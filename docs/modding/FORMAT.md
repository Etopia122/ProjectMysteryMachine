# Mod format (version 1)

A mod is a folder or a `.zip` with two parts:

```
mod.ini        name, version and identity
data/          the game files it replaces or adds
extras/        optional read-mes, manuals, screenshots (ignored by the game)
```

`data/` is a copy of the extracted disc's root. For example:

```
MyMod/
├── mod.ini
├── data/
│   ├── boot.HIP
│   ├── sd2.ini
│   └── H0/
│       └── h001.HIP
└── extras/
    └── README.txt
```

A file at `data/H0/h001.HIP` replaces the game's `H0/h001.HIP`. A path that the
base game does not have is added. Paths are matched without case, and `/` and
`\` are the same separator.

## `mod.ini`

Plain INI, UTF-8 recommended:

```ini
[mod]
name = Party at Mystic Manor
version = 1.0
author = Example Author
description = A new party level.
id = party-at-mystic-manor
format = 1
source = Party_at_Mystic_Manor.zip
```

| Key | Required | Meaning |
| --- | --- | --- |
| `name` | yes, for current mods | Name shown in the launcher. The folder name comes from it. |
| `version` | no | Free text, shown as-is (`1.0`, `v2.0`, `2026-12-14`). |
| `author` | no | Free text. |
| `description` | no | Free text. |
| `id` | no | Stable identity for updates. Without it, the name is the identity. |
| `format` | no | `1` is this format. A newer number is not loaded (the launcher shows **Unsupported**). |
| `source` | no | Tool information (the archive a converter read). Ignored by the game. |

The parser reads the `[mod]` section only. Key names are case-insensitive.
`;` and `#` start comments. Unknown keys are ignored. Importing a current-
format zip keeps its `mod.ini`; the importer writes a new manifest only for an
old archive.

A folder without `mod.ini` is still read as a mod and named after its folder.
That keeps hand-made experiments easy, but a published mod should have a
manifest.

## Identity and updates

When a zip is imported:

1. If a mod with the same `id` is installed, it is replaced and keeps its
   on/off state.
2. With no `id`, a mod with the same name is replaced.
3. Otherwise a new folder is made from the name. If that folder exists, a
   number is added: `Name (2)`.

The `id` is what makes updates safe. Keep it stable; change `name` freely.

## On and off

The launcher writes a `.disabled` file in the mod's folder to turn it off.
Remove the file to turn it on. The game and the launcher use the same marker,
so a hand-edited mod behaves the same way.

Load order is the folder name, sorted without case. Later names win when two
mods change one file. Prefix names to control order, for example `01-HD
Textures` and `02-UI Fixes`.

## What the game does with the files

`pc/src/dvd.cpp` builds one file table from:

1. the extracted disc (`data/` beside the program, or `SCOOBY_DATA`), then
2. every enabled mod's `data/` tree, in load order.

A mod entry replaces a base entry's path, or adds a new entry. The game opens
mod files with ordinary file reads, so `.HIP` archives, `.BIK` movies, `sd2.ini`
and every other file work the same way as the disc. Mods do not change game
code, and they are not sandboxed: only install mods you trust.

The log (`%APPDATA%\ProjectMysteryMachine\logs\scooby.log`) says:

```
[mods] folder: ...
[mods] 2 mod(s), 2 on, 41 file(s)
[mods] 40 file(s) replace the game's, 1 are new
```

## Import rules

The shared importer (`pc/modlib/mod_lib.cpp`) accepts:

- **Current layout**: `mod.ini` at the top and game files under `data/`.
- **Wrapped current layout**: `MyMod/mod.ini` + `MyMod/data/...`.
- **`files/` layout**: the older Dolphin/Riivolution-style tree, with game
  files under `files/`. The `files/` part is removed.
- **Wrapped `files/` layout**: `MyMod/files/...`. Both wrappers are removed.
- **Wrapped disc root**: one top folder with the disc files inside, no `files/`.
- **Disc root**: `sd2.ini` and level folders at the top, as in
  `Party_at_Mystic_Manor.zip`.

Detection order is `data/`, `<folder>/data/`, `<folder>/files/`, `files/`, a
single wrapped folder, then the disc root.

