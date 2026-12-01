# Issue #44: Production default boot `7.2.0-rc2-g84a2f73956ee` — first validation

- **Date:** 2026-12-01 (`14:38:54Z` scheduled reboot, booted `14:40:03 UTC`)
- **Device:** Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`, host `mb007`)
- **Promotion:** owner-authorized (Gregor, `2026-12-01 14:10 UTC`); `loader.conf`
  default set to `pmos-s10-prod-84a2f739.conf` at `14:15 UTC`
- **Prior test basis:** same commit `84a2f73956ee` validated earlier as a 4-hour
  one-shot boot with a 15-min combined CPU+GPU soak (Part D6, PR #121).
  The **24 h production soak starts with this boot and is NOT yet complete.**

## 1. Boot identity (measured)

| Check | ERWARTET | GEMESSEN | Status |
| --- | --- | --- | --- |
| `uname -r` | `7.2.0-rc2-g84a2f73956ee` | `7.2.0-rc2-g84a2f73956ee` | **PASS** |
| Boot mode | normal default boot, **no one-shot** | `ubootefi.var == ubootefi.var.orig` (`cmp rc=0`), no `LoaderEntryOneShot` | **PASS** |
| Boot time | — | `14:40:03 UTC`, uptime continuous since (single `boot_id` `615c3196-d32f-4e1e-ae7a-5157055250ca`) | **PASS** |
| `tainted` | `4` (out-of-tree `s10_cp_boot` loads) | `4` | **PASS** (expected) |
| Loader entries | exactly `3` | `pmos-s10-prod-84a2f739.conf` (default), `pmos-s10-prod-4335ac7b.conf` (fallback), `safemode.conf` | **PASS** |

Evidence log: `/root/default-boot-check.log` (service
`s10-default-boot-check.service`, ran `14:40:05–14:40:07`, exit 0).

## 2. Subsystems (measured)

| Check | GEMESSEN | Status |
| --- | --- | --- |
| Network | `wlan0` up after NetworkManager completion, 5 GHz association (`5620 MHz`, VHT80), DHCP lease; ping `1.1.1.1` `2/2`, `0%` loss, `12.6/17.2/21.7 ms` | **PASS** (see race note below) |
| SSH | `sshd` listening on `0.0.0.0:22` and `[::]:22` | **PASS** |
| OpenClaw | gateway session active on this boot (supervisor ticks running) | **PASS** |
| Camera | `s5k2l4` probed (`model 0x20c4`, `revision 0xa102`), `s5k2l4-capture.service` finished; raw frame captured, SHA-256 `b30d690ffacbdc9942bf903c34201a1c…`; frame stats (u16 LE samples): `mean 632.7`, `min 64` (black pedestal), `max 1023` | **PASS** |
| Modem (SIM-free) | `s10_cp_boot` loaded, CP bring-up finished `14:40:22`, `/dev/ttyCP0` registered, ModemManager created modem, stop point `sim-missing` (expected without SIM) | **PASS** (expected stop) |
| Crash evidence | `0` `Oops`/`BUG:`/`WARNING:`/panic lines in `dmesg` this boot; `pstore` empty (no stored panic); no `external abort` | **PASS** |

**Race note:** the boot-check script ran at `14:40:07`, ~2 s after boot, before
NetworkManager finished associating, so its network section shows
`wlan0 DOWN` / `Network unreachable` and its modem section shows the CP bring-up
still `activating`. Both were re-measured live at `14:48–14:56 UTC` with the
results above. The script's `oops/BUG/WARNING in dmesg: 5` counter is a
false positive: the pattern is case-insensitive and matches `ramoops`/`pstore`
lines; a direct case-sensitive scan found `0` real crash lines.

## 3. Known non-blocking journal errors (15 `-p err` lines, all boot-time, none new)

- `exynos-clkout` probe `-22`, `exynos_arm64_register_cmu` bus clock `-2`
- `samsung-pinctrl: pin_config_group_set op failed` (groups 24/18) — known, #112
  addressed the debugfs *read* path; these group-set lines are unchanged
- Bluetooth: `brcm/BCM4362A2*.hcd` not found — known, firmware out of scope
- `panfrost: error -ENODEV: _opp_set_regulators: no regulator (mali)` — known,
  GPU still probes (`mali-g76 id 0x7211`, devfreq `156 MHz` idle, OPPs work,
  verified in #108/#21)
- `Failed to find module 'autofs4'`, `bpf-restrict-fs` BPF object,
  `systemd-vconsole-setup` `ENOSPC` on `/dev/tty1` font check (non-fatal, unit
  failed once, no runtime impact)

## 4. 24 h stability observation (OPEN)

- **Start:** `2026-12-01 14:40 UTC` on this boot.
- **Criteria:** same `boot_id` for 24 h, `0` crashes, network/SSH/camera/modem
  remain functional at observation points, no unexpected reboot.
- **Earliest completion claim:** `2026-12-02 14:40 UTC`, only if actually
  measured. **Not claimed at the time of this document.**

## 5. Supervisor notes

- Return/reboot machinery from the one-shot era was disarmed before this boot
  (`s10-gnss-return.timer` disabled, `s10-agy-issue8` disabled,
  `g84a2f73956ee` removed from the return-service case list, no marker files,
  only the 5-min `mb007-telemetry.timer` remains). Verified after boot.
- The boot-gated `s10-agy-issue20.service` first attempt failed with
  `assignment file must be owner-only (mode 600)`; `chmod 600` on
  `~/.config/sprintcx/agy/issue-20-wlan-regfix.md` fixed it, service restarted,
  worker running (session `e0ec143c…`).
- Recovery path if this default ever fails: fallback entry
  `pmos-s10-prod-4335ac7b.conf` remains untouched and bootable; safe mode
  untouched.
