# Galaxy S10+ (`beyond2lte`) Charger & Fuel-Gauge Audit (`MAX77705` / `max17042`) — Issue #12

Root-cause analysis of the `constant_charge_current` mismatch (`450000 µA` /
`1800000 µA` readback vs. `2850000 µA` in DT), stock DT comparison, 10-minute
read-only live audit, and minimal driver fix for
[#12](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/12) on
Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`, unit `mb007`).

> **Scope & Guardrails**
> - **Read-only live audit:** Zero writes to `/sys/class/power_supply/`, no
>   physical plug/unplug, no load/stress tests (concurrent 60-min WLAN soak
>   undisturbed).
> - **No system/boot mutation:** No audio, no reboot, no full kernel build on
>   the device, no changes to loader entries, `/boot/ubootefi.var`, or
>   initramfs (3 boot entries untouched).
> - **No pinctrl/gpio debugfs reads** and **no device identifiers, MAC/IP/SSID,
>   IMEI, serial numbers, private paths, or binary blobs** in the repository.

Every technical statement below is tagged with its evidence class:
**measured** (read directly on `mb007`), **stock** (read-only inspection of
this unit's stock DT partitions `/dev/sda12` + `/dev/sda13` OV[9]),
**reference** (mainline/sibling driver behavior), or **in-tree** (source code
in this repository, not yet boot-tested on hardware).

---

## 1. Root Cause: Why `constant_charge_current` Ignored `2850000 µA`

### 1.1 Device Tree & `power_supply_core` Parsing (`in-tree` + `measured`)

1. `arch/arm64/boot/dts/exynos/exynos9820-common.dtsi` defines:
   - `battery: battery` (`compatible = "simple-battery"`):
     `over-voltage-threshold-microvolt = <4500000>`,
     `voltage-min-design-microvolt = <3480000>`,
     `voltage-max-design-microvolt = <4350000>`.
   - `max77705_charger: charger@69` (`compatible = "maxim,max77705-charger"`):
     `monitored-battery = <&battery>`.
   - `fuel-gauge@36` (`compatible = "maxim,max77705-battery"`):
     `power-supplies = <&max77705_charger>`, `maxim,rsns-microohm = <5000>`.
2. `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts` extends `&battery`:
   - `constant-charge-current-max-microamp = <2850000>;`
   - `charge-full-design-microamp-hours = <4000000>;`
3. **Measured** in the live running DTB on `mb007` (`7.2.0-rc2-g4b1096ac3a6a`):
   `/proc/device-tree/battery/constant-charge-current-max-microamp` contains
   `0x002b7cd0` (`2850000`), and `charger@69` carries `monitored-battery`
   pointing to `/battery`.
4. **In-tree** (`drivers/power/supply/power_supply_core.c:699-700`):
   `power_supply_get_battery_info()` parses
   `constant-charge-current-max-microamp` into
   `info->constant_charge_current_max_ua` (`2850000`).

### 1.2 Driver Omission in `max77705_charger.c` (`in-tree` + `measured`)

In `drivers/power/supply/max77705_charger.c`:

- `max77705_charger_initialize()` calls `power_supply_get_battery_info(chg->psy_chg, &info)`
  and applies `info->voltage_max_design_uv` (`4350000 µV`) via
  `max77705_set_float_voltage()` (`MAX77705_CHG_CV_PRM`, `CNFG_04[5:0]`).
- It **never writes `MAX77705_CHG_CC_LIM` (`CNFG_02[5:0]`)**. At lines 531–535,
  the driver explicitly comments `/* charge current 450mA(default) */` and
  writes only `MAX77705_OTG_ILIM` (`CNFG_02[7:6]`). Because
  `regmap_field_write()` performs a masked RMW on bits `7:6`, bits `5:0`
  (`CHG_CC`) stay at whatever value the chip held before Linux probed.
- Likewise, `MAX77705_CHG_CHGIN_LIM` (`CNFG_09[6:0]`) is never initialized at
  probe (only `MAX77705_CHG_EN`, bit `7`, is written).

This completely explains **both** measured states on `mb007`:

- **Measured (2026-11-13 & 2026-11-14, USB-SDP 500 mA attachment):**
  `constant_charge_current = 450000 µA` (`CNFG_02[5:0] = 0x09`, MAX77705 POR
  default) and `input_current_limit = 500000 µA` (`CNFG_09[6:0] = 0x13`).
- **Measured (2026-12-02, current session supply):**
  `constant_charge_current = 1800000 µA` (`CNFG_02[5:0] = 0x24 = 36`,
  `36 × 50 mA`) and `input_current_limit = 1800000 µA`
  (`CNFG_09[6:0] = 0x47 = 71`, `(71 + 1) × 25 mA`) — still ignoring the
  `2850000 µA` DT limit because `CHG_CC` remained at whatever S-Boot / CCIC /
  the attached supply had configured prior to probe.

### 1.3 Additional Findings in `max77705_charger` & MFD (`in-tree`)

1. **6-bit `CHG_CC_LIM` upper-bound wrap bug:** `MAX77705_CHG_CC_LIM` is
   `REG_FIELD(CNFG_02, 0, 5)` (6 bits, max code `0x3f = 63` → `3150000 µA`).
   `max77705_set_property()` previously clamped `CONSTANT_CHARGE_CURRENT` to
   `MAX77705_CURRENT_CHGIN_MAX` (`3200000 µA`), yielding `3200000 / 50000 = 64`
   (`0x40`), which wraps to `0` (`100 mA`) in the 6-bit field.
2. **7-bit `CHG_CHGIN_LIM` off-by-one & overflow bug:**
   `max77705_get_input_current()` decodes `CHGIN_LIM` code `n > 3` as
   `(n + 1) × 25000 µA` (`n <= 3` → `100000 µA`; `0x7f = 127` → `3200000 µA`),
   matching MAX77705 hardware. `max77705_set_property()` wrote `val / 25000`
   without subtracting `1`, causing writes to read back `+25 mA` high and
   `3200000 / 25000 = 128` (`0x80`) to overflow the 7-bit field to `0`.
3. **Why `input_current_limit` (`CHGIN_LIM`) must NOT be raised to 2.85 A at
   probe (`reference`):** `CHG_CC_LIM` sets the battery-side fast-charge CC
   ceiling, whereas `CHGIN_LIM` limits VBUS source draw. Raising `CHGIN_LIM`
   blindly at probe without USB-PD/BC1.2 source classification risks VBUS droop
   or AICL trips on 500 mA USB-SDP host ports.
4. **Harmless MFD probe warning (`measured` + `in-tree`):** `dmesg` logs
   `max77705-charger: Failed to locate of_node [id: -1]` because
   `drivers/mfd/max77705.c` registers a platform `MFD_CELL_OF("max77705-charger")`
   under `pmic@66`, whereas `drivers/power/supply/max77705_charger.c` is an I2C
   driver bound directly to sibling `i2c-1/1-0069` (`charger@69`).

---

## 2. Stock DT Comparison (`stock`)

Strictly read-only extraction of this unit's stock base DTB (`/dev/sda12`,
FDT[0] @ `0x40`, `239,680` B) merged with active overlay 9 (`/dev/sda13`, OV[9]
@ `0x18c948`, `180,864` B, `compatible = "samsung,BEYOND2LTE EUR OPEN 26"`,
`dtbo-hw_rev = <0x1a>`), decompiled to `/tmp` only (no blobs in repo).

| Parameter | Stock DT (`samsung,sec-battery` / `max77705-fuelgauge` / `cable-info`) | Mainline DT (`exynos9820-common.dtsi` + `beyond2lte.dts`) | Assessment |
|---|---|---|---|
| Max fast-charge CC | `battery,max_charging_current = <0xb22>` (`2850 mA`), `standard_curr = <0xb22>` (`2850 mA`), `step_charging_current = <0xc4e 0xb22>` (`3150 / 2850 mA`) | `constant-charge-current-max-microamp = <2850000>` | **Matches** (`2850 mA`) |
| Float / CV voltage | `battery,chg_float_voltage = <0x10fe>` (`4350 mV`) | `voltage-max-design-microvolt = <4350000>` | **Matches** (`4350 mV`) |
| Design capacity | `battery,battery_full_capacity = <0xfa0>` (`4000 mAh`), `fuelgauge,capacity = <0xf76>` (`3958`) | `charge-full-design-microamp-hours = <4000000>`, live FG `charge_full_design = 3958000 µAh` | **Matches** |
| Sense resistor scaling | `fuelgauge,fg_resistor = <0x02>`, `full_check_current_1st = <0x190>` (`400 mA`) | `maxim,rsns-microohm = <5000>` (1 mAh/LSB); live FG `charge_term_current = 400000 µA` (`400 mA`) | **Matches** (keep `5000 µΩ`) |
| Max input current | `battery,max_input_current = <0xbb8>` (`3000 mA`); `cable-info` `default_input_current = <0x708>` (`1800 mA`), USB SDP `current_group_1` (`500 mA` in / `500 mA` chg), TA/DCP `current_group_4` (`1650 mA` in / `2850 mA` chg) | Managed dynamically by hardware/CCIC/AICL; not hardcoded in DT | **Consistent** (`CHGIN_LIM` left untouched at probe) |
| Empty / min voltage | `sw_v_empty_voltage = <0xc80>` (`3200 mV`), `sw_v_empty_recover_voltage = <0xd98>` (`3480 mV`) | `voltage-min-design-microvolt = <3480000>`, live FG `voltage_min_design = 3350000 µV` | **Consistent** |

---

## 3. Read-Only Live Audit (`measured`, 2026-12-02)

- **Unit / Kernel:** `mb007` (`SM-G975F`, `beyond2lte`),
  `Linux 7.2.0-rc2-g4b1096ac3a6a #36 SMP PREEMPT` (unpatched mainline charger
  driver).
