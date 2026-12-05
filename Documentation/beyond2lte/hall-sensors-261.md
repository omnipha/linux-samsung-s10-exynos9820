# Galaxy S10+ (`beyond2lte`) Hall-Effect Cover Sensors (Issue #261)

The two Hall-effect magnetic flip-cover sensors on `beyond2lte` (`SM-G975F`) are
wired in mainline using the standard `gpio-keys` (`EV_SW`) driver rather than
Samsung's out-of-tree `hall.c` / `certify_hall.c` drivers.

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Devicetree Changes (`in-tree`)

- **`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`**:
  - Added `&pinctrl_alive` pin states:
    - `hall_irq`: `gpa3-6`, `EXYNOS_PIN_FUNC_EINT`, `EXYNOS_PIN_PULL_NONE`,
      `EXYNOS7_PIN_DRV_LV1`.
    - `certify_hall_irq`: `gpa0-2`, `EXYNOS_PIN_FUNC_EINT`,
      `EXYNOS_PIN_PULL_NONE`, `EXYNOS7_PIN_DRV_LV1`.
  - Added root node `gpio-hall-effect-sensor` (`compatible = "gpio-keys"`,
    `label = "GPIO Hall Effect Sensor"`):
    - `event-hall-effect-sensor`: `label = "Hall Effect Sensor"`,
      `gpios = <&gpa3 6 GPIO_ACTIVE_LOW>`, `linux,input-type = <EV_SW>`,
      `linux,code = <SW_LID>`, `debounce-interval = <10>`, `linux,can-disable`,
      `wakeup-source`.
    - `event-certify-hall-sensor`: `label = "Certify Hall Effect Sensor"`,
      `gpios = <&gpa0 2 GPIO_ACTIVE_LOW>`, `linux,input-type = <EV_SW>`,
      `linux,code = <SW_MACHINE_COVER>`, `debounce-interval = <10>`,
      `linux,can-disable`.

---

## 2. Verification (`mb007`, `7.2.0-rc2-gbcfc6ac19b93`) (`measured`)

Booted cleanly on `7.2.0-rc2-gbcfc6ac19b93` (`tainted = 4100`, `0` Oops/BUG/WARNING,
`/sys/fs/pstore` empty):

- **Input device registration (`/proc/bus/input/devices`, `dmesg`)**:
  - `input: GPIO Hall Effect Sensor as /devices/platform/gpio-hall-effect-sensor/input/input2`
    (`/dev/input/event2`).
  - `EV=21`, `SW=10001`.
  - `EVIOCGBIT(EV_SW) = 0x0000000000010001` (`SW_LID` bit `0` = `1`,
    `SW_MACHINE_COVER` bit `16` = `1`).
  - `EVIOCGSW = 0x0000000000000000` (`SW_LID = 0`, `SW_MACHINE_COVER = 0` with
    no cover/magnet present).
- **Interrupts (`/proc/interrupts`)**:
  - IRQ `141`: `gpa3 6 Edge Hall Effect Sensor` (`0` interrupts, `0` spurious).
  - IRQ `142`: `gpa0 2 Edge Certify Hall Effect Sensor` (`0` interrupts, `0` spurious).
- **Userspace integration (`systemd-logind`, `UPower`)**:
  - `systemd-logind`: `Watching system buttons on /dev/input/event2 (GPIO Hall Effect Sensor)`,
    `LidClosed = false`, no spurious blanking or suspend.
  - `UPower`: `LidIsPresent = true`, `LidIsClosed = false`.
- **Companion checks on the same boot**:
  - `wlan0`: `UP` (`LOWER_UP`), default gateway ping `2/2` (`0%` packet loss).
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `203` frames in
    `3.01s` (`67.5 fps`).
  - Bluetooth (`s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`,
    `exit_code=0`.
  - Camera (`s5k2l4-capture-onboot`): `2016x1512` raw capture `rc=0`
    (`6096384` bytes).
  - Display & PMIC: `card1-DSI-1` `connected`/`enabled`, `s2dos05-vdd1`
    `1600000 uV`, `s2dos05-vdd2` `1800000 uV`, `s2dos05-vdd5` `3000000 uV`.
  - IIO sensors: `max86915` (`iio:device1`) `in_intensity_ir_raw = 13904`;
    `sx9330` (`iio:device8`) `in_proximity0_raw = 0`, `in_proximity1_raw = 3325`.
  - ALSA cards: `S10` (`s10-abox`), `S10Mic` (`s10-mic`).
  - NFC & `clkout1`: `clkout1` `26000000 Hz` (`clk_enable_count = 1`, consumer
    `4-0027`); `s10-nfc-trigger.py --oneshot` hit initial cold `DEV_UP` `-110`
    (`ETIMEDOUT`), then succeeded on retry (`DEV_UP`, `START_POLL`, `rfreg`
    `success`) and `--down` (`DEV_DOWN` succeeded).
  - Watchdog: `/dev/watchdog0` (`S3C2410 Watchdog`), `state = active`,
    `timeout = 60`.

### Not Measured (Requires Physical Magnet / Flip Cover)
- Live state transition `0 -> 1 -> 0` on `SW_LID` (`gpa3-6`) and
  `SW_MACHINE_COVER` (`gpa0-2`) and corresponding IRQ counter increments.
