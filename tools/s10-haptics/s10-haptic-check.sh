#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Non-intrusive validation hook for tools/s10-haptics/ on beyond2lte.
# Checks profile config, feedbackd JSON theme ("$device" expansion under
# theme='default'), expected PWM duty values, and read-only input/DT state.
# Does not modify live udev or play any audio or haptic event.

set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
CONF_FILE="${1:-$SCRIPT_DIR/10-beyond2lte-haptic.conf}"
DT_COMPAT_PATH="${S10_HAPTIC_DT_COMPAT:-/sys/firmware/devicetree/base/compatible}"
INSTALLED_THEME_PATH="${S10_HAPTIC_INSTALLED_THEME:-/usr/share/feedbackd/themes/samsung,beyond2lte.json}"
GSCHEMA_OVERRIDE_PATH="${S10_HAPTIC_GSCHEMA_OVERRIDE:-/usr/share/glib-2.0/schemas/90_beyond2lte_feedbackd.gschema.override}"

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

python3 - "$THEME_PATH" "$SCRIPT_DIR/s10-haptic-measure.py" "$HAPTIC_PWM_PERIOD_NS" "$HAPTIC_FF_GAIN_HEX" <<'EOF'
import importlib.util
import json
import sys

theme_path, measure_path, period_ns, gain_hex = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4], 16)
with open(theme_path, "r", encoding="utf-8") as fh:
    theme = json.load(fh)

if theme.get("name") != "$device":
    raise SystemExit(f"ERROR: theme name must be '$device', got {theme.get('name')!r}")
if theme.get("parent-name") != "default":
    raise SystemExit(f"ERROR: theme parent-name must be 'default', got {theme.get('parent-name')!r}")

quiet = next((p for p in theme.get("profiles", []) if p.get("name") == "quiet"), None)
if quiet is None:
    raise SystemExit("ERROR: 'quiet' profile missing in device theme")

events = {fb["event-name"]: fb for fb in quiet.get("feedbacks", [])}
spec = importlib.util.spec_from_file_location("s10_haptic_measure", measure_path)
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)

expected_events = {
    "button-pressed": (0.25, 28991),
    "key-pressed": (0.25, 28991),
    "window-close": (0.25, 28991),
    "notification-new-generic": (0.50, 33568),
    "phone-incoming-call": (0.75, 38146),
}
for ev_name, (want_mag, want_duty) in expected_events.items():
    fb = events.get(ev_name)
    if not fb:
        raise SystemExit(f"ERROR: event {ev_name!r} missing in quiet profile")
    mag = fb["magnitudes"][0] if "magnitudes" in fb else fb["magnitude"]
    if abs(float(mag) - want_mag) > 1e-6:
        raise SystemExit(f"ERROR: {ev_name} magnitude={mag}, expected {want_mag}")
    got_duty = mod.expected_duty_ns(int(float(mag) * 0xFFFF), period_ns, gain_hex)
    if got_duty != want_duty:
        raise SystemExit(f"ERROR: {ev_name} duty={got_duty} ns, expected {want_duty} ns")
EOF

DEV_BASE=$(basename -- "$HAPTIC_INPUT_DEVICE")
SYS_NAME="${S10_HAPTIC_SYS_NAME:-/sys/class/input/$DEV_BASE/device/name}"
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

if [ -r "$DT_COMPAT_PATH" ] && tr '\0' '\n' < "$DT_COMPAT_PATH" | grep -qx "$FEEDBACKD_COMPATIBLE"; then
    if [ ! -r "$INSTALLED_THEME_PATH" ]; then
        echo "ERROR: installed device theme missing: $INSTALLED_THEME_PATH" >&2
        exit 1
    fi
    if ! cmp -s "$THEME_PATH" "$INSTALLED_THEME_PATH"; then
        echo "ERROR: installed $INSTALLED_THEME_PATH differs from $THEME_PATH" >&2
        exit 1
    fi
    if [ -r "$GSCHEMA_OVERRIDE_PATH" ] && grep -Eq "^\s*theme\s*=\s*['\"]?$FEEDBACKD_COMPATIBLE" "$GSCHEMA_OVERRIDE_PATH"; then
        echo "ERROR: $GSCHEMA_OVERRIDE_PATH must not set theme='$FEEDBACKD_COMPATIBLE'" >&2
        exit 1
    fi
    ACTIVE_THEME=""
    if [ -n "${S10_HAPTIC_GSETTINGS_THEME:-}" ]; then
        ACTIVE_THEME="$S10_HAPTIC_GSETTINGS_THEME"
    elif command -v gsettings >/dev/null 2>&1; then
        if [ "$(id -un)" = "debian" ]; then
            ACTIVE_THEME=$(gsettings get org.sigxcpu.feedbackd theme 2>/dev/null || true)
        elif command -v sudo >/dev/null 2>&1 && sudo -n -u debian test -d /run/user/1000 2>/dev/null; then
            ACTIVE_THEME=$(sudo -n -u debian XDG_RUNTIME_DIR=/run/user/1000 gsettings get org.sigxcpu.feedbackd theme 2>/dev/null || true)
        fi
    fi
    if [ -n "$ACTIVE_THEME" ]; then
        if [ "$ACTIVE_THEME" != "'default'" ] && [ "$ACTIVE_THEME" != "default" ]; then
            echo "ERROR: org.sigxcpu.feedbackd theme is $ACTIVE_THEME (expected 'default' so \$device loads $FEEDBACKD_COMPATIBLE)" >&2
            exit 1
        fi
        echo "OK: org.sigxcpu.feedbackd theme=$ACTIVE_THEME (\$device -> $FEEDBACKD_COMPATIBLE.json)"
    else
        echo "INFO: unable to query debian user gsettings; skipping live theme key check"
    fi
fi

echo "HAPTIC_PROFILE_CHECK_OK ($FEEDBACKD_COMPATIBLE theme=default device_theme=\$device click=$HAPTIC_MAG_CLICK_HEX/$HAPTIC_MAG_CLICK_NORM)"
