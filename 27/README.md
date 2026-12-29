# openVana 27

A complete everyday desktop operating system, built entirely from source:
its own package manager **vpm**, its own kernel
**VanaKernel 2.2**, and a desktop written from scratch in a synthwave design.

> **Status: all 6 stages done, in development.** The base system, graphics, sound, the desktop
> (window manager, taskbar, start menu, quick settings, notifications, lock screen, boot animation)
> and the apps Files, Settings, Notepad, Vana Browser, Wine and the graphical installer work.
> Next: the final `27` release.

![openVana 27 desktop](docs/desktop.png)

## Plan

| Area | openVana 27 |
|---|---|
| **Base** | Linux From Scratch 13.1 (systemd), everything compiled from source |
| **Kernel** | [VanaKernel 2.2](../vanakernel/2.2/) (gaming profile, switchable while running): Linux 7.4 with openVana's own subsystem, profiles and boot logo, plus NTSync (Wine games), Intel SOF audio, Wi-Fi, live boot |
| **Packages** | `vpm`: openVana's own package manager, packages built on GitHub |
| **Desktop** | Built from scratch: window manager (wlroots), taskbar with the striped "27" start button, start menu, quick settings, notifications, lock screen, settings |
| **Design** | Synthwave: neon pink `#FF2BD6`, cyan `#3FD7FF`, violet `#8A3BFF`, night blue `#0B0420`; angular, slanted shapes |
| **Browser** | Vana Browser (WebKitGTK) |
| **Files** | Own file explorer, opens `.exe` with Wine |
| **Boot** | Synthwave boot animation and startup sound |

## Roadmap

1. **Base:** LFS, VanaKernel, `vpm`, bootable live ISO (text mode). *Done.*
2. **Graphics and sound:** Mesa, Wayland, PipeWire. *Done (3D and sound tested in a VM).*
3. **Desktop stage 1:** window manager, taskbar, start menu, wallpaper. *Done.*
4. **Desktop stage 2:** quick settings, notifications, lock and login screen, boot animation. *Done.*
5. **Desktop stage 3:** settings app, file explorer, graphical installer. *Done (install tested in a VM).*

   ![Files](docs/files.png)
   ![Settings](docs/settings.png)
   ![Installer](docs/installer.png)
6. **Apps:** Vana Browser, Notepad, Wine. *Done (tested in a VM).*

   ![Vana Browser](docs/browser.png)
   ![Notepad](docs/notepad.png)
   ![Wine](docs/wine.png)

   Video and audio in the browser come from GStreamer and FFmpeg (no DRM sites like Netflix).
   Wine includes Mono and Gecko, so .NET programs run; `.exe` files open from Files.

   ![Video in Vana Browser](docs/video.png)
   ![.NET program in Wine](docs/dotnet.png)
   ![.exe from Files](docs/files-exe.png)
7. **Polish:** Wi-Fi in Settings (iwd), "Unlock" for system settings (password, through sudo),
   Settings tabs sorted by use. *Done (tested in a VM with simulated Wi-Fi).*

   ![Wi-Fi](docs/wifi.png)
   ![Unlock](docs/unlock.png)

   Files: drag & drop (inside a window, between windows, onto folders and sidebar places;
   moves on the same drive, copies across drives). Pictures, videos, music and web pages
   open in their own **Viewer** window (←/→ steps through the folder, F11 full screen).

   ![Viewer](docs/viewer.png)

   **Login screen** (vana-login + `vanawm --greeter`): pick a person, type the password, or restart /
   shut down. Logging out returns to it. "Log in automatically" is a switch in the installer and in
   Settings → Users. The screen also locks itself after 10 minutes without input
   (`~/.config/openvana/idle-lock`, minutes, 0 = never).

   ![Login](docs/login.png)

   **Files:** right-click menu (Open with…, Extract here, Compress to .zip, Copy path, Move to Trash,
   Properties), a Trash place (restore, empty), thumbnails for pictures and videos, "New text file".

   **Desktop:** icons for the files in ~/Desktop (double click opens), search in the start menu (just type),
   windows snap to the left / right half or full screen at the screen edges (or Super+←/→),
   screenshots with Print (screen) and Shift+Print (area) into Pictures/Screenshots, battery and Wi-Fi in
   the taskbar, and colour themes (Synthwave, Sunset, Ocean, Vaporwave) plus picture wallpapers in
   Settings → Appearance.

   ![Files menu](docs/files-menu.png)
   ![Appearance](docs/appearance.png)

   **More apps:** Music (vana-music, plays ~/Music with GStreamer), System Monitor (CPU, memory, network
   graphs, end programs), Software (browse, install, update and remove vpm packages), and a Welcome tour
   on the first login (look, Wi-Fi, keys, programs). Notepad colours code (C, Python, shell, JS, JSON,
   HTML, Markdown, …).

   **Bluetooth and printing:** BlueZ and CUPS are included. Settings → Bluetooth turns it on, searches,
   pairs, connects and forgets devices; Settings → Printers adds network printers by address (driverless
   IPP Everywhere / AirPrint), prints a test page and picks the default.

   ![Music](docs/music.png)
   ![System Monitor](docs/monitor.png)
   ![Software](docs/software.png)
   ![Welcome](docs/welcome.png)
   ![Printers](docs/printers.png)

   **Signed updates:** `vpm update` only accepts a package list signed with a trusted key
   (`/etc/vpm/keys`, Ed25519). CI signs with the `VPM_SIGNING_KEY` secret; `vpm-keygen` makes a new key pair.

   **Software Update:** Settings → Software Update works like on a phone: it checks by itself when it
   opens (no password needed), lists every package that changes (installed version → new version, size),
   and **Update Now** installs them all after the password, with a progress bar and "Restart now" when
   needed. Your files are safe: vpm never writes to home folders (`/home`, `/root`, `/mnt`, `/media`,
   `/srv`), keeps configuration files you changed (the new one is saved as `FILE.vpmnew`), copies a file
   of yours to `FILE.vpmsave` before a package puts its own there, and only deletes files that a package
   installed itself. Everything is downloaded and checked before anything changes, and the update
   installs exactly the list that was shown.

   ![Software Update](docs/software-update.png)

