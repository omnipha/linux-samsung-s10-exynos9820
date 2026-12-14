# `cpuidle-psci`: Enter RCU Idle on WFI Fallback After `cpu_pm_enter()` Veto (`beyond2lte`)

Fix for `synchronize_rcu()` stalls, multi-second `close(/dev/input/event*)` delays,
and inflated `pmOS-rd` / `systemd` boot times on Linux `7.3.8` with Exynos 9820
C2 idle active (`beyond2lte`, unit `mb007`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Cause (`measured` + `in-tree`)

1. **`drivers/cpuidle/dt_idle_states.c` (`in-tree`)**:
   - DT-parsed idle states (`state1`, C2: `cpu-ananke-sleep`,
     `cpu-prometheus-sleep`, `cpu-cheetah-sleep`) set
     `CPUIDLE_FLAG_RCU_IDLE`, so `cpuidle_enter_state()` skips
     `ct_cpuidle_enter()` and expects the driver to enter RCU idle.
2. **`drivers/cpuidle/cpuidle-psci.c` (`in-tree` + `measured` on `7.3.8-ga1d739876e72`)**:
   - When `cpu_pm_enter()` vetoed C2 entry (due to `exynos9820_c2_group`
     exclusion `{0, 1, 0, 1, 0, 1, 1, 2}` or `ank-perf`
     `!exynos9820_cl1_c2_allowed()`), `psci_enter_idle_state()` fell back
     directly to `cpu_do_idle()` (WFI) **without** calling
     `ct_cpuidle_enter()` / `ct_cpuidle_exit()`.
   - Because `tick_nohz_idle_stop_tick()` had already stopped the tick, a vetoed
     CPU slept in WFI for seconds with `CT_RCU_WATCHING` still set (verified
     via ftrace + kprobes on `rcu_watching_snap_{save,recheck}`: `recheck`
     returned `0` for `1.7–8.7 s`), stalling `synchronize_rcu()` (including
     `evdev_detach_client()` on `close(/dev/input/event*)`), slowing
     `pmOS-rd` (`Switching root` at `80.79 s`), and delaying `systemd`
     `/dev/watchdog0` open (`91.87 s` on `7.3.8-ga1d739876e72`; previously
     triggering a `174.9 s` `CONFIG_WATCHDOG_OPEN_TIMEOUT=180` reset).

---

## 2. Implementation Summary (`in-tree`)

- **`drivers/cpuidle/cpuidle-psci.c`** (commit `a6d96fdf9fee6`, branch `fix/7.3-cpuidle-psci-rcu-idle`):
  - Included `<linux/context_tracking.h>`.
  - In `psci_enter_idle_state()`'s `if (cpu_pm_enter())` WFI fallback path,
    wrapped `cpu_do_idle()` with `ct_cpuidle_enter()` and `ct_cpuidle_exit()`
    when `drv->states[idx].flags & CPUIDLE_FLAG_RCU_IDLE` is set.

---

## 3. Verification on `mb007` (`7.3.8-ga6d96fdf9fee`) (`measured`)

Measured on `mb007` after booting `7.3.8-ga6d96fdf9fee` (`fix/7.3-cpuidle-psci-rcu-idle`):

1. **Boot & watchdog open timing**:
   - **Pre-fix (`7.3.8-ga1d739876e72`)**:
     - `systemd-analyze`: `16.563s (firmware) + 30.438s (loader) + 1min 20.938s (kernel) + 34.788s (userspace) = 2min 42.728s`.
     - `[pmOS-rd]: Switching root`: `80.791279 s`.
     - `systemd[1]: Using hardware watchdog ... /dev/watchdog0`: `91.865911 s`.
   - **Fixed (`7.3.8-ga6d96fdf9fee`)**:
     - `systemd-analyze`: `16.564s (firmware) + 30.439s (loader) + 4.850s (kernel) + 21.557s (userspace) = 1min 13.412s`.
     - `[pmOS-rd]: Switching root`: `4.683061 s`.
     - `systemd[1]: Using hardware watchdog ... /dev/watchdog0`: `5.269719 s`.
   - System health: `systemctl is-system-running == running`, `0` failed units
     (`system` and `user@1000`), `/sys/fs/pstore` empty, `dmesg -l err,crit,alert,emerg`
     empty, `journalctl -b -p err` empty, `tainted == 4100`.
2. **`close(/dev/input/event*)` latency with C2 active (`disable=0` on all 8 CPUs)**:
   - **Pre-fix (`7.3.8-ga1d739876e72`, C2 enabled)**: `event5 close()` `[0.1745, 0.5801, 6.2368]` s.
   - **Fixed (`7.3.8-ga6d96fdf9fee`, 25 iterations each, C2 enabled on `cpu0..cpu7`)**:
     - `/dev/input/event1`: `min=15.295 ms`, `median=23.329 ms`, `p95=34.763 ms`, `max=36.631 ms`.
     - `/dev/input/event2`: `min=14.729 ms`, `median=23.363 ms`, `p95=31.406 ms`, `max=32.124 ms`.
     - `/dev/input/event5`: `min=7.081 ms`, `median=7.705 ms`, `p95=15.647 ms`, `max=15.771 ms`.
   - C2 residency (`cpu*/cpuidle/state1/{usage,time}`) verified `disable=0` and
     advancing across all 8 CPUs (`cpu0`: `36111 -> 36405`, `cpu1`: `9419 -> 9601`,
     `cpu2`: `13066 -> 13161`, `cpu3`: `8688 -> 8753`, `cpu4`: `5562 -> 5593`,
     `cpu5`: `2056 -> 2076`, `cpu6`: `5846 -> 5848`, `cpu7`: `6751 -> 6757`).
3. **Companion subsystems & UI checks on `7.3.8-ga6d96fdf9fee`**:
   - `s10-modem` `make check`: `57/57` OK; `mmcli -L` `SM-G975F` (`emergency only: yes`).
   - `s10-bt` `make test`: `68/68` OK; `s10-bt-health --json`: `healthy` (`exit_code=0`).
   - `s10-wifi`: `14/14` OK; `beyond2lte-wifi-watchdog --status`: `wlp1s0` `up`.
   - `s10-gnss`: `19/19` + `11/11` OK; `net.hadess.SensorProxy` `HasAccelerometer=true`, `HasAmbientLight=true`, `HasProximity=true`.
   - `s10-nfc`: `4/4` OK.
   - `s10-mfc-test`: `18/18` codecs/tests OK; `s10-smfc-test /dev/video6`: `SMFC_TEST_PASS`.
   - `s10-haptic-check.sh`: `HAPTIC_PROFILE_CHECK_OK` (`/dev/input/event0 -> max77693-haptic`).
   - `debian-s10-gpu-probe`: `STATUS=PASS renderer="Mali-G76 (Panfrost)" surface=pbuffer` (`14.207 ms`).
   - `cam -c 1..5 -C2`: all 5 cameras captured 2 frames cleanly.
   - `keel` (`25/25` OK), `deck` (`86/90` OK, `4` skipped locale screenshots, `0` fail), `rudder` (`76/76` OK, `--no-suite screenshots`), `deck.service` + `rudder.service` `active (running)`.
