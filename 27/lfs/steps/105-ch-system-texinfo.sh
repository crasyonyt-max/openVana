#!/bin/bash
# Texinfo-7.3  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=texinfo-7.3.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr

make

make install

make TEXMF=/usr/share/texmf install-tex

cd "$SRC"; rm -rf "$dir"
