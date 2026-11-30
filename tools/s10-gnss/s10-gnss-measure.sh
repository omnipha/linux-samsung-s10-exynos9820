#!/bin/sh
# One-shot measurement for the BCM4773 GNSS / sensor hub transport (#8, #5)
# on the beyond2lte one-shot kernel.
#
# Runs unattended after the one-shot boot, collects every measurable fact
# into /root/gnss-oneshot-measure.log and leaves the raw dmesg in
# /root/gnss-oneshot-dmesg.log.  Nothing is committed: the numbers are read
# out by the coordinator and turned into an evidence comment.
#
# SPDX-License-Identifier: GPL-2.0
set -u

LOG=/root/gnss-oneshot-measure.log
SPI=/sys/bus/spi/devices/spi17.0

exec >>"$LOG" 2>&1

echo "=== $(date -u '+%F %T') GNSS one-shot measurement start ==="
echo "kernel: $(uname -r)"
echo "cmdline: $(cat /proc/cmdline)"

section() {
    echo
    echo "--- $1"
}

section "1. device tree nodes (spi17 / sensorhub / ldo21m)"
for p in /proc/device-tree/spi@10970000 \
         /proc/device-tree/spi@10970000/sensorhub@0 \
         /proc/device-tree/regulator@... ; do
    [ -e "$p" ] && echo "present: $p"
done
if [ -d /proc/device-tree/spi@10970000/sensorhub@0 ]; then
    cd /proc/device-tree/spi@10970000/sensorhub@0 || exit 0
    for f in compatible reg vdd-mcu-supply host-req-gpios mcu-req-gpios \
             mcu-resp-gpios gps-pwr-en-gpios shub-int-gpios batch-wake-gpios \
             spi-max-frequency; do
        if [ -e "$f" ]; then
            printf '%s = ' "$f"
            tr -d '\000' < "$f" | tr '\n' ' '
            echo
        fi
    done
    cd - >/dev/null || exit 0
fi
echo "spi17 alias: $(tr -d '\000' < /proc/device-tree/aliases/spi17 2>/dev/null)"
echo "usi16 alias: $(tr -d '\000' < /proc/device-tree/aliases/usi16 2>/dev/null)"

section "2. regulator vdd_mcu_1p8 (ldo21m)"
for d in /sys/class/regulator/regulator.*; do
    [ -e "$d/name" ] || continue
    n=$(cat "$d/name")
    case "$n" in
        *mcu*|*ldo21*|*1p8*)
            echo "$n: state=$(cat "$d/state" 2>/dev/null) uV=$(cat "$d/microvolts" 2>/dev/null) type=$(cat "$d/type" 2>/dev/null)"
            ;;
    esac
done

section "3. dmesg: spi17 / usi16 / bcm477x probe"
dmesg | grep -iE "10970000|109700c0|spi17|usi16|bcm477|peric1|ssp_bcm" | tail -40

section "4. load ssp_bcm477x module"
modprobe ssp_bcm477x
echo "modprobe rc=$?"
ls -la /dev/ttyBCM 2>&1
ls -la "$SPI" 2>&1

section "5. sysfs handshake initial state"
for a in gps_pwr_en mcu_req mcu_resp host_req shub_int batch_wake irq_count; do
    printf '%s = ' "$a"
    cat "$SPI/$a" 2>&1
done

section "6. gpio debugfs state of gpg0-2 (gps pwr en)"
# Exposed by the exynos pinctrl driver as /sys/kernel/debug/pinctrl/*/pinmux-pins
for f in /sys/kernel/debug/pinctrl/*/pinmux-pins; do
    [ -r "$f" ] || continue
    grep -E "gpg0-2|gpg4-1|gpg4-2|gpa1-7|gpa4-0" "$f"
done

section "7. enable gps_pwr_en and check handshake"
if [ -w "$SPI/gps_pwr_en" ]; then
    echo 1 > "$SPI/gps_pwr_en"
    echo "gps_pwr_en write rc=$?"
    sleep 1
    printf 'gps_pwr_en = '; cat "$SPI/gps_pwr_en"
    for f in /sys/kernel/debug/pinctrl/*/pinmux-pins; do
        [ -r "$f" ] || continue
        grep -E "gpg0-2" "$f"
    done
    echo "--- pulse mcu_req (AP -> hub wake)"
    echo 1 > "$SPI/mcu_req" 2>&1
    sleep 1
    printf 'mcu_req = '; cat "$SPI/mcu_req"
    printf 'mcu_resp = '; cat "$SPI/mcu_resp"
    printf 'host_req = '; cat "$SPI/host_req"
    printf 'irq_count = '; cat "$SPI/irq_count"
