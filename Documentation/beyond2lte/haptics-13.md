# Galaxy S10+ (`beyond2lte`) Haptics: Magnitude Ladder & `feedbackd` Profile — Issue #13

Objective PWM/regulator measurement protocol and `feedbackd` profile for
[#13](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/13) on
Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`, unit `mb007`).

> **Scope & Guardrails**
> - **No audio:** Zero audio streams, no A2DP/HFP/SCO interaction, no `fbcli`
>   sound-triggering events.
> - **No boot/kernel/system mutation:** No reboot, no kernel build, no changes to
>   loader entries, `/boot/ubootefi.var`, initramfs, DTB, live udev rules, or
>   installed `/usr/share/feedbackd/themes/`.
> - **No pinctrl/gpio debugfs reads** and **no device identifiers, firmware
>   blobs, or credentials**.

---

## 1. Environment & Hardware Path

- **Unit / Kernel (gemessen):** `mb007` (`SM-G975F`, `beyond2lte`),
  `Linux 7.2.0-rc2-g38b0e16cdc9c #34 SMP PREEMPT` (2026-12-02 UTC).
- **Input device (gemessen):** `/dev/input/event0` (`max77693-haptic`,
  `EV_FF` / `FF_RUMBLE`, `EVIOCGEFFECTS = 16`, udev `FEEDBACKD_TYPE=vibra` via
  `/usr/lib/udev/rules.d/72-feedbackd.rules`, stable by-path symlink
  `/dev/input/by-path/platform-15d60000.i2c-platform-max77705-haptic-event`).
- **Userspace daemon (gemessen):** `feedbackd-0.8.10-r0` (`/usr/libexec/feedbackd`)
  running in the Phosh session with `/dev/input/event0` open (`fd 5`), DT
  compatible `samsung,beyond2lte` (falling back to `default.json` because no
  `samsung,beyond2lte.json` is installed yet).
- **Regulator (gemessen):** `/sys/class/regulator/regulator.2` (`haptic`,
  `gpio-regulator` on `gpg1-7` in `exynos9820-common.dtsi:203-214`):
  `state = enabled`, `microvolts = 1800000` (held enabled while `event0` is open
  via `max77693_haptic_open()`).
- **PWM channel (gemessen + tree inspection):** `10510000.pwm` (`pwmchip0`),
  channel `pwm-1` (`pwms = <&pwm 1 48828 0>` in `exynos9820-common.dtsi:316`),
  exclusively requested by kernel consumer `haptic`.
  - `/sys/class/pwm/pwmchip0/pwm1/` is not present in sysfs because channel 1 is
    owned by the kernel consumer (exporting would return `-EBUSY`).
  - `/sys/kernel/debug/pwm` (read-only PWM debugfs, no pinctrl/gpio debugfs)
    exposes the live `requested configuration` (`enabled`/`disabled`,
    `duty_cycle/48828 ns`, `normal polarity`). `actual configuration` reports
    `-EOPNOTSUPP` because `pwm-samsung` does not implement `.get_state()`.

---

## 2. Driver Duty-Cycle Path & `FF_GAIN = 0xc000` (Tree Inspection + Binary Check)

1. `feedbackd-0.8.10` initializes the vibra `evdev` node with **75 % master
   gain** (`FF_GAIN = 0xc000`, verified via binary string
   `"Setting master gain to 75%%"` in `/usr/libexec/feedbackd`).
2. `drivers/input/ff-memless.c:270` scales `FF_RUMBLE` `strong_magnitude` by
   the active `FF_GAIN`:
   ```c
   effective_magnitude = (u32)strong_magnitude * gain / 0xffff;
   ```
3. `drivers/input/misc/max77693-haptic.c:75,177,258-261` converts
   `effective_magnitude` into an external-PWM LRA duty cycle centered around
   50 % (`period / 2 = 24414 ns` = zero drive, `48828 ns` = 100 % drive,
   `MAX77693_HAPTIC_PWM_DIVISOR_128` -> `20.48 kHz / 128 = 160 Hz` LRA drive):
   ```c
   pwm_duty   = ((u64)period * effective_magnitude) >> 16;
   duty_cycle = (period + pwm_duty) / 2;
   ```

At `gain = 0xc000` (75 %), `0xffff` maps to `duty_cycle = 42724 ns`
(`87.50 %`), reproducing the `42724/48828 ns` value originally recorded on
2026-11-13 in Issue #13 to the exact nanosecond.

---

## 3. Magnitude-Ladder Measurement Protocol (2026-12-02)

Procedure: for each of the 6 magnitudes (`0x1000`, `0x2000`, `0x4000`,
`0x8000`, `0xc000`, `0xffff`), 3 consecutive runs of 400 ms `FF_RUMBLE` were
uploaded via `EVIOCSFF` on `/dev/input/event0`, started via `EV_FF` write,
sampled at `t ≈ 150 ms` and `t ≈ 272 ms` (mid-effect) and `t ≈ 554 ms`
(post-effect) from `/sys/kernel/debug/pwm`, `/sys/class/regulator/regulator.2/`,
and `/proc/interrupts` (`15d60000.i2c`, IRQ 99), and erased via `EVIOCRMFF`.

| Magnitude (`strong_magnitude`) | `duty_cycle` [ns] (Mittelwert ± Spanne, n=3) | `period` [ns] | Duty-Ratio | Δ über 50 %-Mitte (`24414 ns`) | PWM-Status (aktiv / danach) | Regulator `haptic` | `EVIOCSFF` / `EVIOCRMFF` rc | Bewertung |
|---|---:|---:|---:|---:|---|---|---|---|
| `0x1000` (`4096`) | `25558 ± 0` | `48828` | `52.34 %` | `+1144 ns` | `enabled` / `disabled` | `enabled`, `1800000 µV` | `0` / `0` | **gemessen** |
| `0x2000` (`8192`) | `26702 ± 0` | `48828` | `54.69 %` | `+2288 ns` | `enabled` / `disabled` | `enabled`, `1800000 µV` | `0` / `0` | **gemessen** |
| `0x4000` (`16384`) | `28991 ± 0` | `48828` | `59.37 %` | `+4577 ns` | `enabled` / `disabled` | `enabled`, `1800000 µV` | `0` / `0` | **gemessen** |
| `0x8000` (`32768`) | `33569 ± 0` | `48828` | `68.75 %` | `+9155 ns` | `enabled` / `disabled` | `enabled`, `1800000 µV` | `0` / `0` | **gemessen** |
| `0xc000` (`49152`) | `38146 ± 0` | `48828` | `78.12 %` | `+13732 ns` | `enabled` / `disabled` | `enabled`, `1800000 µV` | `0` / `0` | **gemessen** |
| `0xffff` (`65535`) | `42724 ± 0` | `48828` | `87.50 %` | `+18310 ns` | `enabled` / `disabled` | `enabled`, `1800000 µV` | `0` / `0` | **gemessen** |

### Additional Runtime Observations (gemessen)

- **Monotonicity & linearity:** Strictly monotonic and linear across all 6
  steps (`+1144 / +2289 / +4578 / +4577 / +4578 ns`), `0 ns` span across all 3
  runs per magnitude, and exact 0 ns residual against `expected_duty_ns(mag, 48828, 0xc000)`.
- **Enable / disable transitions:** All 18/18 runs showed `enabled` at both
  mid-effect samples (`~150 ms` and `~272 ms`) and cleanly returned to
  `disabled` by `~554 ms`.
- **MAX77705 I2C bus activity (`15d60000.i2c`, IRQ 99):** Every run showed at
  least `+3` IRQs on enable and `+6` IRQs total across enable + disable
  (`MCONFIG` register writes via `max77693_haptic_configure()`).
- **Kernel log (`dmesg`):** `0` new haptic/PWM/I2C warnings or errors across all
  18 runs.

---

## 4. `feedbackd` Profile (`tools/s10-haptics/`)

Added in [`tools/s10-haptics/`](../../tools/s10-haptics/):

- [`10-beyond2lte-haptic.conf`](../../tools/s10-haptics/10-beyond2lte-haptic.conf):
  Profile parameters (`FEEDBACKD_COMPATIBLE="samsung,beyond2lte"`,
  `/dev/input/event0`, `max77693-haptic`, `FF_GAIN=0xc000`, and the 4-tier
  magnitude ladder grounded in Section 3).
- [`samsung,beyond2lte.json`](../../tools/s10-haptics/samsung,beyond2lte.json):
  Native `feedbackd` 0.8.x device theme inheriting `default` (`full` audio and
  `silent` LED profiles untouched) and setting `quiet` haptic events:
  - Button/key clicks (`button-pressed`, `key-pressed`, `15 ms`): `0.25`
    (`0x4000`, measured `28991/48828 ns`, `59.37 %` duty; replaces `default.json`'s
    very short `0.2` / `7 ms`).
  - Notifications & terminal bell (`notification-new-generic`,
    `message-new-instant`, `bell-terminal`, `timeout-completed`): `0.50`
    (`0x8000`, measured `33569/48828 ns`, `68.75 %` duty).
  - Calls / alarms / demo (`phone-incoming-call`, `alarm-clock-elapsed`,
    `theme-demo`): `0.75` (`0xc000`, measured `38146/48828 ns`, `78.12 %` duty).
  - Emergency cellbroadcast (`message-new-cellbroadcast`): `1.00` (`0xffff`,
    measured `42724/48828 ns`, `87.50 %` duty).
- [`s10-haptic-measure.py`](../../tools/s10-haptics/s10-haptic-measure.py) &
  [`s10-haptic-check.sh`](../../tools/s10-haptics/s10-haptic-check.sh):
  Measurement runner and read-only validation hook.
- [`README.md`](../../tools/s10-haptics/README.md): Manual install path and
  documented (non-installed) udev symlink option if the `eventN` index ever
  changes.

### Validation (gemessen, 2026-12-02)

- `sh -n tools/s10-haptics/10-beyond2lte-haptic.conf`: **PASS**
- `sh -n tools/s10-haptics/s10-haptic-check.sh`: **PASS**
- `python3 -m py_compile tools/s10-haptics/s10-haptic-measure.py`: **PASS**
- `python3 tools/s10-haptics/s10-haptic-measure.py --self-test`: **`SELF_TEST_OK`**
- `fbd-theme-validate --compatible samsung,beyond2lte tools/s10-haptics/samsung,beyond2lte.json`:
  **`Validation successful.`** (validated against `/usr/share/feedbackd/themes/default.json` without installing live)
- `tools/s10-haptics/s10-haptic-check.sh`:
  **`HAPTIC_PROFILE_CHECK_OK (samsung,beyond2lte click=0x4000/0.25)`**

---

## 5. Live `feedbackd` `$device` Theme Selection & Event Duties (`#520`, `7.3.8-g5b658a70cfdc`)

Measured on `mb007` (`7.3.8-g5b658a70cfdc`, `boot_id=88404296-2a90-45c2-9c92-4d36b7c65447`,
Debian trixie, `feedbackd 0.8.2-1`):

- **Correct selection (`org.sigxcpu.feedbackd theme == 'default'`):**
  - Alongside `profile='quiet'` and `prefer-flash=false` from
    [`90_beyond2lte_feedbackd.gschema.override`](../../tools/s10-debian/kiosk-session/90_beyond2lte_feedbackd.gschema.override),
    keeping `theme='default'` enables `feedbackd`'s `gm_device_tree_get_compatibles()`
    (`samsung,beyond2lte`) lookup and `$device` expansion (`"name": "$device"`,
    `"parent-name": "default"`), automatically loading
    `/usr/share/feedbackd/themes/samsung,beyond2lte.json` (byte-identical to
    [`tools/s10-haptics/samsung,beyond2lte.json`](../../tools/s10-haptics/samsung,beyond2lte.json))
    over `/usr/share/feedbackd/themes/default.json`.
  - `G_MESSAGES_DEBUG=all /usr/libexec/feedbackd` confirms:
    `fbd-theme-expander-INFO: Loading theme file at '/usr/share/feedbackd/themes/samsung,beyond2lte.json'`
    and `Loading themefile for compatible 'samsung,beyond2lte' at: /usr/share/feedbackd/themes/samsung,beyond2lte.json`.
- **Why explicit `theme='samsung,beyond2lte'` breaks selection (measured `CRITICAL`):**
  - Setting `org.sigxcpu.feedbackd theme` to `'samsung,beyond2lte'` causes
    `feedbackd` to look for a named theme `"samsung,beyond2lte"` instead of
    expanding `"$device"`, emitting:
    `fbd-theme-expander-CRITICAL **: Theme 'samsung,beyond2lte' not found, falling back to default theme`
    (observed on `2026-12-17` at `21:16:30Z`, `21:20:35Z`, and `21:29:17Z`),
    skipping `samsung,beyond2lte.json`, and loading only `default.json`.
- **Live `/sys/kernel/debug/pwm` (`pwm-1 (haptic)`) per `fbcli` event (`theme='default'`, `profile='quiet'`):**

  | `fbcli -E <event>` | Theme magnitude | Measured `pwm-1` active | Post-event state |
  |---|---:|---|---|
  | `button-pressed` | `0.25` | `enabled, 28991/48828 ns` | `disabled, 28991/48828 ns` |
  | `key-pressed` | `0.25` | `enabled, 28991/48828 ns` | `disabled, 28991/48828 ns` |
  | `window-close` | `0.25` | `enabled, 28991/48828 ns` | `disabled, 28991/48828 ns` |
  | `notification-new-generic` | `0.50` | `enabled, 33568/48828 ns` | `disabled, 33568/48828 ns` |
  | `phone-incoming-call` | `0.75` | `enabled` ramping to `38146/48828 ns` | `disabled, 38146/48828 ns` |

  (`notification-new-generic` yields `33568 ns` because `fbd-dev-vibra` maps
  `0.50` via `int(0.50 * 0xffff) = 32767` rather than `0x8000 = 32768`;
  under `default.json` without `samsung,beyond2lte.json`, `notification-new-generic`
  would be `0.25` / `28991 ns` and `phone-incoming-call` would be `0.50` /
  `33568 ns`.)
- **Automated validation (`make -C tools/s10-haptics check`):**
  - `test-haptic-selection.py` (`4/4` OK), `s10-haptic-measure.py --self-test`
    (`SELF_TEST_OK`), and `s10-haptic-check.sh` (`HAPTIC_PROFILE_CHECK_OK`)
    verify `"name": "$device"`, `"parent-name": "default"`, `theme='default'`
    (rejecting `'samsung,beyond2lte'`), byte-identical installed theme JSON, and
    the `28991`/`33568`/`38146` ns duty calculations.

---

## 6. Not Measured / Open Items (Issue #13 Remains Open)

- **Owner hand check (`#13`):** Subjective confirmation by hand that the
  magnitude steps (`0x4000` vs `0x8000` vs `0xffff`) are clearly
  distinguishable on the chassis and subjective haptic feel in `deck`/`rudder`.
- **Audio output:** Sound cues remain muted (`@DEFAULT_AUDIO_SINK@`
  `Volume: 0.59 [MUTED]`).
