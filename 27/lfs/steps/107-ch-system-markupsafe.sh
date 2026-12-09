#!/bin/bash
# MarkupSafe-3.0.3  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=markupsafe-3.0.3.tar.gz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

pip3 wheel -w dist --no-cache-dir --no-build-isolation --no-deps $PWD

pip3 install --no-index --find-links dist Markupsafe

cd "$SRC"; rm -rf "$dir"
