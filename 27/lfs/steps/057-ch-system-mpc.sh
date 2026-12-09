#!/bin/bash
# MPC-1.4.1  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=mpc-1.4.1.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr    \
            --disable-static \
            --docdir=/usr/share/doc/mpc-1.4.1

make
make html

make install
make install-html

cd "$SRC"; rm -rf "$dir"
