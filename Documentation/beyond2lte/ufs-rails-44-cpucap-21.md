# Issue #44 + #21: UFS Power Rails Audit & DT Draft, `mb007-cpu-cap` Lift & `cpucl2` Thermal Load (`7.2.0-rc2-ge97e23f1b232`)

Measured on `2026-12-01` (`06:15–06:33 UTC`) on one Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`) running mainline kernel `7.2.0-rc2-ge97e23f1b232` (`#25 SMP PREEMPT Tue Dec 1 04:15:59 UTC 2026`, `origin/main` `14529cb6d`, on top of PR #109 `e97e23f1b` and PR #110 `14529cb6d`).

All work complied strictly with the session constraints:
- **No kernel/DTB build, no reboot, no `/boot` or loader edits, no audio tests, no `~/.local/bin/agy` edits.**
- Stock DTB/DTBO inspection was strictly read-only from the on-device partitions (`/dev/disk/by-partlabel/dtb` = `/dev/sda12`, `/dev/disk/by-partlabel/dtbo` = `/dev/sda13`); no stock binaries or blobs were copied into the repository.
- Everything not directly measured on hardware is explicitly marked **`not-measured`**.

---

## Part A — Issue #44: UFS Supply Measurement, Stock DT Comparison & DT Fix Draft

### A1. Live State Measured on `7.2.0-rc2-ge97e23f1b232` (Read-Only)

#### 1. `dmesg` (UFS & Regulators)

Exact lines from `dmesg | grep -i -E 'ufshcd|vdd-hba|vccq|regulator|s2mps19|s2mps20|exynos-ufs|13d60000'`:

```text
[    0.134461] exynos5_usb3drd_phy 10b00000.phy: supply vbus not found, using dummy regulator
[    0.134526] exynos5_usb3drd_phy 10b00000.phy: supply vbus-boost not found, using dummy regulator
[    0.244248] hci_uart_bcm serial0-0: supply vbat not found, using dummy regulator
[    0.247851] exynos-ufshc 13d60000.ufs: ufshcd_populate_vreg: unable to find vcc-max-microamp
[    0.252293] hci_uart_bcm serial0-0: supply vddio not found, using dummy regulator
[    0.257831] exynos-ufshc 13d60000.ufs: ufshcd_populate_vreg: unable to find vccq-max-microamp
[    0.257838] exynos-ufshc 13d60000.ufs: ufshcd_populate_vreg: unable to find vccq2-max-microamp
[    0.289318] scsi host0: ufshcd
[    0.412137] exynos-ufshc 13d60000.ufs: Power mode changed to : FAST series_B G_2 L_2
[    0.534341] cs35l41 2-0040: supply VA not found, using dummy regulator
[    0.534431] cs35l41 2-0040: supply VP not found, using dummy regulator
[    0.608858] cs35l41 2-0041: supply VA not found, using dummy regulator
[    0.641442] cs35l41 2-0041: supply VP not found, using dummy regulator
[    1.039113] cfg80211: Loading compiled-in X.509 certificates for regulatory database
[    2.639904] panfrost 18500000.gpu: error -ENODEV: _opp_set_regulators: no regulator (mali) found
[    2.643547] s10-s2mpb03 4-0056: S2MPB03 ID=0x2 STATUS=0x0; camera regulators
```

