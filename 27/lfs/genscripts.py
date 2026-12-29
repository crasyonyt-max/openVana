#!/usr/bin/env python3
"""Generate the openVana 27 base build steps from the LFS book (XML source, systemd).

    genscripts.py BOOK.xml OUTDIR

BOOK.xml is the resolved book: in an LFS git checkout run
    ./git-version.sh systemd
    xmllint --xinclude --noent --nonet --dropdtd --output BOOK.xml index.xml
Writes OUTDIR/NNN-<section>.sh (book order) and OUTDIR/phases.txt ("<phase> <script>").
Phases: hostroot (root on the build host), host (user "lfs", chapters 5-6), chroot (7-8).

Like the official jhalfs tool, it follows the book's own markup: commands marked as tests
(remap="test"), "don't run" (role="nodump"), SysV-only (revision="sysv") and the optional
all-locales command (remap="locale-full") are left out; the standard locale set is kept. Also left out are the parts
openVana 27 does itself (partitioning, kernel, boot loader, network, hostname, os-release).
"""
import os, re, sys
import xml.etree.ElementTree as ET

book_xml, outdir = sys.argv[1:3]
root = ET.parse(book_xml).getroot()

SKIP = re.compile(r"^ch-(partitioning|materials|preps)-|^ch-tools-(generalinstructions|changingowner|kernfs|"
                  r"bindmount|kernfsmount|chroot)$|^ch-system-(pkgmgt|aboutdebug)$|^ch-config-(network|hostname|"
                  r"hosts|symlinks|clock|console|locale|systemd-custom|udev|usage)$|^ch-bootable-|^ch-finish-")
DROP_COMMANDS = {                         # interactive / session commands inside otherwise useful sections
    "ch-tools-createfiles": [r"^exec /usr/bin/bash --login"],
    "ch-tools-cleanup": [r"^exit$", r"umount|mountpoint", r"^cd \$LFS", r"tar -c|tar -x"],
}
SKIP_REMAP = {"test", "locale-full"}
NO_ERREXIT = {"ch-system-stripping"}   # the book: strip errors on non-ELF files "can be safely ignored"
REPLACE = {"<xxx>": "UTC", "<paper_size>": "A4"}   # the book's <replaceable> choices for openVana 27
# The ISO runs on other computers than the one that built it (older PCs, emulators such as Limbo with
# a plain "qemu64" CPU), so nothing may be tuned to the build machine's CPU. The book notes both cases.
PORTABLE = {
    "ch-system-libffi": [(r"--with-gcc-arch=native", "--with-gcc-arch=x86-64")],
    "ch-system-gmp": [(r"(\./configure --prefix=/usr\s*\\\n)", r"\1            --enable-fat     \\\n")],
}

def walk(e, excluded=False):
    """yield elements in document order, skipping SysV-only parts"""
    if excluded or e.get("revision") == "sysv":
        return
    yield e
    for c in e:
        yield from walk(c)

def text(e):
    out = e.text or ""
    for c in e:
        inner = text(c)
        out += REPLACE.get(inner, inner) if c.tag == "replaceable" else inner
        out += c.tail or ""
    return out

sections = [el for el in walk(root) if el.tag == "sect1" and el.get("id", "").startswith("ch-")]

os.makedirs(outdir, exist_ok=True)
phases, n, phase = [], 0, "host"
for sect in sections:
    sid = sect.get("id")
    if sid == "ch-tools-creatingminlayout":
        phase = "hostroot"
    elif sid == "ch-tools-binutils-pass1":
        phase = "host"
    elif sid == "ch-tools-creatingdirs":
        phase = "chroot"
    if SKIP.search(sid):
        continue
    blocks = []
    for el in walk(sect):
        if el.tag != "screen":
            continue
        for ui in el.iter("userinput"):
            if ui.get("remap") in SKIP_REMAP:
                continue
            # "nodump" blocks are not run; the standard locale set (remap="locale-test") is the
            # exception: jhalfs installs it too, and openVana needs C.UTF-8 / en_US.UTF-8 etc.
            if el.get("role") == "nodump" and ui.get("remap") != "locale-test":
                continue
            cmd = text(ui).strip()
            for pat, rep in PORTABLE.get(sid, []):
                cmd = re.sub(pat, rep, cmd)
            if any(re.search(p, cmd, re.M) for p in DROP_COMMANDS.get(sid, [])):
                continue
            if cmd:
                blocks.append(cmd)
    if not blocks:
        continue
    title = re.sub(r"\s+", " ", text(sect.find("title"))).strip()
    url = (sect.findtext("sect1info/address") or "").strip()
    tarball = url.rsplit("/", 1)[-1] if ".tar" in url else None
    if sid == "ch-tools-libstdcpp":            # built from the GCC sources
        tarball = next(s.findtext("sect1info/address").strip().rsplit("/", 1)[-1]
                       for s in sections if s.get("id") == "ch-tools-gcc-pass1")
    n += 1
    name = f"{n:03d}-{sid}.sh"
    with open(os.path.join(outdir, name), "w") as f:
        f.write(f"#!/bin/bash\n# {title}  (generated from the LFS book by genscripts.py, phase: {phase})\n")
        f.write("set +e   # errors here are expected and harmless (see the book)\n" if sid in NO_ERREXIT else "set -e\n")
        if tarball:
            f.write(f'cd "$SRC"\npkg={tarball}\ndir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)\n'
                    f'rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"\n\n')
        else:
            f.write('cd "$SRC"\n\n')
        f.write("\n\n".join(blocks) + "\n")
        if tarball:
            f.write('\ncd "$SRC"; rm -rf "$dir"\n')
    phases.append(f"{phase} {name}")
open(os.path.join(outdir, "phases.txt"), "w").write("\n".join(phases) + "\n")
print(f"{n} steps written to {outdir}", file=sys.stderr)
