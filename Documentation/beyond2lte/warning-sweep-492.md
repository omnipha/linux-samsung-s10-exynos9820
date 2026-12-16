# `beyond2lte`: Per-Boot Warning Sweep (Issue #492)

Elimination of the remaining spurious per-boot warnings on Galaxy S10+
(`beyond2lte`, unit `mb007`) for
[omnipha/linux-samsung-s10-exynos9820#492](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/492).

Every statement below is either **measured** (directly observed on `mb007`) or
**in-tree** (verified in repository source).

---

## 1. Baseline (`measured`)

On baseline `7.3.8-g8a47a7cc39f2` (`boot_id=2b985dfe-b7ea-4236-987a-7ba59b80df79`,
booted `2026-12-16 08:49:54Z`, default `debian-s10.conf`), `sudo journalctl -b -p warning --no-pager | wc -l`
was `33` lines (`16` lines across the five `#492` warning groups, `5` built-in
netfilter/PF_KEY deprecation lines, `3` `systemd-journald` unclean-shutdown
lines from the prior transition, `7` justified steady-state/userspace lines,
and `2` later session/supervisor lines):

1. **`cs35l41 2-0040` / `2-0041` missing DT metadata (`6` lines/boot):**
   - `speaker_amp` (`amplifier@40`) and `receiver_amp` (`amplifier@41`) in
     [`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`](../../arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts)
     omitted `VA-supply`, `VP-supply`, and `cirrus,subsystem-id`, so
     [`sound/soc/codecs/cs35l41.c`](../../sound/soc/codecs/cs35l41.c) logged
     `supply VA not found, using dummy regulator`,
     `supply VP not found, using dummy regulator`, and
     `Subsystem ID not found` twice each (`0.667571 s`..`0.784480 s`).
2. **`s10-s2mpb02` / `s10-s2mpb03` boot-active regulators (`6` lines/boot):**
   - [`drivers/media/platform/samsung/exynos9820-camera/s10-s2mpb02.c`](../../drivers/media/platform/samsung/exynos9820-camera/s10-s2mpb02.c)
     (`s2mpb02-ldo6` `0xb0`, `s2mpb02-ldo12` `0xd8`, `s2mpb02-ldo14` `0xec`,
     `s2mpb02-ldo16` `0xd8`, `s2mpb02-ldo17` `0xde`) and
     [`drivers/media/platform/samsung/exynos9820-camera/s10-s2mpb03.c`](../../drivers/media/platform/samsung/exynos9820-camera/s10-s2mpb03.c)
     (`LDO3` `0xac`) logged `dev_warn(..., "already active at boot ...; registering anyway")`
     before skipping teardown restore and logging the initial state at `dev_info`.
   - Checked live consumers in `/sys/kernel/debug/regulator/regulator_summary`:
     `VDDIO_1.8V_VT` (`s2mpb02-ldo6`), `VDDAF_2.8V_SUB` (`s2mpb02-ldo12`,
     `14-000f-vdd`), `VDDAF_COMMON_CAM` (`s2mpb02-ldo14`, `14-000c-vdd`),
     `VDDAF_2.8V_VT` (`s2mpb02-ldo16`, `15-000c-vdd`), `VDD_GRIP_3P3`
     (`s2mpb02-ldo17`, `3-0028-vdd` `sx9330`), and `VDDIO_1.8V_CAM`
     (`s2mpb03-ldo3`, `14-000f-vddio` & `14-000c-vddio` `ak7374` VCMs). These
     rails are legitimately left active across warm reboots (and `ldo17`/`LDO3`
     by the bootloader).
3. **`ModemManager` duplicate `add` uevents (`2` lines/boot):**
   - [`tools/s10-modem/s10-cp-bringup.sh`](../../tools/s10-modem/s10-cp-bringup.sh)
     loaded `s10-modem-tty` (causing the kernel to emit `add` uevents for
     `ttyCP0`, `ttyCP1`, and `rmnet0`) and then unconditionally ran
     `udevadm trigger --action=add` for `ttyCP*` and `rmnet0` milliseconds
     later (`08:50:15`), hitting `mm-plugin-manager.c:1290`
     `<wrn> [plugin-manager] task 1: port context already scheduled` twice.
4. **`iio-sensor-proxy 3.7-3` `Not a switch` (`1` line/boot):**
   - Verified in upstream `iio-sensor-proxy` `3.7` (`src/iio-sensor-proxy.c` +
     `src/drv-input-proximity.c`): `find_sensors()` iterates all `iio` devices
     before `input` devices and runs `input_proximity.discover()` ->
     `input_device_is_switch()` without checking `subsystem == "input"`, logging
     `g_warning_once("Not a switch [%s]", path)` on the first `iio` device in
     sysfs order (`iio:device8`, `104f00c0.usi` `sx9330`, even though
     [`81-beyond2lte-sx9330.rules`](../../tools/s10-phosh/81-beyond2lte-sx9330.rules)
     already clears `IIO_SENSOR_PROXY_TYPE`). Fixed upstream in `iio-sensor-proxy`
     `master` by returning `FALSE` when `subsystem != "input"`.
5. **`upower 1.90.9-1` `did not recognize type Wireless` (`1` line/boot):**
   - [`drivers/power/supply/s10-mfc-charger.c`](../../drivers/power/supply/s10-mfc-charger.c)
     (`idt,p9320`) correctly registers `POWER_SUPPLY_TYPE_WIRELESS` (`"Wireless"`).
     `upower` `1.90.9` (and `upower` `master` `src/linux/up-device-supply.c`)
     only recognizes `"mains"`, `"battery"`, and `"USB"` in
     `up_device_supply_guess_type()`, logging
     `g_warning("did not recognize type %s, please report", "Wireless")` before
     `up_device_supply_coldplug()` immediately promotes it to
     `UP_DEVICE_KIND_LINE_POWER` (`line_power_wireless`) via its `online`
     attribute.
6. **Built-in deprecated netfilter/PF_KEY helpers (`5` lines/boot):**
   - `beyond2lte_defconfig` built `CONFIG_NET_KEY=y`,
     `CONFIG_NF_CONNTRACK_IRC=y`, and `CONFIG_NF_CONNTRACK_PPTP=y` into the
     kernel (all absent from upstream `arch/arm64/configs/defconfig`), causing
     `nf_conntrack_irc`, `nf_conntrack_pptp`, and `af_key.c` to log deprecation
     warnings on every boot even when unused.

---

## 2. Implementation (`in-tree`)

1. **`cs35l41` DT supplies & subsystem ID ([`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`](../../arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts)):**
   - Added `VA-supply = <&reg_dummy>;`, `VP-supply = <&reg_dummy>;`, and
     `cirrus,subsystem-id = "samsung-beyond2lte";` to `speaker_amp` and
     `receiver_amp`, matching `Documentation/devicetree/bindings/sound/cirrus,cs35l41.yaml`
     (metadata only; no mixer or playback changes).
2. **`s10-s2mpb02` / `s10-s2mpb03` boot-active log level ([`s10-s2mpb02.c`](../../drivers/media/platform/samsung/exynos9820-camera/s10-s2mpb02.c), [`s10-s2mpb03.c`](../../drivers/media/platform/samsung/exynos9820-camera/s10-s2mpb03.c)):**
   - Downgraded the `"already active at boot"` message from `dev_warn` to
     `dev_info` (`registering without teardown restore`), preserving the boot
     register snapshot in `dmesg` and leaving regulator behavior unchanged.
3. **`ModemManager` duplicate-`add` fix ([`tools/s10-modem/s10-cp-bringup.sh`](../../tools/s10-modem/s10-cp-bringup.sh)):**
   - Tracked `tty_was_loaded` and skipped `udevadm trigger --action=add` when
     `s10-cp-bringup` itself just loaded `s10-modem-tty` (re-triggering only on
     re-runs when `s10_modem_tty` was already loaded).
4. **GLib upstream-bug warning filter ([`tools/s10-debian/log-filter/`](../../tools/s10-debian/log-filter/README.md)):**
   - Added `libbeyond2lte-glib-log-filter.so` (`BEYOND2LTE_LOG_SUPPRESS=iio-not-switch`
     for `iio-sensor-proxy.service` and `upower-wireless` for `upower.service`),
     suppressing only `"Not a switch [/sys/devices/.../iio:device*/../capabilities/sw]"`
     (matching `iio:device*` only so real `input` switches still warn) and
     `"did not recognize type Wireless, please report"` (keeping
     `POWER_SUPPLY_TYPE_WIRELESS` in `s10-mfc-charger.c`).
   - Added `/usr/local/lib/@{multiarch}/libbeyond2lte-glib-log-filter.so mr,` to
     [`tools/s10-debian/apparmor/profiles/usr.libexec.iio-sensor-proxy`](../../tools/s10-debian/apparmor/profiles/usr.libexec.iio-sensor-proxy).
5. **Modular deprecated net/netfilter options ([`arch/arm64/configs/beyond2lte_defconfig`](../../arch/arm64/configs/beyond2lte_defconfig)):**
   - Changed `CONFIG_NET_KEY`, `CONFIG_NF_CONNTRACK_IRC`, and
     `CONFIG_NF_CONNTRACK_PPTP` from `=y` to `=m` (preserving on-demand
     module availability while avoiding unconditional boot warnings).

---

## 3. Verification on `mb007` (`measured`)

### 3.1 Offline tests & live userspace checks (`7.3.8-g8a47a7cc39f2`)

- `make -C tools/s10-debian/log-filter test`: `PASS` (`--baseline` emits both
  warnings; `--suppressed` drops only the two targeted messages while preserving
  real `input` `"Not a switch"` warnings, unknown non-`Wireless` types, and
  unrelated warnings).
- `make -C tools/s10-debian/apparmor test`: `5/5 OK`.
- `make -C tools/s10-modem check`: `57/57` unit tests + `py_compile` + `sh -n` OK.
- Installed `libbeyond2lte-glib-log-filter.so`, systemd drop-ins, AppArmor
  profile update (`apparmor_parser -r`), and `/usr/local/bin/s10-cp-bringup`,
  then restarted `iio-sensor-proxy.service` and `upower.service`:
  - `journalctl -u iio-sensor-proxy` since restart: `0` warnings; `net.hadess.SensorProxy`
    exposes `HasAccelerometer=true`, `HasAmbientLight=true` (`LightLevel=103.0`),
    and `HasProximity=true`.
  - `journalctl -u upower` since restart: `0` warnings; `upower -d` lists
    `/org/freedesktop/UPower/devices/line_power_wireless` (`online: no`) and
    `battery_max170xx_battery`.

### 3.2 One-shot boot verification (`debian-s10-test.conf`, `7.3.8-g0d5ad8d1314a`)

- `boot_id=8e9eee54-958d-4f4d-87e3-d966180bc720` (booted `2026-12-16 11:06:46Z`,
  one-shot `debian-s10-test.conf`, `LoaderEntryOneShot` consumed cleanly and
  `LoaderEntryDefault=debian-s10.conf` preserved):
  - `sudo journalctl -b -p warning --no-pager` dropped to `7` boot lines (`1`
    `s10_cp_boot: loading out-of-tree module taints kernel.` + `6`
    SIM/app-filter lines) with `0` hits across `cs35l41`, `already active at boot`,
    `port context already scheduled`, `Not a switch`, `did not recognize type Wireless`,
    and `nf_conntrack_irc|pptp|PFKEY`.
  - `exynos9820-g3d-pd` `entry-ok`/`first-wake`/`post-wake-entry-ok` stayed at
    `PRIORITY=6` (`info`), `debian-s10-gpu-probe` (`Mali-G76 (Panfrost)`) passed,
    `geoclue` + `s10-gnss-geoclue` + `s10-sensorhub` + `s10-gnss-gpsd` +
    `ModemManager` (`SM-G975F`) + `bluetoothd` (`s10-bt-health` `healthy`) +
    `SensorProxy` + `upower` all verified healthy with `0` failed units and
    `@DEFAULT_AUDIO_SINK@` `Volume: 0.59 [MUTED]`.

### 3.3 Fresh default boot verification (`debian-s10.conf`, `7.3.8-g0d5ad8d1314a` & `#494` follow-up)

- Promoted default `7.3.8-g0d5ad8d1314a` (`boot_id=e05e4726-e436-4a26-a253-b3314072a5f7`,
  booted `2026-12-16 11:41:45Z`) reproduced the `7`-line boot warning floor
  (`0` hits across all `#492` and `#488` patterns), leaving only the `6`
  SIM/app-filter userspace lines and `s10_cp_boot: loading out-of-tree module taints kernel.`.
- The follow-up in [s10-cp-boot-intree-494.md](s10-cp-boot-intree-494.md)
  (`7.3.8-gbb4498a8b1bd`, `boot_id=7aa895f7-0f38-4ed8-964e-d186f4e27dc7`) moved
  `s10-cp-boot` and `s10-modem-tty` in-tree, clearing `/proc/sys/kernel/tainted`
  to `0` and bringing `journalctl -b -p warning` at boot down to the `6`
  SIM/app-filter lines (`0` kernel warnings).
