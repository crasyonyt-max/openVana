#!/bin/bash
# Sed-4.10  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=sed-4.10.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr

make
make html

make install
install -vDm644 doc/sed.html -t /usr/share/doc/sed-4.10

cd "$SRC"; rm -rf "$dir"
