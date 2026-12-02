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
- `beyond2lte-bt-setup.service` — `systemd` oneshot unit ordered before
  `bluetooth.service` and `bluetooth.target` (parallel to `sshd.service`).
- `test-s10-bt-setup.py` — offline unit test suite (`make test`, no root).
- `Makefile` — install/uninstall/test targets.

## Install on `beyond2lte`

```sh
sudo make -C tools/s10-bt install
sudo /usr/local/sbin/s10-bt-setup --init-bdaddr-from-efs
sudo systemctl daemon-reload
systemd-analyze verify /etc/systemd/system/beyond2lte-bt-setup.service
sudo systemctl enable beyond2lte-bt-setup.service
```

Check status (redacted, read-only):

```sh
sudo /usr/local/sbin/s10-bt-setup --status
```
