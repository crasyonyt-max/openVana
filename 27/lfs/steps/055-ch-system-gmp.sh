#!/bin/bash
# GMP-6.3.0  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=gmp-6.3.0.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

ABI=32 ./configure ...

sed -i '/long long t1;/,+1s/()/(...)/' configure

./configure --prefix=/usr    \
            --enable-cxx     \
            --disable-static \
            --docdir=/usr/share/doc/gmp-6.3.0

make
make html

cat $(find -name '*.log') | grep -c ^PASS

make install
make install-html

cd "$SRC"; rm -rf "$dir"
