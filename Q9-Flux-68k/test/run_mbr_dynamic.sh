#!/usr/bin/env bash
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
IMAGE="$ROOT/local_images/OS9SYS.cf_mbr_test.hda"
# os9 image tool (ToolShed) and the 68k mbr binary (built in Q9-Tools: SYSTEM/mbr); both can be
# set from outside.
OS9="${Q9_OS9:-$(command -v os9 || true)}"
MBR="${Q9_MBR:-$ROOT/os9/mbr/mbr}"

if [[ ! -x "$ROOT/build/native/q9.exe" ]]; then
    echo "Missing: $ROOT/build/native/q9.exe" >&2
    exit 1
fi
if [[ -z "$OS9" || ! -x "$OS9" ]]; then
    echo "Missing: os9 image tool (set Q9_OS9)" >&2
    exit 1
fi
if [[ ! -f "$MBR" ]]; then
    echo "Missing: mbr binary $MBR (set Q9_MBR)" >&2
    exit 1
fi

echo "Replacing mbr in the test image ..."
"$OS9" del "$IMAGE,CMDS/mbr" >/dev/null 2>&1 || true
"$OS9" copy "$MBR" "$IMAGE,CMDS/mbr"

mkdir -p "$ROOT/test/expect/results"

expect -f - "$ROOT" <<'EOF'
set timeout 240
# Shell prompt: "<directory># " (bash, e.g. "/dd/HOME/ROOT# ") or "$" (mshell).
set prompt {(/[^\r\n ]*# |\$ ?)$}
set root [lindex $argv 0]
set config [file join $root test cf emu_mbr_raw_test.q9]
set exe [file join $root build native q9.exe]
set log [file join $root test expect results test_mbr_dynamic.log]

log_file -noappend $log
spawn $exe $config

expect "devices online"
sleep 2
send "\r"
expect -re {User name\?:}
send "super\r"
expect -re {Password[^:]*:}
send "Al35uUbC\r"
expect -re $prompt

send "attr -e -pe /dd/CMDS/BOOTOBJS/d\r"
expect -re $prompt
send "attr -e -pe /dd/CMDS/mbr\r"
expect -re $prompt

send "load /dd/CMDS/BOOTOBJS/d\r"
expect -re $prompt
send "iniz d\r"
expect -re $prompt
send "load /dd/CMDS/mbr\r"
expect -re $prompt

send "chd /dd/PROJECTS\r"
expect -re $prompt
send "mbr /d@ /dd/PROJECTS/pcf.tmpl /dd/PROJECTS/rbf.tmpl\r"
expect {
    -re {Descriptor created:} {}
    timeout { puts "MBR_DESCRIPTOR_MISSING"; exit 1 }
}
expect -re $prompt

send "attr -e -pe /dd/PROJECTS/d0\r"
expect -re $prompt
send "load /dd/PROJECTS/d0\r"
expect -re $prompt
send "iniz d0\r"
expect -re $prompt

send "dir -e /d0\r"
expect -re $prompt
send "free /d0\r"
expect -re $prompt
send "makdir /d0/MBRTEST\r"
expect -re $prompt
send "copy /dd/SYS/motd /d0/MBRTEST/MOTD.TXT\r"
expect -re $prompt
send "list /d0/MBRTEST/MOTD.TXT\r"
expect -re $prompt

send "\x1d"
expect eof
EOF

echo "MBR /d0 test finished. Log: $ROOT/test/expect/results/test_mbr_dynamic.log"
