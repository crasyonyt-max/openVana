#!/bin/bash
# Zstd-1.5.7  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=zstd-1.5.7.tar.gz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

make prefix=/usr

make prefix=/usr install

rm -v /usr/lib/libzstd.a

cd "$SRC"; rm -rf "$dir"
