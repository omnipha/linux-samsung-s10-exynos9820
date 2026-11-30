<!-- SPDX-License-Identifier: GPL-2.0-only -->

# `tools/s10-gnss` — BCM4773 / BCM47752 BBD/SSI ROM Probe (`beyond2lte`)

Firmware-free userspace probe and one-shot measurement hook for step 3 of the GNSS / sensor-hub bring-up plan on Samsung Galaxy S10+ (`beyond2lte`, SM-G975F), tracking issues [#8](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/8) and [#5](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/5).

See [Documentation/beyond2lte/gnss-bcm4773.md](../../Documentation/beyond2lte/gnss-bcm4773.md) for the full hardware topology, pin map, BBD framing specification, and measurement history.

## Files

- `s10-bbd-probe.py`: Standalone Python 3 (stdlib-only) BBD/SSI ROM probe. Opens `/dev/ttyBCM` (`ssp_bcm477x.ko`), sends the `0x80` autobaud wake bytes, executes the BBD Transport Layer `SeqIdRequest` / `SeqIdResponse` sync handshake, and sends the firmware-free `GetVersion` RPC (`0x00`) to decode `VersionResponse` (`0x03`, ASIC/ROM/patch words). Logs full raw TX/RX hexdumps so any unexpected ROM output is preserved.
- `test-bbd-probe.py`: Unit tests validating Stock Broadcom golden frame vectors (`bcm_gps_regs.c`, `bbd_rpc_lh.c`), CRC-8/byte-stuffing/RPC encoding, non-looping sysfs write guard, end-to-end PTY mock ROM handshakes/timeouts, and the `s10-bbd-probe.sh` measurement hook.
- `s10-bbd-probe.sh`: One-shot measurement hook appending section `7b` (probe output, raw hexdumps, post-probe `host_req` IRQ/wakeup-source check) to `/root/gnss-oneshot-measure.log`.
- `10-bbd-probe.conf`: Systemd drop-in for `s10-gnss-measure.service` invoking `ExecStartPost=-/usr/local/sbin/s10-bbd-probe.sh`.
- `Makefile`: `test`, `check`, and coordinator `install` targets.

## Evidence Classes

- **Stock** (`LineageOS/android_kernel_samsung_exynos9820` commit `4bcfb0263b21`, `drivers/sensorhub/brcm/bbdpl/bbd_rpc_lh.c` & `bcm_gps_regs.c`):
  - Transport framing delimiters (`B0 00` SOP, `B0 01` EOP), byte stuffing (`0xB0 -> B0 03`, `0x11 -> B0 04`, `0x13 -> B0 05`), XON/XOFF filtering (`0x11`, `0x13`), 16-bit flag bitmask and ascending-bit detail ordering, nibble-swapped CRC-8 (`poly 0x4D` over `SizeLow..Payload`), RPC 7/15-bit varint ID/length encoding, autobaud `0x80` wake bytes, and golden `SeqIdRequest` / `SeqIdResponse` vectors (`B0 00 00 02 80 03 00 00 00 01 B1 B0 01` / CRC `0x43`).
- **Reference** (`butztill/s10-linux` commit `d8135b24` `userspace/sensors/s10shub.py` on SM-G973F `beyond1lte`; `gangg111/S10Plus_Linux` commit `b194b70a` `tools/phone/hubd/hubd.py` & `docs/R20-czujniki.md` on SM-G975F `beyond2lte`):
  - 36-byte `0x80` autobaud burst, `SeqIdResponse` field offsets (`next_tx_seq = pl[2] + 1`, `next_tx_rel = pl[4] + 1`, `remote_tx_seq = pl[5]`, `remote_tx_rel = pl[6]`), reliable `GetVersion` RPC `0x00` -> `VersionResponse` RPC `0x03` payload `<III` (`asic_version`, `rom_version`, `patch_level`, BCM4775 B0 family mask `0x4775B0`), and sysfs write-return-0 hang warning.
- **Measured** (on this SM-G975F, 5th one-shot run, kernel `7.2.0-rc2-g2b8c4b98fc4b`):
  - `ldo21m` 1.8 V enabled, `bcm477x-ssi spi17.0` probes, `/dev/ttyBCM` (`10:261`) created, `gps_pwr_en=1` + `mcu_req` pulse -> `mcu_resp=1`, `host_req` IRQ 132 at 0 events and not armed as a wakeup source.
- **Not measured** (pending coordinator one-shot run with this probe):
  - Live BBD sync (`SeqIdResponse`) and `GetVersion` (`VersionResponse` ASIC/ROM ID) exchange over `/dev/ttyBCM` on this SM-G975F.

## Safety Guarantees

- **Hard deadline**: Every open, poll, read, write, sleep, and retry step is strictly bounded by `--timeout` (default 8 s in CLI, 10 s in hook).
- **No unbounded writes**: Writes are chunked (`<= 1024 B`), capped on `EAGAIN` retries, and fail immediately on zero-byte writes.
- **No sysfs loops**: `write_sysfs_once()` performs exactly one `os.write()` call and fails immediately if `written <= 0` (preventing the SM-G975F sysfs return-0 infinite-loop hang documented in `gangg111/S10Plus_Linux`).
- **Firmware-free**: Contains only GPL-2.0-only protocol code; no proprietary `lhd`, `gpsd`, or `bbd_patch` payloads are included or required.

## Testing (Host / Device without Hardware)

```sh
make -C tools/s10-gnss check
```

## Coordinator Installation (One-Shot Measurement)

Option A — install probe, sibling hook, and systemd drop-in for `s10-gnss-measure.service` (leaves existing `/usr/local/sbin/s10-gnss-measure.sh` untouched):

```sh
sudo make -C tools/s10-gnss install
sudo systemctl daemon-reload
```

Option B — install the updated `tools/s10-gnss/s10-gnss-measure.sh` (which runs section `7b` inline right after section `7` and before section `8`) together with `/usr/local/bin/s10-bbd-probe`:

```sh
sudo install -m 0755 tools/s10-gnss/s10-bbd-probe.py /usr/local/bin/s10-bbd-probe
sudo install -m 0755 tools/s10-gnss/s10-gnss-measure.sh /usr/local/sbin/s10-gnss-measure.sh
```

(If both are installed, `s10-gnss-measure.sh` creates `/run/s10-bbd-probe.ran` so `10-bbd-probe.conf` skips duplicate execution.)

Manual run on a booted `ssp_bcm477x` kernel:

```sh
sudo /usr/local/bin/s10-bbd-probe --reset-on-retry
```

Exit codes: `0` = sync + `VersionResponse` OK, `1` = device/OS error, `2` = sync timeout, `3` = synced but `GetVersion` timeout.
