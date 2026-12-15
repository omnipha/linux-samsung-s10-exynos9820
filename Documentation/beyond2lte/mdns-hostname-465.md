# `beyond2lte`: Unique Hostname & Avahi mDNS Name (Issue #465)

Implementation and post-reboot measurement record for
[#465](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/465)
on Galaxy S10+ (`beyond2lte`, unit `mb007`, kernel `7.3.8-gbb88a487922b`,
Debian trixie + `keel`/`deck`/`rudder`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Problem & Root Cause (`measured`)

- **Baseline (`7.3.8-gbb88a487922b`, `boot_id=8e437b73-ed97-4bad-96ef-120d16f5c860`):**
  - The system hostname (`/etc/hostname`, `/etc/hosts` `127.0.1.1`) was `mb007` and `/etc/avahi/avahi-daemon.conf` left `host-name` unset, so `avahi-daemon` derived `mb007.local` from the system hostname.
  - Because another host on the same LAN already owned `mb007.local`, `avahi-daemon` logged `Host name conflict, retrying with mb007-2` and republished as `mb007-2.local`, while `getent hosts mb007.local` resolved to the other LAN host.

---

## 2. Implementation (`in-tree`)

- [`tools/s10-debian/hostname/debian-s10-hostname`](../../tools/s10-debian/hostname/debian-s10-hostname) (installed to `/usr/local/sbin/debian-s10-hostname`, default target `mb007-s10`):
  - Sets `host-name=<name>` under `[server]` in `/etc/avahi/avahi-daemon.conf` (uncommenting/replacing existing entries and collapsing duplicates within `[server]`).
  - Updates `127.0.1.1` in `/etc/hosts` and writes `/etc/hostname` via atomic temp-file replacement (with `--dry-run`, `--no-live`, and symlink refusal).
  - Synchronizes `hostnamectl set-hostname`, NetworkManager `ipv4.dhcp-hostname` / `ipv6.dhcp-hostname` fields matching the old hostname, and restarts `avahi-daemon.service`.
- [`tools/s10-debian/hostname/test-debian-s10-hostname.py`](../../tools/s10-debian/hostname/test-debian-s10-hostname.py), [`Makefile`](../../tools/s10-debian/hostname/Makefile), and [`README.md`](../../tools/s10-debian/hostname/README.md): offline `py_compile` and 11 unit tests.

---

## 3. Verification (`measured` on `mb007`, `7.3.8-gbb88a487922b`)

### Offline tests (`measured`)

- `make -C tools/s10-debian/hostname test`: `11/11 OK` (`py_compile` + `unittest`).

### Post-reboot verification (`measured`, `boot_id=a50627bc-1f64-46ed-bb50-34ed104fa9bc`, `debian-s10.conf`)

- **Avahi & mDNS collision check:**
  - `sudo journalctl -b | grep -c 'Host name conflict'`: `0`.
  - `sudo journalctl -b | grep 'Server startup complete'`: `avahi-daemon[5865]: Server startup complete. Host name is mb007-s10.local. Local service cookie is 278164548.`
  - `avahi-daemon` registered the `wlp1s0.IPv4` address record for `mb007-s10.local` with zero conflicts; `getent hosts mb007-s10.local` resolved to the phone's `wlp1s0` DHCPv4 address, while `getent hosts mb007.local` still resolved to the separate LAN host (untouched).
- **Hostname & NetworkManager consistency:**
  - `hostname`: `mb007-s10`; `hostnamectl --static`: `mb007-s10`; `/etc/hostname`: `mb007-s10`.
  - `/etc/hosts`: `127.0.1.1	mb007-s10`; `getent ahosts mb007-s10` resolved to `127.0.1.1`.
  - `/etc/avahi/avahi-daemon.conf`: `host-name=mb007-s10`.
  - Active `wlp1s0` NetworkManager connection `ipv4.dhcp-hostname`: `mb007-s10`.
- **System health & boot invariants:**
  - `uname -r`: `7.3.8-gbb88a487922b`.
  - `systemctl is-system-running`: `running`, `0` failed units (`system`, `user@1000`, `user@10000`).
  - `sudo dmesg -l err,crit,alert,emerg` empty, `sudo journalctl -b -p err..emerg` empty, `/sys/fs/pstore/` empty.
  - `card1-DSI-1` `connected`; `s10-bt-health --json` `status=healthy` (`exit_code=0`); `debian-s10-boot-health-gate --dry-run --no-reboot` `last_result=healthy` (`consecutive_unhealthy=0/5`); `@DEFAULT_AUDIO_SINK@` `Volume: 0.59 [MUTED]`.
  - `LoaderEntryDefault=debian-s10.conf`, `LoaderEntrySelected=debian-s10.conf`, `LoaderEntryOneShot=<absent>`, `safemode.conf` md5 `51fb0408a791aa6c96e8a050e6105fbd`, `/boot/loader/loader.conf` md5 `d99dcde9b70c26e0a7ae28525cf562d7`, `/boot/ubootefi.var` md5 `c9e9d904eae5f593dbe5621390ccee12`.

### Before / After Summary (`measured`)

| Check | Before (`boot_id=8e437b73-ed97-4bad-96ef-120d16f5c860`) | After (`boot_id=a50627bc-1f64-46ed-bb50-34ed104fa9bc`) |
|---|---|---|
| `avahi-daemon` conflicts (`journalctl -b \| grep -c 'Host name conflict'`) | `1` (`retrying with mb007-2`) | `0` |
| Published Avahi mDNS name (`Server startup complete`) | `mb007.local` -> `mb007-2.local` | `mb007-s10.local` |
| `hostname` / `/etc/hostname` / `/etc/hosts` `127.0.1.1` | `mb007` | `mb007-s10` |
| `/etc/avahi/avahi-daemon.conf` `host-name` | Unset | `host-name=mb007-s10` |
| `getent hosts mb007-s10.local` | Not published | Resolves to `wlp1s0` DHCPv4 address |
| `getent hosts mb007.local` | Separate LAN host (collision) | Separate LAN host (untouched) |
| Boot health (`systemctl --failed`, `err` logs, `debian-s10.conf`) | Healthy | Healthy (`0` failed units, `0` errors) |

---

## 4. Install & Rollback (`in-tree` + `measured`)

### Install and apply

```sh
make -C tools/s10-debian/hostname test
sudo make -C tools/s10-debian/hostname install
sudo /usr/local/sbin/debian-s10-hostname --hostname mb007-s10 --dry-run
sudo /usr/local/sbin/debian-s10-hostname --hostname mb007-s10
```

### Rollback

`debian-s10-hostname` writes timestamped `.bak-YYYYMMDDTHHMMSSZ` backups beside any modified `/etc/avahi/avahi-daemon.conf`, `/etc/hosts`, and `/etc/hostname` before replacing them. To revert:

1. Either switch to another hostname directly via `sudo /usr/local/sbin/debian-s10-hostname --hostname <previous-name>`, or restore the `.bak-*` files for `/etc/avahi/avahi-daemon.conf`, `/etc/hosts`, and `/etc/hostname`.
2. If restoring `.bak-*` files manually, also revert `hostnamectl set-hostname <previous-name>`, update any NetworkManager `ipv4.dhcp-hostname` / `ipv6.dhcp-hostname` connection properties if desired, and run `sudo systemctl restart avahi-daemon.service`.

---

## 5. What Was Not Measured (`not measured`)

- External LAN client mDNS queries (`avahi-resolve` / `getent hosts mb007-s10.local` from a separate machine on the same subnet).
- DHCP client hostname display in the upstream LAN router's lease table.
- Behaviour on hardware units other than `mb007`.
