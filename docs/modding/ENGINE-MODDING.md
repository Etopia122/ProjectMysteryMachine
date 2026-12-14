# Engine-level modding: design and roadmap

This document plans a full modding suite. It describes what exists now, the
interfaces to add, and the order to add them. It is a design document, not a
promise: code mods need a stable ABI and a security decision before they ship.

## Goals

1. **Data mods stay simple.** A zip with `mod.ini` + `data/` remains the base
   format. No build tools are required for a texture or level replacement.
2. **Engine mods are explicit.** A code mod registers for named events through
   a small C ABI. It does not patch random addresses.
3. **One load order, one log.** The manager, the game and the log agree on
   which mods are on, in which order, and what each one changed.
4. **Saves are safe.** Vanilla and modded saves live apart by default, and a
   profile can be tied to a mod set.
5. **No game assets are distributed.** Tools read the player's own extracted
   disc. Mods contain only their changes.

## What exists now

| Layer | File | Job |
| --- | --- | --- |
| Zip reader, manifest, import | `pc/modlib/mod_lib.cpp` | Detect old/current layouts, validate, extract, enable/disable, remove. |
| Game discovery and overlay list | `pc/src/mods.cpp` | Resolve the mods folder, import dropped zips, scan enabled mods. |
| File table | `pc/src/dvd.cpp` | Apply mod files over the extracted disc. |
| Save root | `pc/src/card.cpp` | `save`, `save/mods`, `--save-dir`, `[game] save_dir`. |
| Launcher | `pc/launcher/launcher.cpp` | Mods page, import, on/off, remove, save folder. |
| Launcher integration | `recomplauncher.json` | `--mods`, Open Mods Folder, saves list; the save root comes from `scooby.ini`. |

The current format is data-only. There is no code entry point, no dependency
resolution, no per-asset override and no mod API.

## Target architecture

```
mods/
├── 01-hd-textures/
│   ├── mod.ini
│   ├── data/...
│   └── (optional) mod.dll
├── 02-ui-fixes/
│   ├── mod.ini
│   └── data/...
└── .zips/                  imported source archives and markers

Game start
  pc_mods_init()
    ├── read mods, resolve order, check dependencies and versions
    ├── build data overlay (dvd.cpp)
    ├── load code mods in order (mod_api.cpp)
    └── select save profile (card.cpp)

Frame / events
  pc_mod_api_frame() -> events: tick, scene load, file open, save, input, draw
```

New files:

- `pc/include/pc_mod_api.h` — the C ABI a code mod includes.
- `pc/src/mod_api.cpp` — loads code mods, dispatches events, owns the registry.
- `pc/tools/modtool.py` — pack/unpack/validate mods, inspect `.HIP`, later
  build code mods.
- `docs/modding/` — this folder.

## Manifest version 2

Keep `format = 1` readable. Add optional keys now, and bump to `2` only when a
key changes meaning.

```ini
[mod]
name = Example Engine Mod
id = example-engine-mod
version = 1.2.0
format = 2
api = 1
type = data            ; data | code | mixed
entry = example.dll    ; code or mixed only
load_after = hd-textures
load_before = ui-fixes
requires = base-fixes>=1.0
conflicts = old-patch
game = GIHE78
save_profile = example-engine-mod
```

| Key | Meaning |
| --- | --- |
| `api` | The code ABI the mod needs. The game refuses a newer value. |
| `type` | `data`, `code` or `mixed`. A data-only mod needs no DLL. |
| `entry` | A 32-bit DLL inside the mod folder. Refused when `type` is `data`. |
| `load_after` / `load_before` | Soft ordering hints. Topological sort, then folder name. |
| `requires` | Mod ids with optional version constraints. A missing dependency disables the mod with a clear log line. |
| `conflicts` | Ids that must not be on at the same time. |
| `game` | `GIHE78` for this port. |
| `save_profile` | A save subfolder name, or `inherit`. |

The launcher should show unresolved dependencies and conflicts before Play, not
after the game starts.

## Code mod API (phase 3)

A code mod is a **32-bit DLL** that exports one function:

