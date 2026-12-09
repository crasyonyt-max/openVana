#!/bin/bash
# Libcap-2.78  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=libcap-2.78.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

sed -i '/install -m.*STA/d' libcap/Makefile

make prefix=/usr lib=lib

make prefix=/usr lib=lib install

cd "$SRC"; rm -rf "$dir"
