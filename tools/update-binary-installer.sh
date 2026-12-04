#!/system/bin/sh
#
# Universal Architecture-Independent AROMA update-binary-installer
# Compatible with modern Android (9-17) devices (arm64, 64-bit-only, arm32, x86_64, x86)
# under custom recovery and AOSP recovery environments.
#
# Note: On older custom recoveries where /sbin/sh is used instead of /system/bin/sh,
# AROMA Installer's aroma_recovery_exec_updater() automatically invokes this script
# via the recovery's built-in shell.
#

API_VER="${1:-3}"
OUTFD="${2:-1}"
ZIPFILE="${3:-$UPDATE_PACKAGE}"
AROMA_DIR="${AROMA_TMP:-/tmp/aroma}"
RECOVERY_TYPE="${AROMA_RECOVERY_TYPE:-unknown}"
RECOVERY_VER="${AROMA_RECOVERY_VERSION:-}"
SLOT_SUFFIX="${AROMA_SLOT_SUFFIX:-}"
ANDROID_API="${AROMA_ANDROID_API:-}"

ui_print() {
  if [ -n "$1" ]; then
    printf 'ui_print %s\n' "$1"
  else
    printf 'ui_print\n'
  fi
}

set_progress() {
  printf 'set_progress %s\n' "$1"
}

aroma_getprop() {
  _file="$AROMA_DIR/$1"
  _key="$2"
  if [ ! -f "$_file" ]; then
    return 1
  fi
  sed -n "s/^${_key}=//p" "$_file" | head -n 1
}

mount_part() {
  _mp="$1"
  if command -v twrp >/dev/null 2>&1; then
    twrp mount "$_mp" >/dev/null 2>&1 && return 0
  fi
  mount "$_mp" >/dev/null 2>&1
}

umount_part() {
  _mp="$1"
  if command -v twrp >/dev/null 2>&1; then
    twrp unmount "$_mp" >/dev/null 2>&1 && return 0
  fi
  umount "$_mp" >/dev/null 2>&1
}

set_progress 0.05
ui_print "@Preparing Universal Android 9-17 Installer"
ui_print "Recovery   : ${RECOVERY_TYPE}${RECOVERY_VER:+ $RECOVERY_VER}"
ui_print "Arch       : $(uname -m 2>/dev/null || echo unknown)"
ui_print "Updater API: $API_VER"
if [ -n "$SLOT_SUFFIX" ]; then
  ui_print "Active Slot: $SLOT_SUFFIX"
else
  ui_print "Active Slot: A-only"
fi
if [ -n "$ANDROID_API" ]; then
  ui_print "Android API: $ANDROID_API"
fi
ui_print "Package    : $ZIPFILE"
ui_print ""

set_progress 0.25
ui_print "@Reading AROMA Selections"
if [ -d "$AROMA_DIR" ]; then
  for _prop in "$AROMA_DIR"/*.prop; do
    [ -f "$_prop" ] || continue
    ui_print "Found selection file: $(basename "$_prop")"
  done
fi

set_progress 0.60
ui_print "@Installing Package"
# ---------------------------------------------------------------------------
# Place your ROM / Mod installation steps here.
# Examples:
#   mount_part /system_root || mount_part /system
#   unzip -o "$ZIPFILE" "system/*" -d /system_root/system/
#   if [ "$(aroma_getprop customize.prop item.1.1)" = "1" ]; then
#     ui_print "Installing optional module 1..."
#   fi
# ---------------------------------------------------------------------------
ui_print "No custom payload configured yet (universal template)."

set_progress 1.00
ui_print "@Installation Complete"
ui_print "Finished successfully."
exit 0
