# Galaxy S10+ (`beyond2lte`) Exynos Boot Cleanup (IOMMU Init Order, Pinctrl IRQ Affinity, SSP SPI IDs, ILI9163)

This note documents four boot-log and driver cleanups on branch `feature/exynos9820-boot-cleanup` (`81909cffe52d`), verified on `mb007` running `7.2.0-rc2-g81909cffe52d`:

1. **Initialize Exynos SysMMU after `iommu_subsys_init()` (`drivers/iommu/exynos-iommu.c`)**: switch `exynos_iommu_init` from `core_initcall` to `subsys_initcall_sync` so `iommu_def_domain_type` is initialized before SysMMU devices attach their master groups (`188d0000.codec` and `19030000.display-controller`).
2. **Update effective affinity mask in Exynos pinctrl IRQ chip (`drivers/pinctrl/samsung/pinctrl-exynos.c`)**: in `exynos_irq_set_affinity()`, validate `parent && parent->chip->irq_set_affinity` and call `irq_data_update_effective_affinity()` with the parent's effective affinity mask (falling back to `dest` if empty) when `parent->chip->irq_set_affinity()` succeeds (`ret >= 0`).
3. **Add `spi_device_id` table to `ssp_sensors` (`drivers/iio/common/ssp_sensors/ssp_dev.c`)**: add `ssp_spi_ids[]` (`sensorhub-rinato`, `sensorhub-thermostat`), `MODULE_DEVICE_TABLE(spi, ssp_spi_ids)`, and `.id_table = ssp_spi_ids` on `ssp_driver`.
4. **Remove unused `CONFIG_TINYDRM_ILI9163=y` (`arch/arm64/configs/beyond2lte_defconfig`)**.

Every statement below is tagged by evidence class: **measured** (directly observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Changes (`in-tree`)

- **`drivers/iommu/exynos-iommu.c`**:
  - Replaced `core_initcall(exynos_iommu_init);` with `subsys_initcall_sync(exynos_iommu_init);`.
- **`drivers/pinctrl/samsung/pinctrl-exynos.c`**:
  - Updated `exynos_irq_set_affinity()` to return `-EINVAL` if `!parent || !parent->chip->irq_set_affinity`, propagate `ret = parent->chip->irq_set_affinity(parent, dest, force)`, and call `irq_data_update_effective_affinity(irqd, !cpumask_empty(eff) ? eff : dest)` when `ret >= 0`.
- **`drivers/iio/common/ssp_sensors/ssp_dev.c`**:
  - Added `ssp_spi_ids[]` (`"sensorhub-rinato"`, `"sensorhub-thermostat"`), `MODULE_DEVICE_TABLE(spi, ssp_spi_ids)`, and `.id_table = ssp_spi_ids` on `ssp_driver`.
- **`arch/arm64/configs/beyond2lte_defconfig`**:
  - Removed `CONFIG_TINYDRM_ILI9163=y`.

---

## 2. Verification (`mb007`, `7.2.0-rc2-g81909cffe52d`) (`measured`)

Booted cleanly on `7.2.0-rc2-g81909cffe52d` (`0` Oops/BUG/WARNING/Call Trace lines in `journalctl -k -b 0`, `/sys/fs/pstore` empty, `systemctl --failed` `0 loaded units listed`, `/proc/sys/kernel/tainted` `4100`):

- **Zero targeted boot warnings**:
  - `journalctl -k -b 0` has **0** `iommu: Failed` lines, **0** `eff. affinity` lines, and **0** `no spi_device_id` lines.
- **SysMMU / Display / MFC**:
  - `journalctl -k -b 0` records `iommu: Default domain type: Translated`, `platform 188d0000.codec: Adding to iommu group 0`, `platform 19030000.display-controller: Adding to iommu group 1`, and `exynos9820-decon 19030000.display-controller: [drm] scanout through SysMMU DPU0`.
  - `tools/s10-mfc/s10-mfc-test`: all 6 H.264/HEVC encode+decode pipelines (`128x128`, `1920x1080`, `3840x2160`) passed (e.g., HEVC `3840x2160` encode `4` chunks in `0.332s`, decode `3/3` in `0.085s`).
- **`gpp3` / `max86915`**:
  - `/proc/interrupts` lists IRQ `162` (`gpp3 0 Edge max30102_irq`).
  - `iio:device1` (`max86915`) reads raw channels (`119655`, `125776`, `21420`, `19023`).
- **BCM47752 Sensorhub & SSP IIO**:
  - `s10-sensorhub.service` and `iio-sensor-proxy.service` both `active (running)` after cold boot.
  - `bcm477x-ssi spi17.0: SSP IIO bridge ready (whoami=0x55 fw=22072000 scanning=0x00050f773f07f6bf)`.
  - `bbd_stats`: `rx_frames=3863 rx_bad_crc=0 rx_bad_escape=0 rx_overflow=0 rx_bad_len=0 synced=1 sensor_writes_dropped=0 reliable_writes_dropped=0`.
  - All 6 `ssp-bcm477x-*` IIO devices (`accel`, `gyro`, `magn`, `press`, `prox`, `als`) report live readings, and `monitor-sensor` reports `tilt: face-up`, ambient light (`48.0..49.0 lux`), and proximity (`near: 0`).
- **Companion checks on the same boot**:
  - `wlan0`: `channel 13 (2472 MHz), width: 20 MHz`, gateway ping `2/2` (`0%` packet loss, avg `6.270 ms`).
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `193` frames in `3.00s` (`64.3 fps`); `G3D` and `MFC` power domains `off-0` in `pm_genpd_summary`.
  - `s2mps20` (`hwmon3`): `curr1_input=94`, `curr2_input=94`, `curr3_input=47`, `power1_input=58398`, `power2_input=108496`, `power3_input=34960`.
  - Bluetooth (`/usr/local/sbin/s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `matches_target=yes`, `exit_code=0`.
  - Camera (`s5k2l4-capture`): `4032x3024` `BA10` capture succeeded (`24385536` bytes, `frame_min_10bit=0`, `frame_max_10bit=401`, `frame_mean_10bit=64.157`).
  - NFC (`tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_START_POLL` (`protocols 0xde`) and `NFC_CMD_DEV_DOWN` succeeded on `nfc0`.
  - `watchdog0` (`S3C2410 Watchdog`, `timeout=1min`), C2 `cpuidle/state1` active (`cpu0` `cpu-ananke-slee: usage=11515 time=20810681`), `12/12` thermal zones (`29.5..59.0 °C`), `s10-cp-bringup.service` `active (exited)`, `max77705-usbc` (`POWER_SUPPLY_ONLINE=1`, `C [PD]`, `9000000 uV`, `3000000 uA`), `typec/port0` + `udc/10c00000.usb`, and capture-only `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1` (`192044` bytes; no audio output).
