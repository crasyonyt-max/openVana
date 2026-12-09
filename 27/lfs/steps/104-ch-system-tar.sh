#!/bin/bash
# Tar-1.35  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=tar-1.35.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

patch -Np1 -i ../tar-1.35-acl_fix-1.patch

FORCE_UNSAFE_CONFIGURE=1  \
./configure --prefix=/usr

make

make install
make -C doc install-html docdir=/usr/share/doc/tar-1.35

cd "$SRC"; rm -rf "$dir"
