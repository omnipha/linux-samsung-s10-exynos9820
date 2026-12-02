# tools/s10-bt — Bluetooth patchram & public BD_ADDR setup for beyond2lte

Device-only boot helper for Samsung Galaxy S10+ (SM-G975F, `beyond2lte`,
BCM4375B1 / BCM4362A2 over UART `serial1` / `serdev` `serial0-0`).

See [Documentation/beyond2lte/bluetooth-19.md](../../Documentation/beyond2lte/bluetooth-19.md)
for full measurements, kernel/DT background, and stock evidence.

## Scope & Policy

- **No firmware blobs or BD/MAC addresses** are stored in this directory.
- **No audio (A2DP/HFP/SCO)** is configured or enabled.
- `s10-bt-setup` uses only the Python 3 standard library and Linux Bluetooth
  MGMT control sockets (`AF_BLUETOOTH`, `HCI_CHANNEL_CONTROL`); `btmgmt`,
  `hciconfig`, and `hciattach` are not needed.
- Raw BD addresses are never printed to stdout, stderr, or journald.

## Files

- `s10-bt-setup.py` — serdev firmware rebind (`build 0000` → `build 0173`) and
  public BD_ADDR programming (`MGMT_OP_SET_PUBLIC_ADDRESS` `0x0039` → kernel
  `btbcm_set_bdaddr()` / HCI `0xFC01`).
- `s10-bt-setup-boot.sh` — bounded boot wrapper with one 90 s delayed retry for
  transient MGMT index unavailability (`TimeoutStartSec=1170`).
- `s10-bt-pairing.py` — redacted BlueZ D-Bus read-only status check, non-audio
  peripheral pairing helper (keyboard/mouse/HID only; audio profiles refused),
  and post-reboot `verify-reconnect` persistence check (Phase 3).
- `beyond2lte-bt-setup.service` — `systemd` oneshot unit ordered before
  `bluetooth.service` and `bluetooth.target` (parallel to `sshd.service`).
- `beyond2lte-bt-setup-retry.service` & `beyond2lte-bt-setup-retry.timer` —
  periodic post-boot retry drop-in (`OnBootSec=7min`, `OnUnitActiveSec=6min`):
  restarts `beyond2lte-bt-setup.service` only while it is not `active`
  (`ExecCondition=/bin/sh -c '! systemctl is-active --quiet beyond2lte-bt-setup.service'`),
  and becomes a quiet no-op once setup succeeds (Phase 4).
- `test-s10-bt-setup.py` — offline unit test suite for `s10-bt-setup.py`.
- `test-s10-bt-pairing.py` — offline unit test suite for `s10-bt-pairing.py`
  (`make check-pairing`, also run by `make test`).
- `test-s10-bt-retry.py` — offline host test suite for the retry service/timer
  and mocked `systemctl` condition logic (`make check-retry`, also run by
  `make test`).
- `Makefile` — install/uninstall/test/check-pairing/check-retry targets.

## Install on `beyond2lte`

```sh
sudo make -C tools/s10-bt install
sudo /usr/local/sbin/s10-bt-setup --init-bdaddr-from-efs
sudo systemctl daemon-reload
systemd-analyze verify \
  /etc/systemd/system/beyond2lte-bt-setup.service \
  /etc/systemd/system/beyond2lte-bt-setup-retry.service \
  /etc/systemd/system/beyond2lte-bt-setup-retry.timer
sudo systemctl enable beyond2lte-bt-setup.service
sudo systemctl enable --now beyond2lte-bt-setup-retry.timer
```

Check status (redacted, read-only):

```sh
sudo /usr/local/sbin/s10-bt-setup --status
sudo /usr/local/sbin/s10-bt-pairing status
```

Pair a non-audio HID peripheral and verify reconnect after reboot (redacted,
no A2DP/HFP/SCO):

```sh
sudo /usr/local/sbin/s10-bt-pairing pair --alias "BT Keyboard" --device-type keyboard --dry-run
sudo /usr/local/sbin/s10-bt-pairing pair --alias "BT Keyboard" --device-type keyboard
# After reboot:
sudo /usr/local/sbin/s10-bt-pairing verify-reconnect --alias "BT Keyboard" --wait 30
```
