/*
 * Q9-Flux: BCM2711 PCIe root complex with the VL805 xHCI of the Raspberry Pi 4/400.
 *
 * Copyright (c) 2026 Q9-Forge
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Models the part of the Broadcom STB PCIe controller (register block at 0xfd500000) that a
 * polled boot driver needs, the fixed link to the VIA VL805 USB 3.0 controller on bus 1 and the
 * outbound memory window CPU 0x6_0000_0000 -> PCI 0xf800_0000:
 *   0x0000-0x0fff  root port configuration space (kept, no function)
 *   0x4068         PCIE_MISC_PCIE_STATUS: link up (bits 4, 5, 7) once the bridge reset is clear
 *   0x8000-0x8fff  EXT_CFG_DATA: configuration space of the device selected by 0x9000
 *   0x9000         EXT_CFG_INDEX: bus << 20 | device << 15 | function << 12
 * Every other register keeps the last value written. The endpoint is QEMU's xHCI with the
 * VL805 IDs (1106:3483, class 0c0330); the Pi 400 keyboard is a USB HID keyboard on it.
 * PCI DMA addresses are CPU addresses, as with the 1 GiB inbound window the boot driver sets.
 * Interrupts are not delivered (the Q9 boot profile polls).
 */
#include "qemu/osdep.h"
#include "qemu/units.h"
#include "qapi/error.h"
#include "hw/core/sysbus.h"
#include "hw/pci/pci.h"
#include "hw/pci/pci_device.h"
#include "hw/pci/pci_host.h"
#include "hw/usb/usb.h"
#include "system/address-spaces.h"
#include "qom/object.h"

#define TYPE_Q9_BCM2711_PCIE "q9-bcm2711-pcie"
OBJECT_DECLARE_SIMPLE_TYPE(Q9Bcm2711PcieState, Q9_BCM2711_PCIE)
#define TYPE_Q9_VL805_XHCI "q9-vl805-xhci"

void q9_bcm2711_pcie_create(void);

#define Q9_PCIE_BASE        0xfd500000ULL
#define Q9_PCIE_REG_SIZE    0x10000
#define Q9_PCIE_WINDOW_CPU  0x600000000ULL
#define Q9_PCIE_WINDOW_BUS  0xf8000000ULL
#define Q9_PCIE_WINDOW_SIZE (64 * MiB)
#define Q9_PCIE_STATUS      0x4068
#define Q9_PCIE_RGR1_SW     0x9210      /* bit 0: bridge reset */
#define Q9_PCIE_CFG_DATA    0x8000
#define Q9_PCIE_CFG_INDEX   0x9000

struct Q9Bcm2711PcieState {
    PCIHostState parent_obj;
    MemoryRegion regs;
    MemoryRegion pci_mem;
    MemoryRegion pci_io;
    MemoryRegion window;
    uint32_t reg[Q9_PCIE_REG_SIZE / 4];
};

/* The endpoint selected by EXT_CFG_INDEX; only bus 1 holds a device (the VL805). */
static PCIDevice *q9_pcie_target(Q9Bcm2711PcieState *s)
{
    uint32_t index = s->reg[Q9_PCIE_CFG_INDEX / 4];
    unsigned bus = (index >> 20) & 0xff;

    if (bus != 1) {
        return NULL;
    }
    return pci_find_device(PCI_HOST_BRIDGE(s)->bus, 0,
                           PCI_DEVFN((index >> 15) & 31, (index >> 12) & 7));
}

static uint64_t q9_pcie_read(void *opaque, hwaddr addr, unsigned size)
{
    Q9Bcm2711PcieState *s = opaque;

    if (addr >= Q9_PCIE_CFG_DATA && addr < Q9_PCIE_CFG_DATA + 0x1000) {
        PCIDevice *dev = q9_pcie_target(s);
        uint32_t offset = addr - Q9_PCIE_CFG_DATA;

        if (!dev) {
            return size == 4 ? 0xffffffff : (1ULL << (size * 8)) - 1;
        }
        return pci_host_config_read_common(dev, offset, pci_config_size(dev), size);
    }
    if (addr == Q9_PCIE_STATUS) {
        /* PHY link up, DL active, RC mode, as soon as the bridge is out of reset */
        bool reset = s->reg[Q9_PCIE_RGR1_SW / 4] & 1;
        return s->reg[addr / 4] | (reset ? 0x80 : 0xb0);
    }
    if (size == 4) {
        return s->reg[addr / 4];
    }
    return extract32(s->reg[addr / 4], (addr & 3) * 8, size * 8);
}

