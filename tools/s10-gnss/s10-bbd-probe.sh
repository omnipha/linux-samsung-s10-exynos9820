#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# One-shot BBD transport sync + GetVersion ROM probe hook (#8, #5).
#
# Intended to run right after the existing handshake section (section 7) of
# /usr/local/sbin/s10-gnss-measure.sh — either invoked via the systemd drop-in
# 10-bbd-probe.conf (ExecStartPost=-/usr/local/sbin/s10-bbd-probe.sh) or called
# inline after section 7. Appends full output (including raw TX/RX hexdumps) to
# /root/gnss-oneshot-measure.log.
#
# Firmware-free: never loads proprietary lhd/gpsd/bbd_patch binaries.
set -u

LOG="${GNSS_MEASURE_LOG:-/root/gnss-oneshot-measure.log}"
SPI="${GNSS_SPI_SYSFS:-/sys/bus/spi/devices/spi17.0}"
DEV="${GNSS_TTY_DEV:-/dev/ttyBCM}"
PROBE="${GNSS_BBD_PROBE:-/usr/local/bin/s10-bbd-probe}"
TIMEOUT="${GNSS_BBD_TIMEOUT:-10}"
RAN_MARKER="${GNSS_BBD_RAN_MARKER:-/run/s10-bbd-probe.ran}"

if [ -z "${GNSS_BBD_FORCE:-}" ] && [ -e "$RAN_MARKER" ]; then
    exit 0
fi

if [ ! -x "$PROBE" ]; then
    SCRIPT_DIR=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
    if [ -x "$SCRIPT_DIR/s10-bbd-probe.py" ]; then
        PROBE="$SCRIPT_DIR/s10-bbd-probe.py"
    fi
fi

# Refuse to exec ourselves if the probe binary was never installed properly
# (e.g. the shell hook accidentally copied over /usr/local/bin/s10-bbd-probe);
# that recursion fork-bombed the service cgroup on the 2026-11-30 07:40 run.
case "$(head -c 64 "$PROBE" 2>/dev/null)" in
    "#!/bin/sh"*)
        if cmp -s "$PROBE" "$0" 2>/dev/null; then
            echo "ERROR: $PROBE is a copy of this hook, not the python probe"
            exit 1
        fi
        ;;
esac

exec >>"$LOG" 2>&1

echo
echo "--- 7b. BBD transport sync + GetVersion ROM probe (#8, #5)"
echo "timestamp: $(date -u '+%F %T') UTC"
echo "device: $DEV"

if [ ! -e "$DEV" ] && [ -z "${GNSS_SKIP_MODPROBE:-}" ]; then
    if command -v modprobe >/dev/null 2>&1; then
        modprobe ssp_bcm477x 2>&1
        echo "modprobe ssp_bcm477x rc=$?"
    fi
fi

if [ ! -e "$DEV" ]; then
    echo "SKIP: $DEV not present (ssp_bcm477x not bound)"
    exit 1
fi

if [ ! -x "$PROBE" ]; then
    echo "ERROR: probe binary not found or not executable: $PROBE"
    exit 1
fi

if [ -d "$SPI" ]; then
    "$PROBE" --device "$DEV" --sysfs-dir "$SPI" --timeout "$TIMEOUT" --reset-on-retry
    RC=$?
else
    "$PROBE" --device "$DEV" --no-sysfs --timeout "$TIMEOUT"
    RC=$?
fi
echo "s10-bbd-probe rc=$RC"

if [ -r /proc/interrupts ]; then
    echo "--- post-probe interrupts (bcm477x / spi17)"
    grep -iE "bcm477|host-req|10970000|spi17" /proc/interrupts | head -20 || true
fi

if [ -r /sys/kernel/debug/wakeup_sources ]; then
    echo "--- post-probe wakeup_sources (host_req must remain unarmed)"
    grep -iE "bcm477|host|req|spi17" /sys/kernel/debug/wakeup_sources | head -20 || true
fi

exit "$RC"