- **Method:** 30 read-only sysfs samples at 20 s interval (`2026-12-02
  13:27:31–13:37:13 UTC`, ~9 min 42 s) over
  `/sys/class/power_supply/{max170xx_battery,max77705-charger}/` plus one
  `upower -d` capture. Raw CSV saved locally in `/tmp/` (not committed).
- **Attachment:** USB cable continuously connected (`online=1`), no
  plug/unplug, battery already near full (`99 %`).

### 3.1 30-Sample Summary (`measured`)

| Supply / Attribute | Min | Max | Mean / Distribution | Notes |
|---|---:|---:|---|---|
| `max77705-charger/online` | `1` | `1` | `1` (30/30) | Stable |
| `max77705-charger/status` | `Full` | `Full` | `Full` (30/30) | Charger terminated (`CHG_DTLS` = EOC/Done) |
| `max77705-charger/charge_type` | `N/A` | `N/A` | `N/A` (30/30) | Expected when `status=Full` |
| `max77705-charger/constant_charge_current` | `1800000 µA` | `1800000 µA` | `1800000 µA` (30/30) | Hardware/bootloader residue; DT `2850000 µA` ignored |
| `max77705-charger/input_current_limit` | `1800000 µA` | `1800000 µA` | `1800000 µA` (30/30) | Untouched by driver |
| `max77705-charger/constant_charge_voltage` | `4350000 µV` | `4350000 µV` | `4350000 µV` (30/30) | Matches DT `voltage-max-design-microvolt` |
| `max170xx_battery/status` | — | — | `15× Charging`, `15× Discharging` | **17 transitions in 29 intervals (58.6 % flip rate)** |
| `max170xx_battery/current_now` | `-11250 µA` | `+6250 µA` | mean `-83.3 µA`, median `0.0 µA` | Zero-crossing noise drives status flapping |
| `max170xx_battery/current_avg` | `+312 µA` | `+1875 µA` | mean `+874.8 µA`, median `+937 µA` | Strictly positive across all 30/30 samples |
| `max170xx_battery/voltage_now` | `4336406 µV` | `4339062 µV` | mean `4337869 µV` (`4.338 V`) | Stable near float ceiling |
| `max170xx_battery/capacity` | `99 %` | `99 %` | `99 %` (30/30) | `charge_now=3898000 µAh`, `charge_full=3930000 µAh` |
| `max170xx_battery/temp` | `295` (`29.5 °C`) | `295` (`29.5 °C`) | `29.5 °C` (30/30) | `health=Good` |

