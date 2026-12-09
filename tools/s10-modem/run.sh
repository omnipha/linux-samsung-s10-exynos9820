#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# usage (root): run.sh <cmd>   -- sends cmd to s10cp and persists the kernel log before returning
LOGDIR=${S10_MODEM_LOG_DIR:-$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)}
mkdir -p "$LOGDIR"
echo "$1" > /sys/kernel/debug/s10cp/ctl
dmesg | tail -${2:-25} > "$LOGDIR/last.log"
sync
cat "$LOGDIR/last.log"
