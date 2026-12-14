#!/usr/bin/env python3
"""Convert older 100 Frights mod archives to the launcher's mod format.

The current format is a zip with mod.ini at the top and the game files under
data/. Older archives use files/, <folder>/files/, a wrapped folder, or the
disc root (sd2.ini + H0/...). This tool detects the layout, writes mod.ini when
it is missing, and puts the game files under data/. Other files (readmes,
manuals) go under extras/, which the game ignores.

usage:
  python pc/tools/convert_mods.py "C:/Users/me/Documents/100frightsmods"
  python pc/tools/convert_mods.py --out build/converted-mods a.zip b.zip
  python pc/tools/convert_mods.py --dry-run --list .
"""
import argparse
import re
import shutil
import sys
import zipfile
from collections import Counter
from pathlib import Path

GAME_EXT = {
    ".hip", ".bik", ".tpl", ".bkp", ".bnr", ".ini", ".dff", ".dat", ".wav",
    ".hps", ".thp", ".szs", ".gci", ".raw", ".bin", ".dol", ".rel", ".arc",
    ".pak", ".bmd", ".bdl", ".bti",
}
DOC_EXT = {
    ".txt", ".pdf", ".md", ".nfo", ".png", ".jpg", ".jpeg", ".gif", ".webp",
    ".doc", ".docx", ".zip", ".7z", ".rar", ".exe", ".dll", ".bat", ".cmd",
    ".url", ".lnk", ".mp4", ".mp3", ".ogg",
}


def norm(name):
    name = name.replace("\\", "/")
    while name.startswith("./"):
        name = name[2:]
    return name


def is_file(name):
    low = norm(name).lower()
    return bool(low) and not low.endswith("/") and not low.startswith("__macosx/") \
        and low != ".ds_store" and "/.ds_store" not in low


def game_file(name):
    base = name.rsplit("/", 1)[-1]
    ext = Path(base).suffix.lower()
    if not ext:
        return True
    if ext in GAME_EXT:
        return True
    return ext not in DOC_EXT


def detect_layout(names):
    files = [norm(n) for n in names if is_file(n)]
    has_data = any(f.lower().startswith("data/") for f in files)
    has_files = any(f.lower().startswith("files/") for f in files)
    top_data, top_files = Counter(), Counter()
    for f in files:
        parts = f.split("/")
        if len(parts) >= 3 and parts[1].lower() == "data":
            top_data[parts[0]] += 1
        if len(parts) >= 3 and parts[1].lower() == "files":
            top_files[parts[0]] += 1
    root_files = any("/" not in f for f in files)
    tops = {f.split("/")[0] for f in files}
    if len(top_files) > 1 or len(top_data) > 1:
        raise SystemExit("more than one mod folder in this archive; convert each mod on its own")
    if has_data:
        prefix = "data/"
    elif top_data:
        prefix = top_data.most_common(1)[0][0] + "/data/"
    elif top_files:
        prefix = top_files.most_common(1)[0][0] + "/files/"
    elif has_files:
        prefix = "files/"
    elif len(tops) == 1 and not root_files:
        top = next(iter(tops))
        marker = any(f.lower() in (top.lower() + "/sd2.ini", top.lower() + "/boot.hip") for f in files)
        level = len(top) == 2 and top[0].isalpha() and top[1].isdigit()
        prefix = top + "/" if marker and not level else ""
    else:
        prefix = ""
    count = 0
    for f in files:
        if not f.lower().startswith(prefix.lower()):
            continue
        rel = f[len(prefix):]
        if not rel or rel.lower() == "mod.ini":
            continue
        if not prefix and not game_file(rel):
            continue
        count += 1
    if not count:
        raise SystemExit("no game files found (looked for data/, files/, a wrapped folder or the disc root)")
    return prefix, files


def display_name(stem):
    s = stem.replace("_", " ")
    version = ""
    m = re.search(r"(?:^|\s)v?(\d+(?:\.\d+)+)\s*$", s, re.IGNORECASE)
    if m:
        version = m.group(1)
        s = s[: m.start()].rstrip()
    s = re.sub(r"\s+(?:Mod\s+)?Files$", "", s, flags=re.IGNORECASE).strip()
    return (s or "Mod"), version


def slug(name):
    s = re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-")
    return s or "mod"


def safe_filename(name):
    s = re.sub(r'[<>:"/\\|?*]', "_", name).strip(" .")
    return s or "Mod"


def existing_manifest(source, prefix=""):
    """(name, version, id, text) for a [mod] mod.ini, or None for legacy/XML."""
    names = []
    if prefix.lower().endswith("data/"):
        names.append(prefix[:-5] + "mod.ini")  # a wrapped current mod
    elif prefix:
        names.append(prefix + "mod.ini")        # a wrapped disc root
    names.append("mod.ini")
    text = None
    for name in names:
        if isinstance(source, zipfile.ZipFile):
            try:
                text = source.read(name).decode("utf-8-sig", "replace")
                break
            except KeyError:
                continue
        else:
            path = source / name
            if path.exists():
                text = path.read_text("utf-8-sig", errors="replace")
                break
    if text is None or not re.search(r"^\s*\[mod\]\s*$", text, re.MULTILINE | re.IGNORECASE):
        return None
    values = {}
    section = ""
    for line in text.splitlines():
        line = line.strip()
        if not line or line[0] in ";#":
            continue
        if line.startswith("["):
            section = line[: line.find("]")].strip("[]").lower()
            continue
        if section == "mod" and "=" in line:
            key, value = line.split("=", 1)
            values[key.strip().lower()] = value.strip()
    return values.get("name"), values.get("version", ""), values.get("id", ""), text


