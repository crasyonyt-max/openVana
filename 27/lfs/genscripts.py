#!/usr/bin/env python3
"""Generate the openVana 27 base build steps from the LFS book (systemd edition).

    genscripts.py LFS-BOOK-<v>-NOCHUNKS.html wget-list OUTDIR

Writes OUTDIR/NNN-<section>.sh (one per book section, in book order) and
OUTDIR/phases.txt ("<phase> <script>" per line). Phases:
    hostroot  run as root on the build host (minimal $LFS layout)
    host      run as the unprivileged user "lfs" (chapters 5-6: cross toolchain)
    chroot    run inside the chroot (chapters 7-8 and generic chapter-9 files)
Test suites are left out, and so are the parts openVana 27 does itself
(partitioning, kernel, boot loader, network, hostname, locale, os-release).
"""
import html, os, re, sys

book_file, wget_list, outdir = sys.argv[1:4]
book = open(book_file, encoding="utf-8").read()
tarballs = [l.strip().rsplit("/", 1)[-1] for l in open(wget_list) if l.strip()]

# ---- what openVana 27 does with each part of the book -------------------------------
SKIP = re.compile(r"^ch-(partitioning|materials|preps)-|^ch-tools-(generalinstructions|changingowner|kernfs|"
                  r"bindmount|kernfsmount|chroot)$|^ch-system-(pkgmgt|aboutdebug)$|^ch-config-(network|hostname|"
                  r"hosts|symlinks|clock|console|locale|systemd-custom)$|^ch-bootable-|^ch-finish-")
ONLY_BLOCKS = {                      # sections where only some command blocks apply
    "ch-tools-createfiles": [0, 1, 2, 3, 4, 6],    # not "exec bash --login"
    "ch-tools-cleanup": [0, 1, 2],                 # the rest is leaving the chroot / backups
}
TEST = re.compile(r"^\s*(\S+\s+)*?(make|ninja)\b[^\n]*\b(check|test|tests|test_harness|check-root|check_local)\b"
                  r"|\bsu (-s \S+ )?tester\b|chown -R tester|test_summary|groupadd -g 102 dummy"
                  r"|bash tests/run\.sh|make test TESTOPTS|TEST_JOBS=", re.M)
TARBALL_PREFIX = {"linux-headers": "linux-", "libstdcpp": "gcc-", "tcl": "tcl", "expect": "expect",
                  "libelf": "elfutils-", "dbus": "dbus-", "sqlite": "sqlite-autoconf-",
                  "flit-core": "flit_core-", "Python": "Python-"}

def text(fragment):
    return html.unescape(re.sub(r"<[^>]+>", "", fragment))

heads = [(m.start(), m.group(1)) for m in re.finditer(r'<a id="(ch-[A-Za-z0-9-]+)"\s+name=', book)]
os.makedirs(outdir, exist_ok=True)
phases, n, phase = [], 0, "host"
for i, (pos, sid) in enumerate(heads):
    body = book[pos:heads[i + 1][0] if i + 1 < len(heads) else len(book)]
    if sid == "ch-tools-creatingminlayout":
        phase = "hostroot"
    elif sid == "ch-tools-binutils-pass1":
        phase = "host"
    elif sid == "ch-tools-creatingdirs":
        phase = "chroot"
    if SKIP.search(sid):
        continue
    blocks = [text(c) for c in re.findall(
        r'<pre class="(?:userinput|root)"><kbd class=\s*"command">(.*?)</kbd></pre>', body, re.S)]
    if sid in ONLY_BLOCKS:
        blocks = [b for k, b in enumerate(blocks) if k in ONLY_BLOCKS[sid]]
    def drop_tests(b):
        first = next((l for l in b.splitlines() if l.strip()), "")
        if TEST.search(first):
            return ""                       # a test block (incl. "su tester" here-documents)
        kept, skip = [], False
        for line in b.splitlines():         # a test line inside a build block
            if skip or TEST.search(line):
                skip = line.rstrip().endswith("\\")
                continue
            kept.append(line)
        return "\n".join(kept).strip()
    blocks = [d for d in (drop_tests(b) for b in blocks) if d]
    if not blocks:
        continue
    title = re.sub(r"\s+", " ", text(body[: body.find("</h")]).split('">')[-1]).strip()
    title = re.sub(r"^[\d.]+\s*", "", title.replace("\xa0", " "))
    tarball = None
    key = sid.split("-", 2)[-1]
    if key in TARBALL_PREFIX:
        tarball = next((t for t in tarballs if t.startswith(TARBALL_PREFIX[key]) and ".tar" in t and "doc" not in t), None)
    m = re.match(r"(.+?)-(\d[\w.+-]*?)(?: - Pass \d)?$", title)
    if not tarball and m:
        want = f"{m.group(1)}-{m.group(2)}".lower().replace(" ", "-")
        tarball = next((t for t in tarballs if t.lower().startswith(want) and ".tar" in t), None)
    n += 1
    name = f"{n:03d}-{sid}.sh"
    with open(os.path.join(outdir, name), "w") as f:
        f.write(f"#!/bin/bash\n# {title}  (generated from the LFS book by genscripts.py, phase: {phase})\n")
        f.write("set -e\n")
        if tarball:
            f.write(f'cd "$SRC"\npkg={tarball}\ndir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)\n'
                    f'rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"\n\n')
        else:
            f.write('cd "$SRC"\n\n')
        f.write("\n\n".join(blocks).rstrip() + "\n")
        if tarball:
            f.write('\ncd "$SRC"; rm -rf "$dir"\n')
    phases.append(f"{phase} {name}")
open(os.path.join(outdir, "phases.txt"), "w").write("\n".join(phases) + "\n")
print(f"{n} steps written to {outdir}", file=sys.stderr)
