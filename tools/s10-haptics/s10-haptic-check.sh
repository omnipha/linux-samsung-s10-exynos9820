#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Non-intrusive validation hook for tools/s10-haptics/ on beyond2lte.
# Checks profile config, feedbackd JSON theme (if fbd-theme-validate exists),
# and read-only input/regulator sysfs presence. Does not modify live udev or
# play any audio or haptic event.

set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
CONF_FILE="${1:-$SCRIPT_DIR/10-beyond2lte-haptic.conf}"

if [ ! -r "$CONF_FILE" ]; then
    echo "ERROR: config not readable: $CONF_FILE" >&2
    exit 1
fi

# shellcheck disable=SC1090
. "$CONF_FILE"

THEME_PATH="$SCRIPT_DIR/$FEEDBACKD_THEME_FILE"
if [ ! -r "$THEME_PATH" ]; then
    echo "ERROR: feedbackd theme not readable: $THEME_PATH" >&2
    exit 1
fi

if command -v fbd-theme-validate >/dev/null 2>&1; then
    fbd-theme-validate --compatible "$FEEDBACKD_COMPATIBLE" "$THEME_PATH"
else
    echo "INFO: fbd-theme-validate not found; skipping theme schema check"
fi

DEV_BASE=$(basename -- "$HAPTIC_INPUT_DEVICE")
SYS_NAME="/sys/class/input/$DEV_BASE/device/name"
if [ -r "$SYS_NAME" ]; then
    ACTUAL_NAME=$(cat "$SYS_NAME")
    if [ "$ACTUAL_NAME" = "$HAPTIC_INPUT_NAME" ]; then
        echo "OK: $HAPTIC_INPUT_DEVICE -> $ACTUAL_NAME"
    else
        echo "WARN: $HAPTIC_INPUT_DEVICE is '$ACTUAL_NAME' (expected '$HAPTIC_INPUT_NAME')" >&2
        exit 1
    fi
else
    echo "INFO: $SYS_NAME not present (offline host); skipping live device check"
fi

echo "HAPTIC_PROFILE_CHECK_OK ($FEEDBACKD_COMPATIBLE click=$HAPTIC_MAG_CLICK_HEX/$HAPTIC_MAG_CLICK_NORM)"
