#!/bin/bash
# Gawk-5.4.1  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=gawk-5.4.1.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

sed -i 's/extras//' Makefile.in

./configure --prefix=/usr

make

rm -f /usr/bin/gawk-5.4.1
make install

ln -sv gawk.1 /usr/share/man/man1/awk.1

install -vDm644 doc/{awkforai.txt,*.{eps,pdf,jpg}} -t /usr/share/doc/gawk-5.4.1

cd "$SRC"; rm -rf "$dir"
