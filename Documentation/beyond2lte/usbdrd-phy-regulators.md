# Galaxy S10+ (`beyond2lte`) USBDRD PHY Regulator Cleanup & `CS47L93` `MICBIAS` `ext-cap` DT Fix

This note documents two fixes on branch `feature/usbdrd-phy-no-vbus-and-micbias-cap` (`59269c4b53e4`), verified on `mb007` running `7.2.0-rc2-g59269c4b53e4`:

1. **Drop spurious `vbus` / `vbus-boost` dummy supplies on `exynos9820_usbdrd_phy` (`10b00000.phy`)**: set `.regulator_names = NULL` and `.n_regulators = 0` on `exynos9820_usbdrd_phy` and guard `n_regulators > 0` in `exynos5_usbdrd_phy_probe()`, `exynos9820_usbdrd_phy_init()`, and `exynos9820_usbdrd_phy_exit()`. On Exynos 9820, the USB PHY rails (`vdd10_usb` / `vdd33_usb`) live on `dwc3-exynos` (`10c00000.usb`), while OTG VBUS is provided by `usb-otg-vbus` (`max77705_otg_vbus`, consumer `1-0025-vbus`).
2. **Fix `cirrus,ext-cap` DT boolean syntax on `CS47L93` `MICBIAS1` / `MICBIAS2`**: changed `cirrus,ext-cap = <1>;` to valueless `cirrus,ext-cap;` in `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`.

Every statement below is tagged by evidence class: **measured** (directly observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Changes (`in-tree`)

- **`drivers/phy/samsung/phy-exynos5-usbdrd.c`**:
  - Set `.regulator_names = NULL, .n_regulators = 0` on `exynos9820_usbdrd_phy`.
  - Guarded `regulator_bulk_get()`, `regulator_bulk_enable()`, and `regulator_bulk_disable()` with `n_regulators > 0` in `exynos5_usbdrd_phy_probe()`, `exynos9820_usbdrd_phy_init()`, and `exynos9820_usbdrd_phy_exit()`.
- **`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`**:
  - Changed `cirrus,ext-cap = <1>;` to `cirrus,ext-cap;` under `MICBIAS1` and `MICBIAS2`.

---

## 2. Verification (`mb007`, `7.2.0-rc2-g59269c4b53e4`) (`measured`)

Booted cleanly on `7.2.0-rc2-g59269c4b53e4` (`0` Oops/BUG/WARNING/Call trace/panic lines in `journalctl -k -b 0`, `/sys/fs/pstore` empty, `systemctl --failed --no-pager` `0 loaded units listed`, `tainted` `4100`):

- **Zero dummy `vbus` / `cirrus,ext-cap` warnings & clean regulator tree**:
  - `journalctl -k -b 0` has **0** `10b00000.phy: supply vbus` / `vbus-boost` lines and **0** `cirrus,ext-cap` value warnings.
  - `/sys/kernel/debug/regulator/regulator_summary` has **0** `10b00000.phy-vbus` or `10b00000.phy-vbus-boost` consumers on `regulator-dummy`, while `vdd10_usb` (`850 mV`, `1` open consumer), `vdd18_usb` (`1800 mV`), `vdd33_usb` (`3000 mV`, `1` open consumer), and `usb-otg-vbus` (`5000 mV`, `1-0025-vbus`) remain wired.
- **USB, Type-C, `madera-extcon`, and capture**:
  - `10c00000.usb` bound to `dwc3`, `10b00000.phy` bound to `exynos5_usb3drd_phy`, `/sys/class/udc/10c00000.usb` present, `usb0` interface present.
  - `max77705-usbc`: `POWER_SUPPLY_ONLINE=1`, `POWER_SUPPLY_USB_TYPE=C [PD]`, `POWER_SUPPLY_VOLTAGE_NOW=9000000`, `POWER_SUPPLY_CURRENT_MAX=3000000`; `typec/port0`: `usb_power_delivery`, `host [device]`, `source [sink]`.
  - `extcon0` (`madera-extcon`): `MECHANICAL=0`, `MICROPHONE=0`, `HEADPHONE=0`; `spi2.0` `runtime_status` = `suspended`; `/proc/interrupts`: `0` `HPDET` / `0` `MICDET` spurious interrupts.
  - `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1` captured `192044` bytes cleanly (capture-only; no audio output).
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, gateway ping `2/2` (`0%` packet loss, avg `3.111 ms`).
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `206` frames in `3.02s` (`68.2 fps`); `G3D` and `MFC` power domains `off-0` at idle.
  - MFC (`tools/s10-mfc/s10-mfc-test`): all 6 H.264/HEVC encode+decode pipelines (`128x128`, `1920x1080`, `3840x2160`) passed.
  - `s2mps20` hwmon (`hwmon3`): `curr1_input=531`, `curr2_input=172`, `curr3_input=47`, `power1_input=313476`, `power2_input=197656`, `power3_input=35156`.
  - Bluetooth (`/usr/local/sbin/s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`.
  - Camera (`s5k2l4-capture`): `4032x3024` `BA10` capture succeeded (`24385536` bytes, `frame_min_10bit=0`, `frame_max_10bit=410`, `frame_mean_10bit=64.145`).
  - NFC (`tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded on `nfc0`.
  - `watchdog0` (`active`, `timeout=60`), C2 `cpuidle/state1/usage` active across all 8 cores (`4790..18408`), `12/12` thermal zones reporting (`29.5..49.0 °C`), and `s10-cp-bringup.service` `active (exited)`.
