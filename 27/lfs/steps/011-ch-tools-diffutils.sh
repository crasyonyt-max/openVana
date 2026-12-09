#!/bin/bash
# Diffutils-3.12  (generated from the LFS book by genscripts.py, phase: host)
set -e
cd "$SRC"
pkg=diffutils-3.12.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr   \
            --host=$LFS_TGT \
            gl_cv_func_strcasecmp_works=yes \
            --build=$(./build-aux/config.guess)

make

make DESTDIR=$LFS install

cd "$SRC"; rm -rf "$dir"
