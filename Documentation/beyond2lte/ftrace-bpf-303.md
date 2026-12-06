# Galaxy S10+ (`beyond2lte`) Dynamic Ftrace & BPF LSM Trampoline Enablement (Issue #303)

This note documents enabling `CONFIG_FUNCTION_TRACER=y` in `arch/arm64/configs/beyond2lte_defconfig` so arm64 dynamic ftrace direct-call trampolines work for `systemd` `bpf-restrict-fs` LSM BPF attachment (issue `#303`, PR `#304`).

Every statement below is tagged by evidence class: **measured** (directly observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Changes (`in-tree`)

- **`arch/arm64/configs/beyond2lte_defconfig`** (`#303`, PR `#304`, commit `af7dc498e`):
  - Added `CONFIG_FUNCTION_TRACER=y`, which enables `CONFIG_DYNAMIC_FTRACE=y`, `CONFIG_DYNAMIC_FTRACE_WITH_ARGS=y`, `CONFIG_DYNAMIC_FTRACE_WITH_CALL_OPS=y`, `CONFIG_DYNAMIC_FTRACE_WITH_DIRECT_CALLS=y`, and `CONFIG_FUNCTION_GRAPH_TRACER=y`.

---

## 2. Verification (`mb007`, `7.2.0-rc2-ge7f5520f9482`) (`measured`)

Booted cleanly on `7.2.0-rc2-ge7f5520f9482` (`0` Oops/BUG/WARNING/Call Trace/Unable to handle/Kernel panic in `journalctl -k -b 0`, `/sys/fs/pstore` empty, `systemctl --failed --no-pager` `0 loaded units listed`):

- **Issue `#303` (`CONFIG_FUNCTION_TRACER` / `bpf-restrict-fs`)**:
  - `/proc/config.gz` confirms `CONFIG_FUNCTION_TRACER=y`, `CONFIG_FUNCTION_GRAPH_TRACER=y`, `CONFIG_DYNAMIC_FTRACE=y`, `CONFIG_DYNAMIC_FTRACE_WITH_DIRECT_CALLS=y`, `CONFIG_DYNAMIC_FTRACE_WITH_CALL_OPS=y`, `CONFIG_DYNAMIC_FTRACE_WITH_ARGS=y`, `CONFIG_BPF_LSM=y`, `CONFIG_DEBUG_INFO_BTF=y`, and `CONFIG_DEBUG_INFO_BTF_MODULES=y`.
  - `/sys/kernel/security/lsm` reports `capability,selinux,bpf`; `/sys/kernel/btf/vmlinux` (`6326979` bytes) and `33` entries under `/sys/kernel/btf/` are present.
  - `dmesg` reports `ftrace: allocating 54995 entries in 216 pages` and `ftrace: allocated 216 pages with 4 groups`; `/sys/kernel/tracing/available_filter_functions` lists `54056` functions.
  - `journalctl -b 0` logs `systemd[1]: bpf-restrict-fs: LSM BPF program attached` with `0` `Failed to link 'restrict_filesystems'` or `Failed to load` errors.
- **Companion checks on the same boot**:
  - `wlan0`: `UP` (`2472.0` MHz), default gateway ping `4/4` (`0%` packet loss, avg `2.370 ms`).
  - GPU (`s10-g3d-render 3`): `renderer: Mali-G76 MC12 (Panfrost)`, `frames: 203 elapsed: 3.01s fps: 67.3`; `/sys/class/devfreq/18500000.gpu/trans_stat` transitioned `156000000 -> 433000000` (`Total transition : 1`); `G3D` power domain `off-0` after render.
  - Bluetooth (`/usr/local/sbin/s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`.
  - NFC (`tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded (`nfc0`).
  - USB/DWC3: `10c00000.usb` bound to `dwc3`; `10b00000.phy` bound to `exynos5_usb3drd_phy`.
  - Display & S2DOS05: `card1-DSI-1` `connected`; `s2dos05-vdd1` `1600000` uV `enabled`, `s2dos05-vdd2` `1800000` uV `enabled`, `s2dos05-vdd5` `3000000` uV `enabled`.
  - IIO & Hall: `max86915` `in_intensity_ir_raw=19169`; `sx9330` `in_proximity0_raw=0`, `in_proximity1_raw=3542`; `GPIO Hall Effect Sensor` (`input2`); `s6sy761` (`input3`).
  - Watchdog: `/sys/class/watchdog/watchdog0` `state=active`, `timeout=60` (`S3C2410 Watchdog`).
  - Hardware TRNG (`/dev/hwrng`): `dd if=/dev/hwrng of=/dev/null bs=4096 count=4` copied `16384` bytes (`88.9KB/s`).
  - `/sys/devices/soc0`: `family=Samsung Exynos`, `machine=Samsung Galaxy S10+ (SM-G975F)`, `revision=11`, `soc_id=EXYNOS9820`.
  - Audio capture (no output): `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1` recorded `187.5K` WAV cleanly.
  - Camera & OIS: `/usr/local/bin/s5k2l4-capture-onboot` exited `0`; `4-0051` (`s10-ois-mcu`) present.
  - Thermal zones: `12/12` zones active (`max170xx_battery`, `cpucl2-thermal`, `cpucl1-thermal`, `cpucl0-thermal`, `g3d-thermal`, `isp-thermal`, `ap-thermal`, `usb-thermal`, `wf-thermal`, `chg-thermal`, `wpc-thermal`, `pa-thermal`).
  - PL330 DMA (`pdma0`): `32` channels under `/sys/class/dma/`.
  - MFC (`tools/s10-mfc/s10-mfc-test`): `12/12` H.264/HEVC enc/dec pipelines passed (`rc=0`).
  - Battery (`max170xx_battery`): `cycle_count=586`, `status=Full`, `capacity=99`.
  - Crypto selftests (`/proc/crypto`): `46/46` entries `selftest : passed`, `0` `alg:` errors in `journalctl -k -b 0`.
  - Modem (`s10-cp-bringup` + `ModemManager`): `s10-cp-bringup` `active`, `/dev/s10modem-{at0,at1,evt,net0}` present, `ModemManager` registered (`SM-G973F`, `state: failed`, `failed reason: sim-missing`).
  - Bootloader promotion: `pmos-s10-prod-e7f5520f9.conf` promoted as default in `/boot/loader/loader.conf` (keeping `pmos-s10-prod-c12cd6f3c.conf` and `safemode.conf` intact).
