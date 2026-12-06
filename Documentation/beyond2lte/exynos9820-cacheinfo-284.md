# Galaxy S10+ (`beyond2lte`) Exynos 9820 CPU Cache Hierarchy (`cacheinfo`) (Issue #284)

This note documents adding the Exynos 9820 CPU L1/L2/L3 cache hierarchy to
`arch/arm64/boot/dts/exynos/exynos9820.dtsi` so `drivers/base/cacheinfo.c`,
`/sys/devices/system/cpu/cpu*/cache/`, and `lscpu` report the hardware cache
topology accurately (issue `#284`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Change (`in-tree`)

- **`arch/arm64/boot/dts/exynos/exynos9820.dtsi`**:
  - Added L1 `i-cache-size`, `i-cache-line-size`, `i-cache-sets`, `d-cache-size`, `d-cache-line-size`, `d-cache-sets`, and `next-level-cache` properties on `cpu0..cpu7`:
    - `cpu0..cpu3` (Cortex-A55): `32 KiB` L1I (`64B`, `128` sets), `32 KiB` L1D (`64B`, `128` sets) -> `&dsu_l2_cache`.
    - `cpu4..cpu5` (Cortex-A75): `64 KiB` L1I (`64B`, `256` sets), `64 KiB` L1D (`64B`, `64` sets) -> `&a75_l2_0` / `&a75_l2_1`.
    - `cpu6..cpu7` (Mongoose M4): `64 KiB` L1I (`128B`, `128` sets), `64 KiB` L1D (`64B`, `256` sets) -> `&m4_l2_cache`.
  - Added shared/private cache nodes under `/cpus`:
    - `dsu_l2_cache` (`l2-cache0`): L2 unified, `1024 KiB`, `64B`, `1024` sets (shared `cpu0..3`).
    - `a75_l2_0` (`l2-cache1`), `a75_l2_1` (`l2-cache2`): private L2 unified, `256 KiB`, `64B`, `512` sets -> `&dsu_l3_cache`.
    - `dsu_l3_cache` (`l3-cache0`): L3 unified, `1024 KiB`, `64B`, `1024` sets (shared `cpu4..5`).
    - `m4_l2_cache` (`l2-cache3`): L2 unified, `1024 KiB`, `64B`, `2048` sets (shared `cpu6..7`) -> `&m4_l3_cache`.
    - `m4_l3_cache` (`l3-cache1`): L3 unified, `3072 KiB`, `64B`, `3072` sets (shared `cpu6..7`).

---

## 2. Verification (`mb007`, `7.2.0-rc2-g2567c0d24bd6`) (`measured`)

Booted cleanly on `7.2.0-rc2-g2567c0d24bd6` (`tainted=4100`, `0` Oops/BUG/WARNING/panic in `dmesg`, `/sys/fs/pstore` empty):

- **`dmesg` / `journalctl -k -b 0`**:
  - `0` occurrences of `cacheinfo` warnings/errors (previously logged `cacheinfo: Unable to detect cache hierarchy for CPU 0`).
- **`/sys/devices/system/cpu/cpu*/cache/index*`**:
  - `cpu0..3`: `index0` L1 `Data` `32K` (`64B`, `128` sets, `4` ways, `shared_cpu_list=0..3`), `index1` L1 `Instruction` `32K` (`64B`, `128` sets, `4` ways), `index2` L2 `Unified` `1024K` (`64B`, `1024` sets, `16` ways, `shared_cpu_list=0-3`).
  - `cpu4..5`: `index0` L1 `Data` `64K` (`64B`, `64` sets, `16` ways), `index1` L1 `Instruction` `64K` (`64B`, `256` sets, `4` ways), `index2` L2 `Unified` `256K` (`64B`, `512` sets, `8` ways, `shared_cpu_list=4`/`5`), `index3` L3 `Unified` `1024K` (`64B`, `1024` sets, `16` ways, `shared_cpu_list=4-5`).
  - `cpu6..7`: `index0` L1 `Data` `64K` (`64B`, `256` sets, `4` ways), `index1` L1 `Instruction` `64K` (`128B`, `128` sets, `4` ways), `index2` L2 `Unified` `1024K` (`64B`, `2048` sets, `8` ways, `shared_cpu_list=6-7`), `index3` L3 `Unified` `3072K` (`64B`, `3072` sets, `16` ways, `shared_cpu_list=6-7`).
- **`lscpu`**:
  - `L1d: 384 KiB (8 instances)`, `L1i: 384 KiB (8 instances)`, `L2: 2.5 MiB (4 instances)`, `L3: 4 MiB (2 instances)`.
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, default gateway ping `4/4` (`0%` packet loss, `3.468 ms` avg).
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `203` frames in `3.01s` (`67.5 fps`).
  - Bluetooth (`/usr/local/sbin/s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`.
  - NFC (`tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded.
  - USB/DWC3: `10c00000.usb` bound to `dwc3`; `10b00000.phy` bound to `exynos5_usb3drd_phy`.
  - Display & S2DOS05: `card1-DSI-1` `connected`; `s2dos05-vdd1` `1600000 uV enabled`, `s2dos05-vdd2` `1800000 uV enabled`, `s2dos05-vdd5` `3000000 uV enabled`.
  - IIO & Hall: `max86915` `in_intensity_ir_raw=22667`; `sx9330` `in_proximity0_raw=0`, `in_proximity1_raw=4320`; `GPIO Hall Effect Sensor` present.
  - Watchdog: `/dev/watchdog0`, `state=active`, `timeout=60`.
  - Hardware TRNG (`/dev/hwrng`): `dd if=/dev/hwrng of=/dev/null bs=4096 count=4` copied `16384` bytes (`100.9KB/s`).
  - `/sys/devices/soc0`: `family=Samsung Exynos`, `machine=Samsung Galaxy S10+ (SM-G975F)`, `revision=11`, `soc_id=EXYNOS9820`.
  - Audio capture (no output): `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1` recorded `187.5K` WAV cleanly.
  - Camera & OIS: `/usr/local/bin/s5k2l4-capture-onboot` exited `0`; `4-0051` (`s10-ois-mcu`) `hw=CDA1 fw=MA1M`.
  - Thermal zones: `12/12` zones enabled (`max170xx_battery`, `cpucl2-thermal`, `wpc-thermal`, `pa-thermal`, `cpucl1-thermal`, `cpucl0-thermal`, `g3d-thermal`, `isp-thermal`, `ap-thermal`, `usb-thermal`, `wf-thermal`, `chg-thermal`), no `wireless` thermal zone.
  - Wireless charger (`7-003b`): `wireless/present=0`, `7-003b/tx_enable=0`, `wc-uno-vbus` `disabled` (`5000000 uV`).
  - PL330 DMA (`pdma0`): `32` channels under `/sys/class/dma/`.
