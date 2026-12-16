#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Persistent BCM47752 sensor hub launcher for beyond2lte (#8).
# Configures the runtime patch_firmware parameter on ssp_bcm477x and launches
# the device-local vendor sensor hub daemon so all six SSP IIO devices and
# iio-sensor-proxy come up cleanly without hardcoding device-private blobs.
set -eu

ANDROID_ROOT=${S10_ANDROID_ROOT:-/opt/android-root}
PATCH_NAME=${S10_LHD_PATCH:-bcm_sensorhub_a1.patch}
FW_DIR=${S10_FW_DIR:-/lib/firmware}
SHIM_SO=${S10_LHD_SHIM:-/usr/local/sbin/lhd-libpropshim.so}
BBD_SPI=${S10_BBD_SPI:-/sys/bus/spi/devices/spi17.0}
RUN_DIR=${S10_SENSORHUB_RUN:-/run/s10-sensorhub}
MOD_PARAM=${S10_SSP_PATCH_PARAM:-/sys/module/ssp_bcm477x/parameters/patch_firmware}
NV_DIR=${S10_NV_DIR:-$RUN_DIR/nv}

WRITE_CONFIG_ONLY=0
if [ "${1:-}" = "--write-config-only" ]; then
	WRITE_CONFIG_ONLY=1
fi

mkdir -p "$RUN_DIR"

if [ ! -d "$NV_DIR" ] || [ ! -w "$NV_DIR" ]; then
	NV_DIR="$RUN_DIR/nv"
	mkdir -p "$NV_DIR"
fi

CONF="$RUN_DIR/lhd.conf"
cat > "$CONF" <<EOF
PortName=tcp:127.0.0.1:300
FlpName=tcp
LheName=bbd
LheSerialControl=BBD:Serial=TTY
LheClockMHz=100

GpioNPowerPath=$BBD_SPI/mcu_req
GpioNStdbyPath=$BBD_SPI/gps_pwr_en

LhePatch=/dev/bbd_patch
LheMaxMcuResetTries=3

LheBbdPacket=/dev/ttyBCM
LheBbdControl=/dev/bbd_control
LheBbdSensor=/dev/bbd_sensor

LheFailSafe=LOG
Lhe477xDebugFlags=RPC:FACILITY=33:STDOUT_PUTS:STDOUT_LOG

Log=JAVA
LogDirectory=$RUN_DIR/log
NvStorageDir=$NV_DIR/
LheSensorIpc=true

LhePinMux=P17=M1
LheAutoBaudDelayMS=10

LoggerWakeLockEnable=false
SkipSensorWakeLock=true
EOF

if [ "$WRITE_CONFIG_ONLY" -eq 1 ]; then
	exit 0
fi

LINKER="$ANDROID_ROOT/system/system/apex/com.android.runtime/bin/linker64"
LHD_BIN="$ANDROID_ROOT/vendor/lhd"

if [ ! -x "$LHD_BIN" ] || [ ! -x "$LINKER" ]; then
	echo "s10-sensorhub: missing device-local vendor binary or linker under $ANDROID_ROOT" >&2
	exit 1
fi

if [ ! -f "$FW_DIR/$PATCH_NAME" ]; then
	echo "s10-sensorhub: missing patch firmware $FW_DIR/$PATCH_NAME" >&2
	exit 1
fi

if [ ! -e "$BBD_SPI/bbd_control" ] && command -v modprobe >/dev/null 2>&1; then
	modprobe -q ssp_bcm477x "patch_firmware=$PATCH_NAME" || true
fi

if [ ! -e "$BBD_SPI/bbd_control" ]; then
	echo "s10-sensorhub: $BBD_SPI/bbd_control unavailable" >&2
	exit 1
fi

if [ -w "$MOD_PARAM" ]; then
	printf '%s' "$PATCH_NAME" > "$MOD_PARAM"
fi

if [ -w "$BBD_SPI/gps_pwr_en" ] && [ "$(cat "$BBD_SPI/gps_pwr_en" 2>/dev/null || echo 0)" != "0" ]; then
	printf '0\n' > "$BBD_SPI/gps_pwr_en"
fi

mkdir -p "$RUN_DIR/log"

export LD_LIBRARY_PATH="$ANDROID_ROOT/system/system/apex/com.android.runtime/lib64:$ANDROID_ROOT/system/system/apex/com.android.runtime/lib64/bionic:$ANDROID_ROOT/system/system/lib64:$ANDROID_ROOT/vendor/lib64"
if [ -r "$SHIM_SO" ]; then
	export LD_PRELOAD="$SHIM_SO"
fi

exec "$LINKER" "$LHD_BIN" "$CONF"
