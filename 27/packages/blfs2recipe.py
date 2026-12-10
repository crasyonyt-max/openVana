#!/usr/bin/env python3
"""Draft an openVana 27 package recipe from a BLFS book page (resolved XML, systemd).
Usage: blfs2recipe.py BLFS.xml PAGE-ID [NAME]   -> prints the recipe draft
The draft holds version, source URL, MD5 and the book's build/install commands (tests,
"nodump" and SysV-only parts removed). Recipes are then reviewed and adjusted by hand
(openVana 27 is Wayland-only, so X11 options are switched off)."""
import re, sys
import xml.etree.ElementTree as ET

book, pid = sys.argv[1:3]
name = sys.argv[3] if len(sys.argv) > 3 else pid.lower()
root = ET.parse(book).getroot()
page = next(e for e in root.iter() if e.get("id") == pid and e.tag in ("sect1", "sect2"))

def walk(e):
    if e.get("revision") == "sysv":
        return
    yield e
    for c in e:
        yield from walk(c)

def text(e):
    return "".join(e.itertext())

title = text(page.find("title")).strip()
version = re.search(r"-(\d[\w.+-]*)$", title)
url = md5 = None
for para in walk(page):
    t = re.sub(r"\s+", " ", text(para))
    if para.tag == "para" and "Download (HTTP)" in t and url is None:
        u = para.find("ulink")
        url = u.get("url").strip() if u is not None else None
    if para.tag == "para" and "Download MD5 sum" in t and md5 is None:
        md5 = t.split(":", 1)[1].strip()
cmds = []
for el in walk(page):
    if el.tag != "screen" or el.get("role") == "nodump":
        continue
    for ui in el.iter("userinput"):
        if ui.get("remap") == "test":
            continue
        c = text(ui).strip()
        if c:
            cmds.append(c)
print(f"# {title}  (drafted from BLFS by blfs2recipe.py, page '{pid}')")
print(f"name={name}\nversion={version.group(1) if version else ''}\nsource={url}\nmd5={md5}\ndepends=\"\"\n")
print("build() {")
for c in cmds:
    print("    " + c.replace("\n", "\n    ") + "\n")
print("}")
