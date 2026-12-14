#!/bin/bash
# openVana 27: turn the finished LFS base into openVana 27 (runs inside the chroot).
set -euo pipefail

# ---- identity ----
echo openvana27 > /etc/hostname
cat > /etc/hosts <<'H'
127.0.0.1  localhost
127.0.1.1  openvana27
::1        localhost ip6-localhost ip6-loopback
H
cat > /etc/os-release <<'R'
NAME="openVana"
VERSION="27"
ID=openvana
VERSION_ID=27
PRETTY_NAME="openVana 27"
BUILD_ID="lfs-13.1-systemd"
HOME_URL="https://github.com/crasyonyt-max/openVana"
BUG_REPORT_URL="https://github.com/crasyonyt-max/openVana/issues"
R
echo 27 > /etc/openvana-release
printf '\nopenVana 27 \\n \\l\n\n' > /etc/issue

# ---- locale, console, time ----
echo 'LANG=C.UTF-8' > /etc/locale.conf
echo 'KEYMAP=us' > /etc/vconsole.conf
ln -sfn /usr/share/zoneinfo/UTC /etc/localtime

# ---- network: every wired card gets DHCP, DNS through systemd-resolved ----
mkdir -p /etc/systemd/network
cat > /etc/systemd/network/20-wired.network <<'N'
[Match]
Name=en* eth*

[Network]
DHCP=yes
N
ln -sfn ../run/systemd/resolve/stub-resolv.conf /etc/resolv.conf
systemctl enable systemd-networkd systemd-resolved
mkdir -p /etc/systemd/system/systemd-networkd-wait-online.service.d
printf '[Service]\nExecStart=\nExecStart=/usr/lib/systemd/systemd-networkd-wait-online --any --timeout=20\n' \
    > /etc/systemd/system/systemd-networkd-wait-online.service.d/openvana.conf

# ---- vpm, the openVana 27 package manager ----
install -m755 /openvana-build/vpm/vpm /usr/bin/vpm
mkdir -p /etc/vpm/keys && install -m644 /openvana-build/vpm/keys/*.pem /etc/vpm/keys/
mkdir -p /var/lib/vpm/installed /var/cache/vpm
echo "repo = https://github.com/crasyonyt-max/openVana/releases/download/vpm-27" > /etc/vpm.conf

# ---- live session: log in automatically (vana-login skips its login screen for root once) ----
passwd -d root >/dev/null
mkdir -p /etc/openvana && echo root > /etc/openvana/autologin
mkdir -p /etc/systemd/system/getty@tty1.service.d
cat > /etc/systemd/system/getty@tty1.service.d/autologin.conf <<'A'
[Service]
ExecStart=
ExecStart=-/sbin/agetty --noclear --autologin root %I $TERM
A
# ---- login shell: /etc/profile runs the scripts in /etc/profile.d (e.g. the desktop start) ----
cat > /etc/profile <<'P'
# /etc/profile — openVana 27
export PATH=/usr/local/bin:/usr/bin:/usr/sbin
[ "$EUID" = 0 ] || PATH=/usr/local/bin:/usr/bin
export LANG=${LANG:-C.UTF-8}
export PS1='\[\e[1;35m\]\u@\h\[\e[0m\]:\[\e[1;36m\]\w\[\e[0m\]\$ '
for f in /etc/profile.d/*.sh; do [ -r "$f" ] && . "$f"; done
unset f
P

cat > /etc/motd <<'M'

  openVana 27
  Package manager:  vpm update | vpm search NAME | vpm install NAME

M
systemctl set-default multi-user.target
