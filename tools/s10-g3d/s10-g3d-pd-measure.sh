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
set -u

OUT=/root/g3d-pd-11
mkdir -p "$OUT"
LOG=$OUT/g3d-pd-11.log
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
	/usr/local/bin/s10-g3d-render "$RENDER_S" > "$OUT/render-$i.txt" 2>&1
	rc=$?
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
