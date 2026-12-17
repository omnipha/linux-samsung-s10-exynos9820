# `beyond2lte`: Unblock `multi-user.target` / `graphical.target` from `beyond2lte-bt-setup.service` (Issue #513)

Optimization and live cold-boot verification record for
[omnipha/linux-samsung-s10-exynos9820#513](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/513)
on Galaxy S10+ (`beyond2lte`, unit `mb007`, kernel `7.3.8-g5b658a70cfdc`,
Debian trixie + `keel`/`deck`/`rudder`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Cause & Baseline (`measured`)

After `#507` and `#511` moved Shannon modem bring-up out of the boot critical
path and tightened `s10modemd.service`, `beyond2lte-bt-setup.service` became
the slowest unit in `systemd-analyze blame` (`2.028s`, `[7.575637]` ->
`[9.604268]`) on `boot_id=92c30d59-2c81-4f32-b727-18446c40e93d`
(`7.3.8-g5b658a70cfdc`):

```text
graphical.target @4.702s
└─power-profiles-daemon.service @4.557s +141ms
  └─multi-user.target @4.528s
    └─beyond2lte-bt-setup.service @2.489s +2.028s
      └─basic.target @2.468s
```

`systemd-analyze time`: `16.572s (firmware) + 5.266s (loader) + 5.085s (kernel) +
5.311s (userspace) = 32.236s` (`graphical.target` reached after `4.702s`).

1. **`hci_uart_bcm` patchram download (`1.901s`):** `[7.304080]` ->
   `[9.205136]` transferring `BCM4362A2.samsung,beyond2lte.hcd` at `2 Mbps`,
   with MGMT ready at `[9.329188]`.
2. **Implicit `Before=multi-user.target` barrier (`~1.23s` stall):**
   `beyond2lte-bt-setup.service` used `DefaultDependencies=yes` with
   `WantedBy=multi-user.target`, causing systemd to order it
   `Before=multi-user.target`. All other `multi-user.target` services
   (`ssh.service`, `greetd.service`) finished by `[8.38s]`, leaving boot
   waiting for `beyond2lte-bt-setup.service` (`[9.604268]`) before reaching
   `multi-user.target` (`[9.614026]`) and `graphical.target` (`[9.788188]`).
3. **Coarse setup polling:** `tools/s10-bt/s10-bt-setup.py` polled `hci_revision`
   every `0.5s` (`wait_for_hci_revision()`), polled MGMT readback every
   `0.25s` (`DEFAULT_POLL_INTERVAL`), and retained an unconditional `2.0s`
   `HCI_AUTO_OFF` poll in `apply_public_bdaddr()` when `not was_powered and
   after["powered"]`.

---

## 2. Implementation (`in-tree`)

Changes in [`tools/s10-bt/`](../../tools/s10-bt/):

1. **[`beyond2lte-bt-setup.service`](../../tools/s10-bt/beyond2lte-bt-setup.service):**
   - Added `DefaultDependencies=no`,
     `After=sysinit.target local-fs.target sys-kernel-debug.mount`,
     `Conflicts=shutdown.target`, and
     `Before=bluetooth.service bluetooth.target shutdown.target` (keeping
     `WantedBy=multi-user.target`).
   - Preserves early startup (`sysinit.target`) and the fallback `serdev` rebind
     path while removing the `Before=multi-user.target` barrier so
     `multi-user.target` and `graphical.target` do not block on Bluetooth
     patchram completion.
2. **[`s10-bt-setup.py`](../../tools/s10-bt/s10-bt-setup.py):**
   - Tightened `DEFAULT_POLL_INTERVAL` from `0.25` to `0.05` and
     `wait_for_hci_revision(..., poll_interval=0.1)` from `0.5`.
   - Made the `HCI_AUTO_OFF` poll in `apply_public_bdaddr()` and
     `_apply_public_bdaddr_once()` opt-in via `wait_auto_off: float = 0.0`.
3. **[`test-s10-bt-setup.py`](../../tools/s10-bt/test-s10-bt-setup.py):**
   - Added `test_apply_does_not_wait_for_hci_auto_off_by_default` and
     `test_apply_waits_for_hci_auto_off_when_requested`.

Installed `/etc/systemd/system/beyond2lte-bt-setup.service` and
`/usr/local/sbin/s10-bt-setup` are byte-identical to the repository files
(`diff -u` empty).

### Unit Tests (`measured`)

```text
make -C tools/s10-bt test
21 (test-s10-bt-setup.py) + 17 (test-s10-bt-pairing.py) + 9 (test-s10-bt-retry.py) + 23 (test-s10-bt-health.py) = 70/70 OK
```

---

## 3. Live Cold-Boot Verification (`measured` on `mb007`)

Measured on fresh cold boot `boot_id=88404296-2a90-45c2-9c92-4d36b7c65447`
(`7.3.8-g5b658a70cfdc`, `debian-s10.conf`):

- **`systemd-analyze time`**:
  `16.565s (firmware) + 5.266s (loader) + 5.021s (kernel) + 7.514s (userspace) = 34.368s`
  (`graphical.target` reached after **`3.359s`** in userspace, down
  **`1.343s`** from `4.702s`).
- **`systemd-analyze critical-chain`**:

  ```text
  graphical.target @3.359s
  └─power-profiles-daemon.service @3.279s +78ms
    └─multi-user.target @3.274s
      └─ssh.service @3.132s +140ms
        └─network.target @3.103s
  ```

  `beyond2lte-bt-setup.service` is completely off `critical-chain`, and
  `multi-user.target` reached active at `@3.274s` vs `@4.528s` (**`1.254s`**
  earlier).
- **Monotonic timeline (`journalctl -b -o short-monotonic`)**:
  - `beyond2lte-bt-setup.service`: started `[7.392037]`, finished `[9.322127]`
    (`1.930s` in `systemd-analyze blame`, down `98 ms` from `2.028s`).
  - `multi-user.target`: reached **`[8.296096]`** (down **`1.318s`** from
    `[9.614026]`).
  - `graphical.target`: reached **`[8.381419]`** (down **`1.407s`** from
    `[9.788188]`).
  - `bluetooth.service`: started `[9.333310]` -> `[9.464869]`, Bluetooth MGMT
    1.23 initialized at `[9.505599]`.
- **Bluetooth state**:
  - `sudo /usr/local/sbin/s10-bt-setup --status`: `serdev=serial0-0`,
    `hci=hci0`, `hci_revision=173`, `patched=yes`,
    `bdaddr_class=valid-unicast-global`, `bdaddr_matches_file=yes`,
    `powered=yes`.
  - `sudo /usr/local/sbin/s10-bt-health --json`: `status="healthy"`,
    `exit_code=0`, `powered=true`, `pairable=true`, `address_type="public"`,
    `bdaddr_class="valid-unicast-global"`, `bdaddr_is_default=false`,
    `matches_target="yes"`, `powered_flips=0`, `setup_unit_state="active"`,
    `setup_unit_result="success"`.
  - `bluetoothctl show`: `Powered: yes`, `PowerState: on`, `Pairable: yes`.
  - `systemctl show beyond2lte-bt-setup.service`: `DefaultDependencies=no`,
    `WantedBy=multi-user.target`,
    `Before=shutdown.target bluetooth.target bluetooth.service beyond2lte-bt-health.service beyond2lte-bt-setup-retry.service`,
    `After=sysinit.target systemd-journald.socket sys-kernel-debug.mount system.slice local-fs.target`,
    `ExecMainStartTimestamp=Thu 2026-12-17 00:33:30 UTC`,
    `ExecMainExitTimestamp=Thu 2026-12-17 00:33:32 UTC`.
  - Journal: `s10-bt-setup: hci0 on serial0-0 already patched (hci_revision=173); skipping rebind`.
- **System health invariants**:
  - `uname -r == 7.3.8-g5b658a70cfdc`, `/proc/sys/kernel/tainted == 0`,
    `/sys/fs/pstore/` empty.
  - `systemctl is-system-running == running`, `0` failed units (`system`,
    `debian@1000`, `user@10000`).
  - `dmesg -l err,crit,alert,emerg` and `journalctl -b -p err..emerg` empty;
    `journalctl -b -p warning` has only the `3` expected `sim-missing` lines
    (`ModemManager` x2, `gnome-calls` x1).
  - `debian-s10-boot-health-gate` `healthy`, `mmcli -L`
    `[Samsung] SM-G975F`, `WAYLAND_DISPLAY=wayland-0 debian-s10-gpu-probe`
    (`11.494 ms`) & `EGL_PLATFORM=gbm debian-s10-gpu-probe` (`11.495 ms`)
    `PASS` (`Mali-G76 (Panfrost)`), `openclaw-gateway.service` `active`.
  - Loader intact: exact `3` entries (`debian-s10.conf`
    `e2e4a3830092f7d345b5c15bfa380b5f`, `pmos-s10-prod-c08cce262.conf`
    `2a916458013012642660872258d48794`, `safemode.conf`
    `51fb0408a791aa6c96e8a050e6105fbd`), `/boot/loader/loader.conf`
    (`d99dcde9b70c26e0a7ae28525cf562d7`), `/boot/ubootefi.var`
    (`c9e9d904eae5f593dbe5621390ccee12`), `LoaderEntryDefault=debian-s10.conf`,
    `LoaderEntrySelected=debian-s10.conf`, `LoaderEntryOneShot` absent.
  - `@DEFAULT_AUDIO_SINK@`: `Volume: 0.59 [MUTED]`.

---

## 4. Not Measured

- Audio output (forbidden without owner authorization).
- Outdoor sky GNSS fix, physical SIM cellular attach/calls/SMS, and physical Bluetooth peripheral pairing/audio streaming.
- Multi-reboot soak beyond this single cold-boot verification cycle.
- Firmware and loader stage times (`16.565s` / `5.266s`, unchanged by this userspace service ordering change).
