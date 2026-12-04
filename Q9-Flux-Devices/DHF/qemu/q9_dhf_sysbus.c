/* QEMU system-bus frontend for the existing Q9 DHF protocol. */
#include "qemu/osdep.h"
#include "dhf_emu_device.h"
#include "dhf_proto.h"
#include "hw/core/qdev-properties.h"
#include "hw/core/sysbus.h"
#include "qapi/error.h"
#include "qemu/module.h"
#include "system/address-spaces.h"

#define TYPE_Q9_DHF "q9-dhf"
OBJECT_DECLARE_SIMPLE_TYPE(Q9DHFState, Q9_DHF)

#define SCRATCH_SIZE (1024 * 1024)
#define PATH_OFFSET 4096
#define DATA_OFFSET 8192

struct Q9DHFState {
    SysBusDevice parent_obj;
    MemoryRegion mmio;
    char *root;
    bool readonly;
    struct dhf_shared registers;
    uint8_t address_high[8];
    dhf_emu_device_t device;
    uint8_t *scratch;
};

static bool copy_path(Q9DHFState *s, uint64_t guest, uint32_t offset,
                      bool init) {
    if (!guest) {
        return true;
    }
    if (guest > UINT64_MAX - DHF_PATH_MAX) {
        return false;
    }
    for (size_t i = 0; i < DHF_PATH_MAX - 1; i++) {
        uint8_t ch;
        if (address_space_read(&address_space_memory, (hwaddr)guest + i,
                               MEMTXATTRS_UNSPECIFIED, &ch, 1) != MEMTX_OK) {
            return false;
        }
        s->scratch[offset + i] = ch;
        if (!ch || (!init && ch <= 0x20)) {
            s->scratch[offset + i] = 0;
            return true;
        }
    }
    return false;
}

static bool has_path(uint8_t cmd) {
    switch (cmd) {
    case DHF_CMD_INIT:
    case DHF_CMD_CREATE:
    case DHF_CMD_OPEN:
    case DHF_CMD_DELETE:
    case DHF_CMD_MKDIR:
    case DHF_CMD_CHDIR:
    case DHF_CMD_RMDIR:
    case DHF_CMD_RENAME:
    case DHF_CMD_RENAMEAT:
    case DHF_CMD_OPENDIR:
    case DHF_CMD_MKDIR_NATIVE:
        return true;
    default:
        return false;
    }
}

