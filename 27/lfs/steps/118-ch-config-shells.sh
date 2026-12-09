#!/bin/bash
# Creating the /etc/shells File  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"

cat > /etc/shells << "EOF"
# Begin /etc/shells

/bin/sh
/bin/bash

# End /etc/shells
EOF