**Finding:** On `7.2.0-rc2-ge97e23f1b232`, `ufshcd_populate_vreg` no longer logs `Unable to find vdd-hba/vcc/vccq/vccq2, assuming enabled` because commit `3629caacc9e1` (PR #45) bound all four properties (`vdd-hba-supply`, `vcc-supply`, `vccq-supply`, `vccq2-supply`) in `exynos9820-beyond2lte.dts` to `&reg_dummy` (`/regulator-0`, `dummy_reg`). Instead, `ufshcd` finds all four phandles pointing to `dummy_reg` (`0x4c`) and logs `unable to find vcc/vccq/vccq2-max-microamp`.

#### 2. `/sys/kernel/debug/regulator/regulator_summary` & `/sys/class/regulator/`

Measured `/sys/kernel/debug/regulator/regulator_summary` (relevant entries):

```text
 regulator                      use open bypass  opmode voltage current     min     max
---------------------------------------------------------------------------------------
 regulator-dummy                  9    8      0 unknown     0mV     0mA     0mV     0mV 
 ...
 dummy_reg                        7    6      0 unknown     0mV     0mA     0mV     0mV 
    13d60000.ufs-vccq2            1                                 0mA     0mV     0mV
    13d60000.ufs-vccq             1                                 0mA     0mV     0mV
    13d60000.ufs-vcc              1                                 0mA     0mV     0mV
    13d60000.ufs-vdd-hba          1                                 0mA     0mV     0mV
    soc@0:usb@10c00000-vdd10      1                                 0mA     0mV     0mV
    soc@0:usb@10c00000-vdd33      1                                 0mA     0mV     0mV
```

- `/sys/class/regulator/regulator.1`: `name = dummy_reg`, `OF_FULLNAME = /regulator-0`, `OF_COMPATIBLE_0 = regulator-fixed`, `num_users = 7`, `microvolts` / `min_microvolts` / `max_microvolts` absent (`0 mV`).
- `/sys/bus/platform/devices/13d60000.ufs/`:
  - `supplier:platform:regulator-0` and `supplier:regulator:regulator.1` are the sole regulator suppliers.
  - All four DT properties (`of_node/vdd-hba-supply`, `vcc-supply`, `vccq-supply`, `vccq2-supply`) resolve to the same phandle `0x4c` (`dummy_reg`).
  - UFS device descriptors (no serial): `SAMSUNG KLUGGAR1FA-B2C1` (UFS spec `0x0210` / UFS 2.1, manufacturer ID `0x01CE`), `power_info`: `FAST_MODE`, `HS_GEAR2`, `HS_RATE_B`, `2` lanes, `ACTIVE`, `rpm_lvl = 3` (`SLEEP`/`HIBERN8`), `spm_lvl = 3` (`SLEEP`/`HIBERN8`).
- **Live S2MPS19 PMIC regulators** (`/sys/class/regulator/regulator.4..43`, via `firmware:power-management:pmic-1/s2mps19-regulator`): all 27 S2MPS19 LDOs (`ldo1m`–`ldo12m`, `ldo15m`–`ldo29m`), 12 bucks (`buck1m`–`buck12m`), and `bbm` are registered and readable in sysfs:
  - Currently `enabled` unnamed LDOs (left on by bootloader, `num_users = 0`, `min = max = 0`): `ldo1m` (`750 mV`), `ldo3m` (`850 mV`), `ldo4m` (`1800 mV`), `ldo5m` (`750 mV`), `ldo6m` (`750 mV`), `ldo7m` (`750 mV`), `ldo8m` (`950 mV`), `ldo9m` (`1200 mV`), `ldo10m` (`850 mV`), `ldo11m` (`1800 mV`), `ldo12m` (`3000 mV`), `ldo16m` (`2800 mV`).
  - **No** regulator node named `ufs-vcc`, `vdd-hba`, `vccq`, or `vccq2` exists in the running DT or `/sys/class/regulator/`.
  - **Live hardware UFS rail voltages (VCC / VCCQ / VCCQ2 / VDD-HBA):** **`not-measured`** (external discrete `ufs-vcc` load-switch has no ADC/voltage telemetry in Linux, and `vdd-hba`/`vccq`/`vccq2` are not mapped to named PMIC regulators in Stock DT).
- Live `pinctrl` / `gpio` status for stock UFS pins:
  - `10830000.pinctrl` (`pinctrl_peric1` / `gpiochip13`, `gpd0`): `pin 38 (gpd0-2)` is `(MUX UNCLAIMED) (GPIO UNCLAIMED)`.
  - `13c40000.pinctrl` (`pinctrl_fsys1`): `pin 9 (gpf3-0)` and `pin 10 (gpf3-1)` are `(MUX UNCLAIMED) (GPIO UNCLAIMED)`.

#### 3. PMU / Power-Domain State (Read-Only)

- `/sys/kernel/debug/pm_genpd/pm_genpd_summary` lists active/registered domains: `AUD` (`on`), `ISPPRE` (`on`), `VRA2`, `VTS`, `MFC`, `IVA`, `ISPLP`, `ISPHQ`, `G2D`, `DSPS`, `DSPM`, `NPU1`, `NPU0` (all `off-0`).
- In `arch/arm64/boot/dts/exynos/exynos9820.dtsi`:
  - `pd_embedded_g3d: power-domain@15862100`: `status = "disabled"` (intentionally left in bootloader `on` state because mainline genpd lacks Samsung's G3D/EL3 TZPC sequence).
  - `pd_fsys0a: power-domain@15862200`: `status = "disabled"`.
  - No `pd_embedded_ufs` or `pd_fsys1` power-domain node exists in either Stock Base DTB or our `exynos9820.dtsi` (UFS resides in `fsys1`, which is not power-gated by a separate PMU PD node).
- Direct PMU register readback (`0x15862100`, `0x15862200`, PHY isolation `0x158607xx`): **`not-measured`** from userspace — `/dev/mem` is absent (`CONFIG_DEVMEM` disabled) and `/sys/kernel/debug/regmap/15860000.system-controller-pmu_regs/range` reports `0-0` (only offset `0: 00000000` exposed via syscon regmap debugfs).

#### 4. Kernel Configuration (`/proc/config.gz`)

Relevant options verified active in the running kernel:

```text
CONFIG_EXYNOS_ACPM_PROTOCOL=y
CONFIG_EXYNOS_ACPM_CLK=y
CONFIG_EXYNOS_ACPM_THERMAL=y
CONFIG_MFD_SEC_CORE=y
CONFIG_MFD_SEC_ACPM=y
CONFIG_REGULATOR=y
CONFIG_REGULATOR_FIXED_VOLTAGE=y
CONFIG_REGULATOR_S2MPS11=y
CONFIG_REGULATOR_S10_S2MPB02=m
CONFIG_REGULATOR_S10_S2MPB03=m
CONFIG_SCSI_UFSHCD=y
CONFIG_SCSI_UFSHCD_PLATFORM=y
CONFIG_SCSI_UFS_EXYNOS=y
```

Both `regulator-fixed` (`CONFIG_REGULATOR_FIXED_VOLTAGE=y`) and the Samsung S2MPS19 ACPM PMIC regulator driver (`CONFIG_REGULATOR_S2MPS11=y` + `CONFIG_MFD_SEC_ACPM=y`) are built-in.

---

### A2. Stock DT Comparison (Read-Only from This Unit)

Read-only extraction via `dtc -I dtb -O dts` directly from this unit's partitions:
- Stock Base DTB: `/dev/disk/by-partlabel/dtb` (`/dev/sda12`), FDT[0] @ offset `0x40`, size `239,680` bytes.
- Stock DTBO: `/dev/disk/by-partlabel/dtbo` (`/dev/sda13`), 10 overlays (`OV[0]..OV[9]`); active hardware overlay `OV[9]` @ offset `0x18c948`, size `180,864` bytes, `compatible = "samsung,BEYOND2LTE EUR OPEN 26"`, `dtbo-hw_rev = <0x1a>`. All 10 overlays were scanned; none add UFS regulator bindings.

#### Stock UFS & Fixed Regulator Nodes (`/dev/sda12` Base DTB + `/dev/sda13` OV[9])

```dts
/* Stock Base DTB (/dev/sda12) */
ufs@0x13D60000 {
    compatible = "samsung,exynos-ufs";
    reg = <0x00 0x13d60000 0x200>,
          <0x00 0x13d61100 0x200>,
          <0x00 0x13d50000 0x8000>,
          <0x00 0x13d70000 0x100>;
    interrupts = <0x00 0xf9 0x00>;
    pinctrl-names = "default";
    pinctrl-0 = <&ufs_rst_n &ufs_refclk_out>; /* gpf3-1 func 2, gpf3-0 func 2 */
    vcc-supply = <&ufs_fixed_vcc>;            /* phandle 0x52 */
    vcc-fixed-regulator;
    ufs,pmd-attr-lane = [02];
    ufs,pmd-attr-gear = [03];
    ...
};

ufs_fixed_vcc: fixedregulator@0 {             /* phandle 0x52 */
    compatible = "regulator-fixed";
    regulator-name = "ufs-vcc";
    gpio = <&gpd0 2 0>;                       /* phandle 0x53 = gpd0, pin 2, GPIO_ACTIVE_HIGH */
    regulator-boot-on;
    enable-active-high;
};

/* Stock DTBO Overlay 9 (/dev/sda13): fragment@40 targeting &ufs */
fragment@40 {
    __overlay__ {
        brd-for-cal = [10];                   /* no regulator overrides */
    };
};

/* Stock DTBO Overlay 9 (/dev/sda13): sleep pinctrl for gpd0-2 */
gpd0-2 {
    samsung,pins = "gpd0-2";
    samsung,pin-con-pdn = <0x00>;             /* OUT0 in sleep/PDN */
    samsung,pin-pud-pdn = <0x00>;             /* PULL_NONE */
};
```

#### Stock PMIC Check (S2MPS19 / S2MPS20 / S2MPB02 / S2MPB03 / S2DOS05 in OV[9])

- `fragment@73` (`s2mps19mfd@00`) defines `BUCK1M–12M`, `LDO1M–12M`, `LDO15M–19M`, `LDO21M–25M`, `LDO27M–28M`.
- `fragment@74` (`s2mps20mfd@00`) defines `BUCK1S–2S`, `LDO1S–2S` (`s_vdd_ldo1` 0.45–0.95 V always-on, `s_vdd_ldo2` 1.60–1.95 V always-on).
- **None** of the PMIC regulator nodes in Stock Base DTB or OV[9] are named or referenced as `vdd-hba`, `vcc`, `vccq`, or `vccq2`. System LDOs such as `LDO3M` (`0.70–1.10 V`, live `0.85 V`, `always-on`), `LDO4M` (`1.60–1.95 V`, live `1.80 V`, `always-on`), `LDO9M` (`0.70–1.30 V`, live `1.20 V`, `always-on`), `LDO16M` (`2.50–3.30 V`, live `2.80 V`, `always-on`) carry only generic `m_vdd_ldo*` names with zero consumer phandle bindings in Stock DT.

#### Side-by-Side Comparison: Stock DT vs. Current Mainline Repo DT

| Item | Stock DT (`/dev/sda12` + OV[9]) | Current Repo DT (`exynos9820.dtsi` + `common` + `beyond2lte`) | Status / Gap |
| --- | --- | --- | --- |
| UFS controller node | `ufs@0x13D60000` (`samsung,exynos-ufs`) | `ufs: ufs@13d60000` (`samsung,exynos9820-ufs`) | Present, enabled in `common` & `beyond2lte` |
| UFS PHY node | child `ufs-phy` (`0x13d64000`, `0x800`) | `ufs_phy: ufs-phy@13d64000` (`samsung,exynos9820-ufs-phy`) | Present |
| UFS pinctrl | `ufs-rst-n` (`gpf3-1`), `ufs-refclk-out` (`gpf3-0`) | Commented out under `#if 0` in `exynos9820.dtsi:1198-1201`; pin nodes not yet in `exynos9820-pinctrl.dtsi` | Separate pinctrl follow-up (boot relies on bootloader pinmux) |
| **`vcc-supply`** | **`&ufs_fixed_vcc`** (`regulator-fixed`, `regulator-name = "ufs-vcc"`, `gpio = <&gpd0 2 GPIO_ACTIVE_HIGH>`, `enable-active-high`, `regulator-boot-on`; **no `min/max-microvolt`**) | `&reg_dummy` (`dummy_reg`, no GPIO, 0 mV) | **Missing real regulator node & binding** -> fixed in A3 patch |
| **`vdd-hba-supply`** | **Not present** (always-on SoC rail, unmapped in Stock DT) | `&reg_dummy` placeholder | Drop `&reg_dummy`; leave unbound (matches Stock & `ufshcd` optional binding) |
| **`vccq-supply`** | **Not present** (always-on rail, unmapped in Stock DT) | `&reg_dummy` placeholder | Drop `&reg_dummy`; leave unbound (matches Stock & `ufshcd` optional binding) |
| **`vccq2-supply`** | **Not present** (always-on rail, unmapped in Stock DT) | `&reg_dummy` placeholder | Drop `&reg_dummy`; leave unbound (matches Stock & `ufshcd` optional binding) |
| `vcc/vccq/vccq2-max-microamp` | Not present in Stock DT | Not present | Not invented (`ufshcd_config_vreg()` returns `0` cleanly when `regulator_count_voltages() <= 0`) |

### A3. DT Patch Design (Branch `issue-44-ufs-rails`, No Build)

Applied in `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`:
1. Adds `ufs_vcc: regulator-ufs-vcc` (`compatible = "regulator-fixed"`, `regulator-name = "ufs-vcc"`, `gpio = <&gpd0 2 GPIO_ACTIVE_HIGH>`, `enable-active-high`, `regulator-boot-on`), matching Stock Base DTB `fixedregulator@0` 1:1.
2. Replaces all four `&reg_dummy` placeholders in `&ufs` with `vcc-supply = <&ufs_vcc>;` and omits `vdd-hba-supply`, `vccq-supply`, and `vccq2-supply` (matching Stock DT and mainline `Documentation/devicetree/bindings/ufs/ufs-common.yaml`).
3. **Voltage values (`regulator-min-microvolt` / `regulator-max-microvolt`): `Spannungswerte nicht gemessen` / omitted** because Stock `fixedregulator@0` defines none and hardware rail voltage was not measured. No blind values, no `reg_dummy` fallback.
4. `exynos9820-common.dtsi` keeps `reg_dummy` intact for `&usbdrd` (`vdd10-supply`, `vdd33-supply`), and `exynos9820-beyond1lte.dts` is untouched because measurements were taken only on `beyond2lte`.

### A4. Test Boundary (Next Step)

- **Build & runtime test of the A3 DT patch: `not-measured`.**
- Verification requires a **new one-shot kernel/DTB build and install** executed by the next supervisor tick (strictly forbidden in this session).
- Expected verification checks after the supervisor installs the next build:
  - `/sys/class/regulator/regulator.*` exposes `ufs-vcc` (`state = enabled`, `num_users = 1`).
  - `/sys/kernel/debug/regulator/regulator_summary` shows `13d60000.ufs-vcc` under `ufs-vcc` and `0` UFS consumers remaining under `dummy_reg`.
  - `/sys/kernel/debug/gpio` shows `gpd0` pin `2` claimed by `ufs-vcc` (`out hi`).
  - `dmesg` shows clean UFS probe with zero regulator errors and rootfs I/O intact.

---

## Part B — Issue #21: `mb007-cpu-cap` Runtime Lift & `cpucl2` Big-Hotplug Thermal Load

### B1. Cap Source Investigation & Runtime Reversibility

1. **Kernel command line (`/proc/cmdline`)**:
   - No `mb007.cpu_cap=` or frequency-cap kernel parameter exists.
2. **Userspace systemd unit (Layer 1 — Runtime-Reversible)**:
   - `/etc/systemd/system/mb007-cpu-cap.service` (`Type=oneshot`, `RemainAfterExit=yes`, enabled) runs `/usr/local/libexec/mb007-cpu-cap` once at boot:
     - `policy0/scaling_max_freq = 1300000` kHz
     - `policy4/scaling_max_freq = 1508000` kHz
     - `policy6/scaling_max_freq = 1664000` kHz
3. **Compiled Device Tree OPP Ceilings (Layer 2 — Runtime-Blocked, Requires DT Rebuild + Reboot)**:
   - In `arch/arm64/boot/dts/exynos/exynos9820.dtsi` (since commit `3629caacc9e1`):
     - `cpucl0_opp_table` (`policy0`): all OPPs `442–1950 MHz` enabled -> `cpuinfo_max_freq = 1950000` kHz.
     - `cpucl1_opp_table` (`policy4`): OPPs `1586–2314 MHz` marked `status = "disabled"` -> hard ceiling `cpuinfo_max_freq = 1508000` kHz.
     - `cpucl2_opp_table` (`policy6`): OPPs `1820–2530 MHz` marked `status = "disabled"` -> hard ceiling `cpuinfo_max_freq = 1664000` kHz.

#### `cpufreq` Policy Table: Baseline vs. Runtime Lift vs. Restored

| Policy | `affected_cpus` | Governor | `cpuinfo_min_freq` (kHz) | `cpuinfo_max_freq` (kHz) | Baseline `scaling_max_freq` (kHz) | Write Test -> Effective `scaling_max_freq` (kHz) | Restored `scaling_max_freq` (kHz) | Runtime Uncap Verdict |
| --- | :---: | :---: | ---: | ---: | ---: | --- | ---: | --- |
| `policy0` (A55) | `0 1 2 3` | `schedutil` | `442000` | `1950000` | `1300000` | `1950000` -> **`1950000`** (applied async via `freq_qos` workqueue) | `1300000` | **Reversible at runtime** |
| `policy4` (A75) | `4 5` | `schedutil` | `507000` | `1508000` | `1508000` | `2314000` -> clamped to **`1508000`** | `1508000` | **Blocked at runtime by DT OPP table** (`opp-1586..2314MHz` `status = "disabled"`) |
| `policy6` (M4) | `6 7` | `schedutil` | `520000` | `1664000` | `1664000` | `2530000` -> clamped to **`1664000`** | `1664000` | **Blocked at runtime by DT OPP table** (`opp-1820..2530MHz` `status = "disabled"`) |

**Verdict for B1:** Lifting `mb007-cpu-cap` at runtime is **partially possible** (`policy0` lifted cleanly from `1300` to `1950 MHz`), while `policy4` (`> 1508 MHz`) and `policy6` (`> 1664 MHz`) are **runtime-blocked by compiled DT OPP ceilings** (not a kernel boot parameter).

---

### B2. 8-Core Thermal Load Run (`policy0 = 1950 MHz`, `policy4 = 1508 MHz`, `policy6 = 1664 MHz`)

- **Window:** `2026-12-01 06:24:01Z – 06:32:21Z`
  - Pre-load sample: `06:24:01Z` (`t = 0.0 s`)
  - Load phase: `06:24:06Z – 06:32:01Z` (`480 s` = 8 min, `n = 96` samples at 5 s interval)
  - Cooldown phase (caps restored): `06:32:06Z – 06:32:21Z` (`20 s`, `n = 4` samples at 5 s interval)
- **Workload:** 8 simultaneous pure-CPU workers pinned 1-to-1 across all cores: `taskset -c 0..7 sha256sum /dev/zero` (4 on `cpucl0`, 2 on `cpucl1`, 2 on `cpucl2`; `stress-ng` not installed).
- **Safety watchdog:** 1 s internal thermal check with hard abort at `>= 95.0 °C` on any zone (strictly below `96 °C` Trip 2) or `480 s` timeout.
- **Exact stop point:** `timeout_480s` at `2026-12-01T06:32:01Z` (`tz1 = 77.0 °C`, well below the `95.0 °C` safety abort).

#### Thermal Zone & Cooling Device Binding Baseline

- `thermal_zone1` (`cpucl2-thermal`, governor `step_wise`):
  - `trip_point_0`: `75.0 °C` passive (hyst `2 °C`, unbound)
  - `trip_point_1`: `83.0 °C` passive (hyst `5 °C`) -> `cdev0 -> cooling_device2` (`cpufreq-cpu6`, `max_state = 11`)
  - `trip_point_2`: `96.0 °C` passive (hyst `5 °C`) -> `cdev1 -> cooling_device2` (`cpufreq-cpu6`, `max_state = 11`)
  - `trip_point_3`: `105.0 °C` hot; `trip_point_4`: `110.0 °C` critical
- `thermal_zone2` (`cpucl1-thermal`): `trip 1 = 83.0 °C` -> `cooling_device1` (`cpufreq-cpu4`, `max_state = 8`)
- `thermal_zone3` (`cpucl0-thermal`): `trip 1 = 80.0 °C` -> `cooling_device0` (`cpufreq-cpu0`, `max_state = 12`)
- `thermal_zone4` (`g3d-thermal`): `trip 0 = 88.0 °C` -> `cooling_device3` (`devfreq-18500000.gpu`, `max_state = 5`)

#### Measured Load & Cooldown Curve (Key Milestones from 5 s CSV, `n = 101`)

| UTC Timestamp | Phase | `t` (s) | `tz1` `cpucl2` (°C) | `tz2` `cpucl1` (°C) | `tz3` `cpucl0` (°C) | `tz4` `g3d` (°C) | `tz0` `batt` (°C) | `tz1` `cdev0` | `tz1` `cdev1` | `cd0/1/2` | `policy0/4/6` `cur_freq` (kHz) | Online |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | :---: | :---: | :---: | :---: | :---: |
| `06:24:01Z` | `pre_load` | `0.0` | `35.0` | `35.0` | `35.0` | `34.0` | `29.5` | `0/11` | `0/11` | `0/0/0` | `442000 / 1508000 / 520000` | `0-7` |
| `06:24:06Z` | `load` | `5.0` | `57.0` | `50.0` | `50.0` | `39.0` | `29.5` | `0/11` | `0/11` | `0/0/0` | `1950000 / 1508000 / 1664000` | `0-7` |
| `06:24:16Z` | `load` | `15.0` | `62.0` | `55.0` | `55.0` | `44.0` | `29.5` | `0/11` | `0/11` | `0/0/0` | `1950000 / 1508000 / 1664000` | `0-7` |
| `06:24:31Z` | `load` | `30.0` | `67.0` | `58.0` | `58.0` | `46.0` | `29.5` | `0/11` | `0/11` | `0/0/0` | `1950000 / 1508000 / 1664000` | `0-7` |
| `06:25:01Z` | `load` | `60.0` | `69.0` | `61.0` | `61.0` | `49.0` | `29.5` | `0/11` | `0/11` | `0/0/0` | `1950000 / 1508000 / 1664000` | `0-7` |
| `06:26:01Z` | `load` | `120.0` | `72.0` | `63.0` | `63.0` | `51.0` | `29.5` | `0/11` | `0/11` | `0/0/0` | `1950000 / 1508000 / 1664000` | `0-7` |
| `06:27:01Z` | `load` | `180.0` | `74.0` | `65.0` | `64.0` | `52.0` | `29.5` | `0/11` | `0/11` | `0/0/0` | `1950000 / 1508000 / 1664000` | `0-7` |
| `06:28:01Z` | `load` | `240.0` | `74.0` | `65.0` | `65.0` | `54.0` | `29.5` | `0/11` | `0/11` | `0/0/0` | `1950000 / 1508000 / 1664000` | `0-7` |
| `06:29:01Z` | `load` | `300.0` | `76.0` | `67.0` | `67.0` | `55.0` | `29.5` | `0/11` | `0/11` | `0/0/0` | `1950000 / 1508000 / 1664000` | `0-7` |
| `06:30:01Z` | `load` | `360.0` | `76.0` | `67.0` | `67.0` | `55.0` | `29.5` | `0/11` | `0/11` | `0/0/0` | `1950000 / 1508000 / 1664000` | `0-7` |
| `06:30:36Z` | `load` | `395.0` | **`77.0`** | **`68.0`** | **`68.0`** | `55.0` | `29.5` | `0/11` | `0/11` | `0/0/0` | `1950000 / 1508000 / 1664000` | `0-7` |
| `06:31:01Z` | `load` | `420.0` | `77.0` | `68.0` | `68.0` | `55.0` | `29.5` | `0/11` | `0/11` | `0/0/0` | `1950000 / 1508000 / 1664000` | `0-7` |
| `06:32:01Z` | `load` | `480.0` | **`77.0`** | **`68.0`** | **`68.0`** | **`56.0`** | `29.5` | `0/11` | `0/11` | `0/0/0` | `1950000 / 1508000 / 1664000` | `0-7` |
| `06:32:06Z` | `cooldown` | `+5.0` | `52.0` | `51.0` | `51.0` | `50.0` | `29.5` | `0/11` | `0/11` | `0/0/0` | `442000 / 507000 / 520000` | `0-7` |
| `06:32:11Z` | `cooldown` | `+10.0` | `55.0` | `54.0` | `54.0` | `48.0` | `29.5` | `0/11` | `0/11` | `0/0/0` | `1300000 / 1508000 / 520000` | `0-7` |
| `06:32:16Z` | `cooldown` | `+15.0` | `53.0` | `52.0` | `51.0` | `47.0` | `29.5` | `0/11` | `0/11` | `0/0/0` | `546000 / 1508000 / 520000` | `0-7` |
| `06:32:21Z` | `cooldown` | `+20.0` | `49.0` | `50.0` | `49.0` | `46.0` | `29.5` | `0/11` | `0/11` | `0/0/0` | `442000 / 1508000 / 520000` | `0-7` |

#### Measured Outcomes & Explicit `not-measured` Items

- **Peak temperatures across all 96 load samples (`480 s`):**
  - `thermal_zone1` (`cpucl2-thermal`): **`77.0 °C`** (`+42.0 °C` above `35.0 °C` pre-load; plateaued at `77.0 °C` from `t = 395 s` to `t = 480 s`; `6.0 °C` below `83.0 °C` Trip 1 `cdev0` and `19.0 °C` below `96.0 °C` Trip 2 `cdev1`).
  - `thermal_zone2` (`cpucl1-thermal`): **`68.0 °C`** (`15.0 °C` below its `83.0 °C` Trip 1).
  - `thermal_zone3` (`cpucl0-thermal`): **`68.0 °C`** (`12.0 °C` below its `80.0 °C` Trip 1).
  - `thermal_zone4` (`g3d-thermal`): **`56.0 °C`** (`32.0 °C` below its `88.0 °C` Trip 0).
  - `thermal_zone0` (`max170xx_battery`): **`29.5 °C`** flat.
- **Frequency lock:** All 96 load samples measured `policy0 = 1950000`, `policy4 = 1508000`, `policy6 = 1664000` kHz (`100 %` of samples at each cluster's maximum enabled OPP).
- **Cooling state transitions (`cur_state > 0` on `thermal_zone1` `cdev0` / `cdev1` and `cooling_device0..2`):** **`not-measured`**. With `policy4` (`1508 MHz`) and `policy6` (`1664 MHz`) hard-capped by the DT OPP table, sustained 8-core SHA-256 load reached a `77.0 °C` steady-state plateau and did not cross the `83.0 °C` (`cdev0`) or `96.0 °C` (`cdev1`) passive trip thresholds. Reaching `>= 83 °C` on `cpucl2` requires either re-enabling higher `cpucl1`/`cpucl2` OPPs in a future DT build or adding simultaneous GPU load (`433 MHz` Panfrost) on top of 8-core CPU load.
- **Stability during & after run:**
  - `0` `-22` errors, `0` new kernel `WARN`/`BUG`/`Oops` lines in `dmesg` (`tainted = 4612` before and after load).
  - `0` `cpucl2` offline events (`online = 0-7` across all 101 samples).
  - `0` fatal userspace signals.
  - Original caps cleanly restored and verified (`policy0 = 1300000`, `policy4 = 1508000`, `policy6 = 1664000` kHz).
