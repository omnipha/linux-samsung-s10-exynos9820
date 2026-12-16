#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# root, on FRESH phone boot: full CP boot + BL handshake. Output -> boot2.out
MODEMDIR=${S10_MODEM_DIR:-$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)}
STATEDIR=${S10_MODEM_STATE_DIR:-$MODEMDIR}
cd "$MODEMDIR" || exit 1
BOOT_PARAMS=$(cat "$STATEDIR/boot.params" 2>/dev/null || true)
# shellcheck disable=SC2086
grep -q '^s10_cp_boot' /proc/modules || modprobe s10-cp-boot $BOOT_PARAMS || insmod boot/s10-cp-boot.ko $BOOT_PARAMS
exec python3 -I "${MODEMDIR}/cp_boot.py" boot2
