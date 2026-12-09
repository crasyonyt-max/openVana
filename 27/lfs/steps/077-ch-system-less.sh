#!/bin/bash
# Less-704  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=less-704.tar.gz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr --sysconfdir=/etc

make

make install

cd "$SRC"; rm -rf "$dir"
