PROJECT: Mystery Machine
=================================

[![Verified developer on RecompStore](https://recompstore.com/assets/press/verified-dark.svg)](https://recompstore.com/dev/etopia122)

A work-in-progress decompilation of *Scooby-Doo! Night of 100 Frights* for the
Nintendo GameCube (Heavy Iron Studios / THQ, 2002).

This repository does **not** contain any game assets or assembly. An existing
copy of the game is required.

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

The PC release installs from [RecompLauncher](https://recomplauncher.com): Easy
Setup checks your GameCube disc, copies the game's files out of it and starts
the game, with its display and graphics settings on the game's page. Its
Add-ons step also takes your own PS2 and Xbox disc images as optional extras,
which add the realtime PS2 cutscenes and the Creeper window's animated surface.
Installing by hand works the same way through `scooby_launcher.exe`.

Supported versions:

- `GIHE78`: Rev 0 (USA) — `main.dol` SHA-1 `c77fb29d39b5898933e8ef4d1ccd2ddac404554e`

Fan project and legal notice
============================

This is an unofficial, non-commercial fan project. It is not affiliated with,
sponsored by or endorsed by Warner Bros. Discovery, Hanna-Barbera, Cartoon
Network, THQ, Heavy Iron Studios or Nintendo. *Scooby-Doo! Night of 100
Frights*, Scooby-Doo and all related characters, names, music and logos are the
property of their respective owners.

Neither this repository nor the PC release archive contains game data: no disc
image, no extracted files, no models, textures, audio or video. You need your
own copy of the game (USA, `GIHE78`) to build or play. Dumping your own disc is
your responsibility under your local law; this project does not host or
redistribute any part of the game. `tools/check_no_game_assets.py` enforces
this: it runs on every push and pull request and fails on a tracked disc image,
extracted asset, archive or oversized blob.

The decompiled sources in `src/`, `include/` and `config/` are derived from the
retail game for study and for building a matching binary. They remain the
copyright of the game's owners, and nothing here grants a licence to them, to
the game, or to any character.

Ports
=====

The decompilation and the two ports are separate builds:

- `pc/` builds **Project: Mystery Machine**, the native Windows port
  (`scooby.exe` and `scooby_launcher.exe`). `sh pc/tools/build.sh` builds only
  this port; `python pc/tools/package.py` makes the asset-free
  `ProjectMysteryMachine.zip` release archive. Every release keeps that plain
  name until the 64-bit port ships, so the version lives in the tag.
- `deprecated/n3ds/` keeps the experimental New 3DS port for reference. It is
  no longer built or released: the `3DS build` workflow is gone, and its scripts
  still assume the old top-level path.

The PC launcher extracts the game files from the player's own USA GameCube ISO
(`GIHE78`) and starts the game. No game assets are stored in this repository or
in the PC release archive. Releases are built by
`.github/workflows/pc-release.yml` when a `v*` tag is pushed (it opens a draft
release with the archive and its checksum).

Mods
====

The PC port loads data mods from a `mods` folder beside the programs: a zip
with `mod.ini` at the top and the game's files under `data/`. The launcher's
**Mods** page imports, turns on/off and removes them, and the game also
imports zips that RecompLauncher's **Mods** action puts in the folder. Old
100 Frights archives (`files/...` or the disc root) are detected and converted
on import; `pc/tools/convert_mods.py` converts a whole library. With mods on,
saves go to `save/mods` by default, so regular saves stay untouched. Mods
change data files only; code mods are not supported yet. The format, converter
and the engine-modding plan are in [`docs/modding/`](docs/modding/).

Releases
========

Pushing a `v*` tag builds the PC release in `.github/workflows/pc-release.yml`,
which opens a **draft** release carrying `ProjectMysteryMachine.zip`, the
matching `.sha256`, and the notes from `docs/releases/vX.Y.Z.md` plus a
generated **Verifying the download** block. `x86` is the released build and its
archive is `ProjectMysteryMachine.zip` for every release until the 64-bit port
ships beside it: the version lives in the tag and the release title, not the
file name. The 64-bit port is still work in progress
(`PC_ARCH=x64 sh pc/tools/build.sh`), so its archive keeps `x64` in the name
(`ProjectMysteryMachine x64.zip`).
Nothing is public until the draft is reviewed and published. The archive is
reproducible from the same tag and MSYS2 toolchain: the programs carry no build
timestamp or checkout path (FFmpeg's objects included, when
`pc/tools/build_ffmpeg.sh` built them) and `package.py` writes fixed zip entries,
so `python pc/tools/package.py` (which prints the SHA-256 and writes the
`.sha256` beside it) rebuilds the bytes CI publishes. This starts with the first
release after v0.3.1: the v0.3.1 and v0.3.0 archives below were built before
those flags, so their hashes are the published values and cannot be rebuilt.

- v0.6.2 — `ProjectMysteryMachine.zip`, 4,057,447 bytes, SHA-256
  `c7af61a64f033bc4cbeb0805a38f7370b24d80956a3ee10f84e9f9e9e59ec208`; built from
  the v0.6.2 tag, and the same value is attached to the release as
  `ProjectMysteryMachine.zip.sha256`. Check it with
  `Get-FileHash '.\ProjectMysteryMachine.zip' -Algorithm SHA256` (Windows) or
  `sha256sum ProjectMysteryMachine.zip`.
- v0.6.1 — `ProjectMysteryMachine.zip`, 4,040,553 bytes, SHA-256
  `5b2e1982d38dcf0eddc1ddd8a39616582533315130a9836f9ab1228308ab9f86`; built from
  the v0.6.1 tag, and the same value is attached to the release as
  `ProjectMysteryMachine.zip.sha256`. Check it with
  `Get-FileHash '.\ProjectMysteryMachine.zip' -Algorithm SHA256` (Windows) or
  `sha256sum ProjectMysteryMachine.zip`.
- v0.5.0 — `ProjectMysteryMachine.zip`, 4,030,043 bytes, SHA-256
  `5c05735aa22ae1e435f3f4bc97a6e4d369222e646e29e0918f7efa9847e61256`; built from
  the v0.5.0 tag, and the same value is attached to the release as
  `ProjectMysteryMachine.zip.sha256`. Check it with
  `Get-FileHash '.\ProjectMysteryMachine.zip' -Algorithm SHA256` (Windows) or
  `sha256sum ProjectMysteryMachine.zip`.
- v0.4.0 — `ProjectMysteryMachine.zip`, 3,987,509 bytes, SHA-256
  `b67d1e60a87778084febd433546ed0d600c2fc308c5553a0ae8f8d34d81589c7`; built from
  the v0.4.0 tag, and the same value is attached to the release as
  `ProjectMysteryMachine.zip.sha256`. Check it with
  `Get-FileHash '.\ProjectMysteryMachine.zip' -Algorithm SHA256` (Windows) or
  `sha256sum ProjectMysteryMachine.zip`.
- v0.3.3 — `ProjectMysteryMachine.zip`, 3,757,509 bytes, SHA-256
  `9b65294b2d7b3a59444e96f35cbf7457f01d6d60c7e584cb069d1147b2e78f4d`; built by
  the tag workflow, and the same value is attached to the release as
  `ProjectMysteryMachine.zip.sha256`. Check it with
  `Get-FileHash '.\ProjectMysteryMachine.zip' -Algorithm SHA256` (Windows) or
  `sha256sum ProjectMysteryMachine.zip`.
- v0.3.2 — `ProjectMysteryMachine.zip`, 3,741,337 bytes, SHA-256
  `531711ee94f1f23630a30d80c56650d931703f5febecf2613dcedf8b7f6797d6`; built by
  the tag workflow, and the same value is attached to the release as
  `ProjectMysteryMachine.zip.sha256`. Check it with
  `Get-FileHash '.\ProjectMysteryMachine.zip' -Algorithm SHA256` (Windows) or
  `sha256sum ProjectMysteryMachine.zip`.
- v0.3.1 — `ProjectMysteryMachine.zip`, 3,740,752 bytes, SHA-256
  `4a41e9332c5906d0300f15bab03b343f365df5f930e5043f8ba9b21ce29d2c4e`; built by
  the tag workflow, and the same value is attached to the release as
  `ProjectMysteryMachine.zip.sha256`. Check it with
  `Get-FileHash .\ProjectMysteryMachine.zip -Algorithm SHA256` (Windows) or
  `sha256sum ProjectMysteryMachine.zip`.
- v0.3.0 — `ProjectMysteryMachine.zip`, 3,666,051 bytes, SHA-256
  `c410f5c54b0b9c77a64e7e1f934b3823de431829119a0b78625526ad697dd752`; the
  same value is attached to the release as `ProjectMysteryMachine.zip.sha256`.
  Check it with `Get-FileHash .\ProjectMysteryMachine.zip -Algorithm SHA256`
  (Windows) or `sha256sum ProjectMysteryMachine.zip`.

Some VirusTotal engines flag the archive's unsigned MinGW binaries with generic
heuristics rather than a specific malware family; per-file results and the
false-positive reports are in
[`docs/false-positive-reports.md`](docs/false-positive-reports.md).

Status
======

- The project builds a `main.dol` that is byte-identical to the retail one.
- Symbols: ~70% of `.text` is named, from the PS2 build's DWARF data
  ([dwarfdb](https://github.com/seilweiss/dwarfdb)) and reference GameCube
  decomps (BFBB, Melee, Wind Waker). See `tools/symbol_import/README.md`.
- Compiler: CodeWarrior for GameCube 1.3.2, `-inline deferred`, signed chars
  (see `docs/compiler.md`).
- Matching source: `Core/x/xBase.cpp` and several Dolphin SDK files (SDK
  sources from [bfbbdecomp/bfbb](https://github.com/bfbbdecomp/bfbb), CC0).

Dependencies
============

Windows
--------

Use native tooling; WSL or msys2 are not required.

- Install [Python](https://www.python.org/downloads/) and add it to `%PATH%`.
- Install [ninja](https://github.com/ninja-build/ninja/releases) and add it to `%PATH%`.
- `pip install pyelftools capstone` (used by the helper tools in `tools/`).

macOS / Linux
-------------

- Install ninja. [wibo](https://github.com/decompals/wibo) is downloaded
  automatically to run the Windows compilers.

Building
========

- Copy your game's disc image to `orig/GIHE78`.
  - **ISO/GCM only**: `tools/prepare_dol.py` reads `main.dol` directly from the
    image. It extracts `orig/GIHE78/sys/main.dol`; keep that file if you delete
    the disc image.

- Configure:

  ```sh
  python configure.py
  ```

- Build:

  ```sh
  ninja
  ```

  The build checks the result against `config/GIHE78/build.sha1`.

Notes
-----

- The retail DOL's entry point is a stack-fill routine (0x80016898) that calls
  `__start`. decomp-toolkit locates `.init` from the entry point, so analysis
  runs on `orig/GIHE78/main_analysis.dol`, a copy with the entry point set to
  `__start`; the link uses `-m fn_80016898` to restore the original.
- The linker script (`config/GIHE78/ldscript.tpl`) uses a 0x1000 debugger stack.

Diffing
=======

After a successful build, `objdiff.json` exists in the project root. Open the
project directory in [objdiff](https://github.com/encounter/objdiff) and pick an
object from the sidebar. Changes to sources, headers, `configure.py`,
`splits.txt` or `symbols.txt` rebuild automatically.

Useful tools:

- `python tools/asm_fn.py GIHE78 <name or address>` — print a function's asm
- `python tools/rename.py GIHE78 0x80001234=Name` — rename a symbol
- `python tools/sync_symbols.py GIHE78` — adopt names from compiled objects
- `python tools/import_splits.py GIHE78 <ref symbols> <ref splits> <TU>` —
  derive splits for TUs shared with another decomp
- `python tools/compiler_probe/probe.py GIHE78 <src>` — test compilers/flags
- `python tools/check_unit.py GIHE78 <unit>` — per-function match % and order check
- `sh tools/diff_fn.sh <src> <function>` — side-by-side diff with the real flags
- `python tools/tu_info.py GIHE78 <unit>` — PS2 signatures, data ranges and asm for a unit
- `python tools/ready_units.py GIHE78` — undecompiled units by size, with unnamed callees
- `python tools/m2c_fn.py GIHE78 <function>` — first C draft of a function via
  [m2c](https://github.com/matt-kempster/m2c)
  (`pip install git+https://github.com/matt-kempster/m2c.git`)

Licence
=======

What is licensed, and what is not:

- **Project code and tooling**: the port and build tooling in `pc/`,
  `deprecated/n3ds/` and `tools/`, plus the decompilation template itself, are
  released under **CC0 1.0**, see [`LICENSE`](LICENSE).
- **Decompiled game code** (`src/`, `include/`, `config/`): not ours to license.
  It is derived from the retail game, remains the copyright of its owners, and
  is included only so the matching binary can be built and studied. It is not
  covered by the CC0 licence above.
- **Third-party software**: SDL2 and zlib (zlib licence), libwinpthread
  (mingw-w64, MIT), FFmpeg (LGPL 2.1 or later; only its Bink decoders, linked
  into `scooby.exe`)
  and Recomp Achievements (Recomp Achievements License 1.0, with rcheevos and
  cJSON under MIT; `pc/third_party/rl-achievements`). The PC release archive
  ships their licence texts in `licences/`, together with the FFmpeg source it
  was built from.
- **Launcher artwork**: see the table below. It is not covered by the CC0
  licence.

The full statement is in [`NOTICE`](NOTICE), which the release archive also
carries as `licences/FAN-PROJECT-NOTICE.txt`.

Launcher artwork
----------------

| File | What it is | Status |
|---|---|---|
| `pc/launcher/logo.png` | "PROJECT: MYSTERY MACHINE" wordmark | Project artwork, supplied by the author |
| `pc/launcher/scooby.png` | Scooby-Doo portrait: the header badge | Third-party clip art |
| `pc/launcher/van.png` | Mystery Machine van in the header | Third-party clip art |
| `pc/launcher/launcher.ico` | Window, taskbar and file icon (16–256 px) | Rendered from `scooby.png` |

The two clip-art files are placeholders and can be replaced with original
artwork at any time. The launcher draws its own Great Dane badge and van in
`pc/launcher/launcher.cpp` when those bitmap resources are absent, so deleting
`scooby.png`, `van.png` and `launcher.ico` is enough to ship without third-party
art at all.

If you are a rights holder and want something removed, open an issue and it will
be taken down.
