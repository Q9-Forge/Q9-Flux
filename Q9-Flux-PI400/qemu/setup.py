#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         setup.py
# Description:  Installs the Q9 PI400 overlay into the pinned QEMU checkout, so that the raspi4b
#               machine runs the Q9 PI400 boot image unchanged:
#               - a second SD drive (-drive if=sd,index=1) is the card in the EMMC2 slot, where
#                 the Pi 4/400 has its SD socket; index 0 stays on the EMMC/SDHOST bus behind the
#                 GPIO routing, so existing Linux recipes keep working;
#               - firmware properties SET/GET_GPIO_STATE and SET/GET_GPIO_CONFIG (expander GPIOs,
#                 e.g. GPIO 132 = SD I/O voltage) report success;
#               - the clock rate of EMMC2 (clock 12) is 100 MHz as on the board;
#               - machine option pi400=on (-machine raspi4b,pi400=on): a minimal device tree when
#                 no -dtb is given (QEMU adds the memory nodes; the Pi firmware would pass its
#                 own), the BCM2711 PCIe root complex with the VL805 xHCI and the built-in
#                 keyboard (q9_bcm2711_pcie.c), and the firmware property NOTIFY_XHCI_RESET.
#               Usage: setup.py [QEMU source tree]   (default Q9-Flux-PI400/third_party/qemu)
#               Every change is applied once; running it again changes nothing.
# Owner:        afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-17| 0.10| Initial version: EMMC2 card, firmware GPIO properties, EMMC2 clock      | afoe
# 26-12-17| 0.11| pi400=on: device tree, PCIe root complex with VL805 xHCI and keyboard    | afoe
#---------+-----+--------------------------------------------------------------------------+------
from pathlib import Path
import shutil
import sys

root = Path(__file__).resolve().parents[2]
qemu = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / 'Q9-Flux-PI400/third_party/qemu'


#--------------------------------------------------------------------------------------------------
# Function:    add_once
# Description: Insert text after (or before) a unique anchor, unless it is already there.
# Parameter:   Path path                            file in the QEMU tree
#              str anchor                           text that occurs exactly once
#              str addition                         text to insert
#              bool before                          insert before the anchor instead of after it
# Return:      None
#--------------------------------------------------------------------------------------------------
def add_once(path, anchor, addition, before=False):
    text = path.read_text()
    if addition in text:
        return
    if text.count(anchor) != 1:
        raise SystemExit(f'Expected unique anchor in {path}: {anchor!r}')
    path.write_text(text.replace(anchor, addition + anchor if before else anchor + addition, 1))


# --- firmware properties ------------------------------------------------------------------------
add_once(qemu / 'hw/misc/bcm2835_property.c', '        /* Clocks */\n', '''\
        /* Q9: firmware GPIO expander (GPIO 128..135, e.g. 132 = SD I/O voltage).
         * The firmware returns status 0 in the GPIO-number word. */
        case RPI_FWREQ_SET_GPIO_STATE:
        case RPI_FWREQ_SET_GPIO_CONFIG:
            stl_le_phys(&s->dma_as, value + 12, 0);
            resplen = 8;
            break;
        case RPI_FWREQ_GET_GPIO_STATE:
            stl_le_phys(&s->dma_as, value + 12, 0);
            stl_le_phys(&s->dma_as, value + 16, 0);
            resplen = 8;
            break;

''', before=True)
add_once(qemu / 'hw/misc/bcm2835_property.c', '            case RPI_FIRMWARE_UART_CLK_ID:\n', '''\
            case 12:            /* Q9: EMMC2, 100 MHz on the Pi 4/400 */
                stl_le_phys(&s->dma_as, value + 16, 100000000);
                break;
''', before=True)

add_once(qemu / 'hw/misc/bcm2835_property.c', '        /* Clocks */\n', '''\
        /* Q9: the firmware loads the VL805 firmware after a PCIe reset; nothing to do here */
        case RPI_FWREQ_NOTIFY_XHCI_RESET:
            resplen = 4;
            break;

''', before=True)

# --- BCM2711 PCIe root complex + VL805 xHCI ------------------------------------------------------
shutil.copyfile(Path(__file__).resolve().parent / 'q9_bcm2711_pcie.c',
                qemu / 'hw/pci-host/q9_bcm2711_pcie.c')