```c
#include "pc_mod_api.h"

static const PcModApi* api;

static void on_scene_load(const PcSceneEvent* e) { /* ... */ }
static void on_frame(const PcFrameEvent* e) { /* ... */ }

PC_MOD_EXPORT int pc_mod_init(const PcModApi* host)
{
    api = host;
    api->subscribe(PC_MOD_EVENT_SCENE_LOAD, on_scene_load);
    api->subscribe(PC_MOD_EVENT_FRAME, on_frame);
    return 1;
}
```

Rules:

- C ABI only. No STL, no exceptions across the boundary, no C++ classes. This
  keeps MinGW and MSVC mods compatible.
- The host passes a struct of function pointers and a version. A mod checks
  `host->api_version`.
- The host owns the event structs. A mod must not keep pointers after the
  callback returns.
- A mod returns 0 from `pc_mod_init` to say "leave me off"; the host logs why.
- No implicit patching. If a hook is not in the table, a mod cannot use it.
- The API is 32-bit because the released game is 32-bit. The x64 port gets its
  own build of the API.

### Planned events

| Event | When | Useful for |
| --- | --- | --- |
| `BOOT` | After the file table and save root exist | Read settings, register commands. |
| `FILE_OPEN` | Before/after a disc file opens | Logging, replacing a file per mod. |
| `SCENE_LOAD` | Before and after a level loads | Spawns, object edits, scripted setup. |
| `FRAME` | Once per presented frame | Timers, UI, camera effects. |
| `INPUT` | After the pad is read | New buttons, macros, accessibility. |
| `SAVE` / `LOAD` | Around card reads and writes | Extra save data, migration. |
| `DRAW_UI` | After the game's 2D pass | HUD, debug overlays, mod menus. |
| `SHUTDOWN` | Before exit | Flush mod save data. |

The first implementation should be **explicit calls in the game code** at
those points, not function detours. A detour library (MinHook, SafetyHook)
widens the attack surface and breaks on every rebuild. Add it only if a real
mod needs a hook the explicit table cannot express.

### Asset-level access (phase 5)

Whole-file replacement cannot change one texture. The next step is a tool that
reads and writes the game's `.HIP` archives and `.TPL` textures:

- `modtool.py hip list <file>` — entries, offsets, sizes, compression.
- `modtool.py hip extract <file> <out>` — individual assets.
- `modtool.py hip repack <dir> <file>` — build a new `.HIP`.
- `mod.ini` gets `[data] patch = texture:<asset name>` rules, or a
  `patches/` folder with a JSON map.
- The DVD layer learns a small virtual file system: a mod can provide one
  asset from inside a `.HIP` without shipping the whole archive.

This is the biggest quality-of-life feature for texture mods. It also removes
the 900 MB-per-mod problem in the example library.

## Save profiles (phase 2)

Today: `save/mods` when mods are on.

Next:

- A profile is a save subfolder plus a mod-set fingerprint.
- `save/profiles/<name>/cardA`, `port_flags.txt` and `profile.json`.
- The launcher lists profiles: **Vanilla**, **Modded**, and any named ones.
- A profile remembers enabled mods, load order and game version. Starting with
  a different mod set warns once.
- `--save-profile <name>` and `[game] save_profile` select one.
- Code mods can store their own data under `<profile>/mods/<id>/`, never in
  the game's card files.
- Export/import a profile as a zip for bug reports.

Keep the current `save` and `save/mods` names working: existing players must
not lose saves.

## Mod manager and suite (phase 6)

The launcher's Mods page grows into a manager:

