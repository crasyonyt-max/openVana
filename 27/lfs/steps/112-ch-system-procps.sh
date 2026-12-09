#!/bin/bash
# Procps-ng-4.0.7  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=procps-ng-4.0.7.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr                           \
            --docdir=/usr/share/doc/procps-ng-4.0.7 \
            --disable-static                        \
            --disable-kill                          \
            --enable-watch8bit                      \
            --with-systemd

make

make install

cd "$SRC"; rm -rf "$dir"
