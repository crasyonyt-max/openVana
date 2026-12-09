#!/bin/bash
# Libpipeline-1.5.8  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=libpipeline-1.5.8.tar.gz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr

make

make install

cd "$SRC"; rm -rf "$dir"
