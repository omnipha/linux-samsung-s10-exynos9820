# Galaxy S10+ (`beyond2lte`) ARMv8 Crypto Extensions (`AES-GCM`/`AES-CCM`) and Crypto Selftests (Issue #292)

This note documents enabling hardware-accelerated ARMv8 Crypto Extensions for `AES-GCM` and `AES-CCM` along with boot-time `CRYPTO_SELFTESTS` in `arch/arm64/configs/beyond2lte_defconfig` (issue `#292`).

Every statement below is tagged by evidence class: **measured** (directly observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Change (`in-tree`)

- **`arch/arm64/configs/beyond2lte_defconfig`**:
  - Added `CONFIG_CRYPTO_SELFTESTS=y` so kernel crypto self-tests run at registration/boot time.
  - Added `CONFIG_CRYPTO_GHASH_ARM64_CE=y` (`gcm-aes-ce` and `rfc4106-gcm-aes-ce`, using ARMv8 `ASIMD` + `PMULL`).
  - Added `CONFIG_CRYPTO_AES_ARM64_CE_CCM=y` (`ccm-aes-ce`, using ARMv8 `AES`).

---

## 2. Verification (`mb007`, `7.2.0-rc2-g8778461c3cf7`) (`measured`)

Booted cleanly on `7.2.0-rc2-g8778461c3cf7` (`tainted=4100`, `0` Oops/BUG/WARNING/Call Trace/cut here/panic in `dmesg` / `journalctl -k -b 0`, `/sys/fs/pstore` empty):

- **ARMv8 Crypto Extensions and self-tests**:
  - `/proc/cpuinfo` `Features`: `fp asimd evtstrm aes pmull sha1 sha2 crc32 atomics fphp asimdhp cpuid asimdrdm dcpop asimddp`.
  - `journalctl -k -b 0` has `0` occurrences of `alg:` self-test errors.
  - `/proc/crypto` reports `46/46` registered entries with `selftest : passed`, including:
    - `gcm(aes)` (`driver : gcm-aes-ce`, `priority : 300`, `selftest : passed`)
    - `rfc4106(gcm(aes))` (`driver : rfc4106-gcm-aes-ce`, `priority : 300`, `selftest : passed`)
    - `ccm(aes)` (`driver : ccm-aes-ce`, `priority : 300`, `selftest : passed`)
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, default gateway ping `4/4` (`0%` packet loss, avg `3.211 ms`).
  - GPU (`s10-g3d-render 3`): `renderer: Mali-G76 MC12 (Panfrost)`, `frames: 210 elapsed: 3.01s fps: 69.8`; `/sys/class/devfreq/18500000.gpu/trans_stat` transitioned `156000000 -> 433000000 -> 156000000` (`Total transition : 2`); `G3D` power domain `off-0` after render.
  - Bluetooth (`/usr/local/sbin/s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`.
  - NFC (`tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded (`nfc0`).
  - USB/DWC3: `10c00000.usb` bound to `dwc3`; `10b00000.phy` bound to `exynos5_usb3drd_phy`.
  - Display & S2DOS05: `card1-DSI-1` `connected`; `s2dos05-vdd1` `1600000 enabled`, `s2dos05-vdd2` `1800000 enabled`, `s2dos05-vdd5` `3000000 enabled`.
  - IIO & Hall: `max86915` `in_intensity_ir_raw=21691`; `sx9330` `in_proximity0_raw=0`, `in_proximity1_raw=4119`; `GPIO Hall Effect Sensor` present (`input2`).
  - Watchdog: `/sys/class/watchdog/watchdog0` `state=active`, `timeout=60` (`S3C2410 Watchdog`).
  - Hardware TRNG (`/dev/hwrng`): `dd if=/dev/hwrng of=/dev/null bs=4096 count=4` copied `16384` bytes (`85.8KB/s`).
  - `/sys/devices/soc0`: `family=Samsung Exynos`, `machine=Samsung Galaxy S10+ (SM-G975F)`, `revision=11`, `soc_id=EXYNOS9820`.
  - Audio capture (no output): `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1` recorded `187.5K` WAV cleanly.
  - Camera & OIS: `/usr/local/bin/s5k2l4-capture-onboot` exited `0`; `4-0051` (`s10-ois-mcu`) `hw=CDA1 fw=MA1M`.
  - Thermal zones: `12/12` zones enabled (`max170xx_battery`, `cpucl2-thermal`, `cpucl1-thermal`, `cpucl0-thermal`, `g3d-thermal`, `isp-thermal`, `ap-thermal`, `usb-thermal`, `wf-thermal`, `chg-thermal`, `wpc-thermal`, `pa-thermal`).
  - PL330 DMA (`pdma0`): `32` channels under `/sys/class/dma/`.
  - MFC (`tools/s10-mfc/s10-mfc-test`): `12/12` H.264/HEVC enc/dec pipelines passed (`rc=0`).
  - Battery (`max170xx_battery`): `cycle_count=586`, `status=Full`, `capacity=99`.
  - Touchscreen (`s6sy761`): `0` occurrences of `the axis have not been set` in `journalctl -k -b 0`.
