#!/bin/bash
# Groff-1.24.1  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=groff-1.24.1.tar.gz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

PAGE=<paper_size> ./configure --prefix=/usr

make -j1

make install

cd "$SRC"; rm -rf "$dir"