### 3.2 `upower -d` Snapshot (`measured`, `2026-12-02 13:27:31 UTC`, redacted)

- `battery_max170xx_battery`: `present: yes`, `state: charging`,
  `percentage: 99%`, `voltage: 4.33781 V`, `temperature: 29.5 °C`,
  `energy: 13.0583 Wh / 13.1655 Wh` (`energy-full-design: 13.2593 Wh`,
  `capacity: 99.29%`), `energy-rate: 0.0240764 W`, **`time to full: 4.5 hours`**.
- UPower `History (rate)` directly reflects the flapping: `0.003–0.035 W`
  alternating `charging`/`discharging` on 5 s ticks.
- `line_power_max77705_charger`: `online: yes`; daemon `on-battery: no`.

### 3.3 Why `max170xx_battery/status` Flaps (`in-tree` + `measured`)

In `drivers/power/supply/max17042_battery.c:131-191` (`max17042_get_status()`):

1. `power_supply_am_i_supplied()` returns `1` (`max77705-charger/online = 1`).
2. End-of-charge full check compares raw registers:
   `(charge_full - charge_now) <= MAX17042_FULL_THRESHOLD` (`10`, i.e., `10 mAh`
   at `5 mΩ` sense resistor). On `mb007`, `FullCAP - RepCap = 3930 - 3898 = 32`
   (`> 10`), so the full check does **not** trigger even though
   `max77705-charger` already terminated charging (`status = Full`).
