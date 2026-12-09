#!/bin/bash
# Libelf from Elfutils-0.195  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=elfutils-0.195.tar.bz2
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr        \
            --disable-debuginfod \
            --enable-libdebuginfod=dummy

make -C lib
make -C libelf

make -C libelf install
install -vm644 config/libelf.pc /usr/lib/pkgconfig
rm /usr/lib/libelf.a

cd "$SRC"; rm -rf "$dir"
