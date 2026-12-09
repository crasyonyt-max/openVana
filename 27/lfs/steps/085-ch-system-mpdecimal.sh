#!/bin/bash
# mpdecimal-4.0.1  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=mpdecimal-4.0.1.tar.gz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr    \
            --disable-static \
            --docdir=/usr/share/doc/mpdecimal-4.0.1

make

make install

cd "$SRC"; rm -rf "$dir"
