#!/bin/bash
# Bc-7.0.3  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=bc-7.0.3.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

CC='gcc -std=c99' ./configure --prefix=/usr -G -O3 -r

make

make install

cd "$SRC"; rm -rf "$dir"
