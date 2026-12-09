#!/bin/bash
# Man-pages-6.18  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=man-pages-6.18.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

rm -v man3/crypt*

make -R GIT=false prefix=/usr install

cd "$SRC"; rm -rf "$dir"