static void q9_pcie_write(void *opaque, hwaddr addr, uint64_t value, unsigned size)
{
    Q9Bcm2711PcieState *s = opaque;

    if (addr >= Q9_PCIE_CFG_DATA && addr < Q9_PCIE_CFG_DATA + 0x1000) {
        PCIDevice *dev = q9_pcie_target(s);

        if (dev) {
            pci_host_config_write_common(dev, addr - Q9_PCIE_CFG_DATA, pci_config_size(dev),
                                         value, size);
        }
        return;
    }
    if (size == 4) {
        s->reg[addr / 4] = value;
    } else {
        s->reg[addr / 4] = deposit32(s->reg[addr / 4], (addr & 3) * 8, size * 8, value);
    }
}

static const MemoryRegionOps q9_pcie_ops = {
    .read = q9_pcie_read,
    .write = q9_pcie_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
    .impl = { .min_access_size = 1, .max_access_size = 4 },
};

static void q9_pcie_set_irq(void *opaque, int irq, int level)
{
    /* polled: the boot profile disables INTx */
}

static int q9_pcie_map_irq(PCIDevice *dev, int pin)
{
    return 0;
}

static void q9_pcie_realize(DeviceState *dev, Error **errp)
{
    Q9Bcm2711PcieState *s = Q9_BCM2711_PCIE(dev);
    PCIHostState *phb = PCI_HOST_BRIDGE(dev);
    SysBusDevice *sbd = SYS_BUS_DEVICE(dev);

    memory_region_init_io(&s->regs, OBJECT(s), &q9_pcie_ops, s, "q9-bcm2711-pcie-regs",
                          Q9_PCIE_REG_SIZE);
    sysbus_init_mmio(sbd, &s->regs);
    memory_region_init(&s->pci_mem, OBJECT(s), "q9-bcm2711-pcie-mem", 4 * GiB);
    memory_region_init(&s->pci_io, OBJECT(s), "q9-bcm2711-pcie-io", 64 * KiB);
    memory_region_init_alias(&s->window, OBJECT(s), "q9-bcm2711-pcie-window", &s->pci_mem,
                             Q9_PCIE_WINDOW_BUS, Q9_PCIE_WINDOW_SIZE);
    sysbus_init_mmio(sbd, &s->window);
    phb->bus = pci_register_root_bus(dev, "pcie.0", q9_pcie_set_irq, q9_pcie_map_irq, s,
                                     &s->pci_mem, &s->pci_io, 0, 1, TYPE_PCIE_BUS);
}

static void q9_pcie_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = q9_pcie_realize;
    dc->desc = "BCM2711 PCIe root complex (Q9-Flux, polled)";
    dc->user_creatable = false;
    set_bit(DEVICE_CATEGORY_BRIDGE, dc->categories);
}

static void q9_vl805_class_init(ObjectClass *klass, const void *data)
{
    PCIDeviceClass *k = PCI_DEVICE_CLASS(klass);

    k->vendor_id = 0x1106;      /* VIA */
    k->device_id = 0x3483;      /* VL805 USB 3.0 host controller */
    k->revision = 0x01;
}

static const TypeInfo q9_pcie_types[] = {
    {
        .name = TYPE_Q9_BCM2711_PCIE,
        .parent = TYPE_PCI_HOST_BRIDGE,
        .instance_size = sizeof(Q9Bcm2711PcieState),
        .class_init = q9_pcie_class_init,
    }, {
        .name = TYPE_Q9_VL805_XHCI,
        .parent = "qemu-xhci",
        .class_init = q9_vl805_class_init,
    },
};
DEFINE_TYPES(q9_pcie_types)

/*
 * Create the root complex at 0xfd500000 (over the unimplemented peripheral range), the
 * outbound window at 0x6_0000_0000, the VL805 on bus 1 and the built-in Pi 400 keyboard.
 */
void q9_bcm2711_pcie_create(void)
{
    DeviceState *dev = qdev_new(TYPE_Q9_BCM2711_PCIE);
    SysBusDevice *sbd = SYS_BUS_DEVICE(dev);
    PCIDevice *xhci;
    BusState *usb;

    object_property_add_child(qdev_get_machine(), "q9-pcie", OBJECT(dev));
    sysbus_realize_and_unref(sbd, &error_fatal);
    sysbus_mmio_map_overlap(sbd, 0, Q9_PCIE_BASE, 1);
    sysbus_mmio_map(sbd, 1, Q9_PCIE_WINDOW_CPU);
    xhci = pci_create_simple(PCI_HOST_BRIDGE(dev)->bus, PCI_DEVFN(0, 0), TYPE_Q9_VL805_XHCI);
    usb = QLIST_FIRST(&DEVICE(xhci)->child_bus);
    usb_create_simple(USB_BUS(usb), "usb-kbd");
}