add_once(qemu / 'hw/pci-host/meson.build', "pci_ss = ss.source_set()\n",
         "pci_ss.add(when: 'CONFIG_RASPI', if_true: files('q9_bcm2711_pcie.c'))\n")

# --- EMMC2 card -----------------------------------------------------------------------------------
add_once(qemu / 'hw/arm/raspi4b.c', '#include <libfdt.h>\n', '''\
#include "system/blockdev.h"
#include "hw/sd/sd.h"
#include "hw/core/qdev-properties-system.h"
''')
add_once(qemu / 'hw/arm/raspi4b.c', 'static void raspi4b_machine_init(MachineState *machine)\n', '''\
/* Q9: SD drive index 1 is the card in the EMMC2 slot (the SD socket of the Pi 4/400). */
static void raspi4b_q9_emmc2_card(BCM2838State *soc)
{
    DriveInfo *di = drive_get(IF_SD, 0, 1);
    BusState *bus = qdev_get_child_bus(DEVICE(&soc->peripherals.emmc2), "sd-bus");
    DeviceState *card;

    if (!di) {
        return;
    }
    if (!bus) {
        error_report("No EMMC2 SD bus");
        exit(1);
    }
    card = qdev_new(TYPE_SD_CARD);
    qdev_prop_set_drive_err(card, "drive", blk_by_legacy_dinfo(di), &error_fatal);
    qdev_realize_and_unref(card, bus, &error_fatal);
}

''', before=True)
add_once(qemu / 'hw/arm/raspi4b.c', '''\
    raspi_base_machine_init(machine, &soc->parent_obj);
''', '''\
    raspi4b_q9_emmc2_card(soc);
    if (s->q9_pi400) {
        q9_bcm2711_pcie_create();
    }
''')

# --- machine option pi400 ----------------------------------------------------------------------
add_once(qemu / 'hw/arm/raspi4b.c', '    BCM2838State soc;\n', '    bool q9_pi400;\n')
add_once(qemu / 'hw/arm/raspi4b.c', 'static void raspi4b_machine_init(MachineState *machine)\n', '''\
void q9_bcm2711_pcie_create(void);

/* Q9: minimal device tree for -machine raspi4b,pi400=on without -dtb (QEMU adds /memory). */
static void *raspi4b_q9_get_dtb(const struct arm_boot_info *info, int *size)
{
    static const char compatible[] = "raspberrypi,400\\0brcm,bcm2711";
    void *fdt = create_device_tree(size);

    if (!fdt) {
        return NULL;
    }
    qemu_fdt_setprop(fdt, "/", "compatible", compatible, sizeof(compatible));
    qemu_fdt_setprop_string(fdt, "/", "model", "Raspberry Pi 400 (Q9-Flux)");
    qemu_fdt_setprop_cell(fdt, "/", "#address-cells", 2);
    qemu_fdt_setprop_cell(fdt, "/", "#size-cells", 1);
    qemu_fdt_add_subnode(fdt, "/chosen");
    return fdt;
}

/* Q9: the Q9 loader copies the tree by its header size; pack it after QEMU's changes. */
static void raspi4b_q9_modify_dtb(const struct arm_boot_info *info, void *fdt)
{
    raspi4_modify_dtb(info, fdt);
    fdt_pack(fdt);
}

static bool raspi4b_get_pi400(Object *obj, Error **errp)
{
    return RASPI4B_MACHINE(obj)->q9_pi400;
}

static void raspi4b_set_pi400(Object *obj, bool value, Error **errp)
{
    RASPI4B_MACHINE(obj)->q9_pi400 = value;
}

''', before=True)
add_once(qemu / 'hw/arm/raspi4b.c', '''\
    s_base->binfo.modify_dtb = raspi4_modify_dtb;
''', '''\
    if (s->q9_pi400) {
        s_base->binfo.get_dtb = raspi4b_q9_get_dtb;
        s_base->binfo.modify_dtb = raspi4b_q9_modify_dtb;
    }
''')
add_once(qemu / 'hw/arm/raspi4b.c', '''\
    mc->init = raspi4b_machine_init;
''', '''\
    object_class_property_add_bool(oc, "pi400", raspi4b_get_pi400, raspi4b_set_pi400);
    object_class_property_set_description(oc, "pi400",
        "Q9-Flux: Raspberry Pi 400 (PCIe with VL805 xHCI and keyboard, device tree without -dtb)");
''')
print(f'Installed Q9 PI400 overlay in {qemu}')