static void execute(Q9DHFState *s, uint8_t command) {
    struct dhf_shared *r = &s->registers;
    uint32_t path_high, data_high;
    memcpy(&path_high, s->address_high, 4);
    memcpy(&data_high, s->address_high + 4, 4);
    uint64_t guest_path = ((uint64_t)ntohl(path_high) << 32) | ntohl(r->a0);
    uint64_t guest_data = ((uint64_t)ntohl(data_high) << 32) | ntohl(r->a1);
    uint32_t count = ntohl(r->d1);
    bool input = command == DHF_CMD_WRITE || command == DHF_CMD_WRITELN;
    bool path2 = command == DHF_CMD_RENAME || command == DHF_CMD_RENAMEAT;
    bool output = command == DHF_CMD_READ || command == DHF_CMD_READLN ||
                  command == DHF_CMD_GETSTT || command == DHF_CMD_GETFD ||
                  command == DHF_CMD_FDINF || command == DHF_CMD_VOLSTORE ||
                  command == DHF_CMD_READDIR;
    size_t length = 0;

    if (has_path(command) && guest_path) {
        if (!copy_path(s, guest_path, PATH_OFFSET, command == DHF_CMD_INIT)) {
            goto invalid;
        }
        r->a0 = htonl(PATH_OFFSET);
    } else {
        r->a0 = 0;
    }
    if (path2 && guest_data) {
        if (!copy_path(s, guest_data, DATA_OFFSET, false)) {
            goto invalid;
        }
        r->a1 = htonl(DATA_OFFSET);
    } else if (command == DHF_CMD_SETFD) {
        length = 16;
        input = true;
    } else if (input || output) {
        length = (command == DHF_CMD_VOLSTORE)
                     ? 16
                     : (command == DHF_CMD_GETSTT
                            ? 64
                            : (command == DHF_CMD_READDIR ? DHF_PATH_MAX + 8
                                                          : count));
    }
    if (length > SCRATCH_SIZE - DATA_OFFSET ||
        (length && (!guest_data || guest_data > UINT64_MAX - length))) {
        goto invalid;
    }
    if (output && length) {
        uint64_t page = guest_data & ~UINT64_C(4095);
        uint64_t last = guest_data + length - 1;
        uint64_t span = (last & ~UINT64_C(4095)) - page + 4096;
        if (!address_space_access_valid(&address_space_memory, page, span, true,
                                        MEMTXATTRS_UNSPECIFIED)) {
            goto invalid;
        }
    }
    if (input && length &&
        (!guest_data ||
         address_space_read(&address_space_memory, guest_data,
                            MEMTXATTRS_UNSPECIFIED, s->scratch + DATA_OFFSET,
                            length) != MEMTX_OK)) {
        goto invalid;
    }
    if ((input || output) && guest_data) {
        r->a1 = htonl(DATA_OFFSET);
    }
    if (output) {
        memset(s->scratch + DATA_OFFSET, 0, length);
    }
    r->command = command;
    if (command == DHF_CMD_CHECK_EXEC) {
        uint32_t handle = ntohl(r->d0);
        if (handle >= DHF_MAX_HANDLES ||
            !s->device.host_fs.handles[handle].in_use) {
            r->status = DHF_ERR_BAD_PATH;
        } else {
            r->status =
                access(s->device.host_fs.handles[handle].path, X_OK) == 0
                    ? DHF_ERR_OK
                    : DHF_ERR_NO_PERMISSION;
        }
        r->command = DHF_CMD_IDLE;
    } else if (command == DHF_CMD_SETATTR_NATIVE) {
        dhf_host_fs_set_native_attr_at(&s->device.host_fs, ntohl(r->d0), count,
                                       &r->status);
        r->command = DHF_CMD_IDLE;
    } else if (command == DHF_CMD_MKDIR_NATIVE) {
        const char *path =
            guest_path ? (const char *)s->scratch + PATH_OFFSET : NULL;
        uint8_t status = DHF_ERR_OK;
        int slot;
        for (slot = DHF_MAX_HANDLES - 1; slot >= 0; slot--) {
            if (!s->device.host_fs.handles[slot].in_use)
                break;
        }
        if (slot < 0) {
            status = DHF_ERR_PATH_FULL;
        } else if (dhf_host_fs_mkdir(&s->device.host_fs, path, 0x3f, &status) ==
                       0 &&
                   dhf_host_fs_open_at(&s->device.host_fs, slot, path,
                                       DHF_MODE_DIR | DHF_MODE_READ,
                                       &status) >= 0) {
            dhf_host_fs_set_native_attr_at(&s->device.host_fs, slot, count,
                                           &status);
            uint8_t ignored;
            dhf_host_fs_close(&s->device.host_fs, slot, &ignored);
        }
        r->status = status;
        r->command = DHF_CMD_IDLE;
    } else {
        dhf_emu_device_process(&s->device);
    }
    if (output && guest_data && r->status == DHF_ERR_OK) {
        if (command == DHF_CMD_READ || command == DHF_CMD_READLN ||
            command == DHF_CMD_READDIR || command == DHF_CMD_GETSTT) {
            length = ntohl(r->d1);
        } else if (command == DHF_CMD_GETFD || command == DHF_CMD_FDINF) {
            length = MIN(count, 256);
        }
        if (length > SCRATCH_SIZE - DATA_OFFSET ||
            address_space_write(&address_space_memory, guest_data,
                                MEMTXATTRS_UNSPECIFIED,
                                s->scratch + DATA_OFFSET, length) != MEMTX_OK) {
            r->status = DHF_ERR_BAD_PATH;
        }
    }
    if (command != DHF_CMD_OPEN && command != DHF_CMD_CREATE &&
        command != DHF_CMD_CHDIR) {
        r->a0 = htonl((uint32_t)guest_path);
    }
    if (command != DHF_CMD_OPEN && command != DHF_CMD_CREATE) {
        r->a1 = htonl((uint32_t)guest_data);
    }
    return;
invalid:
    r->a0 = htonl((uint32_t)guest_path);
    r->a1 = htonl((uint32_t)guest_data);
    r->status = DHF_ERR_BAD_PATH;
    r->command = DHF_CMD_IDLE;
}

