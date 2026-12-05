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
- `s10-bt-bluez-config.sh` — idempotent BlueZ `main.conf` helper enabling
  `AlwaysPairable = true` and `PairableTimeout = 0` under `[General]` so
  `Pairable: yes` persists across cold boots and `bluetoothd` restarts (#237).
- `bluetooth-dbus-resilience.conf` — `bluetooth.service.d/10-s10-dbus-resilience.conf`
  drop-in (`BindsTo=dbus.service`, `After=dbus.service`, `Restart=always`,
  `RestartSec=3s`) so `bluetoothd` recovers automatically when `dbus-broker`
  restarts (#237).
- `s10-bt-pairing.py` — redacted BlueZ D-Bus read-only status check, non-audio
  peripheral pairing helper (keyboard/mouse/HID only; audio profiles refused),
  and post-reboot `verify-reconnect` persistence check (Phase 3).
- `s10-bt-health.py` — strictly read-only BlueZ D-Bus recovery health check and
  BD_ADDR persistence guard (no pairing, no audio): reports adapter presence,
  `Powered`, `PowerState`, `Pairable`, `bdaddr_class` (category only, never raw
  BD_ADDR), `Powered` flip count since boot, and age since the last successful
  `beyond2lte-bt-setup` run; supports `/run/` unattended-boot markers and
  reboot BD_ADDR category stability checks (Phase 5).
- `beyond2lte-bt-setup.service` — `systemd` oneshot unit ordered before
  `bluetooth.service` and `bluetooth.target` (parallel to `sshd.service`).
- `beyond2lte-bt-setup-retry.service` & `beyond2lte-bt-setup-retry.timer` —
  periodic post-boot retry drop-in (`OnBootSec=7min`, `OnUnitActiveSec=6min`):
  restarts `beyond2lte-bt-setup.service` only while it is not `active`
  (`ExecCondition=/bin/sh -c '! systemctl is-active --quiet beyond2lte-bt-setup.service'`),
  and becomes a quiet no-op once setup succeeds (Phase 4).
- `beyond2lte-bt-health.service` & `beyond2lte-bt-health.timer` — periodic
  unattended-boot health check (`OnBootSec=12min`, `OnUnitActiveSec=10min`)
  writing redacted proof markers under `/run/s10-bt-health/` (never `/root`,
  never the repo; Phase 5).
- `test-s10-bt-setup.py` — offline unit test suite for `s10-bt-setup.py`.
- `test-s10-bt-pairing.py` — offline unit test suite for `s10-bt-pairing.py`
  (`make check-pairing`, also run by `make test`).
- `test-s10-bt-retry.py` — offline host test suite for the retry service/timer
  and mocked `systemctl` condition logic (`make check-retry`, also run by
  `make test`).
- `test-s10-bt-health.py` — offline mocked BlueZ test suite for
  `s10-bt-health.py`, the persistence guard, and `beyond2lte-bt-health.{service,timer}`
  (`make check-health`, also run by `make test`).
- `Makefile` — install/uninstall/test/check-pairing/check-retry/check-health targets.

## Install on `beyond2lte`

```sh
sudo make -C tools/s10-bt install
sudo /usr/local/sbin/s10-bt-setup --init-bdaddr-from-efs
sudo systemctl daemon-reload
systemd-analyze verify \
  /etc/systemd/system/beyond2lte-bt-setup.service \
  /etc/systemd/system/beyond2lte-bt-setup-retry.service \
  /etc/systemd/system/beyond2lte-bt-setup-retry.timer \
  /etc/systemd/system/beyond2lte-bt-health.service \
  /etc/systemd/system/beyond2lte-bt-health.timer
sudo systemctl enable beyond2lte-bt-setup.service
sudo systemctl enable --now beyond2lte-bt-setup-retry.timer
sudo systemctl enable --now beyond2lte-bt-health.timer
```

Check status (redacted, read-only):

```sh
sudo /usr/local/sbin/s10-bt-setup --status
sudo /usr/local/sbin/s10-bt-pairing status
sudo /usr/local/sbin/s10-bt-health
sudo /usr/local/sbin/s10-bt-health --json
```

### Health-check exit codes & unattended-boot markers (`s10-bt-health`)

| Exit code | Meaning |
| --- | --- |
| `0` | Healthy: adapter present, `Powered=yes`, `PowerState=on`, valid non-default `bdaddr_class` (`matches_target=yes` when target file readable), and persistence guard satisfied (when enabled). `Pairable=no` is normal and healthy. |
| `1` | Controller not usable: `Powered=no`, `PowerState!=on`, Broadcom default/invalid/mismatched `bdaddr_class`, `matches_target=no`, persistence-guard failure, or BlueZ D-Bus error. |
| `2` | No Bluetooth adapter found on BlueZ D-Bus. |

When `beyond2lte-bt-health.timer` runs `beyond2lte-bt-health.service`, redacted
boot markers are maintained strictly under `/run/s10-bt-health/` (ephemeral
`tmpfs`, never `/root` and never in the repository):

- `/run/s10-bt-health/healthy` — present only when the latest check exited `0`
  (includes `first_healthy_uptime` for unattended recovery timing).
- `/run/s10-bt-health/unhealthy` — written on exit `1` or `2` (removed once a
  later check exits `0`).
- `/run/s10-bt-health/state.json` — per-boot flip counter (`powered_flips`) and
  first-healthy uptime (contains no raw addresses).

Unattended boot proof check:

```sh
test -f /run/s10-bt-health/healthy && test ! -e /run/s10-bt-health/unhealthy && cat /run/s10-bt-health/healthy
```

### BD_ADDR persistence guard (across reboot)

```sh
# Record redacted BD_ADDR category baseline before reboot (stores category only, never raw BD_ADDR):
sudo /usr/local/sbin/s10-bt-health --record-baseline

# After reboot: enforce before_eq_after=yes & matches_target=yes (red redacted stderr on drift):
sudo /usr/local/sbin/s10-bt-health --persistence-guard
```

Pair a non-audio HID peripheral and verify reconnect after reboot (redacted,
no A2DP/HFP/SCO):

```sh
sudo /usr/local/sbin/s10-bt-pairing pair --alias "BT Keyboard" --device-type keyboard --dry-run
sudo /usr/local/sbin/s10-bt-pairing pair --alias "BT Keyboard" --device-type keyboard
# After reboot:
sudo /usr/local/sbin/s10-bt-pairing verify-reconnect --alias "BT Keyboard" --wait 30
```
