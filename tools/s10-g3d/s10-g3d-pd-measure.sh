#!/bin/sh
# Issue #11 measurement: Exynos 9820 G3D power domain runtime PM on
# beyond2lte (one-shot kernel 7.2.0-rc2-g22a55868e6db).
#
# Runs 10 idle -> render -> idle cycles and records, per cycle:
#   - panfrost runtime_status (suspended <-> active)
#   - GPU devfreq cur_freq
#   - g3d thermal zone temperature
#   - panfrost job IRQ delta
#   - dmesg delta lines mentioning DTZPC / panfrost faults / oops
#
# Read-only with respect to /boot, loader and default entries; the only
# side effect is GPU load. No audio. No reboot.
#
# Shutdown safety (2026-12-02 reboot): a renderer blocked in glFinish()
# survives SIGKILL and keeps the root filesystem busy while systemd waits.
# Every renderer call is therefore bounded by `timeout -s KILL`, the script
# stops at the first hung render, and a leftover renderer from an earlier run
# makes the script refuse to start instead of piling up more of them.
set -u

OUT=/root/g3d-pd-11
LOG=$OUT/g3d-pd-11.log
RENDER=/usr/local/bin/s10-g3d-render
RENDER_TIMEOUT_S=30

# systemd 262 on this image ignores ConditionKernelRelease=, so the unit
# cannot gate on the kernel. Gate here instead: the coordinator exports
# S10_G3D_EXPECT_KERNEL=<release> when starting the measurement.
if [ -n "${S10_G3D_EXPECT_KERNEL:-}" ] && [ "$(uname -r)" != "$S10_G3D_EXPECT_KERNEL" ]; then
	echo "g3d-pd: skipping, kernel $(uname -r) != $S10_G3D_EXPECT_KERNEL" >&2
	exit 0
fi

if pgrep -x s10-g3d-render >/dev/null 2>&1; then
	echo "g3d-pd: refusing to start, s10-g3d-render already running:" >&2
	pgrep -ax s10-g3d-render >&2
	exit 1
fi

mkdir -p "$OUT"
exec >>"$LOG" 2>&1

GPU=/sys/devices/platform/soc@0/18500000.gpu
DEV=/sys/class/devfreq/18500000.gpu
THERM=$(cat /sys/class/thermal/thermal_zone4/temp 2>/dev/null || echo 0)

echo "=== g3d-pd start $(date -u +%FT%TZ) kernel=$(uname -r) boot_id=$(cat /proc/sys/kernel/random/boot_id) ==="

dmesg > "$OUT/dmesg-start.txt"
START_LINES=$(wc -l < "$OUT/dmesg-start.txt")

probe_init=$(dmesg | grep -c "registered G3D power domain" || true)
echo "g3d-pd probe lines: $probe_init"
dmesg | grep -i "G3D power domain" | tail -3
dmesg | grep -iE "DTZPC|panfrost.*(fail|error|fault)|mmu fault|job fault" | tail -10

irq_count() {
	grep -i panfrost /proc/interrupts | awk '{s+=$2} END {print s+0}'
}

CYCLES=10
IDLE_S=3
RENDER_S=2

i=1
while [ "$i" -le "$CYCLES" ]; do
	# --- idle phase ---
	sleep "$IDLE_S"
	st_idle=$(cat "$GPU/power/runtime_status" 2>/dev/null || echo "?")
	susp_t=$(cat "$GPU/power/runtime_suspended_time" 2>/dev/null || echo 0)
	act_t=$(cat "$GPU/power/runtime_active_time" 2>/dev/null || echo 0)
	freq_idle=$(cat "$DEV/cur_freq" 2>/dev/null || echo 0)
	irq_a=$(irq_count)

	# --- render phase (forces runtime resume / power_on) ---
	# Bounded: a wedged GPU must not leave a renderer behind for shutdown.
	timeout -s KILL "$RENDER_TIMEOUT_S" "$RENDER" "$RENDER_S" > "$OUT/render-$i.txt" 2>&1
	rc=$?
	if [ "$rc" -eq 137 ] || [ "$rc" -eq 143 ]; then
		echo "cycle $i: renderer timed out after ${RENDER_TIMEOUT_S}s (rc=$rc); GPU wedged, stopping measurement"
		if pgrep -x s10-g3d-render >/dev/null 2>&1; then
			echo "cycle $i: renderer still alive after SIGKILL (D state), reboot required" >&2
		fi
		break
	fi
	freq_load=$(cat "$DEV/cur_freq" 2>/dev/null || echo 0)
	irq_b=$(irq_count)

	# --- back to idle ---
	sleep "$IDLE_S"
	st_after=$(cat "$GPU/power/runtime_status" 2>/dev/null || echo "?")

	echo "cycle $i rc=$rc idle_status=$st_idle after_status=$st_after freq_idle=$freq_idle freq_load=$freq_load irq_delta=$((irq_b - irq_a)) susp_time=$susp_t act_time=$act_t"
	grep -E "^(renderer|frames)" "$OUT/render-$i.txt" | tr '\n' ' '
	echo
	i=$((i + 1))
done

dmesg > "$OUT/dmesg-end.txt"
END_LINES=$(wc -l < "$OUT/dmesg-end.txt")
tail -n +$((START_LINES + 1)) "$OUT/dmesg-end.txt" > "$OUT/dmesg-new.log"

echo "--- new dmesg lines: $((END_LINES - START_LINES)) ---"
grep -icE "DTZPC unlock SMC failed" "$OUT/dmesg-new.log" | sed 's/^/dtzpc_smc_failed: /'
grep -icE "Oops:|BUG:|Kernel panic|external abort" "$OUT/dmesg-new.log" | sed 's/^/oops_bug_panic: /'
grep -icE "Mali GPU fault|GPU_READ_TIMEOUT|mmu fault|job fault" "$OUT/dmesg-new.log" | sed 's/^/gpu_faults: /'
grep -icE "panfrost" "$OUT/dmesg-new.log" | sed 's/^/panfrost_lines: /'
echo "--- new dmesg excerpt ---"
grep -iE "panfrost|g3d|DTZPC|Mali|devfreq|18500000" "$OUT/dmesg-new.log" | tail -25

echo "=== g3d-pd end $(date -u +%FT%TZ) ==="
exit 0
