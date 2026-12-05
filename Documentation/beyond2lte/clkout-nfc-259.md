# Exynos 9820 PMU CLKOUT (`CLKOUT0`/`CLKOUT1`) & NFC `OSC_NFC` Clock (`beyond2lte`, Issue #259)

The Exynos 9820 PMU clock-out outputs (`CLKOUT0` at `0xa00` and `CLKOUT1` at
`0xa0c`) are driven directly by the mainline Common Clock Framework driver
`drivers/clk/samsung/clk-exynos-clkout.c` (`exynos-clkout`, instantiated by
`drivers/soc/samsung/exynos-pmu.c`), eliminating the out-of-tree
`s10-nfc-clkout.ko` helper for the S3FWRN5 NFC `OSC_NFC` reference clock.

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Driver & Devicetree Changes (`in-tree`)

- **`drivers/clk/samsung/clk-exynos-clkout.c`**:
  - Generalized `exynos_clkout` to support per-variant channel arrays
    (`struct exynos_clkout_ch` / `struct exynos_clkout_ch_desc`, up to
    `EXYNOS_CLKOUT_MAX_CLKS = 2`).
  - Added `samsung,exynos9820-pmu` (`exynos_clkout_exynos9820`,
    `mux_mask = 0x3f`) exposing two channels:
    - Index `0`: `clkout` at `EXYNOS_PMU_DEBUG_REG` (`0xa00`,
      `CLK_SET_RATE_PARENT | CLK_SET_RATE_NO_REPARENT | CLK_IGNORE_UNUSED`).
    - Index `1`: `clkout1` at `EXYNOS9820_PMU_CLKOUT1_REG` (`0xa0c`,
      `CLK_SET_RATE_PARENT | CLK_SET_RATE_NO_REPARENT`, bit `0` =
      `CLK_GATE_SET_TO_DISABLE`).
- **`arch/arm64/boot/dts/exynos/exynos9820.dtsi`**:
  - Added `#clock-cells = <1>`, `clock-names = "clkout0"`, `clocks = <&oscclk>`
    to `pmu_system_controller: system-controller@15860000`.
- **`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`**:
  - Wired `clocks = <&pmu_system_controller 1>` on `sec_nfc: nfc@27`
    (`hsi2c20@108e0000`), consumed by `drivers/nfc/s3fwrn5/i2c.c` via
    `devm_clk_get_optional_enabled()`.
- **`tools/s10-nfc/s10-nfc-trigger.py`**:
  - Checks `/sys/kernel/debug/clk/clkout1/clk_enable_count` first and skips
    loading `s10-nfc-clkout` when CCF `clkout1` is already active (`> 0`).

---

## 2. Verification (`mb007`, `7.2.0-rc2-g0b416fe0c4b8`) (`measured`)

Booted cleanly on `7.2.0-rc2-g0b416fe0c4b8` (`tainted = 4100`, `0` Oops/BUG/WARNING,
`/sys/fs/pstore` empty, `exynos-clkout` `-22` probe error gone):

- **CCF Clock Tree (`/sys/kernel/debug/clk/clk_summary` & debugfs)**:
  - `oscclk` -> `system-controller@15860000` (`clkout0`, `26000000 Hz`).
  - `clkout`: `26000000 Hz`, `clk_enable_count = 0`, `clk_prepare_count = 0`,
    flags `CLK_SET_RATE_PARENT | CLK_IGNORE_UNUSED | CLK_SET_RATE_NO_REPARENT`.
  - `clkout1`: `26000000 Hz`, `clk_enable_count = 1`, `clk_prepare_count = 1`,
    consumer `4-0027` (`sec_nfc`).
- **NFC Bring-up Without `s10_nfc_clkout`**:
  - `/sys/class/nfc/nfc0` -> `4-0027`; `lsmod` confirms `s10_nfc_clkout` is not
    loaded.
  - `tools/s10-nfc/s10-nfc-trigger.py --oneshot`: skipped `s10-nfc-clkout`,
    `NFC_CMD_DEV_UP` succeeded, `NFC_CMD_START_POLL` succeeded (`protocols 0xde`).
  - `dmesg`: `nfc nfc0: rfreg configuration update: sec_s3fwrn5_rfreg.bin` ->
    `nfc nfc0: rfreg configuration update: success`.
  - `tools/s10-nfc/s10-nfc-trigger.py --down`: `NFC_CMD_DEV_DOWN` succeeded
    so NFC remains off in idle boot.
- **Companion checks on the same boot**:
  - `wlan0`: `UP` (`LOWER_UP`), default gateway ping `2/2` (`0%` packet loss).
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `204` frames in
    `3.00s` (`68.0 fps`).
  - Bluetooth (`s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`,
    `exit_code=0`.
  - Camera (`s5k2l4-capture-onboot`): `2016x1512` raw capture `rc=0`
    (`6096384` bytes).
  - Display & PMIC: `card1-DSI-1` `connected`/`enabled`, `s2dos05-vdd2`
    `1800000 uV`, `s2dos05-vdd5` `3000000 uV`, `s2dos05-vdd1` `1600000 uV`.
  - IIO sensors: `max86915` (`iio:device1`) `in_intensity_ir_raw = 16716`;
    `sx9330` (`iio:device7`) `in_proximity0_raw = 0`, `in_proximity1_raw = 3530`.
  - ALSA cards: `S10` (`s10-abox`), `S10Mic` (`s10-mic`).
  - Watchdog: `/dev/watchdog0` (`S3C2410 Watchdog`), `state = active`,
    `timeout = 60`.
