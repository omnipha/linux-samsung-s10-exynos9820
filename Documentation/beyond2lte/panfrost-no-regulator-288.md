# Galaxy S10+ (`beyond2lte`) Panfrost ACPM-Managed Regulatorless GPU (Issue #288)

This note documents skipping Linux regulator setup in `drm/panfrost` for
Exynos 9820 (`samsung,exynos9820-mali`) so `panfrost` probes cleanly without
logging `error -ENODEV: _opp_set_regulators: no regulator (mali) found`
(issue `#288`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Change (`in-tree`)

- **`drivers/gpu/drm/panfrost/panfrost_drv.c`**:
  - Set `.num_supplies = 0, .supply_names = NULL` on `exynos9820_data`.
  - Exynos 9820 Mali-G76 voltage scaling is handled by ACPM firmware alongside
    `EXYNOS9820_CLK_ACPM_DVFS_G3D`; there is no Linux `mali-supply` regulator
    in DT.
- **`drivers/gpu/drm/panfrost/panfrost_devfreq.c`**:
  - Guard `devm_pm_opp_set_regulators(dev, pfdev->comp->supply_names)` in
    `panfrost_devfreq_init()` with `if (pfdev->comp->num_supplies > 0)` so
    `_opp_set_regulators()` is not called when a SoC has zero supplies.
- **`drivers/gpu/drm/panfrost/panfrost_device.c`**:
  - Return early in `panfrost_regulator_init()` when `!pfdev->comp->num_supplies`
    and in `panfrost_regulator_fini()` when `!pfdev->regulators || !pfdev->comp->num_supplies`.

---

## 2. Verification (`mb007`, `7.2.0-rc2-gabb5f9c24d45`) (`measured`)

Booted cleanly on `7.2.0-rc2-gabb5f9c24d45` (`tainted=4100`, `0`
Oops/BUG/WARNING/panic in `dmesg` / `journalctl -k -b 0`, `/sys/fs/pstore` empty):

- **Zero regulator probe error**:
  - `dmesg` has `0` occurrences of `no regulator (mali) found` and `0`
    occurrences of `Couldn't set OPP regulators`.
  - Panfrost probe output:
    - `panfrost 18500000.gpu: clock rate = 156000000`
    - `panfrost 18500000.gpu: mali-g76 id 0x7211 major 0x0 minor 0x0 status 0x0`
    - `panfrost 18500000.gpu: shader_present=0x770077 l2_present=0x1`
    - `[drm] Initialized panfrost 1.6.0 for 18500000.gpu on minor 0`
- **GPU render, devfreq, thermal cooling, and power domain**:
  - `s10-g3d-render 3`: `renderer: Mali-G76 MC12 (Panfrost)`, `frames: 202 elapsed: 3.01s fps: 67.0`.
  - `/sys/class/devfreq/18500000.gpu`: `governor=simple_ondemand`,
    `available_frequencies=156000000 200000000 260000000 325000000 377000000 433000000`;
    `trans_stat` transitioned `156000000 -> 433000000 -> 156000000` (`Total transition : 2`).
  - `/sys/class/thermal/cooling_device3`: `type=devfreq-18500000.gpu`,
    `max_state=5`, `cur_state=0`.
  - `/sys/kernel/debug/pm_genpd/pm_genpd_summary`: `G3D` idle `off-0` before
    and after `s10-g3d-render 3`.
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, default gateway ping `4/4` (`0%` packet loss).
  - Bluetooth (`/usr/local/sbin/s10-bt-health`): `status=healthy`, `powered=yes`,
    `pairable=yes`, `exit_code=0`.
  - NFC (`tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`):
    `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded (`nfc0`).
  - USB/DWC3: `10c00000.usb` bound to `dwc3`; `10b00000.phy` bound to `exynos5_usb3drd_phy`.
  - Display & S2DOS05: `DSI-1` `connected`; `s2dos05-vdd1` `1600000 uV enabled`,
    `s2dos05-vdd2` `1800000 uV enabled`, `s2dos05-vdd5` `3000000 uV enabled`.
  - IIO & Hall: `max86915` `in_intensity_ir_raw=22170`; `sx9330`
    `in_proximity0_raw=0`, `in_proximity1_raw=4067`; `GPIO Hall Effect Sensor` present.
  - Watchdog: `/dev/watchdog0`, `state=active`, `timeout=60` (`S3C2410 Watchdog`).
  - Hardware TRNG (`/dev/hwrng`): `dd if=/dev/hwrng of=/dev/null bs=4096 count=4`
    copied `16384` bytes (`88.5KB/s`).
  - `/sys/devices/soc0`: `family=Samsung Exynos`, `machine=Samsung Galaxy S10+ (SM-G975F)`,
    `revision=11`, `soc_id=EXYNOS9820`.
  - Audio capture (no output): `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1`
    recorded `187.5K` WAV cleanly.
  - Camera & OIS: `/usr/local/bin/s5k2l4-capture-onboot` exited `0`; `4-0051`
    (`s10-ois-mcu`) `hw=CDA1 fw=MA1M`.
  - Thermal zones: `12/12` zones enabled (`max170xx_battery`, `cpucl2-thermal`,
    `wpc-thermal`, `pa-thermal`, `cpucl1-thermal`, `cpucl0-thermal`,
    `g3d-thermal`, `isp-thermal`, `ap-thermal`, `usb-thermal`, `wf-thermal`,
    `chg-thermal`).
  - PL330 DMA (`pdma0`): `32` channels under `/sys/class/dma/`.
  - MFC (`tools/s10-mfc/s10-mfc-test`): `12/12` H.264/HEVC enc/dec pipelines `rc=0`.
  - Battery (`max170xx_battery`): `cycle_count=586`, `status=Full`, `capacity=99`.
