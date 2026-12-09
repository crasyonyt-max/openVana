#!/bin/bash
# Gperf-3.3  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=gperf-3.3.tar.gz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr --docdir=/usr/share/doc/gperf-3.3

make

make install

cd "$SRC"; rm -rf "$dir"
