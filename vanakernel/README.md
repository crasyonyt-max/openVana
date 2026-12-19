# VanaKernel 2.1

VanaKernel is openVana's own kernel. It is not written from scratch: it is **Linux 7.3** with
openVana's own subsystem, patches, defaults and boot logo on top. For now only **openVana 27**
uses VanaKernel 2.1; Base 1 and Server 1.0 stay on VanaKernel 2.0 (Linux 7.3.9). The profiles
for all editions are ready:

| Edition | Name | Profile | `uname -r` |
|---|---|---|---|
| openVana Base 1 (later) | VanaKernel 2.1 | desktop | `7.3.x-VanaKernel2.1` |
| openVana Server 1.0 (later) | VanaKernel 2.1 Hydra | server | `7.3.x-vanakernel2.1-hydra` |
| openVana 27 | VanaKernel 2.1 | gaming | `7.3.x-VanaKernel2.1` |

## What makes it VanaKernel

**Its own subsystem** (`src/vanakernel/`, built into the kernel):

- A **VanaKernel menu** in the kernel configuration: version, edition, tuning profile, logo.
- **`/proc/vanakernel`**, a summary for people:
  ```
  VanaKernel 2.1
  Edition:   27
  Profile:   gaming
  Based on:  Linux 7.3.10
  Release:   7.3.10-VanaKernel2.1
  Features:  vanakernel-identity profile-gaming boot-logo no-split-lock-slowdown ntsync zstd-modules
  Defaults:  vm.swappiness=30 vm.max_map_count=1048576
  ```
- **`/sys/kernel/vanakernel/`** for programs: `name`, `version`, `edition`, `profile`, `linux`,
  `features`. openVana Settings and the Server login message read these.
- Its own line in the boot log: `VanaKernel 2.1 (27, gaming profile), based on Linux 7.3.10`.

**Changed Linux behaviour** (`patches/`), chosen by the profile:

| | desktop | gaming | server (= Linux) |
|---|---|---|---|
| `vm.swappiness` (how eagerly memory is swapped out) | 30 | 30 | 60 |
| `vm.max_map_count` (memory mappings per program; Wine/Proton games and Android apps need many) | 1048576 | 1048576 | 65530 |
| Split-lock slowdown (pauses programs 10 ms per split lock; causes stutter in some Windows games) | on | **off** | on |

All three can still be changed at runtime with `sysctl`.

**Its own look:** the VanaKernel logo (a synthwave sun with a V) replaces Tux on the boot
console and on the panic screen. `logo/make-logo.py` draws it.

**Build fixes:** objtool gets a large enough signal stack on musl (openVana Base builds on Alpine).

## Files

| Path | What it is |
|---|---|
| `VERSION` | VanaKernel version (2.1) |
| `LINUX` | The Linux series it is based on (7.3) |
| `kver.sh` | Prints the newest Linux release of that series (security updates come automatically) |
| `apply.sh` | Turns a Linux source tree into VanaKernel: copies `src/` in, applies `patches/` |
| `src/` | New files: the `vanakernel/` subsystem and the logos |
| `patches/` | Changes to existing Linux files |
| `vanakernel.config` | Settings every edition shares |
| `logo/make-logo.py` | Draws the boot and panic logos |

openVana 27's build script (`27/kernel`) calls `kver.sh` and
`apply.sh`, then adds its own configuration fragment (`vanakernel27.config`). New 7.3.x releases are used automatically.
A new Linux series (7.4) needs the patches checked first: `apply.sh` stops the build with a clear
message if one no longer applies.

VanaKernel is licensed like Linux: GPL-2.0.
