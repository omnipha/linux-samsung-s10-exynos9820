# samsung-beyond2lte: Debian trixie arm64 userspace (systemd-nspawn)

> [!NOTE]
> Migrated from `omnipha/images` (`devices/samsung-beyond2lte/`, commit `18017e4448b2`, [omnipha/images#121](https://github.com/omnipha/images/issues/121)). Accompanying device tools, audio profiles, Wi-Fi watchdog, systemd/udev configs, patches, and tests live under [`tools/s10-audio/`](../../../tools/s10-audio/), [`tools/s10-wifi/`](../../../tools/s10-wifi/), [`tools/s10-phosh/`](../../../tools/s10-phosh/), [`tools/s10-haptics/`](../../../tools/s10-haptics/), and [`tools/s10-debian/`](../../../tools/s10-debian/).

Reproducible procedure and verification record for bootstrapping a Debian
`trixie` (`arm64`) userspace at `/var/lib/machines/debian-s10` beside the
running Nura system on Galaxy S10+ (`beyond2lte`, host `mb007`), tracked in
[omnipha/images#7](https://github.com/omnipha/images/issues/7).

> [!NOTE]
> This documents a local `debootstrap` rootfs running under `systemd-nspawn`
> beside Nura. It is **not** a flashable image, **not** an `omnipha/builder`
> artifact, and **not** a release. Historical Nura measurements and `/boot`
> loader configuration remain untouched. Mobile interface packages (`deck`,
> `keel`, `rudder`) are out of scope for the base rootfs setup here; for the
> headless UI session on this rootfs, see [headless-session.md](headless-session.md).

## Host baseline

Verified on `mb007` before bootstrapping:

- Host OS: `Nura edge` (`ID_LIKE="alpine"`)
- Kernel: `7.2.0-rc2-gc08cce262d6c` (`aarch64`, unchanged)
- Host networking: `NetworkManager.service` + `systemd-resolved.service` (`systemd-networkd.service` inactive)
- Device entry in `omnipha/ports`: `devices/samsung-beyond2lte/device.yaml`

## 1. Install host bootstrap tools

On Nura (`apk`), install `debootstrap`, `dpkg`, and `debian-archive-keyring`:

```sh
sudo apk add --no-cache debootstrap dpkg debian-archive-keyring
```

Installed host package versions verified on `mb007`:

- `debootstrap-1.0.142-r0`
- `dpkg-1.23.7-r0`
- `debian-archive-keyring-2025.1-r1`

## 2. Bootstrap Debian trixie arm64 rootfs

Create `/var/lib/machines/debian-s10` with `debootstrap` (native `arm64`),
including `systemd`, `dbus`, `ca-certificates`, `iproute2`, `iputils-ping`,
`sudo`, and `locales`:

```sh
sudo mkdir -p /var/lib/machines
sudo debootstrap \
  --arch=arm64 \
  --include=systemd,dbus,ca-certificates,iproute2,iputils-ping,sudo,locales \
  trixie \
  /var/lib/machines/debian-s10 \
  https://deb.debian.org/debian
```

Note: During the first run on `mb007`, `libaudit-common` (`1:4.0.2-2+deb13u1`)
hit a transient download error; re-running the same `debootstrap` command
reused the cached `.deb` archives in
`/var/lib/machines/debian-s10/var/cache/apt/archives` and completed with
`I: Base system installed successfully.`

## 3. Configure hostname, apt sources, locale, and non-root user

Configure the rootfs inside `systemd-nspawn` without touching the host root:

```sh
sudo systemd-nspawn -D /var/lib/machines/debian-s10 /bin/bash -c '
set -euo pipefail
echo "debian-s10" > /etc/hostname
if ! grep -q "127.0.1.1" /etc/hosts; then
  printf "127.0.1.1\tdebian-s10\n" >> /etc/hosts
fi
cat <<EOF > /etc/apt/sources.list
deb https://deb.debian.org/debian trixie main
deb https://deb.debian.org/debian trixie-updates main
deb https://security.debian.org/debian-security trixie-security main
EOF
sed -i "s/^# *en_US.UTF-8 UTF-8/en_US.UTF-8 UTF-8/" /etc/locale.gen
locale-gen
if ! id debian >/dev/null 2>&1; then
  adduser --disabled-password --gecos "Debian User" debian
fi
usermod -aG sudo debian
id debian
'
```

## 4. Start beside Nura with systemd-nspawn

Because `systemd-networkd.service` is inactive on the Nura host (which uses
`NetworkManager` + `systemd-resolved`), launch `systemd-nspawn` directly with
host-shared networking instead of `systemd-nspawn@.service` (`--network-veth`):

```sh
sudo systemd-nspawn \
  --boot \
  --machine=debian-s10 \
  --directory=/var/lib/machines/debian-s10 \
  --console=read-only
```

## 5. Verification evidence (2026-12-08, mb007)

Each check below was executed one at a time against the booted `debian-s10`
container running beside Nura:

1. **Container registration and systemd state**:
   - `sudo machinectl list --no-pager` -> `debian-s10 container systemd-nspawn debian 13`
   - `sudo systemd-run --machine=debian-s10 --pipe --wait --quiet /bin/bash -c 'cat /etc/os-release && uname -a && systemctl is-system-running'`
   - Observed: `PRETTY_NAME="Debian GNU/Linux 13 (trixie)"`, `DEBIAN_VERSION_FULL=13.8`, kernel `7.2.0-rc2-gc08cce262d6c #127 SMP PREEMPT Mon Dec  7 02:46:41 UTC 2026 aarch64 GNU/Linux`, `systemctl is-system-running` = `running`.
2. **Networking (DNS + ICMP)**:
   - `sudo systemd-run --machine=debian-s10 --pipe --wait --quiet /bin/bash -c 'getent hosts deb.debian.org && ping -c 2 -W 5 deb.debian.org'`
   - Observed: `getent hosts deb.debian.org` resolved `debian.map.fastlydns.net`; `ping` received 2/2 packets (`0% packet loss`, RTT `25.192/26.287/27.383 ms`).
3. **`apt` and HTTPS**:
   - `sudo systemd-run --machine=debian-s10 --pipe --wait --quiet /bin/bash -c 'apt-get update && apt-get install -y --no-install-recommends curl && curl -fsSI https://deb.debian.org/debian/dists/trixie/Release | head -n 5'`
   - Observed: `trixie`, `trixie-updates`, and `trixie-security` indices fetched (`7091 kB` in 4s); installed `curl` (`8.14.1-2+deb13u7`) plus 14 dependencies; `curl -fsSI` returned `HTTP/2 200`.
4. **Non-root user (`debian`)**:
   - `sudo systemd-run --machine=debian-s10 --uid=debian --pipe --wait --quiet /bin/bash -c 'id && whoami && touch ~/nspawn-nonroot-ok && ls -l ~/nspawn-nonroot-ok && rm ~/nspawn-nonroot-ok && curl -fsSI https://deb.debian.org/debian/dists/trixie/InRelease | head -n 3'`
   - `sudo systemd-run --machine=debian-s10 --pipe --wait --quiet /bin/su - debian -c 'whoami && pwd && apt-cache policy curl | head -n 4'`
   - Observed: `uid=1000(debian) gid=1000(debian) groups=1000(debian),27(sudo),100(users)`, writable `/home/debian`, HTTPS `HTTP/2 200` as `debian`, and `su - debian` login shell succeeded.
5. **Installed versions and footprint after verification**:
   - `dpkg-query -W | wc -l`: `171` packages (`apt 3.0.4`, `curl 8.14.1-2+deb13u7`, `dbus 1.16.2-2`, `dpkg 1.22.22`, `iproute2 6.15.0-1`, `iputils-ping 3:20240905-3`, `locales 2.41-12+deb13u5`, `sudo 1.9.16p2-3+deb13u5`, `systemd 257.13-1~deb13u1`).
   - `sudo du -sh /var/lib/machines/debian-s10`: `530.4M`.
   - Clean shutdown verified with `sudo machinectl poweroff debian-s10`; host `/etc/os-release` remained `Nura edge`.

## 6. Deferred bare-metal boot step (not executed)

Per issue boundaries, `/boot`, `/boot/loader/loader.conf`,
`/boot/loader/entries/*`, kernel, and initramfs were **not** modified and the
device was **not** rebooted.

Read-only inspection of the active boot setup on `mb007` showed:

- `/boot/loader/loader.conf` defaults to `pmos-s10-prod-c08cce262.conf`
- `/boot/loader/entries/pmos-s10-prod-c08cce262.conf` references:
  - `/boot/vmlinuz-7.2.0-rc2-gc08cce262d6c`
  - `/boot/initramfs-7.2.0-rc2-gc08cce262d6c-fw`
  - `/boot/dtbs/exynos/7.2.0-rc2-gc08cce262d6c.dtb`
- `init_functions.sh` inside `/boot/initramfs-7.2.0-rc2-gc08cce262d6c-fw`
  mounts `pmos_root_uuid` at `/sysroot` and only bind-mounts a subdirectory if
  `.stowaways/pmos/usr/lib/os-release` is present; it has no generic
  `rootsubdir` cmdline option.

Before a future bare-metal boot test can be attempted:

1. Provide a bare-metal root mount path for Debian without overwriting Nura:
   either place the Debian rootfs on a separate partition/image with its own
   `UUID` (`pmos_root_uuid=<DEBIAN_ROOT_UUID>` or `root=UUID=<DEBIAN_ROOT_UUID>`)
   or add a separate Debian-capable initramfs with subdirectory-root support.
2. Stage `/lib/modules/7.2.0-rc2-gc08cce262d6c`, `/etc/fstab`, and bare-metal
   SSH/network configuration inside the Debian rootfs.
3. Add a non-default loader entry `/boot/loader/entries/debian-s10.conf`
   referencing `/boot/vmlinuz-7.2.0-rc2-gc08cce262d6c`,
   `/boot/dtbs/exynos/7.2.0-rc2-gc08cce262d6c.dtb`, and the Debian initramfs/root
   options, leaving `/boot/loader/loader.conf` default on
   `pmos-s10-prod-c08cce262.conf`.
4. Trigger a single non-default test boot only when ready with:

```sh
sudo bootctl set-oneshot debian-s10.conf
```

## 7. Bare-metal `console-ui` & Sole Browser (`chromium`)

On bare-metal Debian `trixie` (`mb007`, `debian-s10.conf`), the shared
[contrib/console-ui/README.md](https://github.com/omnipha/deck/blob/main/contrib/console-ui/README.md)
setup installs `chromium` (`156.0.8078.149-1~deb13u1`, sole browser with no
fallback browser; `epiphany-browser` purged) with native Wayland +
`zwp_text_input_v3` OSK flags, always-on loopback CDP
(`--remote-debugging-port=9222` on `127.0.0.1` only with explicit
`--user-data-dir=~/.config/chromium-omnipha` and single-instance tab reuse),
touch top-chrome, overscroll navigation / pull-to-refresh / smooth scrolling,
zero-copy GPU tile rasterization (`--enable-zero-copy`), readable minimum font
floor (`--blink-settings=textAutosizingEnabled=true,minimumFontSize=12`),
first-run/keyring-free autologin (`--no-first-run --password-store=basic`),
`--renderer-process-limit=3 --process-per-site`, recommended policies
(`BookmarkBarEnabled: false`, `HighEfficiencyModeEnabled: true`,
`DownloadDirectory: ${user_home}/Downloads`, `DefaultBrowserSettingEnabled: false`,
`BrowserSignin: 0`, `SyncDisabled: true`), mobile User-Agent (`omnipha-browser`),
and `http`/`https`/`text/html`/`application/xhtml+xml` -> `chromium.desktop`.

On `mb007`, `greetd` runs the Wayland session as `debian` (uid `1000`), while
OpenClaw runs as `user` (uid `10000`) and attaches to `127.0.0.1:9222` via
`attachOnly: true` (`cdpUrl: http://127.0.0.1:9222`) over the shared profile
seeded from `/home/user/.config/chromium` (preserving existing profile data on
disk). Note: loopback CDP has no per-user authentication, so any local account
can control the browser via `127.0.0.1:9222`.

Measured on `mb007` (`7.3.8-g7a8c815a42e0`, `DSI-1` `1440x3040@60`,
`Scale: 3.000000`; see [debian-userspace.md](debian-userspace.md) §64):

- `xdg-open https://example.org` rendered `Example Domain` natively on Wayland (`0` X11 windows, `0` keyring prompts, `W=532 H=973 DPR=3`).
- Touch tap in `<input>` and omnibox opened `rudder` (`sm.puri.OSK0.Visible = true`) and delivered key taps; touch swipe scrolled cleanly; 2-tab switch worked.
- 60 s live run (`2` tabs): survived `60 s` cleanly (`12` processes, `PSS 453.5 -> 452.7 MB`, `RSS sum 1118.6 -> 1119.6 MB`).

## 8. `systemd-boot` Menu Timeout & Reimage Persistence (`#447`, `#450`)

- Reference `loader.conf` for `samsung-beyond2lte`: [`devices/samsung-beyond2lte/loader.conf`](https://github.com/omnipha/images/blob/main/devices/samsung-beyond2lte/loader.conf) in `omnipha/images` ([`devices/samsung-beyond2lte/README.md`](https://github.com/omnipha/images/blob/main/devices/samsung-beyond2lte/README.md)).
- **Exact device file path:** `/boot/loader/loader.conf`
- **Exact line to write after an ESP reimage:** `timeout 5` (preserving `default` and `console-mode`, while `LoaderEntryDefault=debian-s10.conf` stays in `/boot/ubootefi.var`).
- **Writer tool & offline tests:** [`tools/s10-debian/loader/debian-s10-loader-timeout`](../../../tools/s10-debian/loader/debian-s10-loader-timeout) (installed at `/usr/local/sbin/debian-s10-loader-timeout`, unit tests [`test-debian-s10-loader-timeout.py`](../../../tools/s10-debian/loader/test-debian-s10-loader-timeout.py)):
  ```sh
  sudo /usr/local/sbin/debian-s10-loader-timeout --timeout 5 --dry-run
  sudo /usr/local/sbin/debian-s10-loader-timeout --timeout 5
  ```
- See [systemd-boot-timeout-447.md](../systemd-boot-timeout-447.md) and [debian-userspace.md](debian-userspace.md) §91–§92.

## 9. Unique Hostname & Avahi mDNS Name (`#465`)

- **Tool & offline tests:** [`tools/s10-debian/hostname/debian-s10-hostname`](../../../tools/s10-debian/hostname/debian-s10-hostname) (installed at `/usr/local/sbin/debian-s10-hostname`, unit tests [`test-debian-s10-hostname.py`](../../../tools/s10-debian/hostname/test-debian-s10-hostname.py)):
  ```sh
  make -C tools/s10-debian/hostname test
  sudo make -C tools/s10-debian/hostname install
  sudo /usr/local/sbin/debian-s10-hostname --hostname mb007-s10 --dry-run
  sudo /usr/local/sbin/debian-s10-hostname --hostname mb007-s10
  ```
- Keeps `/etc/avahi/avahi-daemon.conf` (`host-name=mb007-s10`), `/etc/hosts` (`127.0.1.1`), `/etc/hostname`, `systemd-hostnamed`, and matching NetworkManager `dhcp-hostname` fields aligned so `mb007-s10.local` does not collide with another LAN host sharing `mb007`.
- See [mdns-hostname-465.md](../mdns-hostname-465.md) and [debian-userspace.md](debian-userspace.md) §93.
