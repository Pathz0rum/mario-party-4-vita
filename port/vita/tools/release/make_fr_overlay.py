#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Copy the French message files from the player's own European disc (GMPP01) into their extracted game folder.

The French text is Nintendo's own localization, read locally from the disc the player supplies. Nothing is generated or shipped.

  make_fr_overlay.py <eur_disc_dir> <game_dir>

<eur_disc_dir>  an extracted GMPP01 disc: sys/boot.bin and files/mess/ (Dolphin "Extract Entire Disc")
<game_dir>      the port's game folder: ux0:data/mp4/game (on the Vita it holds sys/ and files/)

Writes files/mess/board_f.dat and files/mess/mini_f.dat under <game_dir>. Exit 0 when both were written and verified.
"""

import argparse
import hashlib
import shutil
import sys
from pathlib import Path

DISC_ID = b"GMPP01"
# SHA-256 of the French message files on the European disc (checked, not trusted as a transfer check only)
FILES = {
    "board_f.dat": "23f4e65805ce30f9edec2ef9058b89a2b56981bae0c3941af0848b68821ee982",
    "mini_f.dat": "29494c9b1a9f2ccdc7532e1f59d041027fa52f7b90860fbf2c514ad6805ca496",
}


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def check_disc(eur):
    """Return a problem string, or None when eur is an extracted GMPP01 disc."""
    boot = eur / "sys" / "boot.bin"
    if boot.is_symlink() or not boot.is_file():
        return "sys/boot.bin is missing: extract the European disc (GMPP01) first"
    with open(boot, "rb") as f:
        head = f.read(6)
    if head != DISC_ID:
        return f"the disc is {head.decode('ascii', 'replace')!r}, not GMPP01 (the European disc)"
    return None


def run(eur, game):
    eur, game = Path(eur), Path(game)
    problem = check_disc(eur)
    if problem:
        print(f"make_fr_overlay: {problem}", file=sys.stderr)
        return 1
    src_dir = eur / "files" / "mess"
    dst_dir = game / "files" / "mess"
    dst_dir.mkdir(parents=True, exist_ok=True)
    for name, want in FILES.items():
        src = src_dir / name
        if src.is_symlink() or not src.is_file():
            print(f"make_fr_overlay: {src} is missing", file=sys.stderr)
            return 1
        if sha256(src) != want:
            print(f"make_fr_overlay: {src} does not match the known French file (wrong disc revision?)", file=sys.stderr)
            return 1
        dst = dst_dir / name
        shutil.copyfile(src, dst)
        if sha256(dst) != want:
            print(f"make_fr_overlay: copy of {name} failed verification", file=sys.stderr)
            return 1
        print(f"make_fr_overlay: {name} ok ({dst.stat().st_size} bytes)")
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("eur_disc_dir")
    ap.add_argument("game_dir")
    a = ap.parse_args(argv)
    return run(a.eur_disc_dir, a.game_dir)


if __name__ == "__main__":
    sys.exit(main())