else
    echo "gps_pwr_en not writable, driver did not bind"
fi

section "7b. BBD transport sync + GetVersion ROM probe (#8, #5)"
if [ -e /dev/ttyBCM ] && [ -x /usr/local/bin/s10-bbd-probe ]; then
    /usr/local/bin/s10-bbd-probe --device /dev/ttyBCM --sysfs-dir "$SPI" --timeout 10 --reset-on-retry
    echo "s10-bbd-probe rc=$?"
    : > /run/s10-bbd-probe.ran 2>/dev/null || true
elif [ -e /dev/ttyBCM ]; then
    echo "SKIP: /usr/local/bin/s10-bbd-probe not installed"
else
    echo "SKIP: /dev/ttyBCM not present"
fi

section "8. wakeup sources: host_req must NOT be armed"
cat /proc/interrupts | grep -iE "gpio|spi|host" | head -20
for f in /sys/kernel/debug/wakeup_sources; do
    [ -r "$f" ] && { echo "--- wakeup_sources"; grep -iE "host|req|spi" "$f" | head -20; }
done

section "9. camera: /dev/video0 and one raw frame"
ls -la /dev/video* /dev/media* 2>&1
if [ -x /usr/local/bin/s5k2l4-capture ]; then
    S5K2L4_SKIP=3 S5K2L4_EXPOSURE=25232 S5K2L4_GAIN=512 \
        /usr/local/bin/s5k2l4-capture /root/gnss-oneshot-frame.raw 2016 1512 4
    echo "capture rc=$?"
fi

section "10. USB role switch to host"
if [ -d /sys/class/usb_role ]; then
    for r in /sys/class/usb_role/*; do
        echo "role dev: $r role=$(cat "$r/role" 2>/dev/null)"
    done
    for r in /sys/class/usb_role/*; do
        echo host > "$r/role" 2>&1
        echo "switch rc=$?"
        break
    done
    sleep 6
    echo "--- xhci"
    ls /sys/bus/xhci/devices/ 2>&1
    dmesg | grep -iE "xhci" | tail -20
    echo "--- usb devices"
    for u in /sys/bus/usb/devices/*/; do
        [ -e "$u/idVendor" ] || continue
        echo "usb $(cat "$u/idVendor"):$(cat "$u/idProduct") $(cat "$u/product" 2>/dev/null)"
    done
    echo "--- scsi hosts"
    ls /sys/class/scsi_host/
    for h in /sys/class/scsi_host/host*/scan; do
        echo "scan $h"; echo "- - -" > "$h" 2>&1
    done
    sleep 3
    dmesg | grep -iE "usb-storage|scsi|sd [0-9]:" | tail -20
    ls /dev/sd* 2>&1
    for r in /sys/class/usb_role/*; do
        echo device > "$r/role" 2>&1
        break
    done
else
    echo "no /sys/class/usb_role"
fi

section "11. modem DT nodes and SIM-free CP"
for n in modem@15020000 modem@11000000 sbd-modem@12c00000 cpinfo@1c000000; do
    for p in "/proc/device-tree/$n" "/proc/device-tree/soc@0/$n"; do
        [ -e "$p" ] && echo "DT present: $p"
    done
done
ls /proc/device-tree/ | grep -iE "modem|sbd|cp" 2>&1
echo "--- ttyCP"
ls -la /dev/ttyCP* 2>&1
echo "--- s10modemd"
ps aux | grep -i s10modem | grep -v grep

section "12. full dmesg tail"
dmesg | tail -60

echo "=== $(date -u '+%F %T') GNSS one-shot measurement end ==="
