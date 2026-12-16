# Project instructions

## Releases

The PC release is built by `.github/workflows/pc-release.yml`: pushing a `v*`
tag builds the port with the MSYS2 mingw32 toolchain, packages it with
`python pc/tools/package.py --no-captures`, verifies the archive and opens a
**draft** release with `ProjectMysteryMachine.zip` and the matching `.sha256`.
Nothing is public until the draft is reviewed and published by hand. Once the
draft has been created, the same workflow merges the tag into `pc-port`, the
branch every later release is cut from. A merge conflict fails the job and
leaves `pc-port` unchanged; resolve it by hand.
Pushes to `pc-port` run the same build, tests, packaging and archive checks
without creating a release. `workflow_dispatch` runs the build and verification
without creating a release, and builds the archive twice to check
reproducibility.

All release builds must run in GitHub Actions. Never publish an archive built
locally. The tag workflow's artifact and its hash are the only valid release
archive and checksum.

Every release needs:

1. `docs/releases/vX.Y.Z.md`, the release notes, checked in **before** the tag
   is pushed (CI fails without it). It holds the prose only: the workflow
   appends a **Verifying the download** block with the archive's real hash and
   byte size, so never write a checksum there.
2. `pc/launcher/launcher.rc` bumped to the same version: CI refuses a tag whose
   version does not match `FILEVERSION` (`v0.3.0` ↔ `0,3,0,0`).
3. a matching bullet in the `Releases` section of `README.md`, with the hash
   from the draft body. The hash only exists once CI has built the archive, so
   this is a follow-up commit on `pc-port`, after the tag workflow has merged
   the release there; a bullet left on a release branch does not reach the
   branch later releases are cut from. The archive is reproducible from the
   same tag and the same MSYS2 toolchain: the programs carry no build timestamp
   or checkout path (FFmpeg's objects too, when `build_ffmpeg.sh` built them)
   and `package.py` writes fixed zip entries, so a rebuild reproduces the
   published
   hash. Delete `build/ffmpeg` first when it was built before the path maps: its
   old absolute paths stay in `scooby.exe` and the hash will not match. A
   `workflow_dispatch` run builds it twice (`build/pc-repro`) and fails if the two
   archives differ.

`x86` is the released architecture, and every release is named
`ProjectMysteryMachine.zip` — version and architecture out of the file name —
until the 64-bit port ships beside it. `pc/tools/verify_release.py` checks the
name against the architecture packaged inside, so a build that names its
archive otherwise fails the run. The 64-bit port is work in progress and
is not published: build it with `PC_ARCH=x64 sh pc/tools/build.sh` (64-bit
FFmpeg: `PC_ARCH=x64 sh pc/tools/build_ffmpeg.sh`), and package.py names its
archive `ProjectMysteryMachine x64.zip`.

The capture check (`pc/tools/captures.py`) needs the extracted disc and a GPU,
so CI always passes `--no-captures`: run the visual check locally before
tagging.

`python pc/tools/package.py` can still build and package an archive by hand for
local testing (it prints the SHA-256 and writes the `.sha256` beside it), but
that archive is only for checking the build. Do not upload or publish it as a
release; every published archive must come from the GitHub Actions workflow.

The checksum is how downloaders verify the archive: the unsigned MinGW builds
draw generic antivirus flags (see `docs/false-positive-reports.md`).
