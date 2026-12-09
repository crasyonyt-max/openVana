#!/bin/bash
# Cleaning up and Saving the Temporary System  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"

rm -rf /usr/share/{info,man,doc}/*

find /usr/{lib,libexec} -name \*.la -delete

rm -rf /tools
