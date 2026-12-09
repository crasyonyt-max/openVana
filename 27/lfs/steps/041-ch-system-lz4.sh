#!/bin/bash
# Lz4-1.10.0  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=lz4-1.10.0.tar.gz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

make BUILD_STATIC=no PREFIX=/usr

make BUILD_STATIC=no PREFIX=/usr install

cd "$SRC"; rm -rf "$dir"
