#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Ensure BlueZ enables AlwaysPairable = true and PairableTimeout = 0 under
# [General] so Pairable stays on after cold boot and bluetoothd restarts (#237).
set -eu

conf="${1:-${S10_BLUEZ_MAIN_CONF:-/etc/bluetooth/main.conf}}"

if [ ! -f "$conf" ]; then
    echo "s10-bt-bluez-config: $conf not present, skipping" >&2
    exit 0
fi

tmp=$(mktemp "${conf}.tmp.XXXXXX")
trap 'rm -f "$tmp"' EXIT

awk '
BEGIN {
    in_general = 0
    saw_general = 0
    done_general = 0
    has_ap = 0
    has_pt = 0
}
function flush_missing() {
    if (!has_ap) {
        print "AlwaysPairable = true"
        has_ap = 1
    }
    if (!has_pt) {
        print "PairableTimeout = 0"
        has_pt = 1
    }
}
/^\[.*\]/ {
    if (in_general) {
        flush_missing()
        in_general = 0
        done_general = 1
    }
    if ($0 == "[General]") {
        in_general = 1
        saw_general = 1
    }
    print
    next
}
in_general && $0 ~ /^[[:space:]]*#?[[:space:]]*AlwaysPairable[[:space:]]*=/ {
    if (!has_ap) {
        print "AlwaysPairable = true"
        has_ap = 1
    }
    next
}
in_general && $0 ~ /^[[:space:]]*#?[[:space:]]*PairableTimeout[[:space:]]*=/ {
    if (!has_pt) {
        print "PairableTimeout = 0"
        has_pt = 1
    }
    next
}
{
    print
}
END {
    if (in_general && !done_general) {
        flush_missing()
    } else if (!saw_general) {
        print ""
        print "[General]"
        print "AlwaysPairable = true"
        print "PairableTimeout = 0"
    }
}
' "$conf" > "$tmp"

if cmp -s "$conf" "$tmp"; then
    exit 0
fi

chmod 0644 "$tmp"
mv -f "$tmp" "$conf"
