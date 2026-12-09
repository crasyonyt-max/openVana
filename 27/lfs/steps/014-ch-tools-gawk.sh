#!/bin/bash
# Gawk-5.4.1  (generated from the LFS book by genscripts.py, phase: host)
set -e
cd "$SRC"
pkg=gawk-5.4.1.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

sed -i 's/extras//' Makefile.in

./configure --prefix=/usr   \
            --host=$LFS_TGT \
            --build=$(build-aux/config.guess)

make

make DESTDIR=$LFS install

cd "$SRC"; rm -rf "$dir"
