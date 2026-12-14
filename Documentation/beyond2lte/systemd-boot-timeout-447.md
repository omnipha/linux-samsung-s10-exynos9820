# `beyond2lte`: `systemd-boot` Menu Countdown Reduction (`timeout 30 -> 5`, Issue #447)

Measurements and configuration record for
[#447](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/447)
on Galaxy S10+ (`beyond2lte`, unit `mb007`, kernel `7.3.8-g688f5a7911cc`,
`systemd-boot 262.2-0` via U-Boot EFI).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Baseline (`measured`)

- **Boot `0` (`boot_id=fee23183-1fd8-404c-b6eb-e7024e2fc270`, 2026-12-14 20:06 UTC):**
  - `systemd-analyze`: `16.568s (firmware) + 30.461s (loader) + 4.927s (kernel) + 21.917s (userspace) = 1min 13.874s` (`graphical.target reached after 21.911s in userspace`).
  - `efivars`: `LoaderInfo='systemd-boot 262.2-0'`, `LoaderTimeInitUSec='16568397'`, `LoaderTimeMenuUSec='16632838'`, `LoaderTimeExecUSec='47029854'`, `LoaderEntryDefault='debian-s10.conf'`.
  - `/boot/loader/loader.conf` (`65` B, md5 `81d64989ce41b16d6b9bcf80d8256b7c`):
    ```
    default pmos-s10-prod-c08cce262.conf
    timeout 30
    console-mode max
    ```
- The `30.461 s` loader phase matched the `timeout 30` menu countdown (`LoaderTimeExecUSec - LoaderTimeMenuUSec = 30.397 s`), while the effective default `debian-s10.conf` came from `/boot/ubootefi.var` (`LoaderEntryDefault=debian-s10.conf`).

---

## 2. Configuration Change (`measured`)

- Updated `/boot/loader/loader.conf` on `mb007` (`64` B, md5 `d99dcde9b70c26e0a7ae28525cf562d7`):
  ```
  default pmos-s10-prod-c08cce262.conf
  timeout 5
  console-mode max
  ```
- Kept `default` and `console-mode` unchanged.
- Left `/boot/ubootefi.var` (`1336` B, md5 `c9e9d904eae5f593dbe5621390ccee12`), all `11` `/boot/loader/entries/*.conf` files, and `safemode.conf` (md5 `51fb0408a791aa6c96e8a050e6105fbd`, `vmlinuz` `788de8cb5e3f51f50bd47d945163e0e7`, `initramfs-muic-guard` `49d095b15680683bd15447d9dc2b7aa4`, `exynos9820-beyond2lte-usb2-ramoops.dtb` `a1f32f9807f352d88cd1a5c0163661a4`) untouched.

---

## 3. Three-Boot Verification (`measured`)

All three consecutive reboots ran `7.3.8-g688f5a7911cc` (`debian-s10.conf`):

| Run | `boot_id` | Firmware | Loader | Kernel | Userspace | Total | `LoaderTime{Init,Menu,Exec}USec` |
|---|---|---|---|---|---|---|---|
| Baseline (`timeout 30`) | `fee23183-1fd8-404c-b6eb-e7024e2fc270` | `16.568s` | `30.461s` | `4.927s` | `21.917s` | `1min 13.874s` | `16568397` / `16632838` / `47029854` |
| Boot 1/3 (`timeout 5`) | `277d69a3-e2fb-4fb1-9b70-03379499d4fe` | `16.560s` | `5.373s` | `5.007s` | `21.556s` | `48.498s` | `16560903` / `16600161` / `21934017` |
| Boot 2/3 (`timeout 5`) | `6627f624-0535-48e7-824f-7aa91a168c78` | `16.563s` | `5.373s` | `4.934s` | `21.766s` | `48.638s` | `16563925` / `16603294` / `21937588` |
| Boot 3/3 (`timeout 5`) | `05fbafa4-c594-46cd-9261-1b2f7a213768` | `16.559s` | `5.374s` | `4.759s` | `21.614s` | `48.309s` | `16559955` / `16599293` / `21934823` |

### Invariants verified on every boot (`1/3`, `2/3`, `3/3`) (`measured`)

- **Loader countdown & entry list (`measured`):** `LoaderTimeExecUSec - LoaderTimeMenuUSec` was `5.334–5.335 s` (`LoaderTimeMenuUSec - LoaderTimeInitUSec` `~39.3–39.4 ms`, `systemd-analyze dump` on Boot 3/3 `Timestamp firmware: 21.934823s`, `Timestamp loader: 5.374868s`), showing the menu initialized and ran the `5 s` countdown before executing `debian-s10.conf`. `LoaderEntries` listed all `11` entries matching `/boot/loader/entries/*.conf`:
  - `pmos-s10-prod-c08cce262.conf`
  - `pmos-mb007.conf`
  - `debian-s10.conf`
  - `debian-s10-prev-862391494.conf`
  - `debian-s10-prev-134d47b0a.conf`
  - `debian-s10-prev-2e0608af1.conf`
  - `debian-s10-prev-0e73f67ea.conf`
  - `debian-s10-prev-f137a212d.conf`
  - `debian-s10-prev-e95de81b2.conf`
  - `debian-s10-prev-fa6dfc041760.conf`
  - `safemode.conf`
- **Default & boot targets intact (`measured`):** `LoaderEntryDefault=debian-s10.conf`, `LoaderEntrySelected=debian-s10.conf`, no `LoaderEntryOneShot` efivar present, `uname -r == 7.3.8-g688f5a7911cc`, `/boot/loader/loader.conf` md5 `d99dcde9b70c26e0a7ae28525cf562d7`, `/boot/ubootefi.var` md5 `c9e9d904eae5f593dbe5621390ccee12`, `safemode.conf` md5 `51fb0408a791aa6c96e8a050e6105fbd` (and kernel `788de8cb5e3f51f50bd47d945163e0e7`, initramfs `49d095b15680683bd15447d9dc2b7aa4`, DTB `a1f32f9807f352d88cd1a5c0163661a4` unchanged), all `11` `/boot/loader/entries/*.conf` files intact.
- **System health (`measured`):** `systemctl is-system-running == running`, `0` failed units (`system`, `user@1000`, `user@10000`), `debian-s10-boot-health-gate.service` (`Result=success`, `ExecMainStatus=0`) and `debian-s10-boot-health-gate --dry-run --no-reboot` (`last_result=healthy consecutive_unhealthy=0/5`), `dmesg -l err,crit,alert,emerg` empty, `journalctl -b -p err..emerg` empty (Boot 3/3), and `/sys/fs/pstore/` empty.

### Not measured

- **Interactive physical key-press reachability (`not measured`):** physically pressing a hardware key (e.g., volume key) during the `5 s` `systemd-boot` countdown to interrupt auto-boot and select another menu entry was not exercised on the device. Only the `~5.33 s` menu timer window (`LoaderTimeMenuUSec` -> `LoaderTimeExecUSec`) and the `11`-entry menu list (`LoaderEntries` / `/boot/loader/entries/*.conf`) were measured.

---

## 4. Reimage Persistence (`in-tree` & `measured`, `#450`)

- The intended `samsung-beyond2lte` `loader.conf` is tracked in `omnipha/images` at [`devices/samsung-beyond2lte/loader.conf`](https://github.com/omnipha/images/blob/main/devices/samsung-beyond2lte/loader.conf) (with [`devices/samsung-beyond2lte/README.md`](https://github.com/omnipha/images/blob/main/devices/samsung-beyond2lte/README.md); `Documentation/beyond2lte/recovery/loader/loader.conf` remains an untouched Nura recovery backup with `timeout 30`).
- After any ESP reimage, the exact file path on the device is `/boot/loader/loader.conf` and the exact line that must be written is `timeout 5` (keeping `default` and `console-mode`):
  ```
  default pmos-s10-prod-c08cce262.conf
  timeout 5
  console-mode max
  ```
- Use [`tools/s10-debian/loader/debian-s10-loader-timeout`](../../tools/s10-debian/loader/debian-s10-loader-timeout) (`/usr/local/sbin/debian-s10-loader-timeout`) to apply `timeout 5` safely with `--dry-run`, dated backup, byte-for-byte preservation of other lines, and guardrails preventing writes to `/boot/ubootefi.var`, `/boot/loader/entries/*.conf`, or `safemode.conf`:
  ```sh
  sudo /usr/local/sbin/debian-s10-loader-timeout --timeout 5 --dry-run
  sudo /usr/local/sbin/debian-s10-loader-timeout --timeout 5
  ```
- **Verified on `mb007` (`measured`, `7.3.8-g688f5a7911cc`, `#450`):**
  - Offline unit tests (`make -C tools/s10-debian/loader test`): `9/9 OK`.
  - Pre-reboot `--dry-run` and write (`--timeout 5`): created `/boot/loader/loader.conf.bak-20261214T212750Z` and wrote `/boot/loader/loader.conf` (`64` B, md5 `d99dcde9b70c26e0a7ae28525cf562d7`, byte-identical to `devices/samsung-beyond2lte/loader.conf`).
  - Post-reboot (`boot_id=533efd89-d1b9-47b5-b4cc-9d7931f0f421`): `systemd-analyze` `16.559s (firmware) + 5.373s (loader) + 4.924s (kernel) + 21.425s (userspace) = 48.282s` (`LoaderEntryDefault=debian-s10.conf`, `LoaderEntrySelected=debian-s10.conf`, `uname -r == 7.3.8-g688f5a7911cc`, `0` failed units, `debian-s10-boot-health-gate` `healthy`, `/sys/fs/pstore/` empty, `/boot/ubootefi.var` `c9e9d904eae5f593dbe5621390ccee12`, `safemode.conf` `51fb0408a791aa6c96e8a050e6105fbd`, and all `11` `/boot/loader/entries/*.conf` files unchanged).