## How the base is built

The build scripts are **generated from the LFS book's XML source** (`lfs/genscripts.py`): one
script per book section, in book order. They're committed in `lfs/steps/`, so every command is visible.
Like the official jhalfs tool, the generator follows the book's own markup. Commands marked as
tests, as "don't run" (upgrade notes, interactive commands) or as SysV-only are left out.

To regenerate the steps for a new LFS version:

```sh
git clone --branch 13.1 https://git.linuxfromscratch.org/lfs.git && cd lfs
./git-version.sh systemd
xmllint --xinclude --noent --nonet --dropdtd --output book.xml index.xml   # needs docbook-xml
../27/lfs/genscripts.py book.xml ../27/lfs/steps
```

- **Left out:** test suites, and the parts openVana 27 does itself (kernel, boot loader, network, branding).
- **`lfs/run.sh`:** downloads and verifies the sources, then runs the steps exactly as the book describes: as the user `lfs` for the cross toolchain, then inside the chroot. Finished steps are recorded, so a build can resume.

```sh
sudo ./build.sh all      # LFS base -> openVana setup -> VanaKernel 2.2 -> out/openvana-27-x86_64.iso
```

You need a Linux host with the [LFS host requirements](https://www.linuxfromscratch.org/lfs/view/stable-systemd/chapter02/hostreqs.html),
`/bin/sh` pointing to bash, about 30 GB of disk space, and a few hours.

**Emulators (e.g. Limbo PC Emulator on Android):** the ISO is built for any 64-bit x86 CPU, so it also runs
on emulated ones without 3D graphics; the desktop then draws with the CPU. Choose x86_64, machine `pc`,
CPU `qemu64`, at least 2 GB of memory, VGA `std` (Cirrus works, but only at 800×600), network e1000,
rtl8139, ne2k_pci or pcnet, and sound AC97, ES1370 or Intel HDA (not SB16). Without hardware
acceleration everything is slow.

## vpm

```sh
vpm update                 # fetch the package index
vpm check                  # what an upgrade would change (no root needed; --json / --tsv for programs)
vpm install NAME           # install (with dependencies)
vpm upgrade                # install updates
vpm remove NAME            # remove
vpm search TEXT / list / info NAME / files NAME / owns PATH
```

Packages are `.vpm` files: a zstd tar archive plus a `.VPMINFO` description. Every download
is checked against the SHA-256 checksum in the package index before it is installed.
`vpm-pack` builds packages, and `vpm-index` writes the index. Only one vpm runs at a time, and
everything it installs or removes is written to `/var/log/vpm.log`.

Licensed under the GNU GPL v3; every package keeps its own license.

## Desktop (vanawm)

The openVana 27 desktop is its own Wayland compositor, `vanawm` (`desktop/vanawm`, C, wlroots + Cairo).
It starts automatically after login on the first console (boot with `openvana.console` to stay in text mode).

| Keys | Action |
|---|---|
| Super | Start menu |
| Super+Enter | Terminal |
| Super+Q, Alt+F4 | Close window |
| Super+Up / Super+Down | Maximise / minimise |
| Alt+Tab | Next window |
| Ctrl+Alt+F1…F6 | Switch console |
| Ctrl+Alt+Backspace | Log out |
| Super+E | Files |
| Super+← / Super+→ | Window to the left / right half |
| Super+L | Lock the screen |
| Print / Shift+Print | Screenshot of the screen / an area |
