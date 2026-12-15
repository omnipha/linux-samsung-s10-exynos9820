# `beyond2lte`: Boot Menu & `/boot` Cleanup (Issue #476)

Cleanup of `/boot/loader/entries/` and orphaned `/boot` artifacts on Galaxy S10+
(`beyond2lte`, unit `mb007`, default kernel `7.3.8-g91626bb030c0`) for
[omnipha/linux-samsung-s10-exynos9820#476](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/476).

Every statement below is either **measured** (directly observed on `mb007`) or
**in-tree** (verified in repository files).

---

## 1. Pre-Cleanup State & Entry Selection (`measured` + `in-tree`)

- Before cleanup (`boot_id=e5ea4ae1-5565-4612-9ee5-a7efd47cdb37`),
  `/boot/loader/entries/` held `14` `.conf` entries: `debian-s10.conf`, `10`
  `debian-s10-prev-*.conf` fallbacks, `pmos-mb007.conf`,
  `pmos-s10-prod-c08cce262.conf`, and `safemode.conf`.
- `pmos-s10-prod-c08cce262.conf` (`7.2.0-rc2-gc08cce262d6c`) was selected as the
  single known-bootable `pmos` entry because it is:
  - referenced as `NURA_PROD_ENTRY` in
    [`tools/s10-debian/lib/debian_s10_ubootefi.py`](../../tools/s10-debian/lib/debian_s10_ubootefi.py)
    and
    [`tools/s10-debian/completion-pipeline/debian-s10-complete-after-tap`](../../tools/s10-debian/completion-pipeline/debian-s10-complete-after-tap),
  - referenced as `default` in `/boot/loader/loader.conf` (and protected by
    `/usr/local/sbin/s10-install-kernel.sh`), and
  - recorded as a verified boot baseline in
    [load-44-soak-20261207.md](load-44-soak-20261207.md).

---

## 2. Kept Entries & Removed Artifacts (`measured`)

### Kept entries (`3` files in `/boot/loader/entries/`)

| Entry | MD5 | Kernel / Initramfs / DTB | Role |
|---|---|---|---|
| `debian-s10.conf` | `a5bc74f6bc69a3c9a926edf53decbc2c` | `vmlinuz-7.3.8-g91626bb030c0`, `initramfs-7.3.8-g91626bb030c0-fw`, `dtbs/exynos/7.3.8-g91626bb030c0.dtb` | Default Debian `trixie` entry (`LoaderEntryDefault=debian-s10.conf`) |
| `pmos-s10-prod-c08cce262.conf` | `2a916458013012642660872258d48794` | `vmlinuz-7.2.0-rc2-gc08cce262d6c`, `initramfs-7.2.0-rc2-gc08cce262d6c-fw`, `dtbs/exynos/7.2.0-rc2-gc08cce262d6c.dtb` | Known-bootable `pmos` fallback entry |
| `safemode.conf` | `51fb0408a791aa6c96e8a050e6105fbd` | `vmlinuz` (`788de8cb5e3f51f50bd47d945163e0e7`), `initramfs-muic-guard` (`49d095b15680683bd15447d9dc2b7aa4`), `dtbs/exynos/exynos9820-beyond2lte-usb2-ramoops.dtb` (`a1f32f9807f352d88cd1a5c0163661a4`) | Untouched safe-mode recovery entry |

All `9` files referenced by the `3` kept entries remain present under `/boot`,
alongside `/boot/loader/loader.conf` (`d99dcde9b70c26e0a7ae28525cf562d7`) and
`/boot/ubootefi.var` (`c9e9d904eae5f593dbe5621390ccee12`).

### Removed artifacts & `/boot` space reclaimed (`measured`)

- Deleted `11` obsolete entries (`10` `debian-s10-prev-*.conf` entries and
  `pmos-mb007.conf`) and `70` orphaned unreferenced kernels, initramfs images
  (including `initramfs-7.3.8-g91626bb030c0-fw.bak-pre229`), and DTBs (`81`
  deleted files total; file size sum `1,135,168,364` B).
- `df -B1 /boot` (`2,143,158,272` B filesystem on `/dev/sda31`):
  - **Before:** `1,318,191,104` B used (`1.3G`, `62%`), `824,967,168` B available (`787M`).
  - **After:** `182,837,248` B used (`175M`, `9%`), `1,960,321,024` B available (`1.9G`).
  - **Freed:** `1,135,353,856` B (`1082.76 MiB`).

---

## 3. Post-Reboot Verification on `mb007` (`measured`)

Measured after a clean default reboot into `debian-s10.conf`
(`boot_id=4a9d2c31-6185-48d0-8332-9ac74378b950`, kernel `7.3.8-g91626bb030c0`):

- **Bootloader & EFI variables:**
  - `LoaderEntryDefault=debian-s10.conf`, `LoaderEntrySelected=debian-s10.conf`,
    `LoaderEntryOneShot` absent.
  - `LoaderEntries` lists exactly the `3` kept entries
    (`pmos-s10-prod-c08cce262.conf|debian-s10.conf|safemode.conf`), matching
    `/boot/loader/entries/` (`3` files).
  - Checksums intact: `debian-s10.conf` (`a5bc74f6bc69a3c9a926edf53decbc2c`),
    `pmos-s10-prod-c08cce262.conf` (`2a916458013012642660872258d48794`),
    `safemode.conf` (`51fb0408a791aa6c96e8a050e6105fbd`, plus untouched
    `vmlinuz`, `initramfs-muic-guard`, and
    `exynos9820-beyond2lte-usb2-ramoops.dtb`), `/boot/loader/loader.conf`
    (`d99dcde9b70c26e0a7ae28525cf562d7`), and `/boot/ubootefi.var`
    (`c9e9d904eae5f593dbe5621390ccee12`).
- **System & hardware health:**
  - `systemd-analyze`: `16.596s (firmware) + 5.285s (loader) + 4.888s (kernel) + 4.763s (userspace) = 31.533s` (`graphical.target reached after 4.753s in userspace`).
  - `systemctl is-system-running` = `running`; `0` failed units (`system`,
    `debian@1000`, `user@10000`).
  - `debian-s10-boot-health-gate.service` exited `0/SUCCESS`
    (`--dry-run --no-reboot`: `effective_default=debian-s10.conf
    last_result=healthy consecutive_unhealthy=0/5`).
  - `sudo journalctl -b -p err..emerg`, `sudo dmesg -l err,crit,alert,emerg`,
    and `/sys/fs/pstore/` are empty.
  - `/sys/class/drm/card1-DSI-1/status` = `connected`.
  - `sudo /usr/local/sbin/s10-bt-health --json` -> `status: "healthy"`,
    `exit_code: 0`.
  - `@DEFAULT_AUDIO_SINK@` = `Volume: 0.59 [MUTED]`.

### Not Measured in This Session

- Booting directly into `pmos-s10-prod-c08cce262.conf` or `safemode.conf` after
  cleanup was not exercised (their `.conf` entries and referenced files were
  verified present with unchanged checksums).
