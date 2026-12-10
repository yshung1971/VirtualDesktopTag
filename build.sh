#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"
mkdir -p build dist

zig_lib_dir="$(zig env | sed -n 's/.*"lib_dir": "\(.*\)",/\1/p')"
build_date="$(date +%Y-%m-%d)"

zig rc \
  /c65001 \
  /:auto-includes gnu \
  /:output-format coff \
  /:target x86_64 \
  /fo build/resources.o \
  res/resources.rc

zig cc \
  --target=x86_64-windows-gnu \
  -std=c11 \
  -Os \
  -s \
  -isystem "$zig_lib_dir/libc/include/any-windows-any" \
  -fno-builtin \
  -fno-ident \
  -fno-stack-protector \
  -fno-asynchronous-unwind-tables \
  -fno-unwind-tables \
  -ffunction-sections \
  -fdata-sections \
  "-DAPP_BUILD_DATE_TEXT=\"$build_date\"" \
  -nostdlib \
  -Wl,--gc-sections \
  -Wl,--subsystem,windows \
  -Wl,--entry,wWinMainCRTStartup \
  -o dist/VirtualDesktopTag.exe \
  src/main.c \
  build/resources.o \
  -lkernel32 \
  -luser32 \
  -lgdi32 \
  -lshell32 \
  -ladvapi32

printf 'Built dist/VirtualDesktopTag.exe (%s bytes)\n' \
  "$(stat -c %s dist/VirtualDesktopTag.exe)"
