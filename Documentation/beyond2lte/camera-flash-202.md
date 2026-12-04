# S2MPB02 Rear Camera Flash & Torch LED on `beyond2lte` (Issue #202)

In-tree LED class support in `drivers/media/platform/samsung/exynos9820-camera/s10-s2mpb02.c`
(`CONFIG_REGULATOR_S10_S2MPB02=m`) for
[#202](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/202) on
Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`, unit `mb007`).

Every statement below is labeled by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in source).

---

## 1. Hardware & Implementation Summary (`in-tree`)

- **Sub-PMIC**: `s2mpb02_pmic@59` on `usi10` (`10920000.i2c`, `5-0059`), already probed by `s10-s2mpb02.c` (`Kconfig` now requires `LEDS_CLASS`).
- **Registers**:
  - `PB02_REG_FLED_CTRL1` (`0x12`): mode bits `7:6` (`0xc0` torch, `0x80` flash, `0x00` off), low-voltage bit `3` (`0x08`, cleared when active).
  - `PB02_REG_FLED_CUR1` (`0x14`): flash current bits `7:4` (`0x0c` = 1250 mA), torch current bits `3:0` (`pb02_torch_table[] = { 2, 4, 4, 5, 6, 8, 9, 10, 10, 12 }` for brightness levels `1..10`).
  - `PB02_REG_FLED_TIME1` (`0x15`): flash timeout bits `7:4` (`0x07` = 500 ms), torch timeout bits `3:0` (`0x0f` = 16 s).
- **LED class devices**:
  - `/sys/class/leds/white:torch` (`max_brightness = 10`)
  - `/sys/class/leds/s2mpb02:strobe` (`max_brightness = 1`)
- **Teardown safety**: `pb02_leds_init()` snapshots initial `0x12`/`0x14`/`0x15` register values and registers `pb02_restore_fled()` via `devm_add_action_or_reset()` before `devm_led_classdev_register()`, plus `pb02_shutdown()` restores boot FLED state on shutdown/unload.

---

## 2. Cold-Boot Verification on `7.2.0-rc2-g48b1ea4cf34b` (`measured`)

Verified after cold-booting `7.2.0-rc2-g48b1ea4cf34b` (branch `issue-202-s2mpb02-flash-led`, commit `48b1ea4cf`):

1. **Driver probe & sysfs registration**:
   - `dmesg`: `s10-s2mpb02 5-0059: FLED initialized (boot ctrl1=0x3b cur1=0xff time1=0x33)`
   - `/sys/class/leds/white:torch/max_brightness` = `10`
   - `/sys/class/leds/s2mpb02:strobe/max_brightness` = `1`
2. **Optical torch verification via `s5k2l4-capture`** (`2016x1512`, `S5K2L4_SKIP=3`, `S5K2L4_EXPOSURE=25232`, `S5K2L4_GAIN=512`):
   - `torch=0`: `frame_mean_10bit=66.538` (`min=39`, `max=182`, `>70: 18.905%`)
   - `torch=1`: `frame_mean_10bit=404.489` (`min=53`, `max=1023`, `>70: 99.666%`)
   - `torch=5`: `frame_mean_10bit=721.265` (`min=61`, `max=1023`, `>70: 99.993%`)
   - `torch=10`: `frame_mean_10bit=845.717` (`min=62`, `max=1023`, `>70: 100.000%`)
   - `torch=0` (restored): `frame_mean_10bit=66.413` (`min=33`, `max=209`, `>70: 18.051%`)
3. **Strobe verification (`s2mpb02:strobe`)**:
   - Regmap (`5-0059`) on `strobe=1`: `12: b3`, `14: cc`, `15: 7f`; on `strobe=0`: `12: 33`.
   - Optical capture via `s5k2l4-capture` (`S5K2L4_SKIP=0`, `EXPOSURE=25232`, `GAIN=512`) with `strobe=1`: `frame_mean_10bit=995.985` (`min=124`, `max=1023`, `>70: 100.000%`).
4. **Camera & AF regression**:
   - All 4 `s5k*-capture-onboot` scripts passed (`rc=0`):
     - `s5k2l4`: `2016x1512`, `frame_mean_10bit=66.498`, `rc=0`
     - `s5k3m3`: `2016x1512`, `frame_mean_10bit=66.362`, `rc=0`
     - `s5k3j1`: `1824x1368`, `frame_mean_10bit=71.085`, `rc=0`
     - `s5k3p9`: `2304x1728`, `frame_mean_10bit=64.630`, `rc=0`
   - `s10-focus-sweep` (`pos=0..480` step `32`):
     - `s5k2l4` with `white:torch=5` (`--exposure 4000 --gain 128`): `best_pos=256`, `best_lap=705.630`, `min_lap=167.988`, `ratio=4.2005` (`tenengrad=348.477` peak vs `44.127` at `0`).
     - `s5k3m3`: swept cleanly (`best_pos=32`, `best_lap=210.480`, `min_lap=204.273`, `ratio=1.0304`, 0 I2C errors).
     - `s5k3j1`: `best_pos=352`, `best_lap=249.702`, `min_lap=211.279`, `ratio=1.1819` (`tenengrad=104.429`).
5. **Baseline system health**:
   - `wlan0`: `UP` / connected
   - `s10-bt-health`: `status=healthy`, `exit_code=0` (`hci0`, `powered=yes`, `matches_target=yes`)
   - `s10-g3d-render 3`: `Mali-G76 MC12 (Panfrost)`, `206 frames`, `68.6 fps`, `rc=0`
