#!/usr/bin/env python3
"""Add the licence files and cheat sheet to a built VIBE FM firmware zip.

Run after the SDK build. Rebuilds sdk/build/<id>.zip (or build/<id>.zip) with
LICENSE, THIRD-PARTY-NOTICES.md, <id>.cheat.html and the full third-party
licence/NOTICE texts. The wasm, manifest, icon and Editor page produced by the
SDK are kept as-is.

Usage: python scripts/package.py [firmware-id]

The id defaults to the single folder under firmware/ that has a firmware.json,
so the script follows the app instead of a hard-coded name.
"""
import os
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SKIP_PARTS = {".git", "__pycache__", "node_modules", "build", "out", "downloads",
              "test-out", "tools"}


def firmware_ids():
    fw = ROOT / "firmware"
    if not fw.is_dir():
        return []
    return sorted(p.parent.name for p in fw.glob("*/firmware.json"))


def find_id(arg):
    if arg:
        return arg
    ids = firmware_ids()
    if len(ids) == 1:
        return ids[0]
    if not ids:
        # fall back to a single built zip
        build = ROOT / "sdk" / "build"
        zips = sorted(p.stem for p in build.glob("*.zip")) if build.is_dir() else []
        if len(zips) == 1:
            return zips[0]
        sys.exit("cannot tell the firmware id; pass it: python scripts/package.py <id>")
    sys.exit("several firmware folders found (" + ", ".join(ids) +
             "); pass one: python scripts/package.py <id>")


def find_zip(fid):
    for base in (ROOT / "sdk" / "build", ROOT / "build"):
        path = base / f"{fid}.zip"
        if path.is_file():
            return path
    sys.exit(f"no built {fid}.zip found (looked in sdk/build and build)")


def main():
    fid = find_id(sys.argv[1] if len(sys.argv) > 1 else None)
    zip_path = find_zip(fid)

    with zipfile.ZipFile(zip_path) as zin:
        entries = [(info, zin.read(info.filename)) for info in zin.infolist()]

    extra = {}

    def add(path, name):
        if path.is_file():
            extra[name] = path.read_bytes()

    add(ROOT / "LICENSE", "LICENSE")
    add(ROOT / "THIRD-PARTY-NOTICES.md", "THIRD-PARTY-NOTICES.md")
    add(ROOT / f"{fid}.cheat.html", f"{fid}.cheat.html")

    for path in sorted(ROOT.rglob("*")):
        if not path.is_file() or any(part in SKIP_PARTS for part in path.relative_to(ROOT).parts[:-1]):
            continue
        name = path.name
        if not (name.startswith("LICENSE") or name.startswith("LICENCE") or name.startswith("NOTICE")):
            continue
        if path == ROOT / "LICENSE":
            continue
        add(path, "licenses/" + path.relative_to(ROOT).as_posix())

    for name in ("LICENSE", "NOTICE"):
        add(ROOT / "sdk" / name, "licenses/sdk/" + name)

    if not extra:
        sys.exit("no licence files found to add")

    tmp = zip_path.with_suffix(".zip.tmp")
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as zout:
        for info, payload in entries:
            if info.filename not in extra:
                zout.writestr(info, payload)
        for name in sorted(extra):
            zout.writestr(name, extra[name])
    os.replace(tmp, zip_path)
    print("packaged licences in", zip_path.relative_to(ROOT).as_posix())
    for name in sorted(extra):
        print("  +", name)


if __name__ == "__main__":
    main()
