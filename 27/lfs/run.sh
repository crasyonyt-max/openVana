#!/bin/bash
# openVana 27 base: build Linux From Scratch from the generated steps (see genscripts.py).
#
#   run.sh sources            download + verify the LFS sources
#   run.sh build [LAST]       run all remaining steps (optionally stop after step number LAST)
#
# Finished steps are recorded in $LFS/.openvana-done, so a build can be continued later
# (e.g. split over several CI jobs). Run as root on a Linux host with the LFS host tools.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
export LFS=${LFS:-/mnt/lfs}
JOBS=${JOBS:-$(nproc)}
MIRROR=${MIRROR:-https://ftp.osuosl.org/pub/lfs/lfs-packages/13.1}
DONE=$LFS/.openvana-done
LOGS=${LOGS:-$LFS/../lfs-logs}

sources() {
    mkdir -p "$LFS/sources"; chmod a+wt "$LFS/sources"
    cd "$LFS/sources"
    while read -r url; do
        [ -n "$url" ] || continue
        f=${url##*/}
        [ -s "$f" ] && continue
        curl -fsSL --retry 3 -o "$f" "$MIRROR/$f" || curl -fsSL --retry 3 -o "$f" "$url"
    done < "$HERE/book/wget-list"
    md5sum -c "$HERE/book/md5sums"
}

mount_vfs() {
    mkdir -p "$LFS"/{dev,proc,sys,run}
    mountpoint -q "$LFS/dev" || mount --bind /dev "$LFS/dev"
    mountpoint -q "$LFS/dev/pts" || mount -t devpts devpts -o gid=5,mode=0620 "$LFS/dev/pts"
    mountpoint -q "$LFS/proc" || mount -t proc proc "$LFS/proc"
    mountpoint -q "$LFS/sys" || mount -t sysfs sysfs "$LFS/sys"
    mountpoint -q "$LFS/run" || mount -t tmpfs tmpfs "$LFS/run"
    if [ -h "$LFS/dev/shm" ]; then
        install -d -m 1777 "$LFS$(realpath /dev/shm)"
    else
        mountpoint -q "$LFS/dev/shm" || mount -t tmpfs -o nosuid,nodev tmpfs "$LFS/dev/shm"
    fi
}
umount_vfs() {
    for d in dev/shm dev/pts dev proc sys run; do
        mountpoint -q "$LFS/$d" 2>/dev/null && umount -l "$LFS/$d"
    done
    return 0
}

run_step() {   # phase script
    local phase=$1 script=$2 log=$LOGS/${2%.sh}.log
    mkdir -p "$LFS/openvana-steps"; cp "$HERE/steps/$script" "$LFS/openvana-steps/"; chmod a+rx "$LFS/openvana-steps"
    case $phase in
    hostroot)
        env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin LFS="$LFS" SRC="$LFS/sources" \
            bash -e "$HERE/steps/$script" ;;
    host)
        id lfs >/dev/null 2>&1 || { groupadd lfs; useradd -s /bin/bash -g lfs -m -k /dev/null lfs; }
        chown -R lfs "$LFS"/{usr,var,etc,tools,sources} 2>/dev/null || true
        [ -d "$LFS/lib64" ] && chown lfs "$LFS/lib64"
        su lfs -s /bin/bash -c "env -i HOME=/home/lfs TERM=xterm LFS='$LFS' LC_ALL=POSIX \
            LFS_TGT=x86_64-lfs-linux-gnu PATH='$LFS/tools/bin:/usr/bin:/bin' \
            CONFIG_SITE='$LFS/usr/share/config.site' MAKEFLAGS=-j$JOBS SRC='$LFS/sources' \
            bash +h -e -c 'umask 022; source \"$LFS/openvana-steps/$script\"'" ;;
    chroot)
        if [ ! -e "$LFS/.openvana-chroot" ]; then      # book 7.2: hand everything to root
            chown --from lfs -R root:root "$LFS"/{usr,var,etc,tools}
            [ -d "$LFS/lib64" ] && chown --from lfs -R root:root "$LFS/lib64"
            touch "$LFS/.openvana-chroot"
        fi
        mount_vfs
        chroot "$LFS" /usr/bin/env -i HOME=/root TERM=xterm PATH=/usr/bin:/usr/sbin \
            MAKEFLAGS=-j$JOBS TESTSUITEFLAGS=-j$JOBS SRC=/sources \
            /bin/bash +h -e "/openvana-steps/$script" ;;
    esac > "$log" 2>&1
}

build() {
    local last=${1:-999}
    [ "$(readlink -f /bin/sh)" = "$(readlink -f /bin/bash)" ] || { echo "LFS needs /bin/sh -> bash on the build host"; exit 1; }
    mkdir -p "$LFS" "$LOGS"; touch "$DONE"
    trap umount_vfs EXIT
    while read -r phase script; do
        num=$((10#${script%%-*}))
        [ "$num" -le "$last" ] || break
        grep -qx "$script" "$DONE" && continue
        start=$(date +%s)
        printf '%-48s ' "$script"
        if run_step "$phase" "$script"; then
            echo "ok ($(( $(date +%s) - start ))s)"
            echo "$script" >> "$DONE"
        else
            echo "FAILED"; echo "---- last lines of ${script%.sh}.log:"; tail -n 60 "$LOGS/${script%.sh}.log"
            exit 1
        fi
    done < "$HERE/steps/phases.txt"
}

case ${1:-} in
    sources) sources ;;
    build) shift; build "$@" ;;
    *) echo "usage: run.sh sources | build [LAST]"; exit 2 ;;
esac
