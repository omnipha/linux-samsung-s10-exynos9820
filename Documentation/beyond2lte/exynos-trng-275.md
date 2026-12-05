# Galaxy S10+ (`beyond2lte`) Hardware TRNG (`exynos-trng` / `/dev/hwrng`) (Issue #275)

This note documents the `trng: rng` DT node (`samsung,exynos850-trng`) enabling
the Exynos9820 hardware true random number generator via TrustZone SMC
(`exynos-trng` / `/dev/hwrng`) on `beyond2lte` (issue `#275`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Changes (`in-tree`)

- **`arch/arm64/boot/dts/exynos/exynos9820.dtsi`**:
  - Added disabled `trng: rng` node with `compatible = "samsung,exynos850-trng"` and clocks `<&cmu_fsys1 CLK_GOUT_FSYS1_SSS_I_ACLK>` (`"secss"`) and `<&cmu_fsys1 CLK_GOUT_FSYS1_SSS_I_PCLK>` (`"pclk"`).
- **`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`**:
  - Enabled `&trng` (`status = "okay"`).
- **`drivers/char/hw_random/exynos-trng.c` (`CONFIG_HW_RANDOM_EXYNOS=y`)**:
  - Uses existing `EXYNOS_SMC` path (`SMC_CMD_RANDOM = 0x82001012` with `HWRNG_INIT=0`, `HWRNG_EXIT=1`, `HWRNG_GET_DATA=2`, `HWRNG_RESUME=3`).

---

## 2. Verification (`mb007`, `7.2.0-rc2-gc3b144efb85d`) (`measured`)

Booted cleanly on `7.2.0-rc2-gc3b144efb85d` (`tainted = 4100`, `0` Oops/BUG/panic
in `dmesg`, `/sys/fs/pstore` empty):

- **Driver probe & clocks**:
  - `dmesg`:
    - `[    0.175110] exynos-trng rng: Exynos True Random Number Generator.`
    - `[    0.175609] random: crng init done`
  - `/sys/kernel/debug/clk/clk_summary`:
    - `gout_fsys1_sss_i_pclk`: enable count `1`, rate `333125000` Hz (consumer `rng`, `pclk`).
    - `gout_fsys1_sss_i_aclk`: enable count `1`, rate `333125000` Hz (consumer `rng`, `secss`).
- **`hw_random` & `/dev/hwrng` entropy / throughput**:
  - `/sys/class/misc/hw_random/rng_available`: `rng none`
  - `/sys/class/misc/hw_random/rng_current`: `rng`
  - `/dev/hwrng`: `crw------- 1 root root 10, 183`
  - 4 KiB read (`4096` bytes): `256/256` unique byte values, mean `126.39`, Shannon entropy `7.9478` bits/byte.
  - 64 KiB read (`65536` bytes): `256/256` unique byte values, mean `127.11`, Shannon entropy `7.9974` bits/byte; distinct from 4 KiB read.
  - Unbuffered Python `read`: `4096` bytes in `0.0451s` (`88.59 KiB/s`), `65536` bytes in `0.7219s` (`88.66 KiB/s`).
  - `dd if=/dev/hwrng of=/dev/null bs=4096 count=16`: `65536` bytes (`64.0KB`) in `0.722268s` (`88.6KB/s`), zero SMC errors in `dmesg`.
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, default gateway ping `2/2` (`0%` packet loss, `3.982 ms` avg).
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `208` frames in `3.01s` (`69.1 fps`).
  - Bluetooth (`s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`; `bnep` loaded.
  - NFC (`tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded.
  - USB/DWC3: `10c00000.usb` bound to `dwc3`; `10b00000.phy` bound to `exynos5_usb3drd_phy`.
  - Display & S2DOS05: `card1-DSI-1` `connected`; `s2dos05-vdd1` `1600000 uV enabled`, `s2dos05-vdd2` `1800000 uV enabled`, `s2dos05-vdd5` `3000000 uV enabled`.
  - IIO & Hall: `max86915` `in_intensity_ir_raw=25338`; `sx9330` `in_proximity0_raw=0`, `in_proximity1_raw=437`; `GPIO Hall Effect Sensor` present.
  - Watchdog: `/dev/watchdog0`, `state=active`, `timeout=60`.
  - Audio capture (no output): `S10Mic` present; `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1` recorded `187.5K` WAV cleanly.
  - Camera & OIS: `s5k2l4-capture-onboot` succeeded (`6096384` bytes, `frame_mean_10bit=64.063`); `s10-ois-mcu` (`4-0051`) `hw=CDA1 fw=MA1M`.
  - Wireless charger: `/sys/class/power_supply/wireless` (`IDT P9320`, `online=0`, `present=0`, `7-003b/tx_enable=0`).
