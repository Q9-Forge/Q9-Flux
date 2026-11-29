#!/usr/bin/env python3
"""
Q9-Gate Tool (invoked by Claude CLI via Bash when /agent is enabled).

Sends an exec / read / write request over localhost RPC (port 2098) to
q9ai_bridge.py, which forwards it through the single /x8 serial channel
to q9ai on OS-9/68k (with [y/N/a] user gate approval).
"""

import json
import os
import socket
import sys


def call_gate(req: dict) -> dict:
    port = int(os.environ.get("Q9_GATE_RPC_PORT", "2098"))
    s = socket.create_connection(("127.0.0.1", port), timeout=180)
    s.settimeout(180)
    payload = (json.dumps(req) + "\n").encode("utf-8")
    s.sendall(payload)
    buf = bytearray()
    while True:
        chunk = s.recv(4096)
        if not chunk:
            break
        buf.extend(chunk)
        if b"\n" in chunk:
            break
    s.close()
    line = buf.split(b"\n", 1)[0].decode("utf-8", errors="replace")
    return json.loads(line)


def main():
    if len(sys.argv) < 3:
        print("Usage: q9_gate_tool.py <exec|read|write> <arg>", file=sys.stderr)
        sys.exit(2)

    op = sys.argv[1].lower()
    arg = " ".join(sys.argv[2:]) if op == "exec" else sys.argv[2]

    req = {"op": op, "arg": arg}
    if op == "write":
        req["body"] = sys.stdin.read()

    try:
        res = call_gate(req)
    except Exception as exc:
        print(f"[Gate RPC Error: {exc}]", file=sys.stderr)
        sys.exit(1)

    if not res.get("ok"):
        print(res.get("output", "[Denied or failed]"), file=sys.stderr)
        sys.exit(1)

    out = res.get("output", "")
    if out:
        sys.stdout.write(out)
        if not out.endswith("\n"):
            sys.stdout.write("\n")


if __name__ == "__main__":
    main()
