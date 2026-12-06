#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# One-shot CP bring-up on the main-based test kernel (no SIM installed).
#
# The CP boot sequence alone (boot2.sh) is NOT enough: it powers the CP and
# answers the mailbox handshake, but the SBD link, the TTY bridge and the
# daemon only come up through the "CP already running" completion branch of
# boot-link.sh. Without that completion the one-shot boot ends with a powered
# CP but no /dev/ttyCP* and an idle s10modemd — which is exactly what the
# measurement of the 2026-11-30 05:00 UTC run found.
#
# So: boot the CP, then complete the link, then serve the AT pipe.
LOG=/root/s10-cp-bringup.log
MODEMDIR=/home/user/s10-modem
cd "$MODEMDIR" || exit 1
R=./run.sh

log() { echo "$*" >>"$LOG" 2>&1; }

{
echo "=== $(date -u '+%F %T') s10 cp bringup start ==="
uname -r

if [ -e /sys/kernel/debug/s10cp ]; then
    echo "--- s10cp already loaded"
else
    echo "--- modprobe s10-cp-boot"
    modprobe s10-cp-boot
    echo "    rc=$?"
fi

echo "--- full SIM-free boot2 sequence"
./boot2.sh > "$MODEMDIR/boot2.out" 2>&1
echo "=== boot2 rc=$? ==="
tail -60 "$MODEMDIR/boot2.out"

echo "--- complete the link: SBD init + TTY bridge"
# The CP is powered now, so boot2.sh must not be repeated; only the link
# completion of boot-link.sh is needed.
for i in 1 2 3 4 5 6 7 8 9 10; do
    $R mbrx 3 >/dev/null 2>&1
    grep -q "ISSR1=000000c1" last.log && { echo "    ISSR1=000000c1 after $i attempt(s)"; break; }
    sleep 1
done
$R initsbd 4 >/dev/null 2>&1
$R "irq 0xcd" 2 >/dev/null 2>&1
sleep 3
dd if=/dev/zero of=/sys/kernel/debug/s10cp/shm bs=1 seek=$((0xb200008)) count=$((0x3f8)) conv=notrunc 2>/dev/null
$R magic 2 >/dev/null 2>&1
$R "irq 0xc2" 2 >/dev/null 2>&1
echo irq_on > /sys/kernel/debug/s10cp/ctl 2>/dev/null
grep -q '^s10_modem_tty' /proc/modules || modprobe s10-modem-tty || insmod tty/s10-modem-tty.ko
echo "    load s10-modem-tty rc=$?"
udevadm trigger --action=add --subsystem-match=tty --sysname-match='ttyCP*' 2>/dev/null
ls -l /dev/ttyCP* 2>&1

echo "--- start the AT daemon (background)"
nohup python3 -I s10modemd.py >>"$LOG" 2>&1 &
echo "    s10modemd pid=$!"
sleep 2

echo "--- modem state"
dmesg | grep -E "s10cp" | tail -60
echo "=== $(date -u '+%F %T') s10 cp bringup end ==="
} >>"$LOG" 2>&1

if [ -f /boot/ubootefi.var.orig ]; then
    echo "--- restoring original /boot/ubootefi.var" >>"$LOG" 2>&1
    cp -f /boot/ubootefi.var.orig /boot/ubootefi.var
    sync
fi
exit 0
