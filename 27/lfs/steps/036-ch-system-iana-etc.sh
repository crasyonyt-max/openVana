#!/bin/bash
# Iana-Etc-20260805  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=iana-etc-20260805.tar.gz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

cp -v services protocols /etc

cd "$SRC"; rm -rf "$dir"