def iter_source(source):
    """Yield (name, opener, date_time) for files in a zip or a folder."""
    if isinstance(source, zipfile.ZipFile):
        for info in source.infolist():
            name = norm(info.filename)
            if not is_file(name):
                continue
            yield name, lambda i=info: source.open(i), info.date_time
    else:
        for path in sorted(source.rglob("*")):
            if path.is_file():
                name = norm(path.relative_to(source).as_posix())
                yield name, lambda p=path: p.open("rb"), (2020, 1, 1, 0, 0, 0)


def convert(source, out_dir, force=False, dry_run=False, list_only=False):
    if isinstance(source, Path) and source.is_dir():
        stem = source.name
        src = source
        files = [(n, o, d) for n, o, d in iter_source(source)]
    else:
        src = zipfile.ZipFile(source)
        stem = Path(source).stem
        files = [(n, o, d) for n, o, d in iter_source(src)]

    prefix, _ = detect_layout([n for n, _, _ in files])
    manifest = existing_manifest(src, prefix)
    if manifest and manifest[0]:
        name, version, ident, text = manifest
    else:
        name, version = display_name(stem)
        ident = slug(name)
        text = "[mod]\nname = %s\n" % name
        if version:
            text += "version = %s\n" % version
        text += "id = %s\nformat = 1\nsource = %s\n" % (ident, Path(source).name if not isinstance(source, Path) else source.name)

    entries = []
    extras = []
    kept_manifest = "mod.ini"
    if prefix:
        candidate = (prefix[:-5] if prefix.lower().endswith("data/") else prefix) + "mod.ini"
        if any(f.lower() == candidate.lower() for f in (n for n, _, _ in files)):
            kept_manifest = candidate
    for fname, fopener, date_time in files:
        if fname.lower() == kept_manifest.lower():
            continue
        if not fname.lower().startswith(prefix.lower()):
            extras.append((fname, fopener, date_time))
            continue
        rel = fname[len(prefix):]
        if not rel or rel.lower() == "mod.ini":
            continue
        if not prefix and not game_file(rel):
            extras.append((fname, fopener, date_time))
            continue
        entries.append((rel, fopener, date_time))
    if not entries:
        raise SystemExit("no game files after removing the wrapper")

    out_name = safe_filename(name)
    out_path = out_dir / (out_name + ".zip")
    if not list_only and out_path.exists() and not force:
        suffix = 2
        while out_path.exists():
            out_path = out_dir / ("%s (%d).zip" % (out_name, suffix))
            suffix += 1
    print("%-34s %-26s %-8s %4d file(s) -> %s" %
          (Path(source).name if not isinstance(source, Path) else source.name, name, version or "-",
           len(entries), out_path.name))
    if list_only or dry_run:
        if not isinstance(source, Path):
            src.close()
        return None

    out_dir.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(out_path, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as dst:
        info = zipfile.ZipInfo("mod.ini", (2020, 1, 1, 0, 0, 0))
        info.compress_type = zipfile.ZIP_DEFLATED
        dst.writestr(info, text.encode("utf-8"))
        for rel, fopener, date_time in entries:
            info = zipfile.ZipInfo("data/" + rel.replace("\\", "/"), date_time)
            info.compress_type = zipfile.ZIP_DEFLATED
            with fopener() as r, dst.open(info, "w") as w:
                shutil.copyfileobj(r, w, 1 << 20)
        for rel, fopener, date_time in extras:
            # Keep read-mes and manuals, but out of the game's file tree.
            low = rel.lower()
            if low == "mod.ini" or low.startswith("__macosx/"):
                continue
            info = zipfile.ZipInfo("extras/" + rel.replace("\\", "/"), date_time)
            info.compress_type = zipfile.ZIP_DEFLATED
            with fopener() as r, dst.open(info, "w") as w:
                shutil.copyfileobj(r, w, 1 << 20)
    if not isinstance(source, Path):
        src.close()
    print("    wrote %s (%d bytes)" % (out_path, out_path.stat().st_size))
    return out_path


def main():
    parser = argparse.ArgumentParser(description="Convert 100 Frights mod archives to the launcher's format.")
    parser.add_argument("sources", nargs="+", help="zip files, or folders of zips")
    parser.add_argument("--out", help="output folder (default: converted beside the first source)")
    parser.add_argument("--force", action="store_true", help="overwrite an output file")
    parser.add_argument("--dry-run", action="store_true", help="show what would be converted")
    parser.add_argument("--list", action="store_true", help="only list the detected mods")
    args = parser.parse_args()

    sources = []
    for item in args.sources:
        path = Path(item)
        if path.is_dir():
            found = sorted(p for p in path.iterdir() if p.is_file() and p.suffix.lower() == ".zip")
            if not found:
                raise SystemExit("no .zip files in %s" % path)
            sources.extend(found)
        elif path.is_file():
            sources.append(path)
        else:
            raise SystemExit("not found: %s" % path)

    out_dir = Path(args.out) if args.out else sources[0].parent / "converted"
    ok = 0
    for source in sources:
        try:
            convert(source, out_dir, args.force, args.dry_run, args.list)
            ok += 1
        except SystemExit as e:
            print("FAILED %s: %s" % (source, e))
        except (zipfile.BadZipFile, OSError, KeyError) as e:
            print("FAILED %s: %s" % (source, e))
    verb = "listed" if args.list else ("planned" if args.dry_run else "converted")
    print("\n%d of %d source(s) %s; output in %s" % (ok, len(sources), verb, out_dir))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
