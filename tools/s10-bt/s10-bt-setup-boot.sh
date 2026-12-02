#!/bin/sh
# Boot wrapper for the BCM4375 Bluetooth bring-up.
#
# Measured on mb007 (2026-12-02 06:59Z boot, kernel 7.2.0-rc2-g4b3dd2b0a7e9):
# the 3-attempt MGMT path and the serdev rebind fallback (PR #140) both failed
# inside the boot unit ("hci0 remained unavailable on MGMT (HCI_SETUP/
# HCI_CONFIG)"). The very same helper succeeded unchanged when run manually
# ~7 minutes later ("fallback rebind ready ... changed=yes matches_target=yes",
# exit 0). The failure is therefore transient, not deterministic, so the boot
# path needs one bounded retry instead of a hard boot-time failure.
#
# Rules: no audio configuration, no pairing, no secrets in the output.
# Exit 0 only when the public BD_ADDR was applied and read back matching.
set -u

HELPER=/usr/local/sbin/s10-bt-setup
RETRY_DELAY="${S10_BT_RETRY_DELAY:-90}"
# Wall-clock budget for the whole wrapper (helper + delay + helper). The
# unit's TimeoutStartSec must stay above this value.
TOTAL_BUDGET="${S10_BT_TOTAL_BUDGET:-1140}"
LOG=/var/log/s10-bt-setup-boot.log
START_TS=$(date +%s)

log() {
    printf '%s %s\n' "$(date -u '+%FT%TZ')" "$*" >> "$LOG" 2>/dev/null || true
}

# A missing or invalid device-private BD_ADDR file is permanent: no retry.
permanent_failure() {
    printf '%s' "$1" | grep -qE 'BD_ADDR file missing|invalid BD_ADDR file'
}

run_helper() {
    _out=$("$HELPER" 2>&1)
    _rc=$?
    printf '%s\n' "$_out"
    return $_rc
}

if [ ! -x "$HELPER" ]; then
    log "helper $HELPER missing, nothing to do"
    exit 0
fi

OUT=$(run_helper)
RC=$?
printf '%s\n' "$OUT"

if [ "$RC" -eq 0 ]; then
    log "setup succeeded on first attempt"
    exit 0
fi

if permanent_failure "$OUT"; then
    log "permanent configuration problem, no retry (rc=$RC)"
    exit "$RC"
fi

ELAPSED=$(( $(date +%s) - START_TS ))
if [ $((ELAPSED + RETRY_DELAY)) -ge "$TOTAL_BUDGET" ]; then
    log "no time left for retry (elapsed ${ELAPSED}s of ${TOTAL_BUDGET}s), giving up"
    exit "$RC"
fi

log "first attempt failed (rc=$RC), retrying in ${RETRY_DELAY}s after ${ELAPSED}s"
sleep "$RETRY_DELAY"

OUT=$(run_helper)
RC=$?
printf '%s\n' "$OUT"

if [ "$RC" -eq 0 ]; then
    log "setup succeeded after retry"
    exit 0
fi

log "setup failed after retry (rc=$RC)"
exit "$RC"
