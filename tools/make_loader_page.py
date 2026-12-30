#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Make the two pages of web/pages/, each one file that works from the disk.

  python3 tools/make_loader_page.py PROJECT_DIR IMAGE_BYTES PACKAGE.fwsc OUT_DIR

tapes-fm1.html          installs PACKAGE over USB and puts samples in the FM-1, without FM-1 Studio
carica-campioni.html   puts samples in the project itself, for FM-1 Studio and its simulator
PROJECT_DIR: the files as they go into tapes.zip. IMAGE_BYTES: the size FM-1 Studio reports for its image, with the three
sounds that come with it: what is left of the 581564 is the room for samples in the firmware."""
import base64
import gzip
import json
import re
import sys
from pathlib import Path

LIMIT, SPARE = 581564, 6000
BLOCKS, BLK, KEEP = 20, 0x30, 0x2F              # the package's marker bytes, as tools/fm1_install.py
root, image, fwsc, out = Path(sys.argv[1]), int(sys.argv[2]), Path(sys.argv[3]).read_bytes(), Path(sys.argv[4])
src = Path(__file__).resolve().parent.parent / "web/pages"


def pack(b):
    return base64.b64encode(gzip.compress(b, 9, mtime=0)).decode()


files = {}
for p in sorted(root.rglob("*")):
    if p.is_file() and "__pycache__" not in p.parts:
        try:
            files[p.relative_to(root).as_posix()] = p.read_bytes().decode("utf-8")
        except UnicodeDecodeError:
            pass                                # (a picture: the project does not need it)
size = {"p": 0, "m": 0, "c": 0}
for k, n in re.findall(r"SMP_([pmc])_\w+\[(\d+)\] __attr", files["firmware/gen/samples.h"]):
    size[k] += (int(n) + 3) // 4 * 4
marks = [(fwsc[i * BLK + KEEP], i) for i in range(BLOCKS)]
product = "".join(chr((m - i - 1) & 255) for m, i in marks if m != 0x7D)
assert re.fullmatch(r"FM-1_\d+", product), product
logical = b"".join(fwsc[i * BLK:i * BLK + KEEP] for i in range(BLOCKS)) + fwsc[BLOCKS * BLK:]
ota = (src / "fm1ota.js").read_text().replace("export class", "class").replace("export function", "function") + "\nwindow.FM1Updater = Updater;\n"
values = {
    "CSS": (src / "page.css").read_text(), "AUDIO": (src / "audio.js").read_text(), "OTA": ota, "PROJECT": pack(json.dumps(files).encode()),
    "FWSC": pack(logical), "PRODUCT": product, "VER": re.search(r"-([\d.]+)\.fwsc$", sys.argv[3])[1],
    "ROOM": str(LIMIT - SPARE - (image - sum(size.values()))), "PIANO": str(size["p"]), "MARIMBA": str(size["m"]), "BREATH": str(size["c"]),
}
for name in ("tapes-fm1", "carica-campioni"):
    page = (src / (name + ".src.html")).read_text()
    page = re.sub(r"@([A-Z]+)@", lambda m: values.get(m[1], m[0]), page)
    (out / (name + ".html")).write_text(page)
    print(name + ".html", len(page), "characters,", product)
