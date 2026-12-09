#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# root, on FRESH phone boot: boot CP, bring SBD link up to INIT_END, then run the RFS server (rfsd.py).
MODEMDIR=${S10_MODEM_DIR:-$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)}
STATEDIR=${S10_MODEM_STATE_DIR:-$MODEMDIR}
LOGDIR=${S10_MODEM_LOG_DIR:-$MODEMDIR}
cd "$MODEMDIR" || exit 1
R="${MODEMDIR}/run.sh"
[ -e "$STATEDIR/DISABLE" ] && { echo 'DISABLE file present, not starting the modem'; exit 0; }
# Restart-safe: if the CP is already powered (module loaded, CP status set),
# e.g. after an automatic bring-up ran only boot2.sh, the boot2 sequence must
# NOT be repeated, but the SBD link, TTY bridge and daemon still have to be
# established — otherwise a powered CP ends up with no /dev/ttyCP* and an idle
# s10modemd.
if grep -q '^s10_cp_boot' /proc/modules && [ "$(cut -d' ' -f3 /sys/kernel/debug/s10cp/mbox 2>/dev/null)" != "00000000" ]; then
  echo 'CP already running, completing link: SBD init + tty + daemon'
  for i in 1 2 3 4 5 6 7 8 9 10; do
    $R mbrx 3 >/dev/null 2>&1
    grep -q "ISSR1=000000c1" "$LOGDIR/last.log" && break
    sleep 1
  done
  $R initsbd 4 >/dev/null 2>&1
  $R "irq 0xcd" 2 > /dev/null 2>&1
  sleep 3
  dd if=/dev/zero of=/sys/kernel/debug/s10cp/shm bs=1 seek=$((0xb200008)) count=$((0x3f8)) conv=notrunc 2>/dev/null
  $R magic 2 >/dev/null 2>&1
  $R "irq 0xc2" 2 >/dev/null 2>&1
  echo irq_on > /sys/kernel/debug/s10cp/ctl 2>/dev/null
  grep -q '^s10_modem_tty' /proc/modules || modprobe s10-modem-tty || insmod tty/s10-modem-tty.ko
  udevadm trigger --action=add --subsystem-match=tty --sysname-match='ttyCP*' 2>/dev/null
  exec python3 -I "${MODEMDIR}/s10modemd.py"
fi
"${MODEMDIR}/boot2.sh" > "$LOGDIR/boot2.out" 2>&1
for i in 1 2 3 4 5 6 7 8 9 10; do
  $R mbrx 3 >/dev/null 2>&1
  grep -q "ISSR1=000000c1" "$LOGDIR/last.log" && break
  sleep 1
done
$R initsbd 4 >/dev/null 2>&1
$R "irq 0xcd" 2 > /dev/null 2>&1
sleep 3
dd if=/dev/zero of=/sys/kernel/debug/s10cp/shm bs=1 seek=$((0xb200008)) count=$((0x3f8)) conv=notrunc 2>/dev/null
$R magic 2 >/dev/null 2>&1
$R "irq 0xc2" 2 >/dev/null 2>&1
echo link up
echo irq_on > /sys/kernel/debug/s10cp/ctl 2>/dev/null
grep -q '^s10_modem_tty' /proc/modules || modprobe s10-modem-tty || insmod tty/s10-modem-tty.ko
udevadm trigger --action=add --subsystem-match=tty --sysname-match='ttyCP*' 2>/dev/null
exec python3 -I s10modemd.py
