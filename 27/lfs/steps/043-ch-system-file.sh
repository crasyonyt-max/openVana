#!/bin/bash
# File-5.48  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=file-5.48.tar.gz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr

make

make install

cd "$SRC"; rm -rf "$dir"