- Table: name, version, author, type, size, status, dependencies, conflicts.
- Drag to reorder, with resolved order shown; folder names remain the fallback.
- Details pane: description, manual, changelog, file list.
- Install from zip, folder, URL (with the player's consent) or RecompLauncher's
  Open Mods Folder.
- Convert old archives on import, with a dry-run report.
- Validate: missing `mod.ini`, unsafe paths, unknown format, duplicate ids,
  changed files, case-only collisions.
- Profiles: save set per mod set.
- Log viewer: `[mods]` lines, import errors, load-order decisions.
- A "Start without mods" button for troubleshooting.

A separate `modtool.py` handles creators: validate, pack, convert, inspect HIP,
and later compile a code mod against `pc_mod_api.h`.

## Distribution and RecompLauncher

RecompLauncher's `mods` manifest field understands `nrm`, `otr` and `hmm`
layouts. This port does not use any of them, so `recomplauncher.json` does not
claim a loader. It uses:

- `start.args`: `--mods "{install}/mods"`. The game's normal default save
  root (`save` beside the program, or `[game] save_dir`) still applies, so a
  custom save folder chosen in the launcher is not overridden.
- `folders.mods`: `{install}/mods`.
- `actions`: **Mods** opens that folder.
- `saves`: `{install}/save` (the `save/mods` subfolder is inside it).

A RecompLauncher plugin (`.rlplugin`, `install` permission) could later list
and install mods from Thunderstore or GameBanana into `{install}/mods`. The
game-side import already handles the result, so the plugin is optional.

## Security and legal

- Code mods run with the player's rights. Show a warning before the first code
  mod, and never load one from `extras/` or a converted archive automatically.
- Validate DLL architecture (32-bit PE) and the folder path. Do not load from a
  temp folder or a UNC path unless the player chose it.
- Scripts (if added) run in a sandbox with no file or network access by
  default. A script mod declares the capabilities it needs.
- Keep the no-assets rule: tools read the player's disc; mods ship only their
  changes. A mod that contains a full `.HIP` from the retail game is a
  redistribution problem, not a technical one.
- Log every code mod loaded with its path, version and API version.

## Testing

- Fixture mods for each layout: current, wrapped, `files/`, wrapped `files/`,
  disc root, bad path, bad CRC, ZIP64, encrypted.
- A headless test that builds the DVD table from a tiny fake disc and checks
  replace/add/order/disable.
- A save test that starts with a mod and checks `save/mods/cardA`, then with
  mods off and checks `save/cardA`.
- A code-mod sample that subscribes to `FRAME`, draws one line and exits; run
  it under the debug build and check the log.
- A capture test for a converted texture mod (one small `.HIP`, not a 900 MB
  archive).
- The launcher UI: import, toggle, remove, save folder, error messages.

## Milestones

| Phase | Deliverable | Depends on |
| --- | --- | --- |
| 1 (done) | Data mods, zip import, old-layout conversion, save separation, launcher page, RecompLauncher options, these docs. | — |
| 2 | Manifest v2 parser, dependencies/conflicts, load-order resolver, save profiles, manager details. | 1 |
| 3 | `pc_mod_api.h`, DLL loader, `BOOT`/`FRAME`/`SCENE_LOAD` events, sample mod, warning UI. | 2 |
| 4 | Lua (or another small VM), sandbox, script events, mod settings schema. | 3 |
| 5 | `modtool.py` HIP/TPL list/extract/repack, per-asset patches, virtual file system. | 1 |
| 6 | Manager profiles, conflict report, install from URL, plugin, capture tests. | 2–5 |

Start with phase 2: it makes the data mods that already work much easier to
manage, and it does not need the risky code-loading decision.

## Open questions

- Code mods: explicit event API only, or also a supported detour API?
- Script language: Lua 5.4 (small, familiar) or a project-specific VM (safer,
  more work)?
- Should a code mod be allowed to replace a render pass, or only observe and
  draw over it?
- Do mods need to declare a game version range, or only an API version?
- How should a mod set be shared: a profile file, a zip of zips, or a
  RecompLauncher collection?
- Can `.HIP` repacking stay byte-stable across tool versions, so two builds of
  the same mod have the same hash?

## File map for future work

```
pc/include/pc_mod_api.h      C ABI for code mods (new)
pc/include/pc_mods.h         game-side mod discovery (exists)
pc/include/mod_lib.h         folder/zip/manifest rules (exists)
pc/src/mod_api.cpp           DLL loader and event dispatch (new)
pc/src/mods.cpp              discovery, import, overlay list (exists)
pc/src/dvd.cpp               file table and per-asset hook (exists; extend)
pc/src/card.cpp              save profiles (exists; extend)
pc/src/main.cpp              --mods/--save-dir and API init (exists; extend)
pc/launcher/launcher.cpp     manager UI (exists; extend)
pc/tools/convert_mods.py     old-format converter (exists)
pc/tools/modtool.py          creator tool (new)
docs/modding/                this documentation
```
