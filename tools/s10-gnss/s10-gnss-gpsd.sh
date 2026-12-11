#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Persistent gpsd launcher for beyond2lte (#8).
# Waits for s10-sensorhub (lhd) to finish its BCM47752 SPI firmware patch
# download (esw_ready=1) before opening the lhd->gpsd named pipes, avoiding
# SPI perturbation during patch transfer.
set -eu

ANDROID_ROOT=${S10_ANDROID_ROOT:-/opt/android-root}
BBD_SPI=${S10_BBD_SPI:-/sys/bus/spi/devices/spi17.0}
RUN_DIR=${S10_SENSORHUB_RUN:-/run/s10-sensorhub}
SHIM_SO=${S10_LHD_SHIM:-/usr/local/sbin/lhd-libpropshim.so}
NV_DIR=${S10_NV_DIR:-$RUN_DIR/nv}
WAIT_SEC=${S10_LHD_WAIT_SEC:-20}

LINKER="$ANDROID_ROOT/system/system/apex/com.android.runtime/bin/linker64"
GPSD_BIN="$ANDROID_ROOT/vendor/gpsd"

if [ ! -x "$GPSD_BIN" ] || [ ! -x "$LINKER" ]; then
	echo "s10-gnss-gpsd: missing vendor gpsd or linker under $ANDROID_ROOT" >&2
	exit 1
fi

mkdir -p "$RUN_DIR/log" "$NV_DIR"

i=0
while [ "$i" -lt "$WAIT_SEC" ]; do
	if [ -p "$NV_DIR/.pipe.gpsd_to_lhd.to_server" ] && \
	   grep -q 'esw_ready=1' "$BBD_SPI/bbd_control" 2>/dev/null; then
		break
	fi
	sleep 1
	i=$((i + 1))
done

if [ ! -p "$NV_DIR/.pipe.gpsd_to_lhd.to_server" ] || \
   ! grep -q 'esw_ready=1' "$BBD_SPI/bbd_control" 2>/dev/null; then
	echo "s10-gnss-gpsd: timed out waiting for lhd esw_ready=1" >&2
	exit 1
fi

CONF="$RUN_DIR/gps.xml"
cat > "$CONF" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<glgps xmlns="http://www.glpals.com/" xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" xsi:schemaLocation="http://www.glpals.com/ glconfig.xsd">
  <hal
    PortName="lhd"
    NvStorageDir="$NV_DIR/"
    LogDirectory="$RUN_DIR/log"
    Log="FILE"
    cLogEnabled="false"
    RILEnabled="false"
    WakeLock="geo"
    LPmode="false"
    SensorsEnable="false"
    SensorsMask="0"
    SuplEnable="false"
    LbsEnable="false"
    HttpSyncLto="false"
    IgnoreJniTime="true"
    AssertEnabled="false"
    IgnoreFwConfig="false"
    DisablePglorNmeaCallback="true"
    GnssYearOfHardware="2016"
    WakelockAlertSec="1800"
  />
  <gll
    LogPriMask="LOG_INFO"
    LogFacMask="LOG_GLLIO | LOG_GLLAPI | LOG_NMEA | LOG_RAWDATA"
    FrqPlan="FRQ_PLAN_26MHZ_2PPM_49_152MHZ_300PPB"
    RfType="GL_RF_4755_BRCM_EXT_LNA"
    MultiCarrLnaMask="L1_EXT_ON"
    MultiCarrRFMode="GL_MULTI_CARR_RF_MODE_L1"
    WarmStandbyTimeout1Seconds="10"
    WarmStandbyTimeout2Seconds="15"
    RfPathLossDb_Cp="5.0"
    RfPathLossDb_Ap="5.0"
  />
  <gll_features
    EnableLowPowerPmm="true"
    EnableBeidou="true"
    EnableGalileo="true"
    EnableACSD="true"
    MPFCollect="true"
  />
</glgps>
EOF

if [ "${1:-}" = "--write-config-only" ]; then
	exit 0
fi

export LD_LIBRARY_PATH="$ANDROID_ROOT/system/system/apex/com.android.runtime/lib64:$ANDROID_ROOT/system/system/apex/com.android.runtime/lib64/bionic:$ANDROID_ROOT/system/system/apex/com.android.i18n/lib64:$ANDROID_ROOT/system/system/apex/com.android.art/lib64:$ANDROID_ROOT/system/system/lib64:$ANDROID_ROOT/vendor/lib64"
if [ -r "$SHIM_SO" ]; then
	export LD_PRELOAD="$SHIM_SO"
fi

exec "$LINKER" "$GPSD_BIN" -c "$CONF"
