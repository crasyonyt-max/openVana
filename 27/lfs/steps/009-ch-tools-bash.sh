#!/bin/bash
# Bash-5.3  (generated from the LFS book by genscripts.py, phase: host)
set -e
cd "$SRC"
pkg=bash-5.3.tar.gz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr                      \
            --build=$(sh support/config.guess) \
            --host=$LFS_TGT                    \
            --without-bash-malloc              \
            --docdir=/usr/share/doc/bash-5.3

make

make DESTDIR=$LFS install

ln -sv bash $LFS/bin/sh

cd "$SRC"; rm -rf "$dir"
