#!/bin/sh
# Cleanly release the initramfs watchdog daemon before switch_root (#229) so
# /dev/watchdog0 is free for systemd without emitting a KERN_CRIT warning.
#
# SPDX-License-Identifier: GPL-2.0-only
set -eu

PIDFILE=${S10_WDT_PIDFILE:-/run/s10-initramfs-watchdog.pid}
KMSG_PATH=${S10_WDT_KMSG:-/dev/kmsg}

log_kmsg() {
	if [ -w "$KMSG_PATH" ]; then
		printf '<6>[pmOS-rd]: %s\n' "$1" > "$KMSG_PATH" 2>/dev/null || true
	fi
}

if [ ! -r "$PIDFILE" ]; then
	exit 0
fi

wdt_pid=$(cat "$PIDFILE" 2>/dev/null || true)
rm -f "$PIDFILE"

if [ -z "$wdt_pid" ] || ! kill -0 "$wdt_pid" 2>/dev/null; then
	exit 0
fi

kill -TERM "$wdt_pid" 2>/dev/null || true

tries=0
while kill -0 "$wdt_pid" 2>/dev/null && [ "$tries" -lt 40 ]; do
	sleep 0.05
	tries=$((tries + 1))
done

if kill -0 "$wdt_pid" 2>/dev/null; then
	kill -KILL "$wdt_pid" 2>/dev/null || true
fi

log_kmsg "S3C2410 watchdog released before switch_root (pid=$wdt_pid)"
