#!/bin/sh
# Build a type-2 AppImage from a verified svxreflector-client-linux test package
# tree, without appimagetool and without modifying the packaged binaries.
#
# The payload keeps the layout of the original package:
#   bin/svxreflector-client-linux        (application ELF, unmodified)
#   run-svxreflector-client-linux        (original launcher, unmodified)
#   lib/*.so*                            (bundled user-space libraries)
#   share/, licenses/, *.txt, *.tsv      (schemas, notices, provenance)
# and adds the AppImage entry points:
#   AppRun, svxreflector-client-linux.desktop, svxreflector-client-linux.png,
#   .DirIcon
#
# glibc, the dynamic loader and the kernel are intentionally NOT bundled; the
# host provides them. Nothing is executed by this script.
set -eu
export LC_ALL=C

usage() {
  cat <<'EOF'
Usage: build-appimage.sh --package-dir DIR --runtime FILE --runtime-sha256 HEX [options]

Required:
  --package-dir DIR        Verified package tree (contains bin/, lib/, SHA256SUMS)
  --runtime FILE           AppImage type-2 runtime ELF (static, e.g. runtime-x86_64)
  --runtime-sha256 HEX     Expected SHA-256 of the runtime binary

Options:
  --runtime-tag TAG        Runtime release tag to record in metadata
  --package-sha256 HEX     SHA-256 of the source .tar.gz, recorded in metadata
  --out-dir DIR            Output directory (default: ./out)
  --name NAME              Output file name (default: <package-basename>.AppImage)
  --check-only             Run every check and stage the AppDir, then stop
                           before creating the squashfs or the AppImage
  -h, --help               Show this help

The script fails if the runtime checksum differs, if the package checksums fail,
if the runtime's ELF section table does not end exactly at EOF (required for
safe concatenation), if any NEEDED library is missing from lib/, or if the
output file already exists.
EOF
}

fail() {
  printf 'ERROR: %s\n' "$1" >&2
  exit 1
}

script_dir=$(CDPATH= cd "$(dirname "$0")" && pwd)

package_dir=
runtime=
runtime_sha=
runtime_tag=
package_sha=
out_dir=./out
name=
check_only=0

while [ "$#" -gt 0 ]; do
  case $1 in
    --package-dir)      [ "$#" -ge 2 ] || fail "missing value for $1"; package_dir=$2; shift 2 ;;
    --runtime)          [ "$#" -ge 2 ] || fail "missing value for $1"; runtime=$2; shift 2 ;;
    --runtime-sha256)   [ "$#" -ge 2 ] || fail "missing value for $1"; runtime_sha=$2; shift 2 ;;
    --runtime-tag)      [ "$#" -ge 2 ] || fail "missing value for $1"; runtime_tag=$2; shift 2 ;;
    --package-sha256)   [ "$#" -ge 2 ] || fail "missing value for $1"; package_sha=$2; shift 2 ;;
    --out-dir)          [ "$#" -ge 2 ] || fail "missing value for $1"; out_dir=$2; shift 2 ;;
    --name)             [ "$#" -ge 2 ] || fail "missing value for $1"; name=$2; shift 2 ;;
    --check-only)       check_only=1; shift ;;
    -h|--help)          usage; exit 0 ;;
    *)                  usage >&2; fail "unknown argument: $1" ;;
  esac
done

[ -n "$package_dir" ] || { usage >&2; fail "--package-dir is required"; }
[ -n "$runtime" ] || { usage >&2; fail "--runtime is required"; }
[ -n "$runtime_sha" ] || { usage >&2; fail "--runtime-sha256 is required"; }

for tool in mksquashfs unsquashfs readelf file od sha256sum sed awk cp wc install tr; do
  command -v "$tool" >/dev/null 2>&1 || fail "required tool not found: $tool"
done

[ -d "$package_dir" ] || fail "package directory not found: $package_dir"
[ -f "$runtime" ] || fail "runtime not found: $runtime"

package_dir=$(CDPATH= cd "$package_dir" && pwd -P)

# --- Payload sanity ---------------------------------------------------------

[ -x "$package_dir/bin/svxreflector-client-linux" ] \
  || fail "missing bin/svxreflector-client-linux"
[ -x "$package_dir/run-svxreflector-client-linux" ] \
  || fail "missing original launcher run-svxreflector-client-linux"
