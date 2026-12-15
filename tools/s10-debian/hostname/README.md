# `debian-s10-hostname`: Unique Hostname & Avahi mDNS Name (`#465`)

Configures the device's Avahi mDNS host-name and system hostname consistently
so the phone does not collide with another LAN host sharing the generic
`mb007` name.

## What it updates

- `/etc/avahi/avahi-daemon.conf`: sets `host-name=<name>` under `[server]`
- `/etc/hosts`: updates `127.0.1.1` to `<name>`
- `/etc/hostname` and `systemd-hostnamed` (`hostnamectl set-hostname <name>`)
- Matching NetworkManager `ipv4.dhcp-hostname` / `ipv6.dhcp-hostname` fields
  that still carry the old hostname, and restarts `avahi-daemon.service`

## Reinstall / Apply

```sh
make -C tools/s10-debian/hostname test
sudo make -C tools/s10-debian/hostname install
sudo /usr/local/sbin/debian-s10-hostname --hostname mb007-s10 --dry-run
sudo /usr/local/sbin/debian-s10-hostname --hostname mb007-s10
```