3. Execution falls through to instantaneous `MAX17042_Current`:
   `if (current_now > 0) *status = CHARGING; else *status = DISCHARGING;`.
   With charging terminated, `current_now` oscillates across `0 µA`
   (`-11.25 mA .. +6.25 mA`, 5 samples exactly `0 µA`), causing 17
   `Charging`/`Discharging` flips in 29 intervals and making UPower report a
   spurious multi-hour `time to full` from `~0.024 W` noise.

Because `max17042_battery.c` is a shared generic fuel-gauge driver and live
plug/unplug testing is not possible in this read-only window, `max17042_battery.c`
is intentionally left unmodified in this PR; a follow-up patch (e.g., querying
supplier `STATUS == FULL` or using `AvgCurrent` with a deadband) should be
verified together with physical plug/unplug testing.

---

## 4. Proposed Minimal Fix & Verification (`in-tree`)

### 4.1 Patch Summary

No device-tree edit is needed (`exynos9820-beyond2lte.dts` already sets
`constant-charge-current-max-microamp = <2850000>`, matching stock).

- `include/linux/power/max77705_charger.h`:
  - Add `MAX77705_CURRENT_CHG_MAX` (`3150000` µA = `0x3f × 50 mA`, the true
    6-bit ceiling of `MAX77705_CHG_CC_LIM`).
