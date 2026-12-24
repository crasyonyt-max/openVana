# VanaKernel

VanaKernel is openVana's own kernel. It is not written from scratch: it is Linux with openVana's
own subsystem (`/proc/vanakernel`, `/sys/kernel/vanakernel`), patches, tuning profiles and boot
logo on top. Each version is built on one Linux series and follows its security releases.

| Version | Based on | Used now by | Next | Folder |
|---|---|---|---|---|
| **VanaKernel 2.2** | Linux 7.4 (newest Linux) | — | openVana 27 | [`2.2/`](2.2/) |
| **VanaKernel 2.1** | Linux 7.3 (long-term Linux, until October 2028) | openVana 27 | openVana Base 1, openVana Server 1.0 (Hydra) | [`2.1/`](2.1/) |
| VanaKernel 2.0 | Linux 7.3.9 (without its own subsystem) | openVana Base 1, openVana Server 1.0 (Hydra) | — | — |

Older: VanaKernel on Linux 6.12 LTS.

Each folder is complete on its own: `kver.sh` prints the Linux release to build, `apply.sh`
turns a Linux source tree into that VanaKernel version. See the folder's README for details.

VanaKernel is licensed like Linux: GPL-2.0.
