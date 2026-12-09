#!/bin/bash
# Jinja2-3.1.6  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=jinja2-3.1.6.tar.gz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

pip3 wheel -w dist --no-cache-dir --no-build-isolation --no-deps $PWD

pip3 install --no-index --find-links dist Jinja2

cd "$SRC"; rm -rf "$dir"
