#!/bin/bash
# Wheel-0.48.0  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=wheel-0.48.0.tar.gz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

pip3 wheel -w dist --no-cache-dir --no-build-isolation --no-deps $PWD

pip3 install --no-index --find-links dist wheel

cd "$SRC"; rm -rf "$dir"