static uint64_t dhf_read(void *opaque, hwaddr offset, unsigned size) {
    Q9DHFState *s = opaque;
    if (offset >= sizeof(s->registers))
        return s->address_high[offset - sizeof(s->registers)];
    return ((uint8_t *)&s->registers)[offset];
}

static void dhf_write(void *opaque, hwaddr offset, uint64_t value,
                      unsigned size) {
    Q9DHFState *s = opaque;
    if (offset >= sizeof(s->registers)) {
        s->address_high[offset - sizeof(s->registers)] = value;
    } else if (offset == offsetof(struct dhf_shared, command) && value &&
               value != DHF_CMD_RETURN) {
        execute(s, value);
    } else {
        ((uint8_t *)&s->registers)[offset] = value;
    }
}

static const MemoryRegionOps dhf_ops = {
    .read = dhf_read,
    .write = dhf_write,
    .endianness = DEVICE_NATIVE_ENDIAN,
    .valid = {.min_access_size = 1, .max_access_size = 1},
    .impl = {.min_access_size = 1, .max_access_size = 1},
};

static void dhf_realize(DeviceState *dev, Error **errp) {
    Q9DHFState *s = Q9_DHF(dev);
    if (!s->root || !s->root[0] ||
        strlen(s->root) >= sizeof(s->device.cfg_basepath)) {
        error_setg(
            errp,
            "q9-dhf requires a host root directory shorter than 1024 bytes");
        return;
    }
    s->scratch = g_malloc0(SCRATCH_SIZE);
    if (dhf_emu_device_init_local(&s->device, &s->registers, s->root) != 0) {
        error_setg(errp, "cannot initialize q9-dhf");
        g_clear_pointer(&s->scratch, g_free);
        return;
    }
    dhf_emu_device_set_ram(&s->device, s->scratch, SCRATCH_SIZE);
    g_strlcpy(s->device.cfg_basepath, s->root, sizeof(s->device.cfg_basepath));
    s->device.cfg_readonly = s->readonly;
    s->device.host_fs.readonly = s->readonly;
    s->registers.version = DHF_QEMU_PROTOCOL_VERSION;
}

static void dhf_reset(DeviceState *dev) {
    Q9DHFState *s = Q9_DHF(dev);
    dhf_host_fs_init(&s->device.host_fs, s->root);
    s->device.host_fs.readonly = s->readonly;
    memset(&s->registers, 0, sizeof(s->registers));
    memset(s->address_high, 0, sizeof(s->address_high));
    s->registers.version = DHF_QEMU_PROTOCOL_VERSION;
}

static void dhf_unrealize(DeviceState *dev) {
    Q9DHFState *s = Q9_DHF(dev);
    dhf_emu_device_cleanup(&s->device);
    g_clear_pointer(&s->scratch, g_free);
}

static void dhf_init(Object *obj) {
    Q9DHFState *s = Q9_DHF(obj);
    memory_region_init_io(&s->mmio, obj, &dhf_ops, s, TYPE_Q9_DHF,
                          sizeof(s->registers) + sizeof(s->address_high));
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
}

static const Property dhf_properties[] = {
    DEFINE_PROP_STRING("root", Q9DHFState, root),
    DEFINE_PROP_BOOL("readonly", Q9DHFState, readonly, false),
};

static void dhf_class_init(ObjectClass *klass, const void *data) {
    DeviceClass *dc = DEVICE_CLASS(klass);
    dc->realize = dhf_realize;
    dc->unrealize = dhf_unrealize;
    device_class_set_legacy_reset(dc, dhf_reset);
    device_class_set_props(dc, dhf_properties);
}

static const TypeInfo dhf_type = {
    .name = TYPE_Q9_DHF,
    .parent = TYPE_DYNAMIC_SYS_BUS_DEVICE,
    .instance_size = sizeof(Q9DHFState),
    .instance_init = dhf_init,
    .class_init = dhf_class_init,
};

static void dhf_register_types(void) { type_register_static(&dhf_type); }
type_init(dhf_register_types)
