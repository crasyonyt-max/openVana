#!/bin/bash
# Diffutils-3.12  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=diffutils-3.12.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr

make

make install

cd "$SRC"; rm -rf "$dir"
