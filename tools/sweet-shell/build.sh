#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

mkdir -p out
clang -target arm64-apple-ios16.0 -O2 -ffreestanding -nostdlib -fno-builtin -fno-stack-protector -Wall -Wextra \
  -c start.S -o out/start.o
clang -target arm64-apple-ios16.0 -O2 -ffreestanding -nostdlib -fno-builtin -fno-stack-protector -Wall -Wextra \
  -c sweet-shell.c -o out/sweet-shell.o

ld64.lld -arch arm64 -platform_version ios 16.0.0 16.0.0 -static -e _start \
  out/start.o out/sweet-shell.o -o out/sweet-shell.unsigned

python3 sign_macho.py out/sweet-shell.unsigned out/ramdisk-init.macho

# Usage: build.sh [DEST]   (DEST defaults to $SHIM_OUT/ramdisk-init.macho)
# fetch-pack.sh / repack.sh pass DEST; SHIM_OUT can be overridden from the environment.
SHIM_OUT="${SHIM_OUT:-$HOME/nokia72-xnu/ddv-shim/out}"
DEST="${1:-$SHIM_OUT/ramdisk-init.macho}"
case "$DEST" in /*) ;; *) echo "build.sh: DEST must be an absolute path (this script cd's): $DEST" >&2; exit 1 ;; esac
if [ -f "$SHIM_OUT/ramdisk-init.macho" ] && [ ! -f "$SHIM_OUT/ramdisk-init.macho.orig" ]; then
	cp -v "$SHIM_OUT/ramdisk-init.macho" "$SHIM_OUT/ramdisk-init.macho.orig"
fi
cp -fv out/ramdisk-init.macho "$DEST"
