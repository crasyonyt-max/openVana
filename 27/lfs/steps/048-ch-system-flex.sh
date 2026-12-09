#!/bin/bash
# Flex-2.6.4  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=flex-2.6.4.tar.gz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr    \
            --disable-static \
            --docdir=/usr/share/doc/flex-2.6.4

make

make install

ln -sv flex   /usr/bin/lex
ln -sv flex.1 /usr/share/man/man1/lex.1

cd "$SRC"; rm -rf "$dir"
