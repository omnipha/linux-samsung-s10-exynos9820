# Galaxy S10+ (`beyond2lte`) `fbcon_get_font` Metadata Fix & Kernel BTF Enablement (Issues #300, #301)

This note documents the `fbcon_get_font()` metadata query fix for tall scaled console fonts (issue `#300`) and kernel BTF generation via `pahole` on `mb007` (issue `#301`).

Every statement below is tagged by evidence class: **measured** (directly observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Changes (`in-tree` / build host)

- **`drivers/video/fbdev/core/fbcon.c:fbcon_get_font()`** (`#300`):
  - Populate `font->charcount` and return `0` early when `!font->data` before checking `if (font->height > vpitch) return -ENOSPC;`.
  - Metadata-only `KD_FONT_OP_GET` queries (`data == NULL`) now succeed for tall fonts (such as `32x64` from `vconsole.font=ter-u32n vconsole.font_scale=2`), while glyph-copy queries (`font->data != NULL`) with `font->height > vpitch` still return `-ENOSPC`.
- **Build host `pahole` (`#301`)**:
  - Installed `pahole` `v1.32` (`pahole-1.32_git20261003-r0`) on `mb007` so Kconfig enables `CONFIG_DEBUG_INFO_BTF=y` and `CONFIG_DEBUG_INFO_BTF_MODULES=y` from `beyond2lte_defconfig`.

---

## 2. Verification (`mb007`, `7.2.0-rc2-gc12cd6f3c728`) (`measured`)

Booted cleanly on `7.2.0-rc2-gc12cd6f3c728` (`tainted=4100`, `0` Oops/BUG/WARNING/Call Trace/Unable to handle/Kernel panic in `journalctl -k -b 0`, `/sys/fs/pstore` empty):

- **Issue `#300` (`fbcon_get_font` / `systemd-vconsole-setup`)**:
  - `systemctl --failed --no-pager`: `0 loaded units listed`.
  - `systemctl status systemd-vconsole-setup.service`: `active (exited)`, `status=0/SUCCESS`.
  - `journalctl -b 0 -u systemd-vconsole-setup`: `0` occurrences of `ENOSPC`, `KD_FONT_OP_GET failed`, or `Failed to check '/dev/tty1' has font support` (systemd notes `Invalid font metadata - width: 32 (max 32), height: 64 (max 32), count: 256 (max 512)` and skips copying to remaining consoles, exiting `0`).
  - Direct `ioctl(KDFONTOP)` checks on `/dev/tty1`:
    - `KD_FONT_OP_GET` (`op=1`, `data=NULL`): returned `w=32 h=64 cc=256 data=0x0` (`rc=0`).
    - `KD_FONT_OP_GET` (`op=1`, `data!=NULL`): returned `OSError errno=28 (No space left on device)` (`-ENOSPC` bounds check preserved).
    - `KD_FONT_OP_GET_TALL` (`op=5`, `height=64`, `data!=NULL`): returned `w=32 h=64 cc=256` (`rc=0`).
- **Issue `#301` (`CONFIG_DEBUG_INFO_BTF` / `bpf-restrict-fs`)**:
  - `/proc/config.gz` confirms `CONFIG_DEBUG_INFO_BTF=y`, `CONFIG_DEBUG_INFO_BTF_MODULES=y`, and `CONFIG_BPF_LSM=y`; `/sys/kernel/security/lsm` is `capability,selinux,bpf`.
  - `/sys/kernel/btf/vmlinux` exists (`6303375` bytes) alongside `32` module BTF files (`33` total entries under `/sys/kernel/btf/`).
  - `journalctl -b 0` has `0` occurrences of `bpf-restrict-fs: Failed to load BPF object`. (Next stage now logs `bpf-restrict-fs: Failed to link 'restrict_filesystems' LSM BPF program: Not supported` because `CONFIG_FUNCTION_TRACER` / `DYNAMIC_FTRACE_WITH_DIRECT_CALLS` is not yet enabled on arm64, tracked separately.)
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, default gateway ping `4/4` (`0%` packet loss, avg `2.661 ms`).
  - GPU (`s10-g3d-render 3`): `renderer: Mali-G76 MC12 (Panfrost)`, `frames: 205 elapsed: 3.01s fps: 68.2`; `/sys/class/devfreq/18500000.gpu/trans_stat` transitioned `156000000 -> 433000000 -> 156000000` (`Total transition : 2`); `G3D` power domain `off-0` after render.
  - Bluetooth (`/usr/local/sbin/s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`.
  - NFC (`tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded (`nfc0`).
  - USB/DWC3: `10c00000.usb` bound to `dwc3`; `10b00000.phy` bound to `exynos5_usb3drd_phy`.
  - Display & S2DOS05: `card1-DSI-1` `connected`; `s2dos05-vdd1` `1600000` uV `enabled`, `s2dos05-vdd2` `1800000` uV `enabled`, `s2dos05-vdd5` `3000000` uV `enabled`.
  - IIO & Hall: `max86915` `in_intensity_ir_raw=20185`; `sx9330` `in_proximity0_raw=0`, `in_proximity1_raw=3824`; `GPIO Hall Effect Sensor` (`input2`); `s6sy761` (`input3`).
  - Watchdog: `/sys/class/watchdog/watchdog0` `state=active`, `timeout=60` (`S3C2410 Watchdog`).
  - Hardware TRNG (`/dev/hwrng`): `dd if=/dev/hwrng of=/dev/null bs=4096 count=4` copied `16384` bytes (`87.4KB/s`).
  - `/sys/devices/soc0`: `family=Samsung Exynos`, `machine=Samsung Galaxy S10+ (SM-G975F)`, `revision=11`, `soc_id=EXYNOS9820`.
  - Audio capture (no output): `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1` recorded `187.5K` WAV cleanly.
  - Camera & OIS: `/usr/local/bin/s5k2l4-capture-onboot` exited `0`; `4-0051` (`s10-ois-mcu`) `hw=CDA1 fw=MA1M`.
  - Thermal zones: `12/12` zones enabled (`max170xx_battery`, `cpucl2-thermal`, `cpucl1-thermal`, `cpucl0-thermal`, `g3d-thermal`, `isp-thermal`, `ap-thermal`, `usb-thermal`, `wf-thermal`, `chg-thermal`, `wpc-thermal`, `pa-thermal`).
  - PL330 DMA (`pdma0`): `32` channels under `/sys/class/dma/`.
  - MFC (`tools/s10-mfc/s10-mfc-test`): `12/12` H.264/HEVC enc/dec pipelines passed (`rc=0`).
  - Battery (`max170xx_battery`): `cycle_count=586`, `status=Full`, `capacity=99`.
  - Crypto selftests (`/proc/crypto`): `46/46` entries `selftest : passed`, `0` `alg:` errors in `journalctl -k -b 0`.
  - Modem (`s10-cp-bringup` + `ModemManager`): `s10-cp-bringup` `active`, `/dev/s10modem-{at0,at1,evt,net0}` present, `ModemManager` registered (`SM-G973F`, `state: failed`, `failed reason: sim-missing`).
