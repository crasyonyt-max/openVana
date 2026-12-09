#!/bin/bash
# Xz-5.8.3  (generated from the LFS book by genscripts.py, phase: host)
set -e
cd "$SRC"
pkg=xz-5.8.3.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr                     \
            --host=$LFS_TGT                   \
            --build=$(build-aux/config.guess) \
            --disable-static                  \
            --docdir=/usr/share/doc/xz-5.8.3

make

make DESTDIR=$LFS install

rm -v $LFS/usr/lib/liblzma.la

cd "$SRC"; rm -rf "$dir"
