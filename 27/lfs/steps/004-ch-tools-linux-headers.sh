#!/bin/bash
# Linux-7.1.8 API Headers  (generated from the LFS book by genscripts.py, phase: host)
set -e
cd "$SRC"
pkg=linux-7.1.8.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

make mrproper

make headers
find usr/include -type f ! -name '*.h' -delete

cp -rv usr/include $LFS/usr

cd "$SRC"; rm -rf "$dir"
