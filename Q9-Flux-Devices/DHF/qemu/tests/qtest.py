#!/usr/bin/env python3
"""Exercise the QEMU DHF device through its MMIO registers and guest RAM."""
import json
import socket
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

qemu = Path(sys.argv[1]).resolve()
high = len(sys.argv) > 2 and sys.argv[2] == '--high'
with tempfile.TemporaryDirectory() as temp:
    root = Path(temp)
    sockpath = root / 'qtest.sock'
    qmppath = root / 'qmp.sock'
    command = [str(qemu), '-machine', 'virt', '-accel', 'tcg', '-m', '4G' if high else '128M',
               '-display', 'none', '-serial', 'none', '-monitor', 'none', '-S',
               '-qtest', f'unix:{sockpath},server=on,wait=off',
               '-qmp', f'unix:{qmppath},server=on,wait=off',
               '-device', f'q9-dhf,root={root}']
    with subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE) as proc:
        try:
            for _ in range(100):
                if sockpath.exists():
                    break
                if proc.poll() is not None:
                    raise RuntimeError(proc.stderr.read().decode())
                time.sleep(0.05)
            with socket.socket(socket.AF_UNIX) as sock:
                sock.connect(str(sockpath))
                stream = sock.makefile('rwb', buffering=0)

                def request(text):
                    stream.write((text + '\n').encode())
                    result = stream.readline().decode().strip()
                    if not result.startswith('OK'):
                        raise AssertionError((text, result))
                    return result

                def write_byte(address, value):
                    request(f'writeb {address:#x} {value:#x}')

                def read_byte(address):
                    return int(request(f'readb {address:#x}').split()[1], 0)

                def write_bytes(address, data):
                    for i, value in enumerate(data):
                        write_byte(address + i, value)

                base, ram = 0x0c000000, 0x100010000 if high else 0x40010000
                assert read_byte(base) == 2
                write_bytes(ram, b'test.txt\0')
                write_bytes(ram + 256, b'hello')
                block = bytearray(32)

                def field(offset, value):
                    struct.pack_into('>I', block, offset, value)

                def transact(cmd):
                    write_bytes(base + 4, block[4:])
                    write_byte(base + 1, cmd)
                    block[2] = read_byte(base + 2)
                    for offset in range(8, 28):
                        block[offset] = read_byte(base + offset)
                    assert block[2] == 0, (cmd, block[2])

                write_bytes(base + 32, struct.pack('>II', ram >> 32, ram >> 32))
                field(8, ram & 0xffffffff)
                field(16, 5)
                field(20, 3)
                field(24, 3)
                transact(1)  # CREATE
                field(12, (ram + 256) & 0xffffffff)
                field(20, 5)
                transact(5)  # WRITE
                assert (root / 'test.txt').read_bytes() == b'hello'
                field(20, 0)
                field(24, 0)
                transact(3)  # SEEK
                # A failed guest-memory write must not advance the file cursor.
                field(12, 0xffff0000)
                field(20, 5)
                write_bytes(base + 36, struct.pack('>I', 0x7f))
                write_bytes(base + 4, block[4:])
                write_byte(base + 1, 4)
                assert read_byte(base + 2) == 201
                write_bytes(base + 36, struct.pack('>I', ram >> 32))
                field(12, (ram + 512) & 0xffffffff)
                field(20, 5)
                transact(4)  # READ
                assert bytes(read_byte(ram + 512 + i) for i in range(5)) == b'hello'
                transact(10)  # CLOSE
                # Reset clears high address registers and releases open paths.
                field(8, ram & 0xffffffff)
                field(16, 5)
                field(24, 1)
                transact(2)
                write_bytes(base + 32, struct.pack('>II', 1, 1))
                with socket.socket(socket.AF_UNIX) as qmp:
                    qmp.connect(str(qmppath))
                    monitor = qmp.makefile('rwb', buffering=0)
                    json.loads(monitor.readline())
                    monitor.write(b'{"execute":"qmp_capabilities"}\n')
                    json.loads(monitor.readline())
                    monitor.write(b'{"execute":"system_reset"}\n')
                    while 'return' not in json.loads(monitor.readline()):
                        pass
                assert all(read_byte(base + offset) == 0 for offset in range(32, 40))
                assert read_byte(base) == 2
                # The previous handle must no longer exist after reset.
                write_bytes(base + 4, bytes(28))
                write_bytes(base + 16, struct.pack('>I', 5))
                write_byte(base + 1, 10)
                assert read_byte(base + 2) == 201
                print('QEMU DHF CREATE, WRITE, SEEK, READ, CLOSE and reset passed')
        finally:
            proc.terminate()
            proc.wait(timeout=10)