For the disc-root layout, only game-like files are taken. A `.txt`, `.pdf`,
image, archive, program or installer at the top becomes an extra or is
ignored. This keeps read-mes out of the game's file table.

Safety rules:

- One mod per archive. A zip with two `<folder>/files/` or `<folder>/data/`
  trees is refused instead of silently taking one; split it first.
- Absolute paths, `..`, drive letters, reserved Windows names and trailing
  dots/spaces are refused.
- Symlinks and encrypted zips are refused.
- Only stored and deflated entries are read; ZIP64 and other methods are
  refused with a message.
- The manifest is limited to 256 KB, and a mod is limited to 4 GB unpacked.
- Files are extracted to a temporary folder and swapped in only when every
  entry passed its CRC check. A failed update keeps the old folder.

The importer leaves the source zip in place. It writes
`mods/.zips/<zip name>.done` with the zip's size and write time and the
installed folder name, so the next start does not import it again while that
folder exists. Removing the mod folder, changing the zip, or deleting the
marker imports it again. The launcher writes the same marker after an import,
so a zip inside the mods folder is not unpacked twice.

## Converting old archives

`pc/tools/convert_mods.py` performs the same detection and writes a new
current-format zip:

```sh
# one archive
python pc/tools/convert_mods.py "C:/mods/Party_at_Mystic_Manor.zip" --out build/converted-mods

# a whole folder, with a dry run first
python pc/tools/convert_mods.py --list "C:/Users/You/Documents/100frightsmods"
python pc/tools/convert_mods.py "C:/Users/You/Documents/100frightsmods" --out "C:/Users/You/Documents/100frightsmods/converted"
```

Options:

| Option | Meaning |
| --- | --- |
| `--out <folder>` | Where the converted zips go. Default: `converted` beside the first source. |
| `--force` | Overwrite an output file instead of adding ` (2)`. |
| `--dry-run` | Print the plan, write nothing. |
| `--list` | Same, but only the detected names and versions. |

The converter:

1. detects the layout with the rules above;
2. reads an existing `[mod] mod.ini`, or makes one from the archive name;
3. writes `data/...` for game files and `extras/...` for read-mes, manuals and
   other non-game files;
4. compresses with Deflate and reports the output size.

Name rules: underscores become spaces, a trailing version (`v1.3`, `2.0`) is
moved to `version`, and packaging words (`Files`, `Mod Files`) are removed.
`Party_at_Mystic_Manor.zip` becomes **Party at Mystic Manor** with id
`party-at-mystic-manor`. `Mystic Practice Mod Files v2.0.zip` becomes **Mystic
Practice** version **2.0**.

### The example library

`C:\Users\Ethan\Documents\100frightsmods` holds four archives in three old
shapes:

| Archive | Layout | Detected as |
| --- | --- | --- |
| `Hardcore Nuzlocke v1.3.zip` | `Hardcore Nuzlocke v1.3/files/...` | name **Hardcore Nuzlocke**, version **1.3** |
| `Mystic Practice Mod Files v2.0.zip` | `files/...` | name **Mystic Practice**, version **2.0** |
| `Party_at_Mystic_Manor.zip` | disc root (`sd2.ini`, `H0/...`) | name **Party at Mystic Manor** |
| `Spooky Studio Files.zip` | `files/...` plus a manual and a text file | name **Spooky Studio**; manual in `extras/` |

Each is large except `Party_at_Mystic_Manor` (about 9 MB). Importing one
replaces whole `.HIP` archives, so a converted copy is roughly the size of the
source. Keep at least 4 GB free when converting all four.

## A minimal current mod

`mod.ini`:

```ini
[mod]
name = My First Mod
id = my-first-mod
format = 1
```

`data/sd2.ini` replaces the game's level table. That is enough to see the mod
load in the log.

## Versioning

`format = 1` describes this document. Future format changes will bump the
number and the game will refuse a format it does not know. New optional
`mod.ini` keys can be added without a bump. See
[ENGINE-MODDING.md](ENGINE-MODDING.md) for the planned version 2 fields
(dependencies, load order, settings, code entries).
