#!/usr/bin/env sh
#
# Build a flashable AROMA Installer ZIP for modern Android custom recoveries
# (Android 9-17, including 64-bit-only and 16KB page-size devices).
#
# Usage:
#   ./tools/build_recovery_zip.sh [AROMA_BINARY] [OUTPUT_ZIP] [CUSTOM_UPDATER|--legacy-updater]
#
# Examples:
#   # 1. Universal Android 9-17 arm64 static build (covers 4KB & 16KB page sizes):
#   make ANDROID_NDK=/path/to/android-ndk ARCH=arm64 API=28 STATIC=1
#   ./tools/build_recovery_zip.sh out/aroma_installer out/aroma-recovery.zip
#
#   # 2. Android 9-17 32-bit ARM build (for legacy 32-bit-only recovery devices):
#   make ANDROID_NDK=/path/to/android-ndk ARCH=arm API=28 STATIC=1
#   ./tools/build_recovery_zip.sh out/aroma_installer out/aroma-recovery-arm32.zip
#
#   # 3. With a custom update-binary-installer script or ELF:
#   ./tools/build_recovery_zip.sh out/aroma_installer out/my-rom.zip my-installer.sh
#

set -eu

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
REPO_ROOT="$(CDPATH= cd -- "$SCRIPT_DIR/.." && pwd)"

AROMA_BIN="${1:-$REPO_ROOT/out/aroma_installer}"
OUT_ZIP="${2:-$REPO_ROOT/out/aroma-recovery.zip}"
CUSTOM_UPDATER="${3:-}"

if [ ! -f "$AROMA_BIN" ]; then
  echo "Error: AROMA binary not found at: $AROMA_BIN" >&2
  echo "Build it first, e.g.:" >&2
  echo "  make ANDROID_NDK=/path/to/android-ndk ARCH=arm64 API=28 STATIC=1" >&2
  exit 1
fi

WORK_DIR="$(mktemp -d "${TMPDIR:-/tmp}/aroma-recovery.XXXXXX")"
cleanup() {
  rm -rf "$WORK_DIR"
}
trap cleanup EXIT INT TERM

cp -R "$REPO_ROOT/assets/." "$WORK_DIR/"
mkdir -p "$WORK_DIR/META-INF/com/google/android"

# Place compiled AROMA Installer as update-binary (invoked directly by recovery)
cp "$AROMA_BIN" "$WORK_DIR/META-INF/com/google/android/update-binary"
chmod 0755 "$WORK_DIR/META-INF/com/google/android/update-binary"

# Use universal architecture-independent POSIX shell update-binary-installer by default
# so the ZIP works on modern Android devices including 64-bit-only phones.
if [ "$CUSTOM_UPDATER" = "--legacy-updater" ]; then
  : # Keep legacy 32-bit ARM assets/META-INF/com/google/android/update-binary-installer
elif [ -n "$CUSTOM_UPDATER" ]; then
  if [ ! -f "$CUSTOM_UPDATER" ]; then
    echo "Error: Custom update-binary-installer not found: $CUSTOM_UPDATER" >&2
    exit 1
  fi
  cp "$CUSTOM_UPDATER" "$WORK_DIR/META-INF/com/google/android/update-binary-installer"
else
  cp "$REPO_ROOT/tools/update-binary-installer.sh" "$WORK_DIR/META-INF/com/google/android/update-binary-installer"
fi

if [ -f "$WORK_DIR/META-INF/com/google/android/update-binary-installer" ]; then
  chmod 0755 "$WORK_DIR/META-INF/com/google/android/update-binary-installer"
fi

mkdir -p "$(dirname -- "$OUT_ZIP")"
OUT_DIR_ABS="$(CDPATH= cd -- "$(dirname -- "$OUT_ZIP")" && pwd)"
OUT_ZIP_ABS="$OUT_DIR_ABS/$(basename -- "$OUT_ZIP")"
rm -f "$OUT_ZIP_ABS"

if command -v zip >/dev/null 2>&1; then
  (cd "$WORK_DIR" && zip -r -9 -q "$OUT_ZIP_ABS" .)
elif command -v python3 >/dev/null 2>&1; then
  python3 - "$WORK_DIR" "$OUT_ZIP_ABS" <<'PYEOF'
import os
import sys
import zipfile

work_dir = os.path.abspath(sys.argv[1])
out_zip = os.path.abspath(sys.argv[2])

with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
    for root, dirs, files in os.walk(work_dir):
        dirs.sort()
        files.sort()
        for fname in files:
            full_path = os.path.join(root, fname)
            rel_path = os.path.relpath(full_path, work_dir)
            info = zipfile.ZipInfo(rel_path)
            st = os.stat(full_path)
            info.external_attr = (st.st_mode & 0xFFFF) << 16
            with open(full_path, "rb") as f:
                zf.writestr(info, f.read())
PYEOF
else
  echo "Error: Neither 'zip' nor 'python3' found to create $OUT_ZIP_ABS" >&2
  exit 1
fi

echo "Created flashable custom recovery ZIP: $OUT_ZIP_ABS"
