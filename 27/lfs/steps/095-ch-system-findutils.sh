#!/bin/bash
# Findutils-4.11.0  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=findutils-4.11.0.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr --localstatedir=/var/lib/locate

make

make install

cd "$SRC"; rm -rf "$dir"
