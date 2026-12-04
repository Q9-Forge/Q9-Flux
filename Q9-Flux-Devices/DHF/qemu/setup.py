#!/usr/bin/env python3
"""Install the Q9 DHF development overlay into the pinned QEMU checkout."""
from pathlib import Path
import shutil
import sys

root = Path(__file__).resolve().parents[3]
qemu = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / 'Q9-Flux-PI400/third_party/qemu'
source = root / 'Q9-Flux-Devices/DHF'
legacy = root / 'Q9-Flux-68k/src/devices/dhf'
destination = qemu / 'hw/misc/q9-dhf'
destination.mkdir(parents=True, exist_ok=True)
for name in ('dhf_host_fs.h', 'dhf_proto.h', 'dhf_shared.h'):
    shutil.copyfile(source / 'include' / name, destination / name)
for name in ('dhf_emu_device.h', 'dhf_socket.h'):
    shutil.copyfile(legacy / name, destination / name)
for path in (source / 'src/dhf_host_fs.c', legacy / 'dhf_emu_device.c', legacy / 'dhf_socket_client.c'):
    content = path.read_text().replace('../include/dhf_host_fs.h', 'dhf_host_fs.h').replace('../include/dhf_proto.h', 'dhf_proto.h')
    (destination / path.name).write_text('#include "qemu/osdep.h"\n' + content)
shutil.copyfile(source / 'qemu/q9_dhf_sysbus.c', destination / 'q9_dhf_sysbus.c')

def add_once(path, anchor, addition):
    text = path.read_text()
    if addition not in text:
        if text.count(anchor) != 1:
            raise SystemExit(f'Expected unique anchor in {path}')
        path.write_text(text.replace(anchor, anchor + addition, 1))

add_once(qemu / 'hw/misc/meson.build',
         "system_ss.add(when: 'CONFIG_EDU', if_true: files('edu.c'))\n",
         "system_ss.add(files('q9-dhf/q9_dhf_sysbus.c', 'q9-dhf/dhf_emu_device.c', 'q9-dhf/dhf_host_fs.c', 'q9-dhf/dhf_socket_client.c'))\n")
add_once(qemu / 'hw/arm/virt.c',
         '    machine_class_allow_dynamic_sysbus_dev(mc, TYPE_RAMFB_DEVICE);\n',
         '    machine_class_allow_dynamic_sysbus_dev(mc, "q9-dhf");\n')
add_once(qemu / 'hw/core/sysbus-fdt.c',
         '    TYPE_BINDING(TYPE_RAMFB_DEVICE, no_fdt_node),\n',
         '    TYPE_BINDING("q9-dhf", no_fdt_node),\n')
print(f'Installed Q9 DHF overlay in {qemu}')
