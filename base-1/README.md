# openVana Base 1

**Open source operating system.** A deliberately tiny desktop OS: a black
screen, a taskbar with the openVana start button, Chromium, and the ability to
run **Android apps (APK, in tablet mode)** and **Windows programs (EXE/MSI)**.

![openVana start menu](docs/start-menu.png)
![Chromium on openVana](docs/chromium.png)

**Download:** [openvana-base-1-x86_64.iso](https://github.com/crasyonyt-max/openVana/releases/latest) (about 500 MB)

Licensed under the GNU GPL v3 (see `LICENSE`). The kernel remains GPL v2.

## What's inside

| Part | What it is |
|---|---|
| **VanaKernel 2.1** | [VanaKernel 2.1](../vanakernel/2.1/) (desktop profile): Linux 7.3, the long-term Linux, with openVana's own subsystem (`/proc/vanakernel`), boot logo and desktop defaults (less swapping, room for the many memory mappings Wine and Android apps use), plus this edition's config (`kernel/vanakernel.config`): boot drivers built in, Android binder enabled, debugging stripped. |
| **vana-shell** | openVana's desktop (`shell/vana-shell.c`, ~400 lines of C, ~30 KB binary): black background, taskbar, clock, start menu with search, *Install APK…*, *Run EXE…*, restart and shut down. |
| **Chromium** | The browser. Runs natively on Wayland. |
| **APK support** | Waydroid (Android in a container). Configured as a **tablet** (`ro.build.characteristics=tablet`, 160 dpi, so the smallest width is at least 600dp), so apps use their tablet layouts. Each app opens in its own window. |
| **EXE support** | Wine 11 (11.21). Open an `.exe` from the start menu, from Chromium's downloads, or run it directly (binfmt). |
| **Base** | Alpine Linux 3.25 (musl, OpenRC, busybox), labwc window manager, PipeWire audio, iwd Wi-Fi. |

The full package list is `rootfs/packages.txt`. Nothing else is installed:
no terminal, no file manager, no office suite.

## Updates

**December 2026 (3):**
- **VanaKernel 2.1** on **Linux 7.3.11**. Linux 7.3 is the long-term Linux, with security fixes until October 2028; new 7.3.x security releases are picked up automatically.

**December 2026 (2):**
- **VanaKernel 2.1:** VanaKernel is now its own kernel built on Linux 7.3 ([`vanakernel/2.1/`](../vanakernel/2.1/)): a VanaKernel subsystem (`/proc/vanakernel`, `/sys/kernel/vanakernel`), the VanaKernel boot logo instead of Tux, and the desktop profile: less eager swapping and a much higher memory-mapping limit, which Wine games and Android apps need.

**December 2026:**
- **VanaKernel 2.0** on Linux 7.3.9 (was VanaKernel on Linux 6.12 LTS). The configuration was adapted to Linux 7 (new "lazy" preemption for a responsive desktop, the legacy iptables switch Waydroid needs, and the sound core for Intel SOF laptops).
- **Alpine Linux 3.25** (was 3.24), with all its package and security updates.
- **Wine 11.21** (was 11.0), Alpine's newer Wine build with many more fixes for Windows programs and games.

**November 2026:**
- **Wine 11** (was Wine 10). Wine's big yearly release finishes the new WoW64 design, so 32-bit Windows programs run without 32-bit Linux libraries. It also brings better fullscreen handling for games and more than 600 bug fixes.
- **Alpine Linux 3.24** (was 3.22), with all security updates since then.
- **VanaKernel 6.12.120** (was 6.12.113), the newest Linux 6.12 LTS security release. The ISO build now always uses the newest 6.12 release, so future kernel security fixes are picked up automatically.
- **Wi-Fi fixed:** VanaKernel was missing the kernel crypto interfaces that the Wi-Fi service (iwd) needs, so iwd stopped right at start and Wi-Fi could not work. They are now built in, including WPA-Enterprise (certificate) support.

## Build

Needs Docker or Podman and about 15 GB of free disk space. Builds run inside an Alpine container.

```sh
cp ~/Downloads/your-app.apk apks/     # APKs to ship with the OS (optional)
make                                  # -> out/openvana-base-1-x86_64.iso
make run                              # try it in QEMU
```

Optional build settings: `KVER=7.3.x` (kernel version), `ALPINE=v3.25`,
`KEYMAP=de` (keyboard layout), `USERNAME=vana`.

To skip the Android download (about 800 MB) on first boot, put Waydroid's
`system.img` and `vendor.img` in `android-images/` before you build.

## Use

* Write the ISO to a USB stick (for example with `dd` or balenaEtcher) and boot it. It boots straight into the desktop.
* **Super key** or the logo button opens the start menu.
* **Install APK…** installs an Android app, which then appears in the start menu.
* **Run EXE…** runs a Windows program. Programs it installs appear in the start menu.
* To install to disk (UEFI): press Ctrl+Alt+F2, log in as `vana`, then run `doas vana-install /dev/nvme0n1`.

## Layout

```
kernel/    VanaKernel config for Base + build script (the VanaKernel itself is in ../vanakernel)
shell/     vana-shell: background, taskbar, start menu
rootfs/    package list, system config overlay, build script
iso/       initramfs init, GRUB menu, ISO build script
apks/      APKs bundled into the image
branding/  openVana logo (start button)
```

## Requirements

Requires an x86_64 PC with a GPU that Mesa supports (Intel, AMD or virtio).
NVIDIA works only with the open-source nouveau driver, and Android apps run poorly on it.
