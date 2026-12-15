# `beyond2lte`: Early KASLR Seed via Exynos TRNG SMC (Issue #463)

Implementation and two-boot measurement record for
[#463](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/463)
on Galaxy S10+ (`beyond2lte`, unit `mb007`, kernel `7.3.8-gbb88a487922b`,
Debian trixie + `keel`/`deck`/`rudder`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Cause (`measured` + `in-tree`)

- **Baseline (`7.3.8-gfdce6c2d6217`, `boot_id=ea04fd14-2d0f-40e7-852f-46e8a021cd87`):**
  - `dmesg`: `[    0.000000] KASLR disabled due to lack of seed`.
  - `/proc/iomem`: `af800000-b19affff : Kernel code`.
  - `/proc/device-tree/chosen/` had no `kaslr-seed` property.
- **Why both mainline KASLR paths failed (`in-tree`):**
  - U-Boot on `beyond2lte` does not expose `EFI_RNG_PROTOCOL` (`CONFIG_EFI_RNG_PROTOCOL` / `CONFIG_DM_RNG` unset), so `efi_get_random_bytes()` in `drivers/firmware/efi/libstub/random.c` returned `EFI_NOT_FOUND` and left `/chosen/kaslr-seed` unset.
  - Exynos 9820 cores do not implement ARMv8.5 `RNDR` (`__early_cpu_has_rndr()` false), so `kaslr_early_init()` in `arch/arm64/kernel/pi/kaslr_early.c` returned `0`.
  - Hardware entropy was already active via Secure World SMC (`EXYNOS_SMC_CMD_RANDOM = 0x82001012` in [exynos-trng-275.md](exynos-trng-275.md)), with `cmu_fsys1` `.auto_clock_gate = true`, only probed too late for KASLR (`drivers/char/hw_random/exynos-trng.c` at ~`0.17–0.19 s`).

---

## 2. Implementation (`in-tree`)

- [`include/soc/samsung/exynos-trng-smc.h`](../../include/soc/samsung/exynos-trng-smc.h):
  - Shared `EXYNOS_SMC_CMD_RANDOM` (`0x82001012`) constants (`EXYNOS_HWRNG_INIT`, `EXYNOS_HWRNG_EXIT`, `EXYNOS_HWRNG_GET_DATA`, `EXYNOS_HWRNG_RESUME`, `EXYNOS_HWRNG_RET_OK`, `EXYNOS_HWRNG_RET_RETRY_ERROR`, `EXYNOS_HWRNG_MAX_TRIES`).
  - `exynos_trng_smc_read_early()`: inline SMCCC v1.1 SMC sequence (`EXYNOS_HWRNG_INIT` -> `EXYNOS_HWRNG_GET_DATA` -> `EXYNOS_HWRNG_EXIT`) using stack-only state (zero globals, zero absolute relocations) and rejecting all-zero output.
  - `exynos_trng_smc_fdt_enabled()`: checks that the FDT contains a `"samsung,exynos850-trng"` node whose `status` is not `"disabled"`.
- [`drivers/firmware/efi/libstub/random.c`](../../drivers/firmware/efi/libstub/random.c):
  - `efi_get_random_bytes()` falls back to `exynos_trng_smc_read_early()` when `EFI_RNG_PROTOCOL` is absent/fails and `get_fdt()` has an enabled `"samsung,exynos850-trng"` node, supplying both `phys_seed` (for `efi_random_alloc()`) and `/chosen/kaslr-seed` (for virtual KASLR).
- [`arch/arm64/kernel/pi/kaslr_early.c`](../../arch/arm64/kernel/pi/kaslr_early.c):
  - `kaslr_early_init()` fallback chain `/chosen/kaslr-seed` -> `RNDR` -> `get_exynos_trng_seed(fdt)` (for non-EFI boots or when `/chosen/kaslr-seed` is absent).
- [`drivers/char/hw_random/exynos-trng.c`](../../drivers/char/hw_random/exynos-trng.c):
  - Reuses the shared `EXYNOS_*` constants from `<soc/samsung/exynos-trng-smc.h>`.

---

## 3. Two-Boot Measurement (`measured` on `mb007`, `7.3.8-gbb88a487922b`)

Two consecutive one-shot boots (`LoaderEntryOneShot=debian-s10-test.conf`, `LoaderEntryDefault=debian-s10.conf`) verified distinct randomized `Kernel code` placements against the `7.3.8-gfdce6c2d6217` baseline:

| Boot | `boot_id` | `dmesg` KASLR status | `/proc/iomem` `Kernel code` | `/chosen/kaslr-seed` | `exynos-trng` + `/dev/hwrng` |
|---|---|---|---|---|---|
| Baseline (`7.3.8-gfdce6c2d6217`) | `ea04fd14-2d0f-40e7-852f-46e8a021cd87` | `KASLR disabled due to lack of seed` | `af800000-b19affff` | Absent | `exynos-trng` `0.187702 s`, `/dev/hwrng` OK |
| Boot 1/2 (`7.3.8-gbb88a487922b`) | `0f30e433-90eb-4b47-81e2-e106e5829869` | `KASLR enabled` + `KPTI forced ON by KASLR` | `a59b0000-a7b5ffff` | `00 00 00 00 00 00 00 00` (wiped) | `exynos-trng` `0.165279 s`, `bc 3f 4c 69 87 38 b8 70` |
| Boot 2/2 (`7.3.8-gbb88a487922b`) | `f88b2fe0-d835-4aa7-a45e-5afff86cd731` | `KASLR enabled` + `KPTI forced ON by KASLR` | `ad320000-af4cffff` | `00 00 00 00 00 00 00 00` (wiped) | `exynos-trng` `0.166965 s`, `71 11 c2 23 e5 82 48 80` |

### System Health & Boot Invariants (`measured`, Boot 2/2 `f88b2fe0-d835-4aa7-a45e-5afff86cd731`)

- **`systemctl is-system-running`**: `running`, `0` failed units (`system` and `user`).
- **Kernel & journal errors**: `sudo dmesg -l err,crit,alert,emerg` empty, `sudo journalctl -b -p err..emerg` empty, `/sys/fs/pstore/` empty.
- **Display & shell**: `card1-DSI-1` `connected`; `keel`, `deck`, and `rudder` running.
- **Health gates & audio**: `s10-bt-health --json` `status=healthy` (`exit_code=0`), `debian-s10-boot-health-gate --dry-run --no-reboot` `last_result=healthy` (`consecutive_unhealthy=0/5`), `@DEFAULT_AUDIO_SINK@` `Volume: 0.59 [MUTED]`.
- **Boot entries**: `LoaderEntryDefault=debian-s10.conf`, `safemode.conf` md5 `51fb0408a791aa6c96e8a050e6105fbd`, `/boot/loader/loader.conf` md5 `d99dcde9b70c26e0a7ae28525cf562d7` unchanged; `7.3.8-gbb88a487922b` promoted to `debian-s10.conf` (`debian-s10-prev-fdce6c2d6217.conf` saved, `debian-s10-test.conf` removed).
