# openVana Server 1.0

A stable server operating system based on **Debian 13 "trixie"** with its own
kernel, **VanaKernel 2.1 Hydra**. It runs Debian software (`.deb`) natively and
Windows programs (`.exe` / `.msi`) through Wine, with or without a screen.

**Download:** [openVana Server 1.0 release](https://github.com/crasyonyt-max/openVana/releases/tag/server-1)
(`openvana-server-1.0-amd64.iso`)

![openVana Server boot screen](docs/boot.gif)

## Preview

**Holidays 2026/27:** until 6 January 2027 openVana Server wears its Christmas and New Year look: the
holiday wallpaper on the desktop and lock screen; a snowy login screen with a greeting and the openVana
logo in a Santa hat; and a holiday greeting in the console and SSH login banner.

| Desktop | Login screen with the greeting |
|---|---|
| ![Holiday desktop](docs/holiday-desktop.png) | ![Holiday login screen](docs/holiday-login.png) |
| **Lock screen** | **First login** |
| ![Holiday lock screen](docs/holiday-lock.png) | ![GNOME desktop](docs/gnome-desktop.png) |

**GNOME login screen** (the desktop is optional; the installer asks):

![GNOME login screen](docs/gnome-login.png)

**Text mode** (without a desktop): the login banner shows the IP address, kernel, memory and disk.

![Text console](docs/console.png)

**Installer:** text-mode wizard with Debian-style software selection.

![Installer software selection](docs/installer.png)

All screenshots are from openVana Server 1.0 running in a virtual machine.

## What's inside

| Part | Details |
|---|---|
| **Base** | Debian 13 "trixie" (stable), with Debian's security updates |
| **VanaKernel 2.1 Hydra** | [VanaKernel 2.1](../vanakernel/2.1/) (server profile): Linux 7.3, the long-term Linux, with openVana's own subsystem and patches, built from Debian's own kernel configuration plus the Hydra changes, packaged as `.deb` |
| **Fallback kernel** | Debian's stock kernel stays installed as a second boot entry |
| **Boot** | Classic openVana Server splash screen with a scrolling bar, plus the startup sound (if the machine has a sound card) |
| **.deb** | Native: `sudo apt install ./program.deb` |
| **.exe / .msi** | Wine (64- and 32-bit): `vana-exe program.exe`, or run the `.exe` directly |
| **Google Chrome** | Google's official `.deb`, installed automatically on the first start with internet, kept up to date automatically |
| **Desktop (optional)** | GNOME: the installer asks, ticked by default like Debian's installer. Without it the server runs in text mode |
| **Network** | Ethernet (cable). Wi-Fi is not set up |
| **Remote access** | OpenSSH |

### VanaKernel 2.1 Hydra

VanaKernel 2.1 Hydra is the same VanaKernel as openVana Base (`/proc/vanakernel` shows it), with the server profile (upstream Linux defaults),
but it starts from **Debian's tested kernel configuration** for the widest server
hardware support. On top of that it applies the VanaKernel changes
(`kernel/hydra.config`):

- **No KSMBD:** the in-kernel SMB server is switched off (security).
- **No staging or media drivers:** drivers that the kernel itself marks as not yet stable (staging) and the TV/webcam media stack are left out.
- **Graphics:** Debian's proven framebuffer console, plus the QEMU and Limbo emulator graphics drivers.
- **No debug info:** smaller and faster to build.

### Stability and security

- **Debian stable:** the most conservative mainstream Linux base.
- **Automatic security updates:** `unattended-upgrades` installs them every day, without automatic reboots.
- **Firewall on by default:** `ufw` blocks everything except SSH. Open more with e.g. `sudo ufw allow 80/tcp`.
- **fail2ban:** blocks addresses that keep guessing SSH passwords.
- **Locked-down accounts:** root can't log in, also not over SSH. Use your admin user with `sudo`.
- **Never sleeps:** suspend and hibernate are blocked.
- **Hardware watchdog:** a frozen machine restarts itself, if it has one. After a kernel panic it also reboots after 10 seconds.
- **Firmware and microcode:** CPU microcode updates for Intel and AMD, plus common network-card firmware.
- **Bounded logs:** logs are kept across reboots and limited to 500 MB.
- **Disk care:** SMART monitoring (`smartd`), SSD TRIM once a week, and a swap file.
- **Unique per machine:** every installation creates its own machine ID and SSH host keys.
- **Fallback kernel:** if VanaKernel Hydra ever fails to boot, pick "Debian GNU/Linux" in the boot menu.

## Updates

**December 2026 (4):**
- **Christmas and New Year 2027 look**, from 1 December 2026 to 6 January 2027; afterwards everything is back to normal by itself:
  - **Desktop and lock screen:** a holiday wallpaper (northern lights, fireworks, a lit tree and snow, in openVana green). A wallpaper you picked yourself in GNOME Settings stays.
  - **Login screen:** the snowy scene as background (a small login-screen extension that only adds a stylesheet, so GNOME's own theme files stay untouched), the greeting "Merry Christmas and a Happy New Year 2027!" and the openVana logo with a Santa hat.
  - **Console and SSH login banner:** a holiday greeting line.
  - The pictures are drawn by [`branding/src/holiday-wallpaper.py`](branding/src/holiday-wallpaper.py) and [`branding/src/holiday-logo.py`](branding/src/holiday-logo.py); `vana-holiday` switches the look on and off at boot.

**December 2026 (3):**
- **VanaKernel 2.1 Hydra** on **Linux 7.3.11** (`linux-image-7.3.11-vanakernel2.1-hydra`). Linux 7.3 is the long-term Linux, with security fixes until October 2028; new 7.3.x security releases are picked up automatically. The kernel's default hostname is now `openvana-server`.

**December 2026 (2):**
- **VanaKernel 2.1 Hydra:** VanaKernel is now its own kernel built on Linux 7.3 ([`vanakernel/2.1/`](../vanakernel/2.1/)): a VanaKernel subsystem (`/proc/vanakernel`, `/sys/kernel/vanakernel`), the VanaKernel boot logo instead of Tux, and the server profile, which keeps Linux's well-tested defaults. Kernel packages: `linux-image-7.3.x-vanakernel2.1-hydra`; older VanaKernel Hydra versions stay in the boot menu.

**December 2026:**
- **VanaKernel 2.0 Hydra** on Linux 7.3.9 (was VanaKernel Hydra on Linux 6.12 LTS). The kernel packages are now named `linux-image-7.3.9-vanakernel2.0-hydra`; on installed servers the old kernel stays in the boot menu. Debian's stock kernel stays installed as the fallback boot entry.
- All Debian 13 package and security updates up to now (Wine stays Debian's tested version).

## Install

1. Write the ISO to a USB stick (balenaEtcher, Rufus, `dd`) and boot it.
   **Turn off Secure Boot:** VanaKernel Hydra is not signed by Microsoft.
2. The live system logs in automatically. Run:
   ```
   sudo vana-install
   ```
3. The installer asks for the disk, hostname, admin user and password, keyboard layout and time zone. It then installs to the disk, for both UEFI and old-BIOS machines.
4. Reboot and log in, on the screen or with `ssh <user>@<ip-address>`. The IP address is shown at login.

Boot menu options in the live system:
- normal boot,
- **load into RAM** (the USB stick can be removed afterwards),
- **safe mode** (basic graphics, no boot screen),
- **Debian fallback kernel**.

## Everyday use

```sh
sudo apt update && sudo apt upgrade     # updates (security updates also install automatically)
sudo apt install ./something.deb        # install a .deb file
vana-exe setup.exe                      # run a Windows program (no screen needed)
sudo vana-get-chrome                    # install Google Chrome now (otherwise automatic)
fastfetch                               # system info
sudo ufw allow 443/tcp                  # open a port in the firewall
sudo ufw status                         # show firewall rules
```

### GNOME desktop

The installer's **Software selection** step offers the GNOME desktop, ticked by
default as in Debian's installer. The GNOME packages are on the ISO, so this also
works without internet. With GNOME:

- **Login:** the computer starts into the GNOME login screen. SSH works as before.
- **Network:** NetworkManager handles the network cable. GNOME shows the connection, and you can set a fixed IP in *Settings → Network*.
- **Look:** dark design with a green accent and a black background. The login screen shows the openVana Server logo. Chrome, Firefox, Files, Terminal and Settings are pinned in the dock.
- **No sleep:** the machine never suspends itself, neither on the desktop nor at the login screen. Sleep modes are blocked system-wide, because a server must stay reachable.

To add GNOME to a text-mode installation later (needs internet):
`sudo apt install gnome-core network-manager`, then
`sudo systemctl disable --now systemd-networkd systemd-networkd.socket` and reboot.

### Google Chrome

Google's license doesn't allow shipping Chrome inside the ISO. Instead, openVana
Server downloads Google's official `chrome.deb` and installs it automatically on
the first start of an installed system with internet. If there's no connection,
it tries again at the next start. Google's package adds Google's update source,
and Chrome updates install automatically like security updates.

- **Install it now:** `sudo vana-get-chrome`. This also works in the live system.
- **Use it without a screen:** `google-chrome --headless --screenshot https://example.com`

### Static IP

With GNOME: *Settings → Network*. In text mode, network cards get their address by DHCP. For a fixed address, edit
`/etc/systemd/network/20-wired.network`:

```ini
[Match]
Name=en* eth*

[Network]
Address=192.168.1.10/24
Gateway=192.168.1.1
DNS=192.168.1.1
```

Then run `sudo systemctl restart systemd-networkd`.

### Kernel updates

Debian's fallback kernel is updated by `apt` like any Debian package. VanaKernel
Hydra is built here, so new versions are published as `.deb` files on the
[release page](https://github.com/crasyonyt-max/openVana/releases/tag/server-1).
Install one with:

```
sudo apt install ./linux-image-*-vanakernel-hydra_*.deb
```

The matching `linux-headers` package is there too, for drivers that need to be
compiled (DKMS).

## Build

You need Docker or Podman and about 40 GB of disk space. Compiling the kernel takes 1–2 hours.

```sh
make            # -> out/openvana-server-1.0-amd64.iso
make run        # try it in QEMU
```

| Folder | What's in it |
|---|---|
| `kernel/` | VanaKernel Hydra: `hydra.config` + build script (produces `.deb` packages) |
| `rootfs/` | Package list, configuration overlay, root filesystem script, installer (`overlay/usr/sbin/vana-install`) |
| `iso/` | Boot menu + ISO script |
| `branding/src/` | Generators for the boot screen and the startup sound |

Licensed under the GNU GPL v3; the kernel stays GPL v2. Debian packages keep their own licenses (see `/usr/share/doc/*/copyright` on the system).
