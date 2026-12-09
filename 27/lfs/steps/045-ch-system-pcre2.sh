#!/bin/bash
# Pcre2-10.47  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=pcre2-10.47.tar.bz2
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr                       \
            --docdir=/usr/share/doc/pcre2-10.47 \
            --enable-unicode                    \
            --enable-jit                        \
            --enable-pcre2-16                   \
            --enable-pcre2-32                   \
            --enable-pcre2grep-libz             \
            --enable-pcre2grep-libbz2           \
            --enable-pcre2test-libreadline      \
            --disable-static

make

make install

cd "$SRC"; rm -rf "$dir"
