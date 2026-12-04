# MAX77705 USB Type-C, USB-PD Sink, and OTG VBUS Boost on `beyond2lte` (Issue #204)

In-tree `max77705-typec` CCIC driver (`CONFIG_TYPEC_MAX77705=y`), `max77705_charger`
`usb-otg-vbus` 5 V boost regulator + AICL/CC fixes, and DT wiring for
[#204](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/204) on
Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`, unit `mb007`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Implementation Summary (`in-tree`)

- **`drivers/usb/typec/max77705-typec.c`** (`CONFIG_TYPEC_MAX77705=y`):
  - Binds to `maxim,max77705-usbc` (`typec@25`, `1-0025`, `interrupts = <3>`).
  - Registers `/sys/class/typec/port0` (`TYPEC_PORT_DRP`, `TYPEC_PORT_DRD`, USB Type-C 1.2, USB PD 3.0) and `/sys/class/typec/port0-partner`, updates USB data role via `usb_role_switch` (`&usbdrd_dwc3`), and controls VBUS sourcing via `vbus-supply` (`&max77705_otg_vbus`).
  - Exposes `/sys/class/power_supply/max77705-usbc` (`POWER_SUPPLY_TYPE_USB`, `POWER_SUPPLY_USB_TYPE_C` / `POWER_SUPPLY_USB_TYPE_PD`).
  - Negotiates fixed sink PDOs up to 9 V / 15 W (`sink-pdos` in `exynos9820-beyond2lte.dts`: `5V/3A`, `9V/2A`, `op-sink-microwatt = <15000000>`), sequencing `max77705-charger` `input_current_limit` around PD requests.
  - Uses a `WQ_FREEZABLE` workqueue plus `max77705_usbc_suspend()` / `max77705_usbc_resume()` (`DEFINE_SIMPLE_DEV_PM_OPS`) to cancel pending work on `s2idle` entry and trigger state resync on resume.
- **`drivers/power/supply/max77705_charger.c`** (`include/linux/power/max77705_charger.h`, `drivers/power/supply/Kconfig`):
  - Registers the `usb-otg-vbus` 5 V fixed regulator (`max77705_otg_desc`, `5000000` uV) and clears `MAX77705_OTG_CTRL` in `max77705_charger_disable()` and `max77705_charger_shutdown()`.
  - Replaces the `CHGIN_LIM` decrement loop in `max77705_aicl_irq()` with `power_supply_changed(chg->psy_chg)` and clears `MAX77705_DIS_AICL_MASK` in `CNFG_06` during initialization.
  - Clamps `CONSTANT_CHARGE_CURRENT` to `max77705_charge_current_max(chg)` and returns `POWER_SUPPLY_STATUS_NOT_CHARGING` when charging is disabled.
- **Device Tree** (`exynos9820-common.dtsi`, `exynos9820-beyond2lte.dts`):
  - Adds `max77705_otg_vbus: usb-otg-vbus` under `charger@69`.
  - Switches `typec@25` to `compatible = "maxim,max77705-usbc"`, removes `extcon = <&max77705_muic>` from `&usbdrd_dwc3`, and adds the `usb-c-connector` child node pointing `usb-role-switch = <&usbdrd_dwc3>`.

---

## 2. Verification on `mb007` (`7.2.0-rc2-gaf0f48ba0b29`) (`measured`)

Verified after cold-booting `7.2.0-rc2-gaf0f48ba0b29` (branch `issue-204-max77705-typec`, commit `af0f48ba0`):

1. **Driver probe & Type-C / PD / charger / regulator sysfs (boot)**:
   - `dmesg`: `max77705-usbc 1-0025: CCIC hw 0x1a fw 1A.00`
   - `/sys/class/typec/port0`:
     - `data_role`: `host [device]`
     - `power_role`: `source [sink]`
     - `power_operation_mode`: `usb_power_delivery`
     - `usb_typec_revision`: `1.2`, `usb_power_delivery_revision`: `3.0`
   - `/sys/class/typec/port0-partner`:
     - `supports_usb_power_delivery`: `yes`, `type`: `not_dfp`
   - `/sys/class/power_supply/max77705-usbc`:
     - `online`: `1`, `usb_type`: `C [PD]`, `voltage_now`: `9000000`, `current_max`: `3000000`
   - `/sys/class/power_supply/max77705-charger`:
     - `online`: `1`, `present`: `1`, `status`: `Full`, `constant_charge_current`: `2850000`, `input_current_limit`: `1650000`
   - `/sys/class/usb_role/10c00000.usb-role-switch/role`: `device`
   - `/sys/class/regulator/regulator.5` (`usb-otg-vbus`): `microvolts`: `5000000`, `state`: `disabled`, `num_users`: `0`
2. **`s2idle` suspend/resume (`sudo rtcwake -m mem -s 3`)**:
   - `rtcwake rc=0`, `/sys/power/suspend_stats/success`: `0 -> 1`, `fail`: `0`.
   - `dmesg`: clean `[   98.590251] PM: suspend entry (s2idle)` -> `[  102.916053] PM: suspend exit`, zero `Internal error`/`Oops`/`SError`/`BUG`/`WARNING`.
   - Post-resume sysfs re-verified unchanged: `port0` (`usb_power_delivery`, `host [device]`, `source [sink]`), `max77705-usbc` (`9000000` uV, `3000000` uA, `C [PD]`), `max77705-charger` (`input_current_limit`: `1650000`, `online`: `1`, `status`: `Full`), `10c00000.usb-role-switch` (`device`), `usb-otg-vbus` (`disabled`).
3. **Post-resume subsystem regressions**:
   - All 4 camera captures passed (`rc=0`): `s5k2l4-capture-onboot`, `s5k3j1-capture-onboot`, `s5k3m3-capture-onboot`, `s5k3p9-capture-onboot`.
   - G3D (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `211 frames`, `3.00s`, `70.2 fps`.
   - WLAN (`wlan0`): `UP,LOWER_UP`, `ping -c 2 1.1.1.1` `0% packet loss` (`11.271/11.568/11.866 ms`).
   - Bluetooth (`s10-bt-health`): `status=healthy`, `exit_code=0`.

## 3. Not Measured on This Run

- Physical USB-OTG peripheral attach (`usb-otg-vbus` boost enabled and `usb_role_switch` -> `host`) was not exercised because `mb007` remained attached to a USB-PD power supply throughout this remote run.
