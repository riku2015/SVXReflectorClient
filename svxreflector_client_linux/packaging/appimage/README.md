# Linux AppImage packaging (type 2)

This folder contains a helper that wraps an **already-built and verified** x86_64 package
tree into an AppImage type 2. It does **not** compile the application and does not change the
binary, libraries, launcher or licenses: the AppImage wraps the original package as-is and adds
the standard `AppRun`, `.desktop` and icon entry points.

**Status:** source- and offline-checked only. This helper is not a from-source recipe; it
consumes a package tree produced by a separate packaging step (see
[Prerequisites](#prerequisites)). A resulting AppImage has not been runtime-tested, signed or
provided with update metadata.

## What it does

`build-appimage.sh`:

1. Verifies the input package tree (`SHA256SUMS`, ELF type, no `RPATH`/`RUNPATH`, every
   `NEEDED` library present in `lib/`, no `client-settings.ini` or `.git`).
2. Verifies the AppImage type-2 runtime by SHA-256 and type-2 magic, and checks that its ELF
   section table ends exactly at the end of the file (required so the SquashFS payload begins
   at the correct offset).
3. Stages an AppDir with the original package layout plus `AppRun`, the desktop entry, the
   icon and `.DirIcon`.
4. Optionally (`--check-only`) stops after staging and verification.
5. Otherwise creates a zstd SquashFS and prepends the runtime with `cat`, then writes a
   `.sha256` file.

Nothing is executed by the script.

## Prerequisites

- A verified x86_64 package tree that contains at least:
  - `bin/svxreflector-client-linux` (the application ELF, dynamically linked, no `RPATH`)
  - `run-svxreflector-client-linux` (the original launcher that sets `LD_LIBRARY_PATH` to its
    own `lib/`)
  - `lib/` (the bundled user-space libraries)
  - `BUILD-INFO.txt` (`package=`, `version=`, `build_number=` lines)
  - `SHA256SUMS`
- The AppImage type-2 runtime binary `runtime-x86_64` from the `AppImage/type2-runtime`
  project, pinned by SHA-256. The pinned asset, tag, digest and signing key are recorded in
  [`APPIMAGE-RUNTIME-NOTICE.txt`](APPIMAGE-RUNTIME-NOTICE.txt). Verify the download before use.
- Host tools: `mksquashfs`, `unsquashfs`, `readelf`, `file`, `od`, `sha256sum`, `sed`, `awk`,
  `cp`, `wc`, `install` and `tr`.

The package tree itself (binary plus bundled libraries, launcher and checksums) is built and
verified separately; building that tree from source is not part of this release. In other
words, this helper is reproducible only relative to its two inputs: a verified package tree and
a verified runtime binary.

## Usage

Run from anywhere; the example uses the release-root layout:

```sh
svxreflector_client_linux/packaging/appimage/build-appimage.sh \
  --package-dir /path/to/verified-package-tree \
  --runtime /path/to/runtime-x86_64 \
  --runtime-sha256 <runtime-sha256-from-APPIMAGE-RUNTIME-NOTICE.txt> \
  --runtime-tag <runtime-tag> \
  --out-dir /path/to/out \
  --check-only
```

`--check-only` runs every check and stages the AppDir but creates no SquashFS or AppImage.
Remove `--check-only` to write the `<package-basename>.AppImage` and its `.sha256`.

The script refuses to run if any precondition fails: runtime digest mismatch, package
`SHA256SUMS` failure, ELF size versus file size, a `NEEDED` library missing from `lib/`, a
launcher that references an absolute build/user path, user data or VCS metadata in the tree, or
an output file that already exists.

## Distribution and redistribution obligations

- The client code is `GPL-3.0-only`; a redistributed AppImage must satisfy GPL-3.0-only and
  provide the corresponding source as the license requires.
- Third-party components in the package keep their own license terms; see the release
  [THIRD_PARTY_NOTICES.md](../../../THIRD_PARTY_NOTICES.md) and the `licenses/` directory of the
  original package.
- The AppImage runtime is redistributed unmodified as the first part of the file. Its own
  embedded notices include libfuse (LGPL-2.0), squashfuse (BSD-2-Clause), libzstd
  (BSD-3-Clause) and musl libc. Keep
  [`APPIMAGE-RUNTIME-NOTICE.txt`](APPIMAGE-RUNTIME-NOTICE.txt) with the distribution.

## ABI and host requirements

- Not universal. glibc, the dynamic loader and the kernel come from the host. In the earlier
  Ubuntu 24.04 x86_64 development build the highest GLIBC symbol version was 2.38, so such a
  binary requires glibc >= 2.38. Hosts with older glibc are below that baseline.
- Host GTK, GIO, gdk-pixbuf and ATK modules load into the process and must be compatible with
  the bundled GTK version. The AppImage is not a universal GTK package.
- The runtime needs a `fusermount` binary on `PATH`. If FUSE is unavailable, use
  `APPIMAGE_EXTRACT_AND_RUN=1` or `--appimage-extract-and-run`.
- If `TMPDIR` (or `/tmp`) is mounted `noexec`, the runtime's mount point cannot execute
  `AppRun`; move `TMPDIR` to an executable location or use extract-and-run.
- Display server, GPU drivers, PulseAudio/PipeWire and the desktop integration stay with the
  host. Wayland popup anchoring and SDL2 audio are unverified.

## Icon regeneration

The icon is original project artwork (`svxreflector-client-linux.svg`). The PNG is produced
with the Python standard library only:

```sh
cd svxreflector_client_linux/packaging/appimage
python3 make_icon.py svxreflector-client-linux.png 256
```

## Not done by this packaging step

- No recompile, strip, `patchelf` change or `RPATH` addition.
- No dependency on `appimagetool`; it is neither installed nor needed.
- No zsync update data, signature or AppImage update metadata.
- No change to version, build number, binary name, signing or release policy.
- No start of the application, GUI, audio, PTT or TX.