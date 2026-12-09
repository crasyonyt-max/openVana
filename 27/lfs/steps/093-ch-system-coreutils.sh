#!/bin/bash
# Coreutils-9.11  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=coreutils-9.11.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

patch -Np1 -i ../coreutils-9.11-i18n-1.patch

autoreconf -fv
automake -af
FORCE_UNSAFE_CONFIGURE=1 ./configure \
            --prefix=/usr

make

groupdel dummy

make install

mv -v /usr/bin/chroot /usr/sbin
mv -v /usr/share/man/man1/chroot.1 /usr/share/man/man8/chroot.8
sed -i 's/"1"/"8"/' /usr/share/man/man8/chroot.8

cd "$SRC"; rm -rf "$dir"
