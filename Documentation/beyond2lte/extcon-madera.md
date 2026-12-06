# Galaxy S10+ (`beyond2lte`) Madera 3.5 mm Jack Detection (`extcon-madera`)

This note documents the Cirrus Logic `CS47L93` (`madera-extcon`) 3.5 mm jack detection driver integration, AoD preservation across runtime resume, and `HPDET` IRQ gating verified on `mb007` running `7.2.0-rc2-g1d92cfc9601e`.

Every statement below is tagged by evidence class: **measured** (directly observed on `mb007`), **in-tree** (verified in repository source), or **unmeasured** (not tested).

---

## 1. Changes (`in-tree`)

- **`drivers/extcon/extcon-madera.c`, `drivers/extcon/extcon-madera.h`, `drivers/extcon/Kconfig`, `drivers/extcon/Makefile`, `arch/arm64/configs/beyond2lte_defconfig`**:
  - Added the `extcon-madera` driver (`CONFIG_EXTCON_MADERA=y`) and `CS47L93` `cirrus,accdet` / `cirrus,gpsw` / `micvdd` / `MICBIAS1..2` DT wiring in `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`.
  - Mapped `MADERA_IRQ_HPDET` via `madera_get_irq_mapping()` and requested it with `IRQF_ONESHOT | IRQF_NO_AUTOEN` in `madera_extcon_probe()`, clearing `MADERA_HPDET_EINT1` and enabling `info->hpdet_irq` in `madera_hpdet_start()` and disabling it in `madera_hpdet_stop()`.
- **`drivers/mfd/madera-core.c`, `include/linux/mfd/madera/core.h`**:
  - Added `madera_keep_aod_on_resume()` (`madera->type == CS47L93`) to skip hard/soft reset during `madera_runtime_resume()` so AoD (`JD1`/`JD2`/`MICD_CLAMP`) state is preserved.
  - Registered `dcvdd_notifier` (`madera_dcvdd_notify()`, 20 ms `msleep` on `REGULATOR_EVENT_DISABLE`) for `CS47L93` so `DCVDD` decays below POR before an immediate runtime resume.

---

## 2. Verification (`mb007`, `7.2.0-rc2-g1d92cfc9601e`) (`measured`)

Booted cleanly on `7.2.0-rc2-g1d92cfc9601e` (`0` Oops/BUG/WARNING/Call trace lines in `journalctl -k -b 0`, `/sys/fs/pstore` empty, `systemctl --failed --no-pager` `0 loaded units listed`, `tainted` `4100`):

- **`madera-extcon` sysfs, input, and `dmesg`**:
  - `journalctl -k -b 0`: `madera spi2.0: CS47L93 silicon revision 1` and `input: Headset as .../madera-extcon/input/input2`, with **0** `Spurious HPDET IRQ`, **0** `vdd_codec_1p2` warnings, and **0** `BOOT_DONE` warnings.
  - `/sys/bus/platform/devices/madera-extcon/driver` -> `madera-extcon`; `hp1_impedance` = `2147483647`.
  - `/sys/class/extcon/extcon0/name` = `madera-extcon`, `state` = `MECHANICAL=0`, `MICROPHONE=0`, `HEADPHONE=0`.
- **Runtime PM & capture transitions (`arecord`, capture-only, no audio output)**:
  - Before capture: `spi2.0` `runtime_status` = `suspended`; `/proc/interrupts`: `madera IRQ` `3`, `MICDET` `0`, `HPDET` `0`, `JACKDET rise` `2`, `JACKDET fall` `1`.
  - Ran `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1 /tmp/mic.wav` twice with 2 s idle gaps.
  - After capture: `spi2.0` returned to `suspended`; `/proc/interrupts`: `madera IRQ` `5`, `MICDET` `0`, `HPDET` `0`, `JACKDET rise` `4`, `JACKDET fall` `3`. **0** `Spurious HPDET IRQ` and **0** `HPDET` interrupts across runtime resume.
- **Regulators and `cs47l92_16bit` regmap**:
  - `/sys/kernel/debug/regulator/regulator_summary`: `MICVDD` `3000mV` (`0` open consumers when idle), `vdd_codec_1p2` `1200mV` (`0` open consumers when idle).
  - `/sys/kernel/debug/regmap/spi2.0-cs47l92_16bit/registers`: `0218: 8064`, `0219: 81ac`, `02c6: 0218`, `02c8: 0003`, `02d3: 0003`, `1845: 0201` (bit 0 `HPDET` masked).
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, gateway ping `2/2` (`0%` loss, `2.638 ms` avg).
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `202` frames in `3.01s` (`67.1 fps`).
  - MFC (`tools/s10-mfc/s10-mfc-test`): all 6 H.264/HEVC encode+decode pipelines (`128x128`, `1920x1080`, `3840x2160`) passed.
  - Bluetooth (`/usr/local/sbin/s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`.
  - Camera (`s5k2l4-capture`): `24385536` bytes (`frame_min_10bit=0`, `frame_max_10bit=457`, `frame_mean_10bit=64.179`, `0` errors).
  - NFC (`tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded on `nfc0`.
  - `s2mps20` hwmon (`hwmon3`): `curr1_input=125`, `curr2_input=203`, `curr3_input=47`, `power1_input=66992`, `power2_input=232812`, `power3_input=35058`.
  - IIO (`max86915`, `sx9330`), USB/Type-C (`max77705-usbc` `C [PD]`, `9000000` uV / `3000000` uA), `watchdog0` (`active`, `timeout=60`), C2 `cpuidle`, `12/12` thermal zones (`29.5..59.0 °C`), and `s10-cp-bringup.service` (`active (exited)`) all healthy.

---

## 3. Unmeasured (`unmeasured`)

- Physical 3.5 mm headset / headphone plug-in and button-press test was not executed remotely (`extcon0` measured idle with `MECHANICAL=0`, `MICROPHONE=0`, `HEADPHONE=0`).
