# Native `agy` on `beyond2lte` (Issue #51) — Measurement and Wrapper Restoration

Measured on 2026-12-01 on one Samsung Galaxy S10+ (SM-G975F, `beyond2lte`) running mainline kernel `7.2.0-rc2-g8f9b0d4369ad` (`#24 SMP PREEMPT Tue Dec 1 02:00:25 UTC 2026`, `origin/main` with [PR #48](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/48) S2MPS19 CPU-cluster supplies merged).

**Result: the native `agy` path is restorable via `taskset -c 0-5 agy.real` on this kernel.** A full two-turn `sprintcx-agy` session (`start` → `send` → `close-input`) completed natively on CPUs 0–5 without `qemu-aarch64` (`exit 0`, pipeline `0 0 0 0`, identical `conversation_id`, empty `denied_actions`, `14.241 s` total for two turns). Mongoose M4 cores 6–7 continue to trap with `SIGILL` (signal 4) because they do not implement ARMv8.3 `LRCPC`.

> **Wrapper state during measurement:** `~/.local/bin/agy` (the `qemu-aarch64` wrapper) was not modified during this verification (`sha256 dfdefd4a59f522edcbb989cfcbd56b67c90ce5e5597646ceed04bfabee68cf3e`, unchanged before and after). The native test ran via an isolated `sprintcx-agy` probe session with `SPRINTCX_AGY_BIN` pointing to a temporary `taskset -c 0-5 agy.real` shim. Wrapper switchover is left to the coordinator.

---

## 1. Hardware Root Cause (`SYS_ID_AA64ISAR1_EL1`)

Boot `dmesg` on `7.2.0-rc2-g8f9b0d4369ad` directly exposes the asymmetric ARMv8.3 `LRCPC` (`ID_AA64ISAR1_EL1` bits `[23:20]`, defined in `arch/arm64/tools/sysreg`) implementation across the Exynos 9820 tri-cluster topology:

```text
[    0.008116] CPU1: Booted secondary processor 0x0000000100 [0x411fd050]
[    0.009025] CPU2: Booted secondary processor 0x0000000200 [0x411fd050]
[    0.009852] CPU3: Booted secondary processor 0x0000000300 [0x411fd050]
[    0.010895] CPU4: Booted secondary processor 0x0000000400 [0x412fd0a1]
[    0.011976] CPU5: Booted secondary processor 0x0000000500 [0x412fd0a1]
[    0.013123] CPU features: SANITY CHECK: Unexpected variation in SYS_ID_AA64ISAR1_EL1. Boot CPU: 0x00000000100001, CPU6: 0x00000000000001
[    0.013224] CPU6: Booted secondary processor 0x0000000100 [0x531f0030]
[    0.014200] CPU features: SANITY CHECK: Unexpected variation in SYS_ID_AA64ISAR1_EL1. Boot CPU: 0x00000000100001, CPU7: 0x00000000000001
[    0.014280] CPU7: Booted secondary processor 0x0000000101 [0x531f0030]
```

| Cluster | CPUs | Core Type | MIDR | `SYS_ID_AA64ISAR1_EL1` | `LRCPC` `[23:20]` |
| --- | --- | --- | --- | --- | --- |
| Little (`policy0`) | 0–3 | ARM Cortex-A55 | `0x411fd050` | `0x00000000100001` | `0x1` (`IMP`, ARMv8.3-RCPC) |
| Mid (`policy4`) | 4–5 | ARM Cortex-A75 | `0x412fd0a1` | `0x00000000100001` | `0x1` (`IMP`, ARMv8.3-RCPC) |
| Big (`policy6`) | 6–7 | Samsung Mongoose M4 | `0x531f0030` | `0x00000000000001` | `0x0` (`NI`, not implemented) |

Because Linux sanitizes CPU feature registers to the intersection of all cores, `/proc/cpuinfo` omits `lrcpc` (`Features: fp asimd evtstrm aes pmull sha1 sha2 crc32 atomics fphp asimdhp cpuid asimdrdm dcpop asimddp`) and marks the kernel `Tainted: [S]=CPU_OUT_OF_SPEC`. Unpinned `agy.real` executes ARMv8.3 `LDAPR` instructions on whichever core the scheduler chooses and faults with `SIGILL` as soon as a thread runs on CPU 6 or CPU 7.

---

## 2. Per-Core and CLI Smoke Probes (`agy.real` 1.5.20)

Measured 2026-12-01 02:51 UTC (`agy.real` `sha256 b3e3fa7044f2bb197ec87907301293d15ca3f3798aa253f06215a16a334acdb7`):

### Per-core `taskset -c N agy.real --version`

| CPU | Cluster / Core | Exit Code | Output / Signal |
| --- | --- | ---: | --- |
| 0 | `policy0` / Cortex-A55 | `0` | `1.5.20` |
| 1 | `policy0` / Cortex-A55 | `0` | `1.5.20` |
| 2 | `policy0` / Cortex-A55 | `0` | `1.5.20` |
| 3 | `policy0` / Cortex-A55 | `0` | `1.5.20` |
| 4 | `policy4` / Cortex-A75 | `0` | `1.5.20` |
| 5 | `policy4` / Cortex-A75 | `0` | `1.5.20` |
| 6 | `policy6` / Mongoose M4 | `132` | `SIGILL` (signal 4): `[process_state.cc : 802] RAW: Raising signal 4 with default behavior` |
| 7 | `policy6` / Mongoose M4 | `132` | `SIGILL` (signal 4): `[process_state.cc : 802] RAW: Raising signal 4 with default behavior` |

Kernel log confirmation for the CPU 6/7 probe:

```text
[ 2442.511977] agy.real: agy.real: potentially unexpected fatal signal 4.
[ 2442.512003] CPU: 7 UID: 10000 PID: 16492 Comm: agy.real Tainted: G S         O        7.2.0-rc2-g8f9b0d4369ad #24 PREEMPT
```

### Model list probe

- Command: `taskset -c 0-5 /home/user/.local/bin/agy.real models`
- Result: exit code `0`, wall-clock duration ~2 s, returned the full available model catalogue from the backend over TLS/gRPC without `qemu-aarch64`.

---

## 3. Full Native Worker-Channel Measurement (`sprintcx-agy`, CPUs 0–5)

Executed via an isolated `sprintcx-agy` session (`SPRINTCX_AGY_SESSION=sprintcx-agy-probe51`) using a temporary shim (`exec taskset -c 0-5 /home/user/.local/bin/agy.real "$@"`) and model `gemini-4-neon-low`:

| Metric | Measured Value |
| --- | --- |
| Start (UTC) | `2026-12-01T02:52:49Z` |
| End (UTC) | `2026-12-01T02:53:03Z` |
| Total wall-clock duration (2 turns + `close-input`) | `14.241 s` |
| Turn 1 (`start`) wall-clock / `agy` `duration_seconds` | `8.086 s` / `4.565 s` (`agent_response` `4.361 s`) |
| Turn 2 (`send`) wall-clock / `agy` step / cumulative | `5.231 s` / `4.512 s` / `9.791 s` |
| `close-input` shutdown duration | `0.712 s` |
| `conversation_id` (init, turn 1, turn 2) | `cae17ae1-0e91-4272-8ee5-1a41c8a99ac0` (identical across both turns) |
| Process verification during run | PID `16729`, `/proc/16729/exe` → `/home/user/.local/bin/agy.real`, `Cpus_allowed_list: 0-5` (no `qemu-aarch64`) |
| `agyStatus` (turn 1 / turn 2) | `SUCCESS` / `SUCCESS` |
| Completion marker | `PACKAGE_COMPLETE` |
| Exit code (`run.exit`) | `0` |
| Pipeline status (`run.pipeline`) | `0 0 0 0` |
| `run.err` | empty (`0` bytes) |
| `denied_actions` | empty (`[]`, none emitted in `result` events) |
| Fatal signals / kernel errors during native run | `0` |

Baseline comparison: the `qemu-aarch64` wrapper takes ~30–50 s per single turn; the native pinned path completed two consecutive turns plus teardown in `14.241 s`.

---

## 4. Regulator, OPP, `cpufreq`, and `dmesg` Evidence (Read-Only)

Collected read-only on the same running kernel `7.2.0-rc2-g8f9b0d4369ad` (PR #48 S2MPS19 CPU supplies active; `s6e3ha9` backlight `dry_run=Y` untouched).

### `regulator_summary` (S2MPS19 CPU cluster rails)

```text
 regulator                      use open bypass  opmode voltage current     min     max
---------------------------------------------------------------------------------------
 m_vdd_buck2                      2    1      0 unknown   587mV     0mA   450mV  1300mV
    cpu6-cpu                      1                                 0mA   587mV   587mV
 m_vdd_buck3                      2    1      0 unknown   587mV     0mA   450mV  1300mV
    cpu4-cpu                      1                                 0mA   587mV   587mV
 m_vdd_buck4                      2    1      0 unknown   793mV     0mA   450mV  1300mV
    cpu0-cpu                      1                                 0mA   818mV   818mV
```

### `cpufreq` policies and OPP voltage ranges

| Policy | CPUs | Consumer / Rail | Driver / Governor | Active `scaling` Range | `cpuinfo` Range | OPP `u_volt_target` Range |
| --- | --- | --- | --- | --- | --- | --- |
| `policy0` | `0 1 2 3` | `cpu0-cpu` / `m_vdd_buck4` (`buck4m`) | `cpufreq-dt` / `schedutil` | `442–1300 MHz` | `442–1950 MHz` | `581.25–1093.75 mV` (`818.75 mV` @ 1300 MHz) |
| `policy4` | `4 5` | `cpu4-cpu` / `m_vdd_buck3` (`buck3m`) | `cpufreq-dt` / `schedutil` | `507–1508 MHz` | `507–1508 MHz` | `587.50–781.25 mV` |
| `policy6` | `6 7` | `cpu6-cpu` / `m_vdd_buck2` (`buck2m`) | `cpufreq-dt` / `schedutil` | `520–1664 MHz` | `520–1664 MHz` | `587.50–768.75 mV` |

Dynamic voltage and frequency tracking observed around the native two-turn run:

| Sample | `policy0` / `m_vdd_buck4` | `policy4` / `m_vdd_buck3` | `policy6` / `m_vdd_buck2` |
| --- | --- | --- | --- |
| Pre-run | `442 MHz` / `581.25 mV` | `507 MHz` / `587.50 mV` | `1664 MHz` / `750.00 mV` |
| `t + 2.7 s` (turn 1 active) | `650 MHz` / `581.25 mV` | `1222 MHz` / `606.25 mV` | `520 MHz` / `587.50 mV` |
| `t + 4.2 s` (turn 1 active) | `442 MHz` / `581.25 mV` | `962 MHz` / `612.50 mV` | `520 MHz` / `587.50 mV` |
| `t + 7.2 s` (turn 1 finishing) | `442 MHz` / `581.25 mV` | `507 MHz` / `587.50 mV` | `624 MHz` / `587.50 mV` |
| Post-run | `806 MHz` / `587.50 mV` | `507 MHz` / `587.50 mV` | `520 MHz` / `587.50 mV` |

### Relevant `dmesg` lines (`cpufreq` / `energy_model` / `regulator`)

```text
[    1.368629] cpu cpu0: EM: created perf domain
[    1.374253] cpu cpu4: EM: created perf domain
[    1.380902] cpu cpu6: EM: created perf domain
[    1.383495] energy_model: updating cpu0 cpu_cap=415 old capacity=354
[    1.383505] energy_model: updating cpu4 cpu_cap=627 old capacity=692
[    1.385389] thermal thermal_zone1: binding cdev cpufreq-cpu6 to trip 2 failed: -22
```

(No `cpu-supply` dummy-regulator fallback warnings appear for `cpu0`, `cpu4`, or `cpu6`.)

### Correlation vs. Causality Note

The 2026-11-30 all-core outage (`SIGILL` → `SIGSEGV` across all cores, 11 crashes) occurred on the pre-#48 kernel `9d36288c3cee` (without S2MPS19 CPU-cluster supplies). On `7.2.0-rc2-g8f9b0d4369ad` (with PR #48 CPU-cluster supplies active), per-core behaviour matches the earlier 2026-11-25 baseline (`4335ac7b`) and the full native `taskset -c 0-5` run passes cleanly. Because no controlled A/B rollback was performed, this establishes a consistent before/after correlation with PR #48 rather than a formal A/B causal proof.

---

## 5. Restoring the Native Wrapper (Coordinator Procedure)

To avoid concurrent edits to `~/.local/bin/agy` while a worker is running, the worker leaves `~/.local/bin/agy` unchanged. The coordinator can restore native execution when all conditions below hold.

### Conditions

1. **Kernel with active S2MPS19 CPU-cluster supplies** (PR #48, `7.2.0-rc2-g8f9b0d4369ad` or newer), verified by `m_vdd_buck2`, `m_vdd_buck3`, and `m_vdd_buck4` attached to `cpu6-cpu`, `cpu4-cpu`, and `cpu0-cpu` in `/sys/kernel/debug/regulator/regulator_summary`.
2. **CPU affinity pinned to `0-5`** (Cortex-A55 + Cortex-A75, `ID_AA64ISAR1_EL1.LRCPC = 1`). Mongoose M4 cores 6–7 (`LRCPC = 0`) still fault with `SIGILL` (signal 4) and must remain excluded.
3. **Fallback preserved:** keep `~/.local/bin/agy.qemu-wrapper.bak` in place. Roll back to `qemu-aarch64` if either (a) a regression kernel without CPU supplies is booted, or (b) a future `agy` release emits ARMv8.4+ / `LRCPC2` (`LDAPUR*`) instructions not supported by A55/A75 (`LRCPC = 1` only).

### Wrapper replacement (coordinator only, between worker runs)

```sh
# 1. Confirm backup of QEMU wrapper exists
test -x ~/.local/bin/agy.qemu-wrapper.bak || cp -a ~/.local/bin/agy ~/.local/bin/agy.qemu-wrapper.bak

# 2. Install pinned native wrapper atomically
cat <<'EOF' > ~/.local/bin/agy.native.tmp
#!/bin/sh
# Exynos 9820 (beyond2lte): Cortex-A55 (0-3) and Cortex-A75 (4-5) implement
# ARMv8.3 LRCPC (ID_AA64ISAR1_EL1 = 0x100001), while Mongoose M4 (6-7) do not
# (0x000001) and trap with SIGILL (signal 4). Pin agy.real to CPUs 0-5.
# Requires a kernel with active S2MPS19 CPU-cluster supplies (PR #48).
exec taskset -c 0-5 /home/user/.local/bin/agy.real "$@"
EOF
chmod 0755 ~/.local/bin/agy.native.tmp
mv ~/.local/bin/agy.native.tmp ~/.local/bin/agy

# 3. Verify
agy --version
agy models >/dev/null && echo OK
```

### Not measured / still open

- Multi-hour native `agy` soak test with heavy tool-calling turns under concurrent load.
- Option B (in-kernel EL0 `undef_hook` emulating `LDAPR`/`LDAPUR*` on Mongoose M4 cores 6–7): not needed for `agy` while pinned to CPUs 0–5; only needed if future ARMv8.3 userspace workloads must run on cores 6–7.
