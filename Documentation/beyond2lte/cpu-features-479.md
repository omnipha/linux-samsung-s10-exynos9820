# `beyond2lte`: Relax Benign Exynos 9820 Mongoose M4 CPU Feature Mismatches (Issue #479)

Elimination of spurious secondary-CPU `SANITY CHECK` warnings and permanent
`TAINT_CPU_OUT_OF_SPEC` kernel taint on Galaxy S10+ (`beyond2lte`, unit
`mb007`, Exynos 9820) for
[omnipha/linux-samsung-s10-exynos9820#479](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/479).

Every statement below is either **measured** (directly observed on `mb007`) or
**in-tree** (verified in repository source).

---

## 1. Root Cause (`measured` + `in-tree`)

- Exynos 9820 boots on Cortex-A55 (`MIDR 0x411fd050`, CPU0) and brings up two
  Samsung Mongoose M4 big cores (`MIDR 0x531f0030`, CPU6 and CPU7) whose ID
  registers differ from CPU0 in `6` `FTR_STRICT` non-security fields whose
  sanitised system values already converge cleanly via `arm64_ftr_safe_value()`.
- **Baseline (`7.3.8-g91626bb030c0`, `boot_id=4a9d2c31-6185-48d0-8332-9ac74378b950`):**
  - `12` `"CPU features: SANITY CHECK: Unexpected variation in ..."` warnings
    at `t=0.024 s` (`6` registers × `2` Mongoose M4 cores, `CPU6` and `CPU7`),
    followed by `CPU features: Unsupported CPU feature variation detected.`.
  - `/proc/sys/kernel/tainted` = `4100` (`TAINT_CPU_OUT_OF_SPEC` bit 2 `4` +
    `s10_cp_boot` `TAINT_OOT_MODULE` bit 12 `4096`).

| Register | Boot CPU (`0x411fd050`, CPU0) | Mongoose M4 (`0x531f0030`, CPU6/7) | Differing field(s) | Relaxation mechanism (`20c37f359a476`) |
|---|---|---|---|---|
| `SYS_CTR_EL0` | `0x00000094448004` | `0x00000084448004` | `IDC` | `relax_cpu_ftr_reg(SYS_CTR_EL0, CTR_EL0_IDC_SHIFT)` |
| `SYS_ID_AA64DFR0_EL1` | `0x00000010305408` | `0x00000010305418` | `TraceVer` | `regp->strict_mask &= ~ID_AA64DFR0_EL1_TraceVer_MASK` |
| `SYS_ID_AA64ISAR1_EL1` | `0x00000000100001` | `0x00000000000001` | `LRCPC` | `relax_cpu_ftr_reg(SYS_ID_AA64ISAR1_EL1, ID_AA64ISAR1_EL1_LRCPC_SHIFT)` |
| `SYS_ID_AA64MMFR1_EL1` | `0x00000010212122` | `0x00000010211102` | `HPDS`, `VMIDBits` | `relax_cpu_ftr_reg()` on `ID_AA64MMFR1_EL1_HPDS_SHIFT` & `ID_AA64MMFR1_EL1_VMIDBits_SHIFT` |
| `SYS_ID_DFR0_EL1` | `0x00000004010088` | `0x00000004011088` | `CopTrc` | `relax_cpu_ftr_reg(SYS_ID_DFR0_EL1, ID_DFR0_EL1_CopTrc_SHIFT)` |
| `SYS_ID_MMFR4_EL1` | `0x00000000021110` | `0x00000000001110` | `HPDS` | `relax_cpu_ftr_reg(SYS_ID_MMFR4_EL1, ID_MMFR4_EL1_HPDS_SHIFT)` |

---

## 2. Implementation (`in-tree`, commit `20c37f359a476`)

- [`arch/arm64/kernel/cpufeature.c`](../../arch/arm64/kernel/cpufeature.c):
  - Uses mainline `relax_cpu_ftr_reg(sys_id, field)` (which looks up `ftr_bits`
    by `shift` and clears `arm64_ftr_mask(ftrp)` from `regp->strict_mask`)
    inside `relax_exynos9820_ftr_regs()`, gated on
    `of_machine_is_compatible("samsung,exynos9820")` and called from
    `init_cpu_features()` after `init_32bit_cpu_features()`.
  - Clears `strict_mask` via `relax_cpu_ftr_reg()` for `SYS_CTR_EL0`
    (`CTR_EL0_IDC_SHIFT`), `SYS_ID_AA64ISAR1_EL1`
    (`ID_AA64ISAR1_EL1_LRCPC_SHIFT`), `SYS_ID_AA64MMFR1_EL1`
    (`ID_AA64MMFR1_EL1_HPDS_SHIFT`, `ID_AA64MMFR1_EL1_VMIDBits_SHIFT`),
    `SYS_ID_DFR0_EL1` (`ID_DFR0_EL1_CopTrc_SHIFT`), and `SYS_ID_MMFR4_EL1`
    (`ID_MMFR4_EL1_HPDS_SHIFT`).
  - Clears `ID_AA64DFR0_EL1_TraceVer_MASK` on `SYS_ID_AA64DFR0_EL1`
    `strict_mask` directly (because `TraceVer` is intentionally omitted from
    `ftr_id_aa64dfr0[]` so KVM hides CoreSight trace registers from guests).
  - Leaves all security-relevant / PAC fields (`API`, `APA`, `GPI`, `GPA`) and
    `FTR_EXACT` fields untouched.
- [`arch/arm64/kernel/cpu_errata.c`](../../arch/arm64/kernel/cpu_errata.c):
  - Preserves `CTR_EL0_IDC_MASK` in `has_mismatched_cache_type()` and
    `cpu_enable_trap_ctr_access()` (`arm64_ftr_reg_ctrel0.strict_mask | CTR_EL0_IDC_MASK`)
    so `ARM64_MISMATCHED_CACHE_TYPE` continues trapping userspace `CTR_EL0`
    reads on cores reporting `IDC=1`.

---

## 3. Verification on `mb007` (`measured`)

### 3.1 One-shot test boot (`debian-s10-test.conf`, `boot_id=33ef2cff-177b-4d5e-befc-9c9c78ccefa3`)

Measured after booting `7.3.8-gf5f4122be0a6` via armed
`LoaderEntryOneShot=debian-s10-test.conf`:

- **CPU features, taint, and CTR_EL0 trapping:**
  - `uname -r` = `7.3.8-gf5f4122be0a6`.
  - `sudo dmesg | grep -c "SANITY CHECK"` = `0` (down from `12`).
  - `sudo dmesg | grep -i "Mismatched cache type"` =
    `[    0.024300] CPU features: detected: Mismatched cache type (CTR_EL0)`.
  - `/proc/sys/kernel/tainted` = `4096` (`TAINT_CPU_OUT_OF_SPEC` bit 2 clear;
    only `TAINT_OOT_MODULE` bit 12 from `s10_cp_boot` remains).
  - `grep -m1 '^Features' /proc/cpuinfo` unchanged:
    `fp asimd evtstrm aes pmull sha1 sha2 crc32 atomics fphp asimdhp cpuid asimdrdm dcpop asimddp`.
  - `LD_SHOW_AUXV=1 /bin/true` unchanged: `AT_HWCAP: 111fff`, `AT_HWCAP2: 0x0`,
    `AT_HWCAP3: 0x0`.
- **Crypto self-tests ([arm64-crypto-ce-292.md](arm64-crypto-ce-292.md)):**
  - `/proc/crypto`: `51/51` registered entries report `selftest : passed`
    (including `gcm-aes-ce`, `rfc4106-gcm-aes-ce`, `ccm-aes-ce`, `xts-aes-ce`,
    `xctr-aes-ce`, `ctr-aes-ce`, `cbc-aes-ce`, `ecb-aes-ce`, `cts-cbc-aes-ce`,
    and `essiv-cbc-aes-sha256-ce`).
  - `sudo journalctl -k -b 0 | grep -E 'alg:|crypto'` has `0` `alg:` errors.
- **System & hardware health:**
  - `systemd-analyze`:
    `16.570s (firmware) + 5.280s (loader) + 4.990s (kernel) + 4.724s (userspace) = 31.566s`
    (`graphical.target reached after 4.688s in userspace`).
  - `systemctl is-system-running` = `running`; `0` failed units (`system`,
    `debian@1000`, `user@10000`).
  - `sudo /usr/local/sbin/debian-s10-boot-health-gate --dry-run --no-reboot`:
    `effective_default=debian-s10.conf last_result=healthy consecutive_unhealthy=0/5`.
  - `sudo journalctl -b -p err..emerg`, `sudo dmesg -l err,crit,alert,emerg`,
    and `/sys/fs/pstore/` are empty; `0` Oops/BUG/WARNING/Call Trace lines in `dmesg`.
  - `/sys/class/drm/card1-DSI-1/status` = `connected`; `greetd`, `keel`,
    `deck`, and `rudder` running.
  - `sudo /usr/local/sbin/s10-bt-health --json` -> `status: "healthy"`,
    `exit_code: 0`.
  - `@DEFAULT_AUDIO_SINK@` = `Volume: 0.59 [MUTED]`.
- **Default promotion & `/boot` state:**
  - Installed `7.3.8-gf5f4122be0a6` to `debian-s10.conf`
    (`9f2fbbb6c65da8a7ad708392fba30079`) via `s10-install-kernel.sh` and
    removed `debian-s10-test.conf` and superseded `7.3.8-g91626bb030c0`
    `/boot` artifacts (`vmlinuz`, `initramfs`, `dtb`).
  - `/boot/loader/entries/` retains exact `3` entries (`debian-s10.conf`,
    `pmos-s10-prod-c08cce262.conf` `2a916458013012642660872258d48794`,
    `safemode.conf` `51fb0408a791aa6c96e8a050e6105fbd`); `LoaderEntryDefault=debian-s10.conf`,
    `/boot/loader/loader.conf` (`d99dcde9b70c26e0a7ae28525cf562d7`), and
    `/boot/ubootefi.var` (`c9e9d904eae5f593dbe5621390ccee12`) intact;
    `df -B1 /boot` = `182,845,440` B used (`9%`), `1,960,312,832` B available.

### 3.2 Clean default boot (`debian-s10.conf`, `boot_id=cbf58a1c-2a81-4e9b-8f60-54c21096d97a`)

Measured after rebooting directly into the promoted default `debian-s10.conf`
(`9f2fbbb6c65da8a7ad708392fba30079`, `LoaderEntryOneShot` absent):

- **Bootloader & EFI variables:**
  - `LoaderEntryDefault=debian-s10.conf`, `LoaderEntrySelected=debian-s10.conf`,
    `LoaderEntryOneShot` absent in `/boot/ubootefi.var` (`c9e9d904eae5f593dbe5621390ccee12`).
  - `/boot/loader/entries/` has exact `3` entries: `debian-s10.conf`
    (`9f2fbbb6c65da8a7ad708392fba30079`), `pmos-s10-prod-c08cce262.conf`
    (`2a916458013012642660872258d48794`), and `safemode.conf`
    (`51fb0408a791aa6c96e8a050e6105fbd`, untouched); `/boot/loader/loader.conf`
    (`d99dcde9b70c26e0a7ae28525cf562d7`) intact.
- **CPU features, taint, and crypto:**
  - `uname -r` = `7.3.8-gf5f4122be0a6`.
  - `sudo dmesg | grep -c "SANITY CHECK"` = `0`;
    `[    0.024345] CPU features: detected: Mismatched cache type (CTR_EL0)`.
  - `/proc/sys/kernel/tainted` = `4096`.
  - `/proc/cpuinfo` `Features` (`fp asimd evtstrm aes pmull sha1 sha2 crc32 atomics fphp asimdhp cpuid asimdrdm dcpop asimddp`) and `LD_SHOW_AUXV=1 /bin/true` (`AT_HWCAP: 111fff`, `AT_HWCAP2: 0x0`, `AT_HWCAP3: 0x0`) unchanged.
  - `/proc/crypto`: `51/51` registered entries `selftest : passed` (including
    all `*-aes-ce` drivers); `0` `alg:` entries in `sudo journalctl -k -b 0`.
- **System & hardware health:**
  - `systemd-analyze`:
    `16.574s (firmware) + 5.262s (loader) + 4.963s (kernel) + 4.745s (userspace) = 31.544s`
    (`graphical.target reached after 4.715s in userspace`).
  - `systemctl is-system-running` = `running`; `0` failed units (`system`,
    `debian@1000`, `user@10000`).
  - `debian-s10-boot-health-gate.service`: `code=exited, status=0/SUCCESS`
    (`effective_default=debian-s10.conf last_result=healthy consecutive_unhealthy=0/5`).
  - `sudo dmesg -l err,crit,alert,emerg`, `/sys/fs/pstore/`, and boot
    `sudo journalctl -b -p err..emerg` (prior to manual diagnostic command)
    empty; `0` Oops/BUG/WARNING/Call trace lines in `dmesg`.
  - `/sys/class/drm/card1-DSI-1/status` = `connected`; `greetd`, `keel`,
    `deck`, and `rudder` running.
  - `sudo /usr/local/sbin/s10-bt-health --json` -> `status: "healthy"`,
    `exit_code: 0`.
  - `@DEFAULT_AUDIO_SINK@` = `Volume: 0.59 [MUTED]`.

### Not Measured in This Session

- Running userspace `mrs CTR_EL0` trap behavior directly on CPU6/CPU7 (verified
  via `Mismatched cache type (CTR_EL0)` capability detection in `dmesg` and
  source inspection of `cpu_errata.c`).
