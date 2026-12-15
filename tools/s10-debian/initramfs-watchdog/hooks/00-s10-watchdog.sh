#!/bin/sh
# Arm the S3C2410 hardware watchdog (timeout 60 s) from early initramfs (#229).
# Runs from /hooks during init_2nd.sh so a hang inside initramfs resets the SoC
# automatically; 99-s10-watchdog.sh releases /dev/watchdog0 cleanly before
# switch_root so systemd can take ownership.
#
# SPDX-License-Identifier: GPL-2.0-only
set -eu

SYSFS_DIR=${S10_WDT_SYSFS_DIR:-/sys/class/watchdog}
DEV_DIR=${S10_WDT_DEV_DIR:-/dev}
PIDFILE=${S10_WDT_PIDFILE:-/run/s10-initramfs-watchdog.pid}
KMSG_PATH=${S10_WDT_KMSG:-/dev/kmsg}
WDT_BIN=${S10_WDT_BIN:-watchdog}
TIMEOUT_SEC=${S10_WDT_TIMEOUT:-60}
INTERVAL_SEC=${S10_WDT_INTERVAL:-10}

log_kmsg() {
	if [ -w "$KMSG_PATH" ]; then
		printf '<6>[pmOS-rd]: %s\n' "$1" > "$KMSG_PATH" 2>/dev/null || true
	fi
}

find_s3c2410_watchdog_dev() {
	if [ -d "$SYSFS_DIR" ]; then
		for wdt_dir in "$SYSFS_DIR"/watchdog*; do
			[ -d "$wdt_dir" ] || continue
			if [ -r "$wdt_dir/identity" ]; then
				id=$(cat "$wdt_dir/identity" 2>/dev/null || true)
				case "$id" in
					*S3C2410*)
						cand="$DEV_DIR/$(basename "$wdt_dir")"
						if [ -c "$cand" ] || [ -n "${S10_WDT_ALLOW_NONCHAR:-}" ]; then
							printf '%s\n' "$cand"
							return 0
						fi
						;;
				esac
			fi
		done
	fi

	if [ -c "$DEV_DIR/watchdog0" ] || [ -n "${S10_WDT_ALLOW_NONCHAR:-}" -a -e "$DEV_DIR/watchdog0" ]; then
		printf '%s\n' "$DEV_DIR/watchdog0"
		return 0
	fi
	return 1
}

if [ -r "$PIDFILE" ]; then
	old_pid=$(cat "$PIDFILE" 2>/dev/null || true)
	if [ -n "$old_pid" ] && kill -0 "$old_pid" 2>/dev/null; then
		exit 0
	fi
	rm -f "$PIDFILE"
fi

if ! WDT_DEV=$(find_s3c2410_watchdog_dev); then
	log_kmsg "S3C2410 watchdog device not found; skipping initramfs watchdog hook"
	exit 0
fi

if ! command -v "$WDT_BIN" >/dev/null 2>&1; then
	log_kmsg "watchdog applet '$WDT_BIN' not found; leaving kernel watchdog worker active"
	exit 0
fi

mkdir -p "$(dirname "$PIDFILE")"
"$WDT_BIN" -T "$TIMEOUT_SEC" -t "$INTERVAL_SEC" "$WDT_DEV"

wdt_pid=""
if [ -n "${S10_WDT_PIDOF_BIN:-}" ] && command -v "$S10_WDT_PIDOF_BIN" >/dev/null 2>&1; then
	wdt_pid=$("$S10_WDT_PIDOF_BIN" "$(basename "$WDT_BIN")" 2>/dev/null | awk '{print $1}' || true)
elif command -v pidof >/dev/null 2>&1; then
	wdt_pid=$(pidof "$(basename "$WDT_BIN")" 2>/dev/null | awk '{print $1}' || true)
fi

if [ -n "$wdt_pid" ]; then
	printf '%s\n' "$wdt_pid" > "$PIDFILE"
fi

log_kmsg "S3C2410 watchdog armed from initramfs ($WDT_DEV, timeout=${TIMEOUT_SEC}s, interval=${INTERVAL_SEC}s, pid=${wdt_pid:-unknown})"
