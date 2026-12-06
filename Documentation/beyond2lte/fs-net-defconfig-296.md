# Galaxy S10+ (`beyond2lte`) Filesystem & Virtual Networking Defconfig Enablement (Issue #296)

This note documents enabling built-in `autofs`, `overlayfs`, `squashfs`, Linux Ethernet `bridge` (with VLAN filtering), and `802.1Q` VLAN support in `arch/arm64/configs/beyond2lte_defconfig` (issue `#296`).

Every statement below is tagged by evidence class: **measured** (directly observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Change (`in-tree`)

- **`arch/arm64/configs/beyond2lte_defconfig`**:
  - Enabled `CONFIG_AUTOFS_FS=y`, `CONFIG_OVERLAY_FS=y`, `CONFIG_SQUASHFS=y`, `CONFIG_SQUASHFS_XATTR=y`, `CONFIG_SQUASHFS_XZ=y`, and `CONFIG_SQUASHFS_ZSTD=y`.
  - Enabled `CONFIG_BRIDGE=y`, `CONFIG_BRIDGE_VLAN_FILTERING=y`, and `CONFIG_VLAN_8021Q=y`.

---

## 2. Verification (`mb007`, `7.2.0-rc2-g7672cdefbfd3`) (`measured`)

Booted cleanly on `7.2.0-rc2-g7672cdefbfd3` (`tainted=4100`, `0` Oops/BUG/WARNING/Call Trace/Unable to handle/Kernel panic in `journalctl -k -b 0`, `/sys/fs/pstore` empty):

- **Config & systemd verification**:
  - `journalctl -b 0` has `0` occurrences of `Failed to find module 'autofs4'` (and `0` `autofs` log lines).
  - `/dev/autofs` present (`10, 235`), `/proc/filesystems` lists `squashfs`, `autofs`, and `overlay`.
  - `/proc/config.gz` confirms `CONFIG_AUTOFS_FS=y`, `CONFIG_OVERLAY_FS=y`, `CONFIG_SQUASHFS=y`, `CONFIG_SQUASHFS_XATTR=y`, `CONFIG_SQUASHFS_XZ=y`, `CONFIG_SQUASHFS_ZSTD=y`, `CONFIG_BRIDGE=y`, `CONFIG_BRIDGE_VLAN_FILTERING=y`, and `CONFIG_VLAN_8021Q=y`.
- **Live functional checks**:
  - `overlay`: mounted `overlay` over `tmpfs` (`lowerdir`/`upperdir`/`workdir`), read `from-lower` from `lowerdir`, wrote `from-upper` through `merged` and verified it in `upperdir`, unmounted cleanly.
  - `autofs`: `AUTOFS_DEV_IOCTL_VERSION` on `/dev/autofs` returned `rc=0` (`major=1 minor=1 size=24`), and `mount -t autofs none ... -o fd=...,minproto=5,maxproto=5,indirect` mounted and unmounted cleanly.
  - `squashfs`: mounted a minimal 4096-byte SquashFS 4.0 image via `-o loop` (`type squashfs (ro,relatime,errors=continue)`), listed root directory, and unmounted cleanly.
  - `bridge` + `802.1Q` `vlan`: created `br-test0` (`type bridge vlan_filtering 1`, `vlan_protocol 802.1Q`) and `br-test0.10` (`vlan protocol 802.1Q id 10`), brought both up, inspected via `ip -d link show`, and deleted both cleanly.
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, default gateway ping `4/4` (`0%` packet loss, avg `3.202 ms`).
  - GPU (`s10-g3d-render 3`): `renderer: Mali-G76 MC12 (Panfrost)`, `frames: 203 elapsed: 3.01s fps: 67.4`; `/sys/class/devfreq/18500000.gpu/trans_stat` transitioned `156000000 -> 433000000 -> 156000000` (`Total transition : 2`); `G3D` power domain `off-0` after render.
  - Bluetooth (`/usr/local/sbin/s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`.
  - NFC (`tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded (`nfc0`).
  - USB/DWC3: `10c00000.usb` bound to `dwc3`; `10b00000.phy` bound to `exynos5_usb3drd_phy`.
  - Display & S2DOS05: `card1-DSI-1` `connected`; `s2dos05-vdd1` `1600000` uV `enabled`, `s2dos05-vdd2` `1800000` uV `enabled`, `s2dos05-vdd5` `3000000` uV `enabled`.
  - IIO & Hall: `max86915` `in_intensity_ir_raw=21022`; `sx9330` `in_proximity0_raw=0`, `in_proximity1_raw=4343`; `GPIO Hall Effect Sensor` present (`input2`); `s6sy761` (`input3`).
  - Watchdog: `/sys/class/watchdog/watchdog0` `state=active`, `timeout=60` (`S3C2410 Watchdog`).
  - Hardware TRNG (`/dev/hwrng`): `dd if=/dev/hwrng of=/dev/null bs=4096 count=4` copied `16384` bytes (`89.2KB/s`).
  - `/sys/devices/soc0`: `family=Samsung Exynos`, `machine=Samsung Galaxy S10+ (SM-G975F)`, `revision=11`, `soc_id=EXYNOS9820`.
  - Audio capture (no output): `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1` recorded `187.5K` WAV cleanly.
  - Camera & OIS: `/usr/local/bin/s5k2l4-capture-onboot` exited `0`; `4-0051` (`s10-ois-mcu`) `hw=CDA1 fw=MA1M`.
  - Thermal zones: `12/12` zones enabled (`max170xx_battery`, `cpucl2-thermal`, `cpucl1-thermal`, `cpucl0-thermal`, `g3d-thermal`, `isp-thermal`, `ap-thermal`, `usb-thermal`, `wf-thermal`, `chg-thermal`, `wpc-thermal`, `pa-thermal`).
  - PL330 DMA (`pdma0`): `32` channels under `/sys/class/dma/`.
  - MFC (`tools/s10-mfc/s10-mfc-test`): `12/12` H.264/HEVC enc/dec pipelines passed (`rc=0`).
  - Battery (`max170xx_battery`): `cycle_count=586`, `status=Full`, `capacity=99`.
  - Crypto selftests (`/proc/crypto`): `46/46` entries `selftest : passed`, `0` `alg:` errors in `journalctl -k -b 0`.
