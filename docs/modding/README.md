# Modding Project: Mystery Machine

This folder is the starting point for mods: what works today, how to make a
mod, how to convert the older 100 Frights archives, and the plan for an
engine-level modding suite.

- [FORMAT.md](FORMAT.md) — the current mod format and the old layouts the
  importer accepts.
- [ENGINE-MODDING.md](ENGINE-MODDING.md) — architecture and roadmap for code
  mods, scripting and a full modding suite.
- `pc/tools/convert_mods.py` — batch converter for old `.zip` mods.

## What works today

The PC port loads **data mods**: mods that replace or add the game's files.
The launcher and the game share one mods folder and the same options.

- The launcher has a **Mods** page: import a `.zip`, turn a mod on or off,
  remove it, and open the folder.
- The game imports any `.zip` it finds in the mods folder when it starts, so
  mods also work when RecompLauncher starts `scooby.exe` directly.
- Enabled mods are read in folder-name order. When two mods change the same
  file, the later name wins. A `.disabled` file in a mod folder turns it off.
- With mods on, saves go to `<save folder>/mods` by default, so the player's
  regular saves stay untouched.
- Old archives are understood as they are: `files/...`, `<name>/files/...`,
  a wrapped folder, or the disc root (`sd2.ini`, `H0/...`). The importer
  writes the current `mod.ini` + `data/` layout into a mod folder.

There is **no code modding yet**. A mod changes data files only; it cannot run
code in the game. The engine-level design and phases are in
[ENGINE-MODDING.md](ENGINE-MODDING.md).

## Where mods live

Default: a `mods` folder beside `scooby.exe` and `scooby_launcher.exe`.

The first match wins:

1. `--mods <folder>` on either program.
2. `PC_MODS_DIR` environment variable.
3. `[game] mods` in `scooby.ini` (the launcher's **Mods folder: Change...**
   button writes this).
4. `mods` beside the program.

Use **Change...** on the Mods page to point the launcher at an existing
library such as `C:\Users\You\Documents\100frightsmods`. If that folder holds
`.zip` files, the status line says how many are there. New or changed zips
import when you press Play; a zip whose installed folder still exists is
skipped.

RecompLauncher passes `--mods "{install}/mods"`. Its game page also has a
**Mods** action that opens that folder. Drop a `.zip` in it and start the game;
the game imports it. RecompLauncher's own mod loader field only knows the
`nrm`, `otr` and `hmm` layouts, so the manifest uses the documented Open Mods
Folder route instead of an incorrect loader name.

## Make a mod

The smallest mod is:

```
HD Textures.zip
├── mod.ini
└── data
    └── boot.HIP
```

`mod.ini`:

```ini
[mod]
name = HD Textures
version = 1.0.0
author = Your Name
description = Sharper textures for the mansion.
id = hd-textures
format = 1
```

Every file under `data/` has the path it has in the extracted disc. The game's
data folder has `boot.HIP`, `sd2.ini`, `H0/`, `B0/`, `C0/`, `E0/`, `W0/` and
so on. A file replaces the game's file at the same path; a new path adds a
file. Names are matched without case.

A mod can also be an unpacked folder with the same shape. Zip entries can use
stored or deflated compression. ZIP64, encrypted zips and other compression
methods are refused.

## Import and convert old mods

The launcher imports old archives directly. **Mods → Import mod (.zip)...**
accepts:

- the current format (`mod.ini` + `data/`),
- `files/...` (Mystic Practice, Spooky Studio),
- `<folder>/files/...` (Hardcore Nuzlocke),
- a wrapped folder,
- the disc root (Party at Mystic Manor).

The importer names the mod from `mod.ini`, or from the archive name when the
archive has no manifest. It strips packaging words such as `Files` and a
trailing version (`v1.3`).

To convert a whole library without importing it, use the Python tool:

```sh
python pc/tools/convert_mods.py "C:/Users/You/Documents/100frightsmods" --out "C:/Users/You/Documents/100frightsmods/converted"
```

It writes one current-format `.zip` per source with `mod.ini`, `data/` and
`extras/` (read-mes and manuals, ignored by the game). An archive with more
than one mod folder is refused; convert each mod on its own. See
[FORMAT.md](FORMAT.md#converting-old-archives) for the rules and the four
archives in the example library.

## Tests

The focused tests need no disc image or GPU:

```sh
sh pc/tools/build.sh
ctest --test-dir build/pc --output-on-failure --no-tests=error
```

They cover the current and old zip layouts, compressed manifests, unsafe,
multi-mod and newer-format rejection, CRC failures, update-by-id, scan order,
the import marker lifecycle and the save-folder decision. The release workflow
runs the same tests before it packages the archive.

## Saves

The save root is the folder that holds `cardA` (the GameCube memory card):

- Default: `save` beside the program.
- `--save-dir <folder>` on either program.
- `PC_SAVE_DIR` environment variable (tests use this).
- `[game] save_dir` in `scooby.ini`.
- The launcher's Mods page has **Save folder: Change...** and **Default**.

By default `[game] separate_mod_saves = 1`: when at least one mod is on, the
game uses `<save root>/mods/cardA`. Turn that option off to use the same card
for vanilla and modded play. `[game] mod_saves = <name>` changes the subfolder
name.

This is how a player keeps a clean save set while trying mods. It is not a
separate profile per mod yet; that is planned in
[ENGINE-MODDING.md](ENGINE-MODDING.md#save-profiles).

## Current limits

- One mod per archive. A zip that holds two mod folders is refused; split it
  into one zip per mod.
- Whole-file replacement only. A mod ships complete `.HIP`/`.BIK`/other files;
  it cannot replace one texture inside a `.HIP` yet.
- No load-order UI, dependencies or conflict report. Folder names are the
  order, and the log says how many files replaced the game's.
- No code mods, scripting or engine hooks yet.
- The game reads every enabled mod at start. A very large library adds start
  time on the first run (import) and one file-table scan per run.

## See also

- `pc/include/mod_lib.h`, `pc/modlib/mod_lib.cpp` — shared zip reader,
  importer and folder rules.
- `pc/src/mods.cpp` — game-side discovery, auto-import and overlay list.
- `pc/src/dvd.cpp` — the file table that applies mod files.
- `pc/src/card.cpp` — save-root resolution.
- `pc/launcher/launcher.cpp` — the Mods page and the shared options.
- `recomplauncher.json` — `start.args`, the Mods action and the saves list.
