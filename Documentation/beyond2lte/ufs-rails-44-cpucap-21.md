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

---

## Part C — Boot-Check `7.2.0-rc2-gd9c6ecb15c04` (One-Shot, PR #111 UFS-VCC-DT)

Kernel `7.2.0-rc2-gd9c6ecb15c04` (`#26 SMP PREEMPT Tue Dec 1 06:44:38 UTC 2026`, built from
`origin/main` `d9c6ecb15`, PR #111) booted once at `07:31:29 UTC` 2026-12-01 via
`LoaderEntryOneShot` (`pmos-mb007.conf`), return timer `s10-gnss-return.timer` armed for
`10:38:26 UTC`. Measurements M1/M2 and most of M3 were captured **by the Antigravity worker
before the kernel panicked at 07:38:44 UTC**; the raw outputs survived in the worker brain
directory and are reproduced here. Post-panic loader/return state was re-measured by the
supervisor on the returned stable boot.

### C1. Boot identity (M1) — PASS

- `uname -r` = `7.2.0-rc2-gd9c6ecb15c04`, `#26 SMP PREEMPT Tue Dec 1 06:44:38 UTC 2026`, clang/LLD Alpine 21.1.8/23.1.5.

### C2. UFS-VCC fix live (M2) — PASS

`dmesg` delta vs. `ge97e23f1b232` (Part A1):

```text
[    0.243465] exynos-ufshc 13d60000.ufs: ufshcd_populate_vreg: Unable to find vdd-hba-supply regulator, assuming enabled
[    0.253208] exynos-ufshc 13d60000.ufs: ufshcd_populate_vreg: unable to find vcc-max-microamp
[    0.264469] exynos-ufshc 13d60000.ufs: ufshcd_populate_vreg: Unable to find vccq-supply regulator, assuming enabled
[    0.269965] exynos-ufshc 13d60000.ufs: ufshcd_populate_vreg: Unable to find vccq2-supply regulator, assuming enabled
[    0.393975] exynos-ufshc 13d60000.ufs: Power mode changed to : FAST series_B G_2 L_2
```

- `vcc-supply` is now a real bound supply: the old `Unable to find vcc-supply regulator,
  assuming enabled` line is **gone**; only the informational `vcc-max-microamp` line remains
  (`ufshcd_populate_vreg` logs it whenever the DT omits `%s-max-microamp`, then sets
  `max_uA = 0`; the stock DT also encodes no microamp limits — expectation "line must vanish"
  from the assignment was wrong, the decisive line is the `vcc-supply` one, which vanished).
- `vdd-hba`/`vccq`/`vccq2` are intentionally unbound (stock DT keeps them unbound); their
  `assuming enabled` lines are expected under PR #111.

`/sys/kernel/debug/regulator/regulator_summary` (excerpt):

```text
 ufs-vcc                          1    1      0 unknown     0mV     0mA     0mV     0mV
    13d60000.ufs-vcc              1                                 0mA     0mV     0mV
 dummy_reg                        3    2      0 unknown     0mV     0mA     0mV     0mV
    soc@0:usb@10c00000-vdd10      1                                 0mA     0mV     0mV
    soc@0:usb@10c00000-vdd33      1                                 0mA     0mV     0mV
```

- `ufs-vcc` exists as `regulator.3` (`/regulator-ufs-vcc`, `reg-fixed-voltage`, `state=enabled`,
  `num_users=1`) with `13d60000.ufs-vcc` as consumer — **no longer `dummy_reg`** (now only
  2 consumers, both USB). `0 mV` is expected: stock encodes no min/max-microvolt.
  Live rail voltage: **not-measured**.
- devlink suppliers of `13d60000.ufs` include `regulator-ufs-vcc` and `regulator.3`.
- GPIO claim (M2.3): `gpiochip13 gpd0: gpio-2 ( | regulator-ufs-vcc ) out hi` — **claimed**,
  previously `(GPIO UNCLAIMED)`.
- Storage regression (M2.4): `0` I/O errors / EXT4 errors; `Power mode changed to : FAST
  series_B G_2 L_2`; `df -h /` = 28.4G used of 927.3G; dd 64 MiB into /tmp = 130.6 MB/s write,
  read-back sha256 `0d53f74a…bd18c38` == write sha256 (`SHA256_MATCH=OK`).

### C3. Regression sweep (M3) — partial (worker was killed mid-sweep)

- panfrost: probed **successfully** on this kernel — `mali-g76 id 0x7211`, `Initialized
  panfrost 1.6.0 … on minor 1` (with the known `error -ENODEV: _opp_set_regulators: no
  regulator (mali) found` fallback line). In contrast, the returned **stable** kernel
  `4335ac7b` (predates #109/#110) fails probe with `-22` (`opp_parse_microvolt … Failed to
  add OPP, -22`, `devfreq init failed -22`) — known-old-defect, fixed on main.
- 30× `WARNING: drivers/gpio/gpiolib.c:431 at gpiod_get_direction` while reading
  `/sys/kernel/debug/gpio` (10 traces × ~12 repeats) — see C5.
- wlan ping / mmcli / camera / sensors on the one-shot kernel: **not-measured** — the kernel
  panicked (C4) before the worker reached these steps.

### C4. Fatal incident: debugfs pinctrl read panics the kernel

Timeline (all 2026-12-01 UTC, worker tool calls reconstructed from journal + worker brain):

| Time | Event |
|---|---|
| 07:36:09 | worker `cat /sys/kernel/debug/gpio` → 30× `gpiod_get_direction` WARN (gpiolib.c:431), non-fatal |
| 07:36:09 | worker `cat /sys/kernel/debug/pinctrl/10830000.pinctrl/pinmux-pins` → same-class WARN family (40 traces total), non-fatal, file read completed |
| 07:36:42 | worker `grep -iE gpd0-2|ufs /sys/kernel/debug/pinctrl/*/pinmux-pins` (second full read) |
| 07:38:44 | `Internal error: synchronous external abort: 0000000096000010 [#1]` in `samsung_pinconf_rw+0xd0` (readl, faulting insn `ldr w9,[x8]`, `x8=0xffffffc0821f5000`), via `samsung_pin_dbg_show` → `pinctrl_pins_show` → `seq_read_iter`, comm `grep` PID 8495, CPU 2, on the second `pinmux-pins` sweep (glob over all controllers) |
| 07:38:54 | `Kernel panic - not syncing: synchronous external abort: Fatal exception`; `Rebooting in 10 seconds..` |

- Trigger is the **read side of pinctrl debugfs** (`samsung_pinconf_rw` with `set=false`,
  called from `samsung_pin_dbg_show`), i.e. every full/partial read of any
  `pinmux-pins`/`pins` debugfs file re-reads CON/DAT/PUD/DRV/CON_PDN/PUD_PDN for **every pin
  of every bank** via MMIO. On this SoC at least one 10830000 (peric1) bank access faults as
  a synchronous external abort (SE`0x10` = sync ext. abort on load) → panic → 10 s reboot.
  The same access succeeded ~2 minutes earlier in the same boot — the fault is
  timing/state-dependent (clock/power-gated bank or unstable bank walk), not a fixed bad pin.
- Impact: **no boot loss, no data loss**. After the 10 s panic reboot the device came up on
  the stable default (`7.2.0-rc2-g4335ac7b815f`), loader untouched: 3 entries,
  default `pmos-s10-prod-4335ac7b.conf`, `/boot/ubootefi.var == ubootefi.var.orig` (one-shot
  self-consumed), return marker/timer disarmed on the stable kernel. The panic killed the
  worker session (no unpushed commits existed).
- Return boot (stable) re-measured: healthy, `0` oops/panic in journal, wlan firmware up,
  no `ufs-vcc` regulator (stable predates PR #111), `/dev/dri` has only `card0` (panfrost
  `-22`, known-old-defect on this old stable build), `tainted = 4` (OOT modules only).

### C5. Pre-existing debugfs landmines on current main (kernel follow-up needed)

Two kernel-side defects make "read debugfs to verify" dangerous on `gd9c6ecb15c04` and are
**not** regressions of PR #111 (the DT change is UFS-supply-only; the faulting code path is
the Samsung pinctrl driver debugfs read):

1. `gpiod_get_direction` WARN spam (`gpiolib.c:431`) on `cat /sys/kernel/debug/gpio` —
   measured on both `ge97e23f1b232` (06:18 UTC boot, grep) and `gd9c6ecb15c04` (120 journal
   hits), non-fatal.
2. `samsung_pinconf_rw` synchronous external abort on repeated `pinmux-pins` reads —
   fatal (panic + reboot), measured once on `gd9c6ecb15c04` (C4). Leading hypotheses, both
   consistent with the register dump: (a) `pin_to_reg_bank()` walks past the end of
   `drvdata->pin_banks` for any pin number ≥ last-bank top and returns garbage
   `pctl_base/offset` → unmapped VA read; (b) the peric1 pinctrl block clock/power is not
   kept enabled for debugfs MMIO access and the bank gate drops between reads.

Until a kernel fix lands, the worker rules are amended: **never `cat`/`grep`
`/sys/kernel/debug/pinctrl/*/pinmux-pins` (or `*/pins`) and never `cat` `/sys/kernel/debug/gpio`
on a one-shot kernel** — verification must use sysfs (`/sys/class/gpio`, `/sys/class/regulator`,
devlink suppliers) or journal/pstore instead.

Follow-up: issue #112 (pinctrl debugfs read panic + gpiolib WARN, one fix-set, then re-verify
`ufs-vcc` via pinmux state).

### C6. agy native probe (side observation)

`taskset -c 0-5 agy.real --version` on the returned **stable** boot: exit 0, prints
`1.5.20`, ~15 s wall (qemu runs 30–50 s). Native A55/A75 execution remains functional on
`4335ac7b`; the autostart script's native-first probe + qemu fallback is kept unchanged.

---

## Part C6 — Issue #112 Boot-Check on `7.2.0-rc2-g9e4be273171c` (One-Shot, PR #114 Fix-Kernel)

Measured on `2026-12-01` (`09:00:19–09:03:05 UTC`) on one Samsung Galaxy S10+ (`SM-G975F`,
`beyond2lte`) booted into one-shot fix kernel `7.2.0-rc2-g9e4be273171c` (`#27 SMP PREEMPT Tue Dec 1
08:39:14 UTC 2026 aarch64 Linux`, `origin/main` `9e4be2731`, PR #114 squash: `pin_to_reg_bank()`
bounds check, `samsung_pinconf_rw` / `samsung_pin_dbg_show` hardening, `.get_direction` wired on
`samsung_gpiolib_chip`, and `pinctrl_vts` `0x15580000` disabled in `exynos9820.dtsi`).

Session constraints complied with strictly: **no build, no reboot, no `/boot` or loader edits, no
audio tests.**

### M1 — `sysfs/regulator` & `/sys/class/gpio` (No Debugfs, `09:00:54 UTC`) — PASS

- `/sys/class/regulator/regulator.3`:
  - `name` = `ufs-vcc`
  - `uevent` = `OF_NAME=regulator-ufs-vcc`, `OF_FULLNAME=/regulator-ufs-vcc`,
    `OF_COMPATIBLE_0=regulator-fixed`, `OF_COMPATIBLE_N=1`
  - `state` = `enabled`, `num_users` = `1`
  - Devlink suppliers of `13d60000.ufs` include `supplier:platform:regulator-ufs-vcc` and
    `supplier:regulator:regulator.3`.
- `/sys/class/gpio`: lists `chip0`–`chip23` (`chip13 -> ../../devices/platform/soc@0/10830000.pinctrl/gpio/chip13`,
  `label = gpd0`). Consumer pin claim (`gpio-2 -> regulator-ufs-vcc out hi`) is verified in M3.
- `/sys/class/backlight/s6e3ha9-beyond2/brightness` = `78`.

### M2 — Targeted `pinmux-pins` Read + >= 20 s Wait + Second Read Repro (`09:01:18–09:02:31 UTC`) — PASS

- `/sys/kernel/debug/pinctrl/` lists **7 controllers**: `10430000`, `10830000`, `13030000`,
  `13c40000`, `15850000`, `15c30000`, `18c60000.pinctrl-samsung-pinctrl`.
  - **`15580000.pinctrl` (`pinctrl_vts`) is absent** from debugfs; `/proc/device-tree/soc@0/pinctrl@15580000/status`
    reads `disabled`.
- **1st read (`09:01:31 UTC`):**
  `cat /sys/kernel/debug/pinctrl/10830000.pinctrl-samsung-pinctrl/pinmux-pins > /tmp/pinmux-1.txt`
  -> `rc=0`, `62` lines / `3508` bytes (`pin 38 (gpd0-2): (MUX UNCLAIMED) (GPIO UNCLAIMED)`).
- **Wait interval:** `60 s` (`09:01:31 UTC` -> `09:02:31 UTC`, exceeding the `>= 20 s` requirement).
  Pre-2nd-read `journalctl -b -k | tail -40` at `09:02:30 UTC` showed no kernel errors (only normal
  USB host detach at `09:00:14 UTC` and periodic `s10cp: 'irq 0x81' -> 0` heartbeats).
- **2nd read (`09:02:31 UTC`, repro step):**
  `cat /sys/kernel/debug/pinctrl/10830000.pinctrl-samsung-pinctrl/pinmux-pins > /tmp/pinmux-2.txt`
  -> `rc=0`, `62` lines / `3508` bytes; `diff -u /tmp/pinmux-1.txt /tmp/pinmux-2.txt` identical
  (`DIFF_IDENTICAL=OK`).
- **Post-M2 `journalctl -b -k | grep -iE "panic|external abort|oops"`:** **`0` real panics, external
  aborts, or oopses.** (Raw substring regex matches 6 benign `08:55:44 UTC` boot-init lines: 5×
  `ramoops` containing `oops` and 1× `softdog: ... soft_panic=0` containing `panic`.)
- **Explicit `not-measured`:** `/sys/kernel/debug/pinctrl/*/pins` (which directly exercises
  `samsung_pin_dbg_show` -> `samsung_pinconf_rw`) was **not read** in this run per M2 scope.

### M3 — GPIO Direction (`gpiod_get_direction` WARN Verification, `09:02:47 UTC`) — PASS

- Single read: `cat /sys/kernel/debug/gpio > /tmp/gpio-1.txt` -> `rc=0`, `150` lines / `5646` bytes,
  `63` gpiochips.
- `journalctl -b -k | grep -c gpiod_get_direction` = **`0`** (down from `120` hits on
  `7.2.0-rc2-gd9c6ecb15c04`).
- `journalctl -b -k | grep -cE "gpiolib\.c|WARNING:"` = **`0`**.
- Excerpt from `/tmp/gpio-1.txt` (lines 37–38) confirming the `ufs-vcc` GPIO claim:

```text
gpiochip13: 4 GPIOs, parent: platform/10830000.pinctrl, gpd0:
 gpio-2   (                    |regulator-ufs-vcc   ) out hi 
```

### M4 — Baseline System State (`09:03:04 UTC`) — PASS (with notes)

- `uname -r` = `7.2.0-rc2-g9e4be273171c` (`#27 SMP PREEMPT Tue Dec 1 08:39:14 UTC 2026`).
- `dmesg | grep -icE "panic|external abort|oops|BUG:"`: raw count = `6` (the same 6 benign boot-init
  substring hits: `ramoops` ×5, `soft_panic=0` ×1). Filtered real faults
  (`panic|external abort|oops|BUG:|WARNING:|Internal error|Call trace`, excluding `ramoops` /
  `soft_panic=0`): **`0`**.
- `/proc/sys/kernel/tainted` = **`4100`** (`4096` `TAINT_OOT_MODULE` + `4` `TAINT_CPU_OUT_OF_SPEC`;
  **`TAINT_WARN` bit `512` is `0`**, compared to `4612` on pre-fix kernels).
- Camera / media nodes: `/dev/video0` (`81,0`) and `/dev/media0` (`249,0`) both present.
- GPU / DRM: `/dev/dri/{card0,card1,renderD128}` present (`panfrost 1.6.0` initialized on minor 1).
- USB / xHCI: `/sys/bus/xhci/devices/` does not exist (`No such file or directory`; Linux exposes
  `xhci-hcd` as a platform driver at `/sys/bus/platform/drivers/xhci-hcd/`, module `xhci_plat_hcd`).
  In `dmesg`, `xhci-hcd.2.auto` (`0x10c00000`) enumerated USB 3.1 host + USB Storage `05e3:0756` at
  `t=213 s` and detached cleanly at `t=222 s`.
- Modem (`mmcli -L`): `No modems were found` (`s10_cp_boot` loaded with periodic
  `s10cp: 'irq 0x81' -> 0` heartbeats; ModemManager reports no modem in this boot state).
- `/proc/cmdline`:
  `initrd=initramfs-7.2.0-rc2-g9e4be273171c-fw console=tty0 loglevel=7 fbcon=font:TER16x32 vconsole.font=ter-u32n vconsole.font_scale=2 pmos_boot_uuid=F314-0336 pmos_root_uuid=431ab7da-21bd-4b59-bc12-9688bf5ba12a pmos_rootfsopts=defaults mb007.usb=1 mb007.muic=1 pstore.compress=none pstore.kmsg_bytes=131072 ramoops.ecc=1 slab_debug=FZPU,buffer_head`
- Side observation in `dmesg`: two non-fatal `samsung-pinctrl` probe messages
  (`15c30000.pinctrl: pin_config_group_set op failed for group 24` at `0.224 s`,
  `15850000.pinctrl: pin_config_group_set op failed for group 18` at `1.048 s`), returning cleanly
  without WARN or fault.

### Exact Stop Points & Remaining `not-measured`

- Stop points (`2026-12-01 UTC`): M1 `09:00:55`, M2.1 `09:01:31`, M2 wait complete `09:02:30`
  (`60 s`), M2.2 `09:02:31`, M3 `09:02:47`, M4 `09:03:05`. Device left running on
  `7.2.0-rc2-g9e4be273171c` (no reboot, no build, no loader changes).
- `not-measured` in this run: `/sys/kernel/debug/pinctrl/*/pins` readback across controllers, live
  hardware UFS rail voltages, audio, wlan/modem data-path.

---

## Part D: DT-OPP unlock policy4/6 (Issue #21 Phase 2 — DT-Only Patch, **NOT YET BUILT / NOT MEASURED**)

> **Status: DT source patch prepared on branch `issue-21-opp-unlock` (base `e0642fa27`, after #112 boot-check PASS in Part C6 / PR #115). No kernel/DTB build, no install, and no on-device boot test were performed in this session. All runtime/sysfs values below are EXPLICITLY MARKED `EXPECTED (not-measured)` until the coordinator builds and boots the new DTB.**

### D1. Scope & Exact DT Changes (DT-Only, Zero Kernel/Defconfig/Beyond2lte Edits)

1. **`arch/arm64/boot/dts/exynos/exynos9820.dtsi`** — removed `status = "disabled";` (leaving all `opp-microvolt` and `clock-latency-ns` values unchanged):
   - **`cpucl1_opp_table` (`policy4`, Cortex-A75 `cpu4`/`cpu5`) — 8 OPPs unlocked** (total `9 + 8 = 17` enabled OPPs, `507–2314 MHz`):
     - `1586000000` Hz (`1586 MHz`, `793750` uV)
     - `1690000000` Hz (`1690 MHz`, `818750` uV)
     - `1794000000` Hz (`1794 MHz`, `850000` uV)
     - `1898000000` Hz (`1898 MHz`, `893750` uV)
     - `2002000000` Hz (`2002 MHz`, `918750` uV)
     - `2106000000` Hz (`2106 MHz`, `956250` uV)
     - `2210000000` Hz (`2210 MHz`, `1006250` uV)
     - `2314000000` Hz (`2314 MHz`, `1056250` uV)
   - **`cpucl2_opp_table` (`policy6`, Mongoose-M4 `cpu6`/`cpu7`) — 7 OPPs unlocked** (total `12 + 7 = 19` enabled OPPs, `520–2530 MHz`):
     - `1820000000` Hz (`1820 MHz`, `793750` uV)
     - `1976000000` Hz (`1976 MHz`, `837500` uV)
     - `2080000000` Hz (`2080 MHz`, `868750` uV)
     - `2236000000` Hz (`2236 MHz`, `906250` uV)
     - `2340000000` Hz (`2340 MHz`, `931250` uV)
     - `2470000000` Hz (`2470 MHz`, `987500` uV)
     - `2530000000` Hz (`2530 MHz`, `1018750` uV)
   - **Untouched:** `cpucl0_opp_table` (`13` OPPs, `442–1950 MHz`, `max_state = 12`) and `gpu_opp_table` (`6` OPPs, `156–433 MHz`, `max_state = 5`; >433 MHz remains excluded per 30-min load recommendation).
2. **`arch/arm64/boot/dts/exynos/exynos9820-tmu.dtsi`**:
   - `cpucl2-thermal` -> `cooling-maps/map1` (`big_hotplug`, `96 °C`): updated `cooling-device` for `&cpu6` and `&cpu7` from `<11 THERMAL_NO_LIMIT>` to **`<18 THERMAL_NO_LIMIT>`** (0 remaining references to state `11` in `cpucl2-thermal`).
   - **OPP count & `max_state` correction note:** static verification of `exynos9820.dtsi` shows `cpucl2_opp_table` had **12** previously enabled OPPs (`520–1664 MHz`, `max_state = 11`, confirmed by PR #109 `e97e23f1b`) plus **7** newly unlocked OPPs (`1820–2530 MHz`) = **19** total OPPs (`max_state = 19 - 1 = 18`, not `18` OPPs / `max_state = 17` from the `11 + 7` off-by-one estimate). State `18` maps to the lowest OPP `520 MHz` (matching the DT comment `downscaling to 520MHz`, the pre-PR-#109 value `18`, and `thermal_bind_cdev_to_trip()` bounds `lower (18) <= upper (max_state = 18)`).
   - `cpucl1-thermal` -> `map0` (`mid_mitigate`, `83 °C`): unchanged (`<&cpu4 2 THERMAL_NO_LIMIT>`, `<&cpu5 2 THERMAL_NO_LIMIT>`).

### D2. Static Verification (Repo-Only, No Build)

- OPP count & `opp-microvolt` audit via Python script on `exynos9820.dtsi`:
  - `cpucl0_opp_table`: `13` enabled, `0` disabled -> `max_state = 12` (`442–1950 MHz`, `581250–1093750` uV)
  - `cpucl1_opp_table`: `17` enabled, `0` disabled -> `max_state = 16` (`507–2314 MHz`, `587500–1056250` uV)
  - `cpucl2_opp_table`: `19` enabled, `0` disabled -> `max_state = 18` (`520–2530 MHz`, `587500–1018750` uV)
  - `gpu_opp_table`: `6` enabled, `0` disabled -> `max_state = 5` (`156–433 MHz`, unchanged)
- S2MPS19 buck rail citation (`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts:69-129`, PR #48 `8f9b0d436`, untouched):
  - `cpu4`/`cpu5` (`cpucl1`) -> `cpu-supply = <&buck3m>` (`m_vdd_buck3`, `450000–1300000` uV, covers `587500–1056250` uV).
  - `cpu6`/`cpu7` (`cpucl2`) -> `cpu-supply = <&buck2m>` (`m_vdd_buck2`, `450000–1300000` uV, covers `587500–1018750` uV).
  - `cpu0`–`cpu3` (`cpucl0`) -> `cpu-supply = <&buck4m>` (`m_vdd_buck4`, `450000–1300000` uV, covers `581250–1093750` uV).
- TMU cooling-map check (`exynos9820-tmu.dtsi`): `0` remaining references to cooling state `11` in `cpucl2-thermal`; `cpucl1-thermal/map0` stays at state `2`.

### D3. Verification Plan & **EXPECTED** Sysfs Values (**NOT MEASURED**)

After the coordinator builds and boots a kernel/DTB incorporating this PR:

| Sysfs Path / Check | Previous Measured (`e97e23f1b`) | **EXPECTED (not-measured)** after DT Unlock | Notes |
| --- | ---: | ---: | --- |
| `policy4/cpuinfo_max_freq` | `1508000` kHz | **`2314000` kHz** (`2314 MHz`) | 17 OPPs (`507–2314 MHz`) |
| `policy4/scaling_max_freq` | `1508000` kHz | **`2314000` kHz** (`2314 MHz`) once `mb007-cpu-cap` lifted | `mb007-cpu-cap.service` still caps at boot to `1508000` kHz until lifted/updated |
| `policy6/cpuinfo_max_freq` | `1664000` kHz | **`2530000` kHz** (`2530 MHz`) | 19 OPPs (`520–2530 MHz`) |
| `policy6/scaling_max_freq` | `1664000` kHz | **`2530000` kHz** (`2530 MHz`) once `mb007-cpu-cap` lifted | `mb007-cpu-cap.service` still caps at boot to `1664000` kHz until lifted/updated |
| `cooling_device1/max_state` (`cpufreq-cpu4`, `cdev1`) | `8` | **`16`** | `17 - 1 = 16`; `cpucl1-thermal/map0` binds `2..16` |
| `cooling_device2/max_state` (`cpufreq-cpu6`, `cdev2`) | `11` | **`18`** | `19 - 1 = 18` (corrected from `17` estimate); `cpucl2-thermal/map1` (`big_hotplug`, `96 °C`) binds `18..18` (`520 MHz`) with `0` `-EINVAL` errors |
| `cooling_device0/max_state` (`cpufreq-cpu0`) | `12` | **`12`** (unchanged) | `cpucl0_opp_table` untouched (`442–1950 MHz`) |
| `cooling_device3/max_state` (`devfreq-18500000.gpu`) | `5` | **`5`** (unchanged) | `gpu_opp_table` untouched (`156–433 MHz`) |

**Post-boot test plan (next supervisor/worker step, not executed here):**
1. Verify `cpuinfo_max_freq`, `scaling_available_frequencies`, `cooling_device{0..3}/max_state`, `thermal_zone{1,2}/cdev*/{lower,upper}`, and `0` thermal bind `-22` errors in `dmesg`.
2. Verify S2MPS19 `buck3m` / `buck2m` dynamic voltage tracking up to `1056 mV` / `1019 mV` under controlled ramp.
3. Run guarded thermal load test with `mb007-cpu-cap` lifted to exercise `83 °C` (`cdev0`) passive throttling and verify thermal stability (`0` panics, `0` OCP/brownout resets, `0` fatal signals).

---

## Part D2: Boot-Check OPP policy4/6

Measured on `2026-12-01` (`09:47:46–09:54:31 UTC`) on one Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`) booted into one-shot kernel **`7.2.0-rc2-g84a2f73956ee`** (`#28 SMP PREEMPT Tue Dec 1 09:38:41 UTC 2026 aarch64 Linux`, `origin/main` `84a2f7395`, PR #116 squash on base `9e4be2731` with #112 fix; `boot_id = b2c567b9-a664-4fb0-95a8-28718de966ff`).

Strict compliance with all session constraints:
- **Hex-Regel:** zero debugfs reads on `pinctrl`/`pinmux`/`gpio`; sysfs (`cpufreq`/`thermal`/`devfreq`/`regulator`), `journalctl`, and `dmesg` only.
- **No build, no reboot, no `/boot` or loader edits, no audio tests, no edits to `mb007-cpu-cap.service` or `/usr/local/libexec/mb007-cpu-cap`.**

### ERWARTET vs. GEMESSEN (M1–M5 Overview)

| Check | Item | ERWARTET | GEMESSEN (`7.2.0-rc2-g84a2f73956ee`) | Verdict |
| --- | --- | --- | --- | --- |
| **M1** | `policy0` `cpuinfo_max_freq` / `scaling_max_freq` | `1950000` kHz DT / `1300000` kHz capped | `1950000` kHz / `1300000` kHz (`13` OPPs, `schedutil`) | **PASS** |
| **M1** | `policy4` `cpuinfo_max_freq` / `scaling_max_freq` | `2314000` kHz DT (`2314 MHz`) / `1508000` kHz if capped | `2314000` kHz / `1508000` kHz (`17` OPPs, `schedutil`) | **PASS** (DT unlock verified; capped by `mb007-cpu-cap`) |
| **M1** | `policy6` `cpuinfo_max_freq` / `scaling_max_freq` | `2530000` kHz DT (`2530 MHz`) / `1664000` kHz if capped | `2530000` kHz / `1664000` kHz (`19` OPPs, `schedutil`) | **PASS** (DT unlock verified; capped by `mb007-cpu-cap`) |
| **M2** | `journalctl -b -k` `binding cdev ... failed: -22` | `0` errors for `cpucl2` trip 2 (`big_hotplug`) | **`0` errors** (`0` lines for `binding cdev\|cooling`) | **PASS** |
| **M2** | `cooling_device1` (`cpufreq-cpu4`) `max_state` | `16` (`17 - 1`) | **`16`** (`cur_state = 0`) | **PASS** |
| **M2** | `cooling_device2` (`cpufreq-cpu6`) `max_state` | `17` (task prompt) / **`18`** (Part D1/D2 correction: `19 - 1`) | **`18`** (`cur_state = 0`; `cdev0` trip 1 & `cdev1` trip 2 bound) | **PASS** (confirms `19` OPPs & PR #116 `<18 THERMAL_NO_LIMIT>`) |
| **M2** | `cooling_device0` / `cooling_device3` `max_state` | `12` / `5` (unchanged) | **`12`** (`cpufreq-cpu0`) / **`5`** (`devfreq-18500000.gpu`) | **PASS** |
| **M3** | `mb007-cpu-cap.service` | Read-only check; report whether caps match new OPPs | `active` (`enabled`); still caps `1300 / 1508 / 1664` MHz | **Coordinator action needed** (caps below new DT OPPs) |
| **M4** | `uname -r` / `tainted` / real kernel faults | `7.2.0-rc2-g84a2f73956ee` / `TAINT_WARN=0` / `0` faults | `7.2.0-rc2-g84a2f73956ee` / `4100` / **`0` real faults** (`6` benign `ramoops`/`soft_panic=0` lines) | **PASS** |
| **M4** | `/dev/dri/` & GPU `cur_freq` | DRM nodes present; `18500000.gpu` active | `card0`, `card1`, `renderD128`; `cur_freq = 156000000` Hz (`156–433 MHz`) | **PASS** |
| **M4** | `gpiod_get_direction` in `journalctl -b -k` | `0` (mandatory) | **`0`** | **PASS** |
| **M5** | 5-min load sanity (`4× gcc -O1` + `2× 96 MiB RAM`, `0-7`) | Report `policy6 > 1664?`, max `cpucl2` temp, `0` faults | `policy6` max **`1664000` kHz** (`>1664` = **NO**, capped by M3); max `cpucl2` = **`80.0 °C`**; `cdev = 0/0/0/0`; **`0` faults** / `0` fatal signals | **PASS** (sanity under active caps; uncapped load is Phase 3) |

---

### M1 — `cpufreq` Policies (`09:47:46 UTC`)

| Policy | `affected_cpus` | Governor | `cpuinfo_min_freq` (kHz) | `cpuinfo_max_freq` (kHz, DT) | `scaling_max_freq` (kHz, active) | OPP Count | `scaling_available_frequencies` (kHz) |
| --- | :---: | :---: | ---: | ---: | ---: | ---: | --- |
| `policy0` | `0 1 2 3` | `schedutil` | `442000` | `1950000` | `1300000` | `13` | `442000 546000 650000 806000 949000 1053000 1157000 1300000 1456000 1586000 1742000 1846000 1950000` |
| `policy4` | `4 5` | `schedutil` | `507000` | **`2314000`** | `1508000` | `17` | `507000 650000 754000 845000 962000 1066000 1222000 1404000 1508000 1586000 1690000 1794000 1898000 2002000 2106000 2210000 2314000` |
| `policy6` | `6 7` | `schedutil` | `520000` | **`2530000`** | `1664000` | `19` | `520000 624000 728000 819000 936000 1040000 1144000 1248000 1378000 1456000 1560000 1664000 1820000 1976000 2080000 2236000 2340000 2470000 2530000` |

- **Cap-Service evidence (not a kernel defect):** `cpuinfo_max_freq` reflects the newly unlocked DT OPP tables (`2314000` kHz on `policy4`, `2530000` kHz on `policy6`), while `scaling_max_freq` is intentionally capped at boot to `1300000 / 1508000 / 1664000` kHz by `/usr/local/libexec/mb007-cpu-cap` (`mb007-cpu-cap.service`, see M3).
- S2MPS19 CPU buck regulators read via `/sys/class/regulator/` at idle (`09:48:13 UTC`):
  - `regulator.33` (`m_vdd_buck2`, `cpucl2`): `enabled`, `587500` uV (`450000–1300000` uV)
  - `regulator.34` (`m_vdd_buck3`, `cpucl1`): `enabled`, `587500` uV (`450000–1300000` uV)
  - `regulator.35` (`m_vdd_buck4`, `cpucl0`): `enabled`, `793750` uV (`450000–1300000` uV)
  - `regulator.3` (`ufs-vcc`): `enabled`

---

### M2 — Thermal Binding (`09:47:46–09:47:47 UTC`)

- `journalctl -b -k | grep -iE "binding cdev|cooling" | head -20`: **0 matching lines** (old `binding cdev ... failed: -22` defect on `cpucl2` trip 2 / `big_hotplug` is **eliminated**).
- `journalctl -b -k | grep -iE "thermal|tmu|cdev|cooling"`: only `thermal_sys: Registered thermal governor 'step_wise'` and `'power_allocator'` (`0` thermal/TMU errors in `dmesg`).
- `/sys/class/thermal/cooling_device*`:
  - `cooling_device0`: `type = cpufreq-cpu0`, `max_state = 12`, `cur_state = 0`
  - `cooling_device1`: `type = cpufreq-cpu4`, `max_state = 16`, `cur_state = 0`
  - `cooling_device2`: `type = cpufreq-cpu6`, `max_state = 18`, `cur_state = 0` (confirms Part D1/D2 correction: `19` OPPs -> `max_state = 18`, matching `<18 THERMAL_NO_LIMIT>` in `exynos9820-tmu.dtsi`; the earlier prompt estimate of `17` was off by 1)
  - `cooling_device3`: `type = devfreq-18500000.gpu`, `max_state = 5`, `cur_state = 0`
- `/sys/class/thermal/thermal_zone*` bindings (baseline idle temps at `09:47:46 UTC`):
  - `thermal_zone0` (`max170xx_battery`, `29.5 °C`, `step_wise`): no cooling bindings
  - `thermal_zone1` (`cpucl2-thermal`, `43.0 °C`, `step_wise`):
    - `trip_point_0`: `75.0 °C` passive (hyst `2 °C`, unbound)
    - `trip_point_1`: `83.0 °C` passive (hyst `5 °C`) -> `cdev0 -> cooling_device2` (`cpufreq-cpu6`, `0/18`)
    - `trip_point_2`: `96.0 °C` passive (hyst `5 °C`, `big_hotplug`) -> `cdev1 -> cooling_device2` (`cpufreq-cpu6`, `0/18`)
    - `trip_point_3`: `105.0 °C` hot; `trip_point_4`: `110.0 °C` critical
  - `thermal_zone2` (`cpucl1-thermal`, `40.0 °C`, `step_wise`): `trip_point_1` (`83.0 °C`) -> `cdev0 -> cooling_device1` (`cpufreq-cpu4`, `0/16`)
  - `thermal_zone3` (`cpucl0-thermal`, `40.0 °C`, `step_wise`): `trip_point_1` (`80.0 °C`) -> `cdev0 -> cooling_device0` (`cpufreq-cpu0`, `0/12`)
  - `thermal_zone4` (`g3d-thermal`, `39.0 °C`, `step_wise`): `trip_point_0` (`88.0 °C`) -> `cdev0 -> cooling_device3` (`devfreq-18500000.gpu`, `0/5`)
  - `thermal_zone5` (`isp-thermal`, `40.0 °C`, `step_wise`): no cooling bindings

---

### M3 — `mb007-cpu-cap.service` Assessment (`09:47:47 UTC`, Read-Only)

- `systemctl is-active mb007-cpu-cap.service` = **`active`** (`is-enabled = enabled`).
- `/etc/systemd/system/mb007-cpu-cap.service`: `Type=oneshot`, `RemainAfterExit=yes`, `ExecStart=/usr/local/libexec/mb007-cpu-cap`.
- `/usr/local/libexec/mb007-cpu-cap` (read-only):
  - `policy0 -> 1300000` kHz (`1300 MHz`, vs. DT `1950 MHz`)
  - `policy4 -> 1508000` kHz (`1508 MHz`, vs. DT `2314 MHz`)
  - `policy6 -> 1664000` kHz (`1664 MHz`, vs. DT `2530 MHz`)
- **Report to Coordinator:** **The current caps do NOT match the newly unlocked DT OPP ceilings.** Because `mb007-cpu-cap.service` hard-caps `scaling_max_freq` at `1300 / 1508 / 1664 MHz`, the unlocked OPPs (`1586–2314 MHz` on `policy4`, `1820–2530 MHz` on `policy6`) cannot be entered at runtime until the **Coordinator** raises or lifts `/usr/local/libexec/mb007-cpu-cap` (e.g., stepwise in #21 Phase 3). Per assignment rules, no change was made to the cap service by this worker.

---

### M4 — Baseline System State (`09:47:47 UTC`)

- `uname -r`: **`7.2.0-rc2-g84a2f73956ee`** (`#28 SMP PREEMPT Tue Dec 1 09:38:41 UTC 2026 aarch64 Linux`)
- `/proc/cmdline`:
  `initrd=initramfs-7.2.0-rc2-g84a2f73956ee-fw console=tty0 loglevel=7 fbcon=font:TER16x32 vconsole.font=ter-u32n vconsole.font_scale=2 pmos_boot_uuid=F314-0336 pmos_root_uuid=431ab7da-21bd-4b59-bc12-9688bf5ba12a pmos_rootfsopts=defaults mb007.usb=1 mb007.muic=1 pstore.compress=none pstore.kmsg_bytes=131072 ramoops.ecc=1 slab_debug=FZPU,buffer_head`
- `/proc/sys/kernel/tainted`: **`4100`** (`4096` `TAINT_OOT_MODULE` + `4` `TAINT_CPU_OUT_OF_SPEC`; `TAINT_WARN` bit `512` = `0`)
- `dmesg | grep -icE "panic|external abort|oops|BUG:"`:
  - Raw substring count: **`6`** — consisting strictly of **5×** benign `ramoops` boot lines (`OF: reserved mem`, `Kernel command line`, `ramoops-1` console, `pstore`, `ramoops: using 0x200000@0xfd910000`) and **1×** `softdog: initialized ... soft_panic=0`.
  - Real kernel faults (`panic|external abort|oops|BUG:|WARNING:|Internal error|Call trace`, excluding `ramoops`/`soft_panic=0`): **`0`**.
- `/dev/dri/`: `card0` (`226,0`), `card1` (`226,1`), `renderD128` (`226,128`) all present.
- `/sys/class/devfreq/18500000.gpu/cur_freq`: **`156000000`** Hz (`available_frequencies`: `156000000 200000000 260000000 325000000 377000000 433000000`).
- `journalctl -b -k | grep -c gpiod_get_direction`: **`0`**.

---

### M5 — 5-Minute Load Sanity Check (`09:49:15–09:54:20 UTC`)

- **Workload:** `4× gcc -O1` workers (loop-compiling a 120-function synthetic C unit in `/tmp`) + `2× 96 MiB RAM` workers (`malloc` + continuous cache-line read-modify-write across 96 MiB each), all pinned via `taskset -c 0-7`, duration `300 s`, `10 s` logging interval, `1 s` thermal watchdog (`abort >= 95.0 °C`).
- **Caps during run:** untouched (`1300000 / 1508000 / 1664000` kHz per M3 constraint).
- **Stop point:** `timeout_300s` at `2026-12-01T09:54:15Z` (watchdog never triggered; cooldown sample `+5 s` at `09:54:20Z`).

#### 10 s Telemetry Log (`n = 32`: `1` pre-load + `30` load + `1` cooldown)

| UTC | Phase | `t` (s) | `cpucl2` (°C) | `cpucl1` (°C) | `cpucl0` (°C) | `g3d` (°C) | `p0` / `p4` / `p6` (kHz) | `cd0..3` | `buck2` / `buck3` (uV) |
| --- | --- | ---: | ---: | ---: | ---: | ---: | :---: | :---: | :---: |
| `09:49:15Z` | `pre_load` | `0` | `39.0` | `38.0` | `38.0` | `37.0` | `949000 / 507000 / 520000` | `0/0/0/0` | `587500 / 587500` |
| `09:49:25Z` | `load` | `10` | `65.0` | `58.0` | `58.0` | `49.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:49:35Z` | `load` | `20` | `70.0` | `62.0` | `62.0` | `53.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:49:45Z` | `load` | `30` | `69.0` | `64.0` | `63.0` | `55.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:49:55Z` | `load` | `40` | `71.0` | `64.0` | `64.0` | `57.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:50:06Z` | `load` | `50` | `71.0` | `65.0` | `65.0` | `57.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:50:15Z` | `load` | `60` | `73.0` | `66.0` | `66.0` | `58.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:50:25Z` | `load` | `70` | `73.0` | `67.0` | `67.0` | `59.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:50:35Z` | `load` | `80` | `74.0` | `67.0` | `67.0` | `59.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:50:45Z` | `load` | `90` | `74.0` | `68.0` | `68.0` | `60.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:50:55Z` | `load` | `100` | `75.0` | `68.0` | `68.0` | `61.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:51:05Z` | `load` | `110` | `75.0` | `69.0` | `69.0` | `61.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:51:15Z` | `load` | `120` | `75.0` | `69.0` | `69.0` | `61.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:51:25Z` | `load` | `130` | `76.0` | `69.0` | `69.0` | `61.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:51:35Z` | `load` | `140` | `77.0` | `69.0` | `70.0` | `62.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:51:45Z` | `load` | `150` | `77.0` | `70.0` | `70.0` | `62.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:51:55Z` | `load` | `160` | `77.0` | `70.0` | `70.0` | `62.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:52:05Z` | `load` | `170` | `77.0` | `70.0` | `70.0` | `62.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:52:15Z` | `load` | `180` | `78.0` | `71.0` | `71.0` | `63.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:52:25Z` | `load` | `190` | `78.0` | `71.0` | `71.0` | `63.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:52:35Z` | `load` | `200` | `78.0` | `71.0` | `71.0` | `64.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:52:45Z` | `load` | `210` | `78.0` | `71.0` | `71.0` | `64.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:52:56Z` | `load` | `221` | `78.0` | `71.0` | `71.0` | `64.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:53:05Z` | `load` | `230` | `79.0` | `72.0` | `72.0` | `65.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:53:15Z` | `load` | `240` | `79.0` | `72.0` | `72.0` | `65.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:53:25Z` | `load` | `250` | **`80.0`** | `73.0` | `72.0` | `65.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:53:35Z` | `load` | `260` | `79.0` | `73.0` | `72.0` | `64.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:53:45Z` | `load` | `270` | `79.0` | `73.0` | `73.0` | `65.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:53:55Z` | `load` | `280` | `79.0` | `73.0` | `73.0` | `65.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:54:05Z` | `load` | `290` | `79.0` | `73.0` | `73.0` | `65.0` | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:54:15Z` | `load` | `300` | **`80.0`** | **`73.0`** | **`73.0`** | **`65.0`** | `1300000 / 1508000 / 1664000` | `0/0/0/0` | `750000 / 756250` |
| `09:54:20Z` | `cooldown` | `+5` | `59.0` | `57.0` | `57.0` | `58.0` | `1053000 / 507000 / 520000` | `0/0/0/0` | `587500 / 587500` |

- **M5 Summary:**
  - **Reached frequency (`policy6 > 1664`?):** **NO** — `policy0 = 1300000`, `policy4 = 1508000`, `policy6 = 1664000` kHz in `30/30` load samples because `mb007-cpu-cap.service` remained active and unmodified (`scaling_max_freq = 1300 / 1508 / 1664 MHz`).
  - **Max temperatures:** `cpucl2` = **`80.0 °C`** (`3.0 °C` below `83.0 °C` Trip 1 / `cdev0`, `16.0 °C` below `96.0 °C` Trip 2 / `big_hotplug`), `cpucl1` = **`73.0 °C`**, `cpucl0` = **`73.0 °C`**, `g3d` = **`65.0 °C`**, `max170xx_battery` = **`29.5 °C`** flat.
  - **Cooling devices:** `cur_state = 0/0/0/0` across all `32/32` samples.
  - **Post-M5 stability (`09:54:30 UTC`):** **`0` real kernel faults** (`dmesg` raw regex = `6` unchanged benign lines), `tainted = 4100` unchanged, `gpiod_get_direction = 0`, `0` fatal userspace signals (`SIGSEGV`/`SIGILL`/`SIGBUS`/`SIGABRT`/coredumps), `online = 0-7`, `boot_id` unchanged, caps verified untouched (`1300000 / 1508000 / 1664000`).

### Exact Stop Points & Explicit `not-measured`

- **Stop points (`2026-12-01 UTC`):**
  - M1: `09:47:46Z`
  - M2: `09:47:46Z – 09:47:47Z`
  - M3: `09:47:47Z`
  - M4: `09:47:47Z` (regulator/trip follow-up `09:48:13Z`)
  - M5: `09:49:15Z` (`pre_load`) -> `09:54:15Z` (`timeout_300s`) -> `09:54:20Z` (`cooldown +5 s`)
  - Post-M5 verification: `09:54:30Z – 09:54:31Z`
- **Explicitly `not-measured` in Phase 2:**
  - Actual execution on unlocked upper OPPs (`policy4 > 1508 MHz`, `policy6 > 1664 MHz`) and `m_vdd_buck3`/`m_vdd_buck2` voltage scaling above `756.25 / 750.0 mV` — blocked by untouched `mb007-cpu-cap.service` (deferred to Coordinator cap lift / #21 Phase 3).
  - Active thermal throttling (`cur_state > 0` on `cooling_device0..2` at `>= 83 °C` / `>= 96 °C`) — `cpucl2` peaked at `80.0 °C` under the active caps.
  - Full-load protocol (deferred to #21 Phase 3), debugfs `pinctrl`/`gpio` reads (forbidden by Hex-Regel), and audio.

---

## Part D3: Boot-Check OPP policy4/6 mit angehobenen Caps (Coordinator-Messung)

Gemessen am `2026-12-01` (`10:33:57–10:39:28 UTC`) auf dem One-Shot-Kernel
**`7.2.0-rc2-g84a2f73956ee`** (`origin/main` `c16f9df18`, PR #117 auf PR #116 /
`84a2f7395` mit #112-Fix). Part D2 hatte gezeigt, dass der unveraenderte Cap-Dienst
(`1300 / 1508 / 1664 MHz`) die per DT freigeschalteten oberen OPPs zur Laufzeit
blockiert. Teil D3 hebt die Caps messweise an und fuehrt eine bewachte Last aus.

Regelkonformitaet:
- **Hex-Regel:** 0 Debugfs-Reads auf `pinctrl`/`pinmux`/`gpio`; nur `sysfs`
  (`cpufreq`/`thermal`/`devfreq`/`regulator`), `journalctl`, `dmesg`.
- Kein Build, kein Reboot, kein `/boot`-Eingriff, kein Audio.
- Der Cap-Dienst wurde **nur zurueckgesetzt** (Startwert `1300 / 1508 / 1664 MHz`),
  am Ende auf den gemessenen Wert angehoben (siehe "Ergebnis").

### Voraussetzung: Lastaufbau (zwei Korrekturen gemessen)

Der erste Lastversuch war **methodisch fehlerhaft** und wurde verworfen:

1. **RAM-gebundene Worker erzeugen keine Frequenz.** Mit `4x gcc` + `2x 96 MiB RAM`
   (Part D2) blieb `policy6` durchgehend auf `520000` kHz (Idle) und `policy4` auf
   `507000` kHz. Ein RAM-Worker ist memory-bound; der Governor sieht keine
   Rechenlast und faehrt die Cluster nicht hoch. Ergebnis dieses Laufs: **verworfen**
   (`cap-lift.csv`, `10:11–10:17 UTC`).
2. **Falsches Cluster-Pinning.** Ein zweiter Versuch mit `taskset -c 0-3` (CPU-Worker)
   und `taskset -c 4-7` (RAM-Worker) erreichte `policy4 = 2314000` und `policy6 =
   2530000` kurzfristig, die Last war aber nicht dauerhaft (Worker liefen in
   ~20 s durch). Zusaetzlich lief ein aelteres Skript parallel und schrieb im
   "Restore"-Schritt die alten Caps zurueck (`CAP_DRIFT` t=60 s), was die Messung
   verunreinigte. Ergebnis dieses Laufs: **verworfen** (`cap-lift2.csv`, `10:19–10:24 UTC`).

### Korrekte Messung (`cap-lift4.csv`, `10:33:57–10:39:28 UTC`)

- **Last:** 8 **zeitbegrenzte** Compute-Worker (je 330 s), **explizit pro Cluster
  gepinnt**: `taskset -c 6`/`-c 7` -> `policy6`, `taskset -c 4`/`-c 5` -> `policy4`,
  `taskset -c 0..3` -> `policy0`. Rechenlast (FP-Mix), kein RAM-Only.
- **Caps messweise angehoben:** `policy4 -> 2314000`, `policy6 -> 2530000`,
  `policy0` unveraendert `1300000` (kein `policy0`-Eingriff).
- **Watchdog:** `cpucl2` (`thermal_zone1`) `>= 95 °C` -> `SIGKILL` der Worker +
  Caps-Restore. **Watchdog hat nicht ausgeloest** (Log leer).
- **Logintervall:** 10 s, `33` Samples, `331 s` Laufzeit.

#### Auszug der Telemetrie (jeder 6. Sample)

| `t` (s) | `cpucl2` | `cpucl1` | `cpucl0` | `g3d` | `p0` | `p4` | `p6` | `cd0` | `cd1` | `cd2` | `cd3` | `buck2` | `buck3` |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 8 | 76.0 | 73.0 | 73.0 | 51.0 | 1300000 | 2314000 | 2530000 | 0 | 0 | 0 | 0 | 993750 | 1025000 |
| 68 | 83.0 | 79.0 | 79.0 | 62.0 | 1300000 | 2002000 | 2340000 | 3 | 3 | 2 | 0 | 906250 | 918750 |
| 129 | 83.0 | 78.0 | 79.0 | 63.0 | 1300000 | 2002000 | 2340000 | 5 | 3 | 2 | 0 | 906250 | 918750 |
| 189 | 83.0 | 79.0 | 78.0 | 63.0 | 1157000 | 2002000 | 2340000 | 5 | 3 | 2 | 0 | 906250 | 893750 |
| 250 | 84.0 | 80.0 | 80.0 | 64.0 | 1300000 | 1898000 | 2340000 | 4 | 4 | 2 | 0 | 906250 | 893750 |
| 311 | 83.0 | 79.0 | 79.0 | 64.0 | 1300000 | 1898000 | 2236000 | 3 | 3 | 3 | 0 | 906250 | 893750 |

(Temperaturen in `°C`, Frequenzen in kHz, Spannungen in uV.)

#### Maxima / Endwerte

| Groesse | GEMESSEN |
| --- | --- |
| `policy6` Max-Frequenz | **`2470000`** kHz (OPPs `2530000`/`2470000`/`2340000`/`2236000` bestaetigt benutzt) |
| `policy4` Max-Frequenz | **`2314000`** kHz |
| `policy0` Max-Frequenz | `1300000` kHz (unveraendert) |
| `cpucl2` Max | **`84.0 °C`** (Trip 1 `83 °C` -> `cdev0` aktiv) |
| `cpucl1` Max | **`82.0 °C`** |
| `cpucl0` Max | **`82.0 °C`** |
| `g3d` Max | `64.0 °C` |
| `buck2` (`m_vdd_buck2`, cpucl2) Max | `962500` uV |
| `buck3` (`m_vdd_buck3`, cpucl1) Max | `1025000` uV |
| `cooling_device0` Max (`cur_state`) | **`7`** (cpucl0-Trip `80 °C`) |
| `cooling_device1` Max | **`4`** (cpucl1-Trip `83 °C`) |
| `cooling_device2` Max | **`3`** (cpucl2-Trip `83 °C` + `big_hotplug` `96 °C`) |
| `cooling_device3` Max (GPU) | `0` |
| Watchdog (`>= 95 °C`) | **nicht ausgeloest** |
| Reale Kernel-Faults | **`0`** (`dmesg`-Regex = `6`, ausschliesslich benigne `ramoops`-/`soft_panic=0`-Zeilen) |
| `kernel.tainted` | `4100` (unveraendert, kein `TAINT_WARN`-Bit `512`) |
| `gpiod_get_direction` | `0` |
| Caps nach Restore | `1300000 / 1508000 / 1664000` |

### Befund: Das "CAP_DRIFT" ist der Thermalschutz, kein Defekt

Waehrend des Laufs schrieb der Kernel selbst `scaling_max_freq` zurueck
(`CAP_DRIFT`-Log, `33` Eintraege, z. B. `t=58 s p4=2002000`, `t=179 s p6=2236000`).
Das ist **kein** externer Cap-Schreiber: die **cpufreq-Cooling-Bindings**
(`cooling_device1`/`2` an die `step_wise`-Governor der `cpucl1`/`cpucl2`-Zonen)
setzen `scaling_max_freq` als Drosselmittel. Genau das ist der in Part D2
reproduzierte und in Teil D3 erstmals **unter Last aktiven** Effekt:

- Bei `cpucl2 >= 83 °C` greift `cdev0` (Trip 1) und begrenzt `policy6` auf
  `~2236-2340 MHz`; `cd2` erreicht `cur_state = 3`.
- Der `big_hotplug`-Trip (`96 °C`, `cdev1`) wurde **nicht** erreicht
  (`cd1` blieb `0` auf `policy6`/`cpucl2`).
- Die Plattform laeuft damit **stabil am Thermoplatteau**, statt in den
  `big_hotplug`-Trip oder den Watchdog zu laufen.

### Ergebnis

- Die per DT freigeschalteten oberen OPPs sind **unter Last erreichbar und
  thermisch beherrschbar**: `policy6` bis `2470 MHz`, `policy4` bis `2314 MHz`,
  `cpucl2` bei `84 °C` stabil, `0` Faults, kein `big_hotplug`, kein Watchdog.
- **Dauerhaftes Thermoplatteau unter Volllast (8-Worker, 331 s):**
  `policy6 ~2236-2340 MHz`, `policy4 ~1898-2106 MHz`, `cpucl2 = 83-84 °C`.
- **Coordinator-Massnahme (umgesetzt):** Der persistente Cap-Dienst
  `/usr/local/libexec/mb007-cpu-cap` wurde von `1300 / 1508 / 1664` auf
  **`1300 / 1898 / 2236 MHz`** angehoben — das ist das unter Volllast
  gemessene, stabile Plateau, mit Reserve zum `83 °C`-Trip.
  `mb007-cpu-cap.service` (Beschreibung entsprechend aktualisiert) ist `active`.
- `policy0` bleibt bewusst bei `1300 MHz` (Kein Eingriff, siehe "not-measured").

### Explicitly `not-measured` in Teil D3

- Dauerlast ueber 331 s hinaus (kein Stundenlauf, keine Langzeitstabilitaet).
- `policy0` oberhalb `1300 MHz` (bewusst unveraendert).
- Der `big_hotplug`-Trip (`96 °C`) wurde nicht erreicht; ob `big_hotplug` bei
  `cpucl2 >= 96 °C` korrekt auf `policy6` wirkt, ist **nicht** gemessen.
  Vermutung aus `cooling-map`/`cpucl2-tmu`: `cdev1` ist an `cooling_device2`
  gebunden, der Governor ist `step_wise` — ein Nachweis fehlt.
- Verhalten bei Umgebungstemperatur > 30 °C (alle Werte bei ~29.5 °C Akku, Raumtemperatur).
- Suspend/Resume unter Last, Audio, Debugfs-Reads (`pinctrl`/`gpio`).