[ -d "$package_dir/lib" ] || fail "missing lib/ directory"
[ -f "$package_dir/BUILD-INFO.txt" ] || fail "missing BUILD-INFO.txt"

for unexpected in AppRun .DirIcon svxreflector-client-linux.desktop \
                  svxreflector-client-linux.png APPIMAGE-BUILD.txt; do
  if [ -e "$package_dir/$unexpected" ]; then
    fail "package tree already contains $unexpected; refusing to overwrite"
  fi
done

for forbidden in client-settings.ini .git; do
  if [ -e "$package_dir/$forbidden" ]; then
    fail "package tree contains user data or VCS metadata: $forbidden"
  fi
done

file -b "$package_dir/bin/svxreflector-client-linux" | grep -q 'ELF 64-bit' \
  || fail "application binary is not a 64-bit ELF"
file -b "$package_dir/bin/svxreflector-client-linux" | grep -q 'x86-64' \
  || fail "application binary is not x86-64"

if readelf -d "$package_dir/bin/svxreflector-client-linux" | grep -qE 'RPATH|RUNPATH'; then
  fail "application binary has RPATH/RUNPATH; the original launcher owns library lookup"
fi

needed=$(readelf -d "$package_dir/bin/svxreflector-client-linux" \
  | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p')
[ -n "$needed" ] || fail "could not read NEEDED entries from the application binary"
for lib in $needed; do
  case $lib in
    libc.so.6|libm.so.6|ld-linux-x86-64.so.2|linux-vdso.so.1) continue ;;
  esac
  [ -e "$package_dir/lib/$lib" ] || fail "NEEDED library not bundled: $lib"
done

if [ -f "$package_dir/SHA256SUMS" ]; then
  ( cd "$package_dir" && sha256sum -c SHA256SUMS --quiet ) \
    || fail "package SHA256SUMS verification failed"
fi

# The launcher must stay path-independent apart from its own directory.
if grep -qE '/tmp/|/home/' "$package_dir/run-svxreflector-client-linux"; then
  fail "launcher references an absolute build/user path"
fi

# --- Runtime verification ---------------------------------------------------

actual_runtime_sha=$(sha256sum "$runtime" | awk '{print $1}')
[ "$actual_runtime_sha" = "$runtime_sha" ] \
  || fail "runtime SHA-256 mismatch: got $actual_runtime_sha, expected $runtime_sha"

magic=$(od -An -tx1 -j8 -N3 "$runtime" | tr -d ' \n')
[ "$magic" = "414902" ] || fail "runtime does not carry the AI\\x02 type-2 magic"

runtime_header=$(readelf -h "$runtime")
shoff=$(printf '%s\n' "$runtime_header" \
  | sed -n 's/^ *Start of section headers: *\([0-9][0-9]*\).*/\1/p')
shentsize=$(printf '%s\n' "$runtime_header" \
  | sed -n 's/^ *Size of section headers: *\([0-9][0-9]*\).*/\1/p')
shnum=$(printf '%s\n' "$runtime_header" \
  | sed -n 's/^ *Number of section headers: *\([0-9][0-9]*\).*/\1/p')
[ -n "$shoff" ] && [ -n "$shentsize" ] && [ -n "$shnum" ] \
  || fail "could not parse the runtime ELF section header layout"
elf_size=$((shoff + shentsize * shnum))
runtime_size=$(wc -c < "$runtime")
[ "$elf_size" -eq "$runtime_size" ] || fail \
  "runtime ELF size ($elf_size) differs from file size ($runtime_size); \
concatenation would put the squashfs at the wrong offset"

# --- Stage the AppDir -------------------------------------------------------

