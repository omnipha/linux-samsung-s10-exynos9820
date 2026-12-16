<!-- SPDX-License-Identifier: GPL-2.0-only -->

# Samsung Galaxy S10 Shannon Modem (S5000AP) Integration

Userspace modem scaffolding, in-tree CP boot/TTY helper modules (`drivers/misc/s10-cp-boot.c`, `drivers/misc/s10-modem-tty.c`), and ModemManager integration for the Exynos 9820 modem (Shannon S5000AP).

Adapted from [butztill/s10-linux](https://github.com/butztill/s10-linux/tree/d8135b2465b3a9f1c0e7f1f6be71451ad185b303) at commit `d8135b2465b3a9f1c0e7f1f6be71451ad185b303` (SM-G973F, `beyond1lte`). Retains SPDX identifiers and upstream attribution.

## Evidence Classes

- **Stock (this unit SM-G975F beyond2lte)**: Reserved memory layout (`modem_if` 0xf0000000/0xb900000, `cp_ram_logging` 0xfb900000/0x2000000, `modem_spare` 0xd0000000/0x1600000); stock config `CONFIG_SEC_SIPC_MODEM_IF=y`, `CONFIG_SEC_MODEM_S5000AP=y`, `CONFIG_LINK_DEVICE_SHMEM=y`, `CONFIG_CP_SECURE_BOOT=y`, `CONFIG_CP_PKTPROC=y`, `CONFIG_CP_DIT=y`, `CONFIG_CP_PMUCAL=y`; stock `mif_pdata` (s5000ap, shmem, ipc 0x32, ap2cp_cfg 0x15020000, mailbox SPI 41); APM clocks (`CLK_GOUT_APM_LHM_AXI_C_MODEM_I_CLK`, `CLK_GOUT_APM_MAILBOX_AP_CP_PCLK`).
- **Reference (other model SM-G973F beyond1lte, butztill/s10-linux d8135b24)**: Userspace modem daemon, stage-1 debugfs boot helper (`s10-cp-boot.c`), TTY/raw-IP bridge (`s10-modem-tty.c`), ModemManager plugin (`mm-plugin-s10.c`), and CLAT integration.
- **Not measured (open on beyond2lte)**: Live hardware CP boot and LTE data bearer across reboots under the mainline kernel.

## Architecture & Components

1. **Stage-1 CP Boot Helper (`drivers/misc/s10-cp-boot.c`, `CONFIG_S10_CP_BOOT`)**:
   - In-tree kernel module (`s10_cp_boot`) exposing debugfs control interface `s10cp/ctl` and shared memory window `s10cp/shm`.
   - Drives CP power sequence via PMU `0x15863000` (`CP_CONFIGURATION`, `CP_STATUS`, `CP_IN`), mailbox `0x15920000`, and EL3 secure monitor authentication (`SMC_ID 0x82000700`, `SMC_ID_CLK 0x82001011`).
2. **TTY & Raw-IP Netdev Bridge (`drivers/misc/s10-modem-tty.c`, `CONFIG_S10_MODEM_TTY`)**:
   - In-tree kernel module (`s10_modem_tty`) registering platform device `s10-modem`.
   - Creates `/dev/ttyCP0` and `/dev/ttyCP1` (sysfs ttys for ModemManager) bridged to misc devices `/dev/s10modem-at0` and `/dev/s10modem-at1`.
   - Creates `rmnet0` raw-IP netdevice (`ARPHRD_RAWIP`, `IFF_POINTOPOINT | IFF_NOARP | IFF_MULTICAST`) bridged to `/dev/s10modem-net0`.
3. **Userspace Modem Daemon (`s10modemd.py`, `ipc.py`, `s10cp.py`, `rfsd.py`)**:
   - Translates AT commands on `/dev/s10modem-at0` to Samsung IPC 0x32 messages on the shared memory rings.
   - Moves packet data between `/dev/s10modem-net0` and the modem shared-memory queues.
   - Handles CP remote file system (RFS) requests (`rfsd.py`).
4. **ModemManager Plugin (`mm-plugin-s10.c`, `s10-ip-config.h`)**:
   - Custom ModemManager plugin compatible with ModemManager `1.24.x` (Debian trixie `1.24.0`) and `1.25.x` (`1.25.95` on postmarketOS).
   - Implements raw-IP bearer setup on `rmnet0`, parses IP configuration from `+S10IPCFG:`, and implements `MMIfaceModemFirmware` (`PLATFORM\S10-MODEM` `device-ids`) so `platform` physdevs avoid generic USB/PCI fallback warnings.
5. **Udev Rules (`78-s10-modem.rules`)**:
   - Tags `/dev/ttyCP0` as primary AT port and `rmnet0` as raw-IP data port for ModemManager.
   - Ignores unserved secondary AT channel `/dev/ttyCP1`.

## Installing & Booting the CP

Install the userspace daemon, udev rule, and systemd unit:

```sh
sudo make -C tools/s10-modem install
sudo systemctl daemon-reload
sudo systemctl disable s10-cp-bringup.service s10modemd.service 2>/dev/null || true
sudo systemctl enable --now s10-cp-bringup.timer
```

`s10-cp-bringup.timer` triggers `s10-cp-bringup.service` 1 s after `graphical.target` / `multi-user.target`
so the 15 s CP boot sequence does not delay `multi-user.target` or `graphical.target`.
`s10-cp-bringup.sh` (installed as `/usr/local/bin/s10-cp-bringup`, driven by
`s10-cp-bringup.service`) boots the CP via `boot2.sh` (when not yet powered)
and **completes the SBD link / TTY bridge** (`initsbd`, `irq 0xcd`/`magic`/`irq 0xc2`,
`s10-modem-tty`). Under systemd (`S10_MODEM_NO_DAEMON=1`), `s10modemd.service`
supervises `s10modemd.py` (`Type=notify`, `Restart=on-failure`) with `/var/lib/s10-modem/rfs-root`
and `/var/log/s10-modem`; when run manually without systemd, `s10-cp-bringup`
still starts `s10modemd.py` if not already running. When run uninstalled from
`/home/user/s10-modem` it continues to use local paths.

`boot-link.sh` defines `R` before both branches so the restart-safe
"CP already running" completion works standalone.

## Boundaries & Privacy Rules

- **Firmware & NV**: Radio partition image (`modem.bin`) is loaded privately at runtime from the device's local storage; never committed to git.
- **Privacy**: No EFS/NV data, IMEI, IMSI, SIM credentials, or APN secrets are stored in this repository or logged.
- **PIN entry**: SIM PIN is entered locally and interactively on the device, never in scripts, environment variables, or logs.

## Host Tests

Synthetic unit tests can be executed without modem hardware or SIM card:

```sh
make -C tools/s10-modem test
```