- `drivers/power/supply/max77705_charger.c`:
  - Add `max77705_set_charge_current()` (clamps to `[100000, 3150000]` µA,
    writes `val / 50000` to `MAX77705_CHG_CC_LIM`) and
    `max77705_set_input_current()` (clamps to `[100000, 3200000]` µA, writes
    `val / 25000 - 1` to `MAX77705_CHG_CHGIN_LIM`, fixing the `+25 mA`
    off-by-one and 7-bit overflow at `3.2 A`).
  - In `max77705_charger_initialize()`:
    - Program `MAX77705_CHG_CC_LIM` from `info->constant_charge_current_max_ua`
      when `> 0` (`2850000 µA` → code `0x39` on `beyond2lte`; `2350000 µA` →
      code `0x2f` on `beyond1lte`); leave unchanged if omitted in DT.
    - Prefer `info->constant_charge_voltage_max_uv` when `> 0`, falling back to
      `info->voltage_max_design_uv` (`4350000 µV` on `beyond2lte`) and `4.2 V`,
      checking error returns.
  - Leave `MAX77705_CHG_CHGIN_LIM`, `MAX77705_OTG_ILIM`, charger
    enable/disable, and reset behavior untouched.

### 4.2 Checks

- `git diff --check`: **PASS**
- `scripts/checkpatch.pl --no-tree --no-signoff`: **0 errors, 0 warnings**
- Single-object compile check (`drivers/power/supply/max77705_charger.o`,
  `ARCH=arm64 LLVM=-21 W=1`): **PASS (0 warnings, 0 errors)**
- Full kernel image build & on-device boot test: **not built / not boot-tested**
  in this window (read-only audit; return reboot scheduled at 15:55 UTC).

---

## 5. Live Boot Verification (`mb007`, 2026-12-04, `7.2.0-rc2-g90e3918d1835`) [`measured`]

