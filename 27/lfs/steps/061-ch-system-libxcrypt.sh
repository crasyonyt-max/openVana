#!/bin/bash
# Libxcrypt-4.5.2  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=libxcrypt-4.5.2.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

sed -i '/strchr/s/const//' lib/crypt-{sm3,gost}-yescrypt.c

./configure --prefix=/usr                \
            --enable-hashes=strong,glibc \
            --enable-obsolete-api=no     \
            --disable-static             \
            --disable-failure-tokens

make

make install

cd "$SRC"; rm -rf "$dir"