mkdir -p "$out_dir"
out_dir=$(CDPATH= cd "$out_dir" && pwd -P)
case $out_dir in
  "$package_dir"|"$package_dir"/*)
    fail "--out-dir must not be inside the package tree" ;;
esac

package_name=$(sed -n 's/^package=//p' "$package_dir/BUILD-INFO.txt")
version=$(sed -n 's/^version=//p' "$package_dir/BUILD-INFO.txt")
build_number=$(sed -n 's/^build_number=//p' "$package_dir/BUILD-INFO.txt")
[ -n "$package_name" ] || fail "BUILD-INFO.txt has no package= line"
[ -n "$name" ] || name="$package_name.AppImage"

appdir=$out_dir/.appdir.$$
squashfs=$out_dir/.payload.$$.squashfs
output=$out_dir/$name

[ ! -e "$output" ] || fail "output already exists: $output"

cleanup() {
  rm -rf "$appdir"
  rm -f "$squashfs"
}
trap cleanup EXIT HUP INT TERM

mkdir -p "$appdir"
cp -a "$package_dir/." "$appdir/"

install -m 0755 "$script_dir/AppRun" "$appdir/AppRun"
install -m 0644 "$script_dir/svxreflector-client-linux.desktop" \
  "$appdir/svxreflector-client-linux.desktop"
install -m 0644 "$script_dir/svxreflector-client-linux.png" \
  "$appdir/svxreflector-client-linux.png"
cp "$appdir/svxreflector-client-linux.png" "$appdir/.DirIcon"
mkdir -p "$appdir/usr/share/icons/hicolor/256x256/apps" \
         "$appdir/usr/share/icons/hicolor/scalable/apps"
install -m 0644 "$script_dir/svxreflector-client-linux.png" \
  "$appdir/usr/share/icons/hicolor/256x256/apps/svxreflector-client-linux.png"
install -m 0644 "$script_dir/svxreflector-client-linux.svg" \
  "$appdir/usr/share/icons/hicolor/scalable/apps/svxreflector-client-linux.svg"

# The desktop entry and the root icon must agree with each other.
icon_name=$(sed -n 's/^Icon=//p' "$appdir/svxreflector-client-linux.desktop")
[ "$icon_name" = "svxreflector-client-linux" ] \
  || fail "unexpected Icon= value in the desktop entry: $icon_name"
[ -f "$appdir/$icon_name.png" ] || fail "desktop Icon= has no matching root PNG"
grep -qx 'Exec=svxreflector-client-linux' "$appdir/svxreflector-client-linux.desktop" \
  || fail "unexpected Exec= value in the desktop entry"

if [ -f "$script_dir/APPIMAGE-RUNTIME-NOTICE.txt" ]; then
  mkdir -p "$appdir/licenses"
  install -m 0644 "$script_dir/APPIMAGE-RUNTIME-NOTICE.txt" \
    "$appdir/licenses/APPIMAGE-RUNTIME-NOTICE.txt"
fi

build_utc=$(date -u +%Y-%m-%dT%H:%M:%SZ)
cat > "$appdir/APPIMAGE-BUILD.txt" <<EOF
appimage_type=2
appimage_packaging_revision=1
source_package=$package_name
source_version=$version
source_build_number=$build_number
source_package_sha256=${package_sha:-not-recorded}
runtime_asset=runtime-x86_64
runtime_tag=${runtime_tag:-not-recorded}
runtime_sha256=$actual_runtime_sha
squashfs_compression=zstd:15
payload_layout=original-package-layout
entrypoint=AppRun
launcher=run-svxreflector-client-linux
glibc=host-provided
build_utc=$build_utc
status=packaged-not-runtime-tested
EOF

# --- Create the payload and the AppImage ------------------------------------

if [ "$check_only" -eq 1 ]; then
  printf '%s\n' \
    "check-only: all preconditions passed; AppDir staged and verified" \
    "check-only: payload files: $(find "$appdir" -type f | wc -l)" \
    "check-only: no squashfs or AppImage was created" \
    "source_package:   $package_name" \
    "runtime_sha256:   $actual_runtime_sha"
  exit 0
fi

mksquashfs "$appdir" "$squashfs" \
  -root-owned -noappend -comp zstd -Xcompression-level 15 -no-progress \
  >/dev/null

unsquashfs -s "$squashfs" >/dev/null 2>&1 \
  || fail "unsquashfs could not read the generated squashfs"

cat "$runtime" "$squashfs" > "$output"
chmod 0755 "$output"

size=$(wc -c < "$output")
sha=$(sha256sum "$output" | awk '{print $1}')
printf '%s  %s\n' "$sha" "$name" > "$output.sha256"

printf '%s\n' \
  "wrote:            $output" \
  "size_bytes:       $size" \
  "sha256:           $sha" \
  "runtime_sha256:   $actual_runtime_sha" \
  "runtime_tag:      ${runtime_tag:-not-recorded}" \
  "squashfs:         zstd level 15" \
  "source_package:   $package_name" \
  "" \
  "Not executed by this script. GUI, audio, input-method, accessibility," \
  "FUSE mount and PTT/TX behaviour still require a separate approved test."