Verified on one-shot boot `7.2.0-rc2-g90e3918d1835` (`#10 SMP PREEMPT Fri Dec 4 17:10:16 UTC 2026`, branch `issue-12-fg-status-fix`, commit `90e3918d1`, carrying PR #156 `65c7db5cb` + the `max17042_get_status()` supplier-`FULL` check and `max77705_get_status()` `POWER_SUPPLY_STATUS_NOT_CHARGING` fix):

1. **Boot-verified DT charge limits (`max77705-charger`):**
   - `constant_charge_current = 2850000` µA (matches `exynos9820-beyond2lte.dts` `2850000 µA` and stock `2850 mA`; also confirmed on prior boot `7.2.0-rc2-g5052f4f2bc7c`), `constant_charge_voltage = 4350000` µV, `input_current_limit = 1800000` µA, `online = 1`, `status = Full`, `health = Good`.
2. **60 s near-full status stability (`17:15:57–17:16:58 UTC`, 31 samples @ 2 s):**
   - `max170xx_battery/status`: **`Full` 31/31** (`0` transitions, eliminating the prior 17/29 `Charging`/`Discharging` flapping) even as `current_now` crossed zero between `-17187 µA` and `+20312 µA` (`charge_now = 3919000 µAh`, `charge_full = 3825000–3859000 µAh`, `voltage_now = 4333593–4336718 µV`, `capacity = 99 %`, `temp = 29.5 °C`).
   - `max77705-charger/status`: **`Full` 31/31**.
   - `upower -d`: `state: fully-charged`, `percentage: 99%`, `energy-rate: 0.030–0.071 W`, `icon-name: 'battery-full-charged-symbolic'` (spurious multi-hour `time to full` gone).
3. **`input_current_limit` sysfs write/readback (`max77705_set_input_current()`):**
   - Single-step test `1800000 -> 1775000 -> 1800000`: exact readback `1775000` and `1800000` (verifies `(val / 25000) - 1` register encoding).
   - Brief 4 s limit test `1800000 -> 100000 -> 1800000`: exact readback `100000` (`current_now` shifted to `-353437..-425000 µA`, `voltage_now` `4.334 -> 4.261 V`), restored cleanly to `1800000` (`voltage_now` recovered to `4.334 V`). Note: while `VBUS` remained online above the charger IC's recharge threshold, `max77705-charger/status` stayed `Full`.
4. **System health on `7.2.0-rc2-g90e3918d1835`:** `0` Oops/BUG/WARNING, `wlan0` UP, `s10-bt-health` `exit_code=0`, `s10-g3d-render 2` `68.9 fps`, `/dev/video0..2`, `/dev/rtc0`, `/dev/dri/card0..1`, `renderD128` all present.

---

## 6. Remaining Human-Blocked Items (Issue #12)

1. **Physical USB cable plug/unplug transitions:** Measure `online`, `status`, `current_now`, `input_current_limit`, and `upower -d` across physical unplug/replug (unplugging kills USB-SSH unless performed by a person or over WLAN).
2. **Discharged-battery (`< 80 %` SOC) charging curve:** Verify sustained `2850 mA` / supply-limited CC charging on a discharged battery.
3. **Hardware `CHG_EN = 0` readback:** `max77705_get_status()` `!chg_en -> POWER_SUPPLY_STATUS_NOT_CHARGING` fix is verified by inspection (`CHG_EN` is not exposed as a writable sysfs property).

---

## 7. Live Boot Verification of Health & Regmap Error-Handling Fix (`mb007`, 2026-12-05, `7.2.0-rc2-gd0f1fa2c373d`) [`measured`]

Verified on one-shot boot `7.2.0-rc2-gd0f1fa2c373d` (`#51 SMP PREEMPT Sat Dec 5 16:34:58 UTC 2026`, branch `issue-12-charger-health-fix`, commit `d0f1fa2c3`) carrying the `max77705_charger.c` fixes for `MAX77705_BATTERY_PREQUALIFICATION` (`*value = POWER_SUPPLY_HEALTH_GOOD`), OVP reporting in `max77705_get_health()` regardless of `is_online`, `POWER_SUPPLY_HEALTH_UNKNOWN` default in `max77705_get_vbus_state()`, and `regmap_read()` / `regmap_field_read()` error propagation across all property getters:

1. **Sysfs & UPower readback (`max77705-charger` / `max170xx_battery`):**
   - `max77705-charger`: `health = Good`, `status = Charging`, `online = 1`, `present = 1`, `charge_type = Fast`, `constant_charge_current = 2850000` µA, `constant_charge_voltage = 4350000` µV, `input_current_limit = 1650000` µA, `voltage_max_design = 4350000` µV.
   - `max170xx_battery`: `health = Good`, `status = Charging`, `present = 1`, `capacity = 95` %, `current_now = 332187` µA, `voltage_now = 4337031` µV, `charge_now = 3694000` µAh, `charge_full = 3930000` µAh.
   - `upower -d`: `line_power_max77705_usbc` `online: yes`; `battery_max170xx_battery` `state: charging`, `percentage: 95%`, `voltage: 4.33797 V`, `energy-rate: 1.06676 W`, `time to full: 44.8 minutes`, `temperature: 29.5 degrees C`.
2. **`input_current_limit` write/restore & 30 s stability:**
   - `input_current_limit` write/restore (`1650000 -> 1625000 -> 1650000` µA) read back exact `1625000` and `1650000` µA.
   - 30 s sampling (`15` samples @ `2 s`): `max77705-charger/health = Good` (`15/15`), `max77705-charger/status = Charging` (`15/15`), `max170xx_battery/status = Charging` (`15/15`), `current_now` `293750..356875` µA.
3. **Companion subsystems & kernel health on `7.2.0-rc2-gd0f1fa2c373d`:**
   - `0` Oops / `0` BUG / `0` WARNING / `0` unbalanced regulator warnings in `dmesg`, `/sys/fs/pstore` empty, `tainted = 4100` (`[S] + [O]`).
   - `cma: Reserved 192 MiB at 0x00000000d4000000`, `s3c2410-wdt` armed at `0.113085 s` and handed off to `systemd` (`/sys/class/watchdog/watchdog0/state = active`, `timeout = 60`), `wlan0` UP, `/usr/local/sbin/s10-bt-health` `exit_code=0`, `mb007-audio-route.service` `status=0/SUCCESS`, `s10-g3d-render 3` `68.5 fps` (`rc=0`), `./tools/s10-mfc/s10-mfc-test` `12/12` H.264/HEVC pipelines `rc=0`.
