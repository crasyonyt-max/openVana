#!/bin/bash
# Expat-2.8.3  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=expat-2.8.3.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr    \
            --disable-static \
            --docdir=/usr/share/doc/expat-2.8.3

make

make install

install -v -m644 doc/*.{html,css} /usr/share/doc/expat-2.8.3

cd "$SRC"; rm -rf "$dir"
