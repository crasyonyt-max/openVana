#!/bin/bash
# Cleaning Up  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"

rm -rf /tmp/{*,.*}

find /usr/lib /usr/libexec -name \*.la -delete

find /usr -depth -name $(uname -m)-lfs-linux-gnu\* | xargs rm -rf

userdel -r tester
