#!/bin/bash
# Automake-1.18.1  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=automake-1.18.1.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr --docdir=/usr/share/doc/automake-1.18.1

make

make install

cd "$SRC"; rm -rf "$dir"
