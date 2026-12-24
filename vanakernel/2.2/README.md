# VanaKernel 2.2

VanaKernel 2.2 is openVana's kernel built on **Linux 7.4**, the newest Linux. It is not written
from scratch: it is Linux with openVana's own subsystem, patches, tuning profiles and boot logo
on top. It is made for **openVana 27** (27 still builds 2.1 until it moves over):

| Edition | Name | Default profile | `uname -r` |
|---|---|---|---|
| openVana 27 | VanaKernel 2.2 | gaming | `7.4.x-VanaKernel2.2` |

openVana Base 1 and Server 1.0 get [VanaKernel 2.1](../2.1/) on Linux 7.3, the long-term Linux.

## New in 2.2

- **Linux 7.4** (was 7.3): HDMI 2.1, FreeSync and variable refresh rate on by default for AMD
  graphics, support for newer hardware, and everything else in the newest Linux.
- **Switch the profile while the system runs:**
  `echo server | sudo tee /sys/kernel/vanakernel/profile` changes all profile settings at once,
  `cat /sys/kernel/vanakernel/profile` shows the current one.
- **Choose the profile at boot:** add `vanakernel.profile=desktop` (or `gaming`, `server`) to
  the kernel command line.
- `/proc/vanakernel` shows the profile in use, the built-in default and the current values.
- Linux is shown the way kernel.org names it ("Linux 7.4", not "7.4.0").
- Android Binder is detected in its new Linux 7.4 form (Rust Binder).
- Fix: each edition's own default hostname is no longer replaced by "openvana".

## What makes it VanaKernel

**Its own subsystem** (`src/vanakernel/`, built into the kernel):

- A **VanaKernel menu** in the kernel configuration: version, edition, default profile, logo.
- **`/proc/vanakernel`**, a summary for people:
  ```
  VanaKernel 2.2
  Edition:   27
  Profile:   gaming (default: gaming)
  Profiles:  desktop gaming server (switch: echo NAME > /sys/kernel/vanakernel/profile)
  Based on:  Linux 7.4
  Release:   7.4.0-VanaKernel2.2
  Features:  vanakernel-identity profile-switching boot-logo ntsync
  Settings:  vm.swappiness=30 vm.max_map_count=1048576 kernel.split_lock_mitigate=0
  ```
- **`/sys/kernel/vanakernel/`** for programs: `name`, `version`, `edition`, `linux`, `features`,
  `profile` (read and write, root only), `default_profile`, `profiles`.
  openVana Settings reads these.
- Its own line in the boot log: `VanaKernel 2.2 (27 edition, gaming profile), based on Linux 7.4`.

**Tuning profiles** (`patches/` set the built-in default, the subsystem switches them):

| | desktop | gaming | server (= Linux) |
|---|---|---|---|
| `vm.swappiness` (how eagerly memory is swapped out) | 30 | 30 | 60 |
| `vm.max_map_count` (memory mappings per program; Wine/Proton games and Android apps need many) | 1048576 | 1048576 | 65530 |
| `kernel.split_lock_mitigate` (pauses programs 10 ms per split lock; causes stutter in some Windows games) | on | **off** | on |

Single values can still be changed with `sysctl`.

**Its own look:** the VanaKernel logo (a synthwave sun with a V) replaces Tux on the boot
console and on the panic screen. `logo/make-logo.py` draws it.

**Build fixes:** objtool gets a large enough signal stack on musl.

## Files

| Path | What it is |
|---|---|
| `VERSION` | VanaKernel version (2.2) |
| `LINUX` | The Linux series it is based on (7.4) |
| `kver.sh` | Prints the newest Linux release of that series (7.4.x security updates come automatically) |
| `apply.sh` | Turns a Linux source tree into VanaKernel: copies `src/` in, applies `patches/` |
| `src/` | New files: the `vanakernel/` subsystem and the logos |
| `patches/` | Changes to existing Linux files |
| `vanakernel.config` | Settings every edition shares |
| `logo/make-logo.py` | Draws the boot and panic logos |

openVana 27's build script (`27/kernel`) calls `kver.sh` and `apply.sh`, then adds its own
configuration fragment (`vanakernel27.config`). A new Linux series (7.5) needs the patches
checked first: `apply.sh` stops the build with a clear message if one no longer applies.

VanaKernel is licensed like Linux: GPL-2.0.
