#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Shannon CP bring-up: boot CP (if not yet powered), complete SBD link + TTY
# bridge, and start s10modemd.py. Restart-safe; never touches bootloader vars.
if [ -n "${S10_MODEM_DIR:-}" ]; then
    MODEMDIR=$S10_MODEM_DIR
elif [ -f /usr/local/lib/s10-modem/s10modemd.py ]; then
    MODEMDIR=/usr/local/lib/s10-modem
else
    MODEMDIR=/home/user/s10-modem
fi

if [ -n "${S10_MODEM_STATE_DIR:-}" ]; then
    STATEDIR=$S10_MODEM_STATE_DIR
elif [ "$MODEMDIR" = /home/user/s10-modem ]; then
    STATEDIR=/home/user/s10-modem
else
    STATEDIR=/var/lib/s10-modem
fi

if [ -n "${S10_MODEM_LOG_DIR:-}" ]; then
    LOGDIR=$S10_MODEM_LOG_DIR
elif [ "$MODEMDIR" = /home/user/s10-modem ]; then
    LOGDIR=/home/user/s10-modem
else
    LOGDIR=/var/log/s10-modem
fi

S10_MODEM_DIR=$MODEMDIR
S10_MODEM_STATE_DIR=$STATEDIR
S10_MODEM_LOG_DIR=$LOGDIR
S10_MODEM_RFS_ROOT=${S10_MODEM_RFS_ROOT:-$STATEDIR/rfs-root}
export S10_MODEM_DIR S10_MODEM_STATE_DIR S10_MODEM_LOG_DIR S10_MODEM_RFS_ROOT

LOG="$LOGDIR/s10-cp-bringup.log"
mkdir -p "$STATEDIR" "$S10_MODEM_RFS_ROOT" "$LOGDIR"
cd "$MODEMDIR" || exit 1
R="${MODEMDIR}/run.sh"

[ -e "$STATEDIR/DISABLE" ] && { echo 'DISABLE file present, skipping modem bring-up' >>"$LOG" 2>&1; exit 0; }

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

cp_mbox=$(cut -d' ' -f3 /sys/kernel/debug/s10cp/mbox 2>/dev/null || echo 00000000)
if [ "$cp_mbox" != "00000000" ] && [ -n "$cp_mbox" ]; then
    echo "--- CP already powered (mbox=$cp_mbox), skipping boot2"
else
    echo "--- full boot2 sequence"
    "${MODEMDIR}/boot2.sh" > "$LOGDIR/boot2.out" 2>&1
    echo "=== boot2 rc=$? ==="
    tail -60 "$LOGDIR/boot2.out"
fi

if grep -q '^s10_modem_tty' /proc/modules; then
    echo "--- s10-modem-tty already loaded, skipping SBD init"
    tty_was_loaded=1
else
    tty_was_loaded=0
    echo "--- complete the link: SBD init + TTY bridge"
    for i in 1 2 3 4 5 6 7 8 9 10; do
        $R mbrx 3 >/dev/null 2>&1
        grep -q "ISSR1=000000c1" "$LOGDIR/last.log" && { echo "    ISSR1=000000c1 after $i attempt(s)"; break; }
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
fi

if [ "${S10_MODEM_NO_DAEMON:-0}" = "1" ]; then
    echo "--- s10modemd managed by s10modemd.service"
elif pgrep -f 's10modemd\.py' >/dev/null 2>&1; then
    echo "--- s10modemd already running"
else
    echo "--- start the AT daemon (background)"
    nohup python3 -I "${MODEMDIR}/s10modemd.py" >>"$LOG" 2>&1 &
    echo "    s10modemd pid=$!"
    i=0
    while [ "$i" -lt 25 ]; do
        [ -S /run/s10modem/ctl.sock ] && break
        sleep 0.2
        i=$((i + 1))
    done
fi

# Fresh modprobe/insmod already emits kernel add uevents for ttyCP* and rmnet0;
# re-triggering --action=add here races with ModemManager task 1 and logs
# "port context already scheduled". Only re-trigger when re-running against an
# already-loaded s10_modem_tty module.
if [ "$tty_was_loaded" -eq 1 ]; then
    udevadm trigger --action=add --subsystem-match=tty --sysname-match='ttyCP*' 2>/dev/null
    udevadm trigger --action=add --subsystem-match=net --sysname-match='rmnet0' 2>/dev/null
fi
ls -l /dev/ttyCP* 2>&1

echo "--- modem state"
dmesg | grep -E "s10cp" | tail -60
echo "=== $(date -u '+%F %T') s10 cp bringup end ==="
} >>"$LOG" 2>&1

exit 0
