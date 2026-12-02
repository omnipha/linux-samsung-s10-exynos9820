# Issue #44 — Rest-Lastprotokoll auf Produktions-Kernel `7.2.0-rc2-g84a2f73956ee`

Gemessen am **2026-12-02 (`09:00:40Z – 09:30:46Z`)** auf einem Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`, Host `mb007`) auf dem laufenden Produktions-Default-Kernel `7.2.0-rc2-g84a2f73956ee` (`#28 SMP PREEMPT Tue Dec 1 09:38:41 UTC 2026`).

Alle Messungen liefen **rein im Userspace**, ohne GUI-Eingriff, ohne Audio, ohne Kernel-/Paket-Build, ohne Reboot, ohne Aenderung an `/boot` oder Loader-Eintraegen und ohne Lesezugriffe auf `/sys/kernel/debug` (`pinctrl`/`gpio` debugfs unberuehrt). Die Roh-CSV (`telemetry.csv`, 60 s Takt) und `dmesg`-Diff-Logs verbleiben lokal ausserhalb des Repos (`/tmp/load-44-20261202/`).

---

## 1. Kurzfassung (Gemessen)

| Kriterium | Gemessener Wert | Bewertung |
| --- | --- | :---: |
| Kernel / Boot | `7.2.0-rc2-g84a2f73956ee` (Boot `08:44:06Z`, `boot_id` `5492e55f-6def-4466-bbf1-1e6419ec47b5` unveraendert) | **PASS** |
| Loader-Invariante | Genau `3` Eintraege (`pmos-s10-prod-84a2f739.conf`, `pmos-s10-prod-4335ac7b.conf`, `safemode.conf`), `ubootefi.var == ubootefi.var.orig` | **PASS** |
| Lastdauer / Samples | `1800 s` (`30 min`), `n = 30` aktive 60 s CSV-Samples (+ `s00` Baseline, + `s31` Post-Load nach 6 s) | **PASS** |
| CPU-Last (`8` Kerne) | `load1` Mittel `9.78` (`1.22`/Core), Max `10.71` (`1.34`/Core); alle `8` Kerne `cpu0..cpu7` bei `99.8–100.0 %`; `6,930,935` SHA-256 + `zlib`-Roundtrip-Iterationen, `0` Fehler | **PASS** |
| Schreiblast (`2` Instanzen) | `3,629` Zyklen (`1,813` + `1,816`): `116,192 MiB` (`113.47 GiB`) `dd` auf `tmpfs` + `58,064 MiB` (`56.70 GiB`) `dd` auf `ext4` (`/dev/sda32`) mit `conv=fsync` + `sync`, `0` Fehler | **PASS** |
| Block-I/O (`/dev/sda` / `sda32`) | `+169,055` Writes (`58,356.18 MiB` / `56.99 GiB`), `+7,222` UFS-Flushes (`7,680 ms`), `io_ticks` `201,636 ms` (`11.2 %` Busy), alle uebrigen Block-Devices `0` Delta-Sektoren | **PASS** |
| RAM (`7,426 MiB` total, `0` Swap) | `MemFree` Min `2,719 MiB` (Mittel `2,815 MiB`), `MemAvailable` Min `4,614 MiB` (Mittel `4,722 MiB`), `Dirty` Max `15.9 MiB`, `Writeback` Max `0.9 MiB` | **PASS** |
| Temperaturen (Max / Mittel) | `cpucl0` `84.0 / 80.9 °C`, `cpucl1` `84.0 / 81.1 °C`, `cpucl2` `89.0 / 87.6 °C`, `g3d` `71.0 / 68.5 °C`, `isp` `73.0 / 70.7 °C`, `battery` `29.5 °C` konstant | **PASS** (aktive `step_wise`-Mitigation) |
| Oops-Watch (`dmesg`-Diff) | `251` neue Zeilen (`240×` Modem-Heartbeat `s10cp: 'irq 0x81' -> 0`, `11×` regulaerer BT-Patchram-Reload `hci_uart_bcm` um `09:05:39–09:05:58Z`), **`0` Oops / `0` BUG / `0` WARNING / `0` Panic / `0` EXT4-/UFS-/SLUB-Fehler** | **PASS** |
| `/proc/sys/kernel/tainted` | Konstant **`4100`** (`0x1004` = `4 [S] CPU_OUT_OF_SPEC` + `4096 [O] OOT_MODULE`) ueber alle `32/32` Samples (`0` neue Taint-Bits) | **PASS** (erwartet) |
| `/sys/fs/pstore` & Userspace-Signale | `pstore` leer (`0` Dateien in `32/32` Samples); `journalctl --since "2026-12-02 09:00:35"`: **`0`** fatale Userspace-Signale (`SIGSEGV`/`SIGILL`/`SIGABRT`/Coredumps) | **PASS** |

---

## 2. Messaufbau

### 2.1 System- und Kernel-Baseline (vor Laststart, `09:00:40Z`)

- **Kernel:** `7.2.0-rc2-g84a2f73956ee` (`#28 SMP PREEMPT Tue Dec 1 09:38:41 UTC 2026`, Default-Eintrag `pmos-s10-prod-84a2f739.conf`).
- **Relevante Kernel-Bootflags (`/proc/cmdline`, ohne UUIDs):** `slab_debug=FZPU,buffer_head`, `pstore.compress=none`, `pstore.kmsg_bytes=131072`, `ramoops.ecc=1`, `mb007.usb=1`, `mb007.muic=1`.
- **Online-CPUs & aktive `cpufreq`-Policies (`cpufreq-dt` / `schedutil`):**
  - `policy0` (`CPU 0–3`, Cortex-A55): HW `442–1950 MHz`, aktives `scaling_max_freq` **`1300 MHz`** (`cooling_device0` `cpufreq-cpu0`, `max_state = 12`).
  - `policy4` (`CPU 4–5`, Cortex-A75): HW `507–2314 MHz`, aktives `scaling_max_freq` **`1898 MHz`** (`cooling_device1` `cpufreq-cpu4`, `max_state = 16`).
  - `policy6` (`CPU 6–7`, Mongoose M4): HW `520–2530 MHz`, aktives `scaling_max_freq` **`2236 MHz`** (`cooling_device2` `cpufreq-cpu6`, `max_state = 18`).
- **GPU `devfreq`:** `18500000.gpu` aktiv (`156 MHz` Idle, `cooling_device3` `devfreq-18500000.gpu`, `max_state = 5`; GPU blieb in dieser Lastphase unbelastet).
- **Speicherpfade (`findmnt` verifiziert):**
  - `tmpfs`: `/tmp` (`tmpfs`, `3.6 GiB` frei)
  - `ext4`: `/var/tmp` auf `/` (`/dev/sda32`, `ext4`, `rw,relatime`, `851.4 GiB` frei)
- **Stromversorgung:** USB angeschlossen, `max170xx_battery` `99 %` (`Full`, `4.333 V` vor Last → `4.335 V` nach Last, Sensor `29.5 °C`).
- **Hinweis zur Shell-Affinitaet:** Die ausfuehrende Agenten-Shell lief mit `Cpus_allowed_list: 0-5` (bekannter Workaround gegen M4-LRCPC-`SIGILL`, #106). Alle Last-Worker wurden daher explizit mit `taskset` auf `0-1`, `2-3`, `4-5`, `6-7` bzw. `0-7` gestartet, sodass alle `8` Kerne inklusive Mongoose M4 (`CPU 6–7`) vollstaendig unter Last standen.

### 2.2 Lastprofil (`1800 s`, 100 % Userspace)

1. **CPU-Last (`4` parallele `stress-ng --cpu 2 --timeout 1800`-Aequivalente mit `taskset`):**
   - `stress-ng` ist auf dem Image nicht installiert; stattdessen startete der Harness `4` parallele 2-Worker-Gruppen (`taskset -c 0-1`, `taskset -c 2-3`, `taskset -c 4-5`, `taskset -c 6-7` → `8` Prozesse auf allen `8` Kernen fuer `1800 s`, ohne `gcc`-Build).
   - Jeder Worker fuehrte in einer engen Schleife `hashlib.sha256` ueber einen `256 KiB` Arbeitsbuffer, `zlib.compress` + `zlib.decompress` mit Byte-fuer-Byte-Roundtrip-Verifikation (`16 KiB` Sliding Slice) sowie Integer-ALU-Operationen aus.
   - Ergebnis: `8/8` Exit-Code `0`, **`6,930,935` Iterationen**, **`0` Integritaetsfehler**:
     - Cortex-A55 (`cpu0–3`, Worker `0–3`): `496,739` / `425,924` / `518,907` / `518,945` Iterationen
     - Cortex-A75 (`cpu4–5`, Worker `4–5`): `908,919` / `907,787` Iterationen
     - Mongoose M4 (`cpu6–7`, Worker `6–7`): `1,579,129` / `1,574,585` Iterationen
2. **Gleichzeitige Schreiblast (`2` parallele Instanzen, `taskset -c 0-7`, `1800 s`):**
   - Beide Instanzen schrieben fortlaufend per BusyBox-`dd` Zufallsdaten (`/dev/urandom`):
     - `dd if=/dev/urandom of=/tmp/.../dd-tmpfs-w<id>-<slot>.bin bs=1M count=32 conv=fsync status=none` (`32 MiB` auf `tmpfs`)
     - `dd if=/dev/urandom of=/var/tmp/s10-load44-ext4/dd-ext4-w<id>-<slot>.bin bs=1M count=16 conv=fsync status=none` + `sync` (`16 MiB` auf `ext4` `/dev/sda32`)
   - Rotierend ueber `4` Datei-Slots mit Groessenpruefung und regelmaessigem `unlink` alle `4` Zyklen (belastet `ext4`-Journal/`jbd2`, Inode-Allokation und `buffer_head`-SLUB unter aktivem `slab_debug=FZPU,buffer_head`), `0.5 s` Taktpause zwischen Zyklen.
   - Ergebnis: `2/2` Exit-Code `0`, **`3,629` Zyklen** (`1,813` + `1,816`), **`116,192 MiB` (`113.47 GiB`) `tmpfs`** + **`58,064 MiB` (`56.70 GiB`) `ext4`** mit `fsync` + `sync`, **`0` Fehler**; alle Testdateien nach Laufende sauber entfernt.

### 2.3 Telemetrie-Erfassung (60 s CSV)

Alle `60 s` wurden in `telemetry.csv` erfasst:
- UTC-Timestamp, `elapsed_s`
- `load1/5/15` absolut und je Core (`/ 8`) aus `/proc/loadavg`, plus per-Core-Auslastung `cpu0_pct..cpu7_pct` aus `/proc/stat`-Deltas
- `MemTotal`, `MemFree`, `MemAvailable`, `Cached`, `Dirty`, `Writeback` aus `/proc/meminfo`
- Block-I/O-Stat fuer saemtliche `/sys/class/block/*/stat`-Eintraege (inkl. `sda`/`sda32` Reads, Writes, Sektoren, `io_ticks`, `time_in_queue`, `flushes`, Intervall-Deltas und Gesamtsumme aller uebrigen Block-Devices)
- Temperaturen aus `/sys/class/thermal/thermal_zone*/temp` (ueber `type` zugeordnet: `cpucl0-thermal`, `cpucl1-thermal`, `cpucl2-thermal`, `g3d-thermal`, `isp-thermal`, `max170xx_battery`), plus `policy0/4/6` Frequenzen, `18500000.gpu` Frequenz und `cooling_device0..3` `cur_state`
- Oops-Watch: exaktes `dmesg`-Diff pro 60 s Intervall (gespeichert in `dmesg-diff.log` + Scan auf Crash-/Fehlersignaturen), `/proc/sys/kernel/tainted`, Dateianzahl in `/sys/fs/pstore`, `boot_id`, lebende Worker

---

## 3. Kennzahlen (Aggregate, `n = 30` aktive 60 s Samples)

### 3.1 CPU, Loadavg je Core und Speicher

| Metrik | Baseline (`s00`) | Min | Mittel | p50 | p95 | Max | Post (`s31`, +6 s) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `load1` | 1.33 | 7.17 | 9.78 | 9.91 | 10.64 | 10.71 | 9.38 |
| `load1` je Core (`/ 8`) | 0.17 | 0.90 | 1.22 | 1.24 | 1.33 | 1.34 | 1.17 |
| `load5` / je Core | 0.85 (0.11) | 2.82 (0.35) | 8.63 (1.08) | 9.43 (1.18) | 10.09 (1.26) | 10.12 (1.26) | 9.69 (1.21) |
| `load15` / je Core | 0.56 (0.07) | 1.29 (0.16) | 6.02 (0.75) | 6.61 (0.83) | 8.60 (1.07) | 8.69 (1.09) | 8.69 (1.09) |
| `cpu0..cpu3` Busy (A55) | — | 99.8 % | 99.99 % | 100.0 % | 100.0 % | 100.0 % | 14.3–19.3 % |
| `cpu4..cpu5` Busy (A75) | — | 99.9 % | 100.00 % | 100.0 % | 100.0 % | 100.0 % | 4.9–5.3 % |
| `cpu6..cpu7` Busy (M4) | — | 99.8 % | 99.99 % | 100.0 % | 100.0 % | 100.0 % | 3.5–3.9 % |
| `MemFree` (MiB) | 3,259 | 2,719 | 2,815 | 2,830 | 2,870 | 2,883 | 3,075 |
| `MemAvailable` (MiB) | 5,059 | 4,614 | 4,722 | 4,730 | 4,780 | 4,800 | 4,908 |
| `Cached` (MiB) | 1,813 | 2,062 | 2,099 | 2,098 | 2,146 | 2,151 | 1,852 |
| `Dirty` (KiB) | 40 | 0 | 1,158 | 0 | 8,992 | 16,296 | 32 |
| `Writeback` (KiB) | 0 | 0 | 105 | 0 | 392 | 912 | 0 |

### 3.2 Block-I/O (`/sys/class/block/*/stat`, Baseline `s00` → Lastende `s30`)

| Device | Reads (MiB) | Writes | Geschriebene Daten | `io_ticks` | `time_in_queue` | Flushes (`flush_ticks`) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `/dev/sda` (UFS LUN0) | `44` (`1.12 MiB`) | `169,055` | **`58,356.18 MiB` (`56.99 GiB`)** | `201,636 ms` (`11.2 %`) | `5,235,336 ms` | **`7,222`** (`7,680 ms`) |
| `/dev/sda32` (`ext4` `/`) | `44` (`1.12 MiB`) | `169,055` | **`58,356.18 MiB` (`56.99 GiB`)** | `202,468 ms` | `5,227,655 ms` | (auf `sda` gezaehlt) |
| Alle uebrigen (`sda1..31`, `sdb..e`, `loop*`, `ram*`, `zram0`) | `0` | `0` | `0` Sektoren | `0 ms` | `0 ms` | `0` |

- Pro 60 s Intervall schrieb `sda`/`sda32` konstant **`1,833.2 – 2,155.3 MiB/min`** (Mittel `1,945.2 MiB/min`, ~`32.4 MiB/s` anhaltend inklusive `fsync`+`sync`) bei **`219 – 293` UFS-Flushes/min** (Mittel `240.7/min`).
- Differenz zwischen Block-Schreibmenge (`58,356 MiB`) und `dd`-Nutzlast auf `ext4` (`58,064 MiB`): `+292 MiB` (`+0.50 %`) `ext4`-Journal- und Metadaten-Overhead.

### 3.3 Temperaturen, Frequenzen und thermische Mitigation

| Sensor / Subsystem | Baseline (`s00`) | Min | Mittel | p50 | p95 | Max | Post (`s31`, +6 s) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `cpucl0-thermal` (`tz3`, A55) | 39.0 °C | 80.0 °C | 80.9 °C | 81.0 °C | 83.0 °C | **84.0 °C** | 65.0 °C |
| `cpucl1-thermal` (`tz2`, A75) | 40.0 °C | 80.0 °C | 81.1 °C | 81.0 °C | 83.0 °C | **84.0 °C** | 66.0 °C |
| `cpucl2-thermal` (`tz1`, M4) | 40.0 °C | 86.0 °C | 87.6 °C | 88.0 °C | 89.0 °C | **89.0 °C** | 67.0 °C |
| `g3d-thermal` (`tz4`, GPU) | 38.0 °C | 64.0 °C | 68.5 °C | 69.0 °C | 70.0 °C | **71.0 °C** | 64.0 °C |
| `isp-thermal` (`tz5`, ISP) | 38.0 °C | 65.0 °C | 70.7 °C | 71.0 °C | 73.0 °C | **73.0 °C** | 65.0 °C |
| `max170xx_battery` (`tz0`) | 29.5 °C | 29.5 °C | 29.5 °C | 29.5 °C | 29.5 °C | **29.5 °C** | 29.5 °C |
| `policy0` (`cdev0` `cur_state`) | 442 MHz (`0`) | 806 MHz (`3`) | 1110 MHz (`6.2`) | 1157 MHz (`6`) | 1300 MHz (`9`) | 1300 MHz (`9`) | 806 MHz (`0`) |
| `policy4` (`cdev1` `cur_state`) | 507 MHz (`0`) | 754 MHz (`0`) | 1501 MHz (`7.2`) | 1404 MHz (`9`) | 1898 MHz (`11`) | 1898 MHz (`11`) | 507 MHz (`0`) |
| `policy6` (`cdev2` `cur_state`) | 520 MHz (`0`) | 520 MHz (`4`) | 1803 MHz (`5.7`) | 1820 MHz (`6`) | 1976 MHz (`7`) | 1976 MHz (`7`) | 520 MHz (`0`) |
| `18500000.gpu` (`cdev3`) | 156 MHz (`0`) | 156 MHz (`0`) | 156 MHz (`0`) | 156 MHz (`0`) | 156 MHz (`0`) | 156 MHz (`0`) | 156 MHz (`0`) |

**Beobachtung zur thermischen Regelung:** Im Gegensatz zum frueheren Lauf auf `7.2.0-rc2-g8f9b0d4369ad` (`thermo-load-protocol.md`, dort `policy4 <= 1508 MHz` und `policy6 <= 1664 MHz`) laufen auf Produktions-`g84a2f73956ee` hoehere OPP-Obergrenzen (`1898 / 2236 MHz`). Unter kombinierter 8-Core-Volllast + 58 GiB UFS-Schreiblast griff der `step_wise`-Thermal-Governor auf allen drei CPU-Clustern stabil ein (`cdev0` bis `9`, `cdev1` bis `11`, `cdev2` bis `7`) und hielt `cpucl2 <= 89.0 °C` (`7 °C` unter `big-hotplug` `96 °C`, `21 °C` unter `big-critical` `110 °C`) sowie `cpucl0/1 <= 84.0 °C`. Bereits `6 s` nach Lastende fielen alle drei `cdev`-Zustaende sauber auf `0/0/0` zurueck.

---

## 4. Oops-Watch, Tainted-Wert und Stabilitaetsnachweis (Gemessen)

1. **`/proc/sys/kernel/tainted`:**
   - Vor, waehrend (`s01..s30`) und nach der Last konstant **`4100`** (`0x1004`):
     - Bit 2 (`4`, `[S]` `TAINT_CPU_OUT_OF_SPEC`): erwartet auf Exynos 9820 wegen heterogener `CTR_EL0`/`ID_AA64*`-Feature-Variation zwischen Boot-CPU (Cortex-A55) und Mongoose M4 (`CPU 6–7`).
     - Bit 12 (`4096`, `[O]` `TAINT_OOT_MODULE`): erwartet durch das beim Boot geladene Out-of-Tree-Modem-Modul `s10_cp_boot`.
   - **Keine neuen Taint-Bits waehrend der 30-Minuten-Last gesetzt** (`4100 -> 4100`).
2. **`dmesg`-Diff (`09:00:40Z – 09:30:46Z`, komplett geprueft):**
   - Insgesamt **`251` neue Zeilen**:
     - `240` regulaere Modem-Heartbeat-Zeilen (`s10cp: 'irq 0x81' -> 0`).
     - `11` regulaere Bluetooth-Initialisierungszeilen um `09:05:39–09:05:58Z` (zeitverzoegerter Boot-Retry von `hci_uart_bcm`: `BCM4375B1` Patchram-Load + `Bluetooth: MGMT ver 1.23`, ohne Fehler).
   - **Gemessen: `0` Oops, `0` BUG, `0` WARNING, `0` Call Trace, `0` Kernel panic, `0` SLUB/`buffer_head`-Fehler, `0` `EXT4-fs error` / UFS / SCSI `I/O error`, `0` OOM-Killer, `0` `synchronous external abort`.**
3. **`/sys/fs/pstore`:**
   - Leer (`0` Dateien) vor Start, in allen `30/30` Last-Samples und nach Abschluss.
4. **Userspace-Signale (`journalctl --since "2026-12-02 09:00:35"`):**
   - **`0` Treffer** fuer `SIGSEGV`, `SIGILL`, `SIGABRT`, `SIGBUS`, `SIGTRAP`, `coredump`, `fatal signal`, `segfault` waehrend des gesamten Lastfensters.
   - *(Kontext-Hinweis zur Transparenz: Vor Testbeginn, bei Boot `+97.388 s` / `08:45:43Z`, trat ein einzelnes bekanntes `agy.real` `SIGILL` auf CPU 7 aus der M4-LRCPC-Thematik #106 auf — ca. 15 min vor Start dieses Lastprotokolls, ohne Bezug zum Lastlauf.)*
5. **Boot- & Loader-Invariante nach Lauf:**
   - `boot_id` unveraendert (`5492e55f-6def-4466-bbf1-1e6419ec47b5`), kein Reboot.
   - `/boot/loader/entries`: exakt `3` Eintraege unveraendert, `ubootefi.var == ubootefi.var.orig`.

---

## 5. Vollstaendige 60 s Zeitreihe (aus `telemetry.csv`)

| Sample | UTC | `t` (s) | `load1` (`/Core`) | `cpu0..7` | `Free / Avail` (MiB) | `sda dW` (MiB) / `Flushes` | `T cl0 / cl1 / cl2 / g3d / bat` (°C) | `pol0/4/6` (MHz) | `cdev 0/1/2` | `dmesg+ / oops / taint / pstore` |
| --- | --- | ---: | ---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| 0 (baseline) | `09:00:40Z` | 0 | 1.33 (0.17) | — | 3259 / 5059 | 0.0 / 0 | 39.0 / 40.0 / 40.0 / 38.0 / 29.5 | 442/507/520 | 0/0/0 | +0 / 0 / 4100 / 0 |
| 1 (load) | `09:01:40Z` | 60 | 7.17 (0.90) | 99.8–99.9% | 2723 / 4614 | 2033.1 / 259 | 80.0 / 80.0 / 86.0 / 64.0 / 29.5 | 1157/1898/1976 | 6/0/5 | +8 / 0 / 4100 / 0 |
| 2 (load) | `09:02:40Z` | 120 | 8.56 (1.07) | 100.0–100.0% | 2774 / 4666 | 2024.8 / 244 | 80.0 / 81.0 / 86.0 / 65.0 / 29.5 | 806/1898/1976 | 9/0/5 | +8 / 0 / 4100 / 0 |
| 3 (load) | `09:03:40Z` | 180 | 8.76 (1.09) | 100.0–100.0% | 2814 / 4708 | 1958.6 / 224 | 81.0 / 81.0 / 87.0 / 65.0 / 29.5 | 1157/1794/1820 | 6/5/6 | +8 / 0 / 4100 / 0 |
| 4 (load) | `09:04:40Z` | 240 | 9.41 (1.18) | 100.0–100.0% | 2815 / 4710 | 2155.3 / 293 | 80.0 / 80.0 / 87.0 / 66.0 / 29.5 | 1300/1690/1820 | 4/6/6 | +8 / 0 / 4100 / 0 |
| 5 (load) | `09:05:40Z` | 300 | 10.49 (1.31) | 100.0–100.0% | 2836 / 4732 | 1930.3 / 239 | 81.0 / 82.0 / 87.0 / 66.0 / 29.5 | 1300/1794/1820 | 3/5/6 | +15 / 0 / 4100 / 0 |
| 6 (load) | `09:06:40Z` | 360 | 10.55 (1.32) | 100.0–100.0% | 2807 / 4705 | 1963.5 / 246 | 80.0 / 81.0 / 87.0 / 67.0 / 29.5 | 1300/1690/1820 | 4/6/6 | +12 / 0 / 4100 / 0 |
| 7 (load) | `09:07:40Z` | 420 | 10.26 (1.28) | 100.0–100.0% | 2817 / 4716 | 1929.4 / 248 | 81.0 / 81.0 / 87.0 / 67.0 / 29.5 | 1157/1690/1820 | 6/6/6 | +8 / 0 / 4100 / 0 |
| 8 (load) | `09:08:40Z` | 480 | 10.34 (1.29) | 100.0–100.0% | 2868 / 4769 | 1896.7 / 229 | 83.0 / 84.0 / 88.0 / 68.0 / 29.5 | 1300/1898/1664 | 4/3/7 | +8 / 0 / 4100 / 0 |
| 9 (load) | `09:09:40Z` | 540 | 10.64 (1.33) | 100.0–100.0% | 2844 / 4716 | 1902.1 / 259 | 83.0 / 82.0 / 88.0 / 68.0 / 29.5 | 1157/1794/1664 | 5/5/7 | +8 / 0 / 4100 / 0 |
| 10 (load) | `09:10:40Z` | 600 | 10.71 (1.34) | 100.0–100.0% | 2737 / 4627 | 1900.9 / 237 | 83.0 / 83.0 / 87.0 / 68.0 / 29.5 | 1157/1794/1664 | 6/4/6 | +8 / 0 / 4100 / 0 |
| 11 (load) | `09:11:40Z` | 660 | 10.39 (1.30) | 100.0–100.0% | 2811 / 4716 | 1864.2 / 219 | 83.0 / 83.0 / 88.0 / 68.0 / 29.5 | 1300/1794/1664 | 5/5/7 | +8 / 0 / 4100 / 0 |
| 12 (load) | `09:12:40Z` | 720 | 9.46 (1.18) | 100.0–100.0% | 2823 / 4745 | 1943.2 / 234 | 84.0 / 82.0 / 88.0 / 69.0 / 29.5 | 1300/1794/1664 | 5/5/7 | +8 / 0 / 4100 / 0 |
| 13 (load) | `09:13:40Z` | 780 | 9.60 (1.20) | 100.0–100.0% | 2847 / 4755 | 1833.2 / 234 | 82.0 / 82.0 / 88.0 / 69.0 / 29.5 | 1157/1690/1664 | 6/6/7 | +8 / 0 / 4100 / 0 |
| 14 (load) | `09:14:40Z` | 840 | 9.56 (1.20) | 100.0–100.0% | 2839 / 4748 | 1898.1 / 245 | 80.0 / 81.0 / 87.0 / 69.0 / 29.5 | 1300/1404/1820 | 4/9/6 | +8 / 0 / 4100 / 0 |
| 15 (load) | `09:15:40Z` | 900 | 9.43 (1.18) | 100.0–100.0% | 2780 / 4691 | 1896.9 / 231 | 80.0 / 80.0 / 87.0 / 69.0 / 29.5 | 1300/1404/1820 | 4/9/6 | +8 / 0 / 4100 / 0 |
| 16 (load) | `09:16:40Z` | 960 | 9.54 (1.19) | 100.0–100.0% | 2816 / 4727 | 1895.1 / 222 | 80.0 / 80.0 / 87.0 / 69.0 / 29.5 | 1053/1404/1820 | 7/9/6 | +8 / 0 / 4100 / 0 |
| 17 (load) | `09:17:40Z` | 1020 | 9.28 (1.16) | 100.0–100.0% | 2845 / 4757 | 1928.6 / 232 | 80.0 / 80.0 / 88.0 / 69.0 / 29.5 | 1157/1222/1820 | 6/10/6 | +8 / 0 / 4100 / 0 |
| 18 (load) | `09:18:40Z` | 1080 | 9.91 (1.24) | 100.0–100.0% | 2836 / 4719 | 1897.1 / 233 | 80.0 / 80.0 / 88.0 / 69.0 / 29.5 | 1300/1404/1820 | 5/9/6 | +8 / 0 / 4100 / 0 |
| 19 (load) | `09:19:40Z` | 1140 | 9.46 (1.18) | 100.0–100.0% | 2863 / 4777 | 1930.2 / 237 | 81.0 / 81.0 / 89.0 / 70.0 / 29.5 | 1157/1404/1820 | 6/9/6 | +8 / 0 / 4100 / 0 |
| 20 (load) | `09:20:40Z` | 1200 | 9.36 (1.17) | 100.0–100.0% | 2853 / 4769 | 1929.9 / 236 | 81.0 / 82.0 / 88.0 / 70.0 / 29.5 | 1053/1404/1976 | 7/9/5 | +8 / 0 / 4100 / 0 |
| 21 (load) | `09:21:40Z` | 1260 | 9.44 (1.18) | 100.0–100.0% | 2883 / 4800 | 1961.1 / 242 | 81.0 / 81.0 / 88.0 / 70.0 / 29.5 | 949/1404/1820 | 8/9/6 | +8 / 0 / 4100 / 0 |
| 22 (load) | `09:22:40Z` | 1320 | 9.45 (1.18) | 100.0–100.0% | 2848 / 4769 | 1961.2 / 243 | 81.0 / 81.0 / 88.0 / 70.0 / 29.5 | 806/1404/1976 | 9/9/5 | +8 / 0 / 4100 / 0 |
| 23 (load) | `09:23:40Z` | 1380 | 10.03 (1.25) | 100.0–100.0% | 2741 / 4644 | 1962.0 / 237 | 81.0 / 80.0 / 89.0 / 70.0 / 29.5 | 1053/1222/1976 | 7/10/5 | +8 / 0 / 4100 / 0 |
| 24 (load) | `09:24:40Z` | 1440 | 10.36 (1.29) | 100.0–100.0% | 2832 / 4753 | 1963.1 / 252 | 80.0 / 80.0 / 88.0 / 70.0 / 29.5 | 1053/1066/1976 | 7/11/5 | +8 / 0 / 4100 / 0 |
| 25 (load) | `09:25:40Z` | 1500 | 10.25 (1.28) | 100.0–100.0% | 2834 / 4758 | 1959.0 / 235 | 80.0 / 80.0 / 88.0 / 70.0 / 29.5 | 1053/1222/1976 | 7/10/5 | +8 / 0 / 4100 / 0 |
| 26 (load) | `09:26:40Z` | 1560 | 10.25 (1.28) | 100.0–100.0% | 2831 / 4748 | 1960.4 / 240 | 80.0 / 80.0 / 88.0 / 70.0 / 29.5 | 1053/1066/1976 | 7/11/5 | +8 / 0 / 4100 / 0 |
| 27 (load) | `09:27:40Z` | 1620 | 10.11 (1.26) | 100.0–100.0% | 2870 / 4780 | 1962.3 / 244 | 80.0 / 81.0 / 88.0 / 70.0 / 29.5 | 1053/1222/1976 | 7/10/5 | +8 / 0 / 4100 / 0 |
| 28 (load) | `09:28:40Z` | 1680 | 9.91 (1.24) | 100.0–100.0% | 2829 / 4755 | 1960.7 / 239 | 81.0 / 81.0 / 88.0 / 70.0 / 29.5 | 806/1404/1976 | 9/9/5 | +8 / 0 / 4100 / 0 |
| 29 (load) | `09:29:40Z` | 1740 | 10.64 (1.33) | 100.0–100.0% | 2719 / 4647 | 1994.2 / 252 | 81.0 / 81.0 / 88.0 / 71.0 / 29.5 | 806/1404/1976 | 9/9/5 | +4 / 0 / 4100 / 0 |
| 30 (load) | `09:30:40Z` | 1800 | 10.20 (1.27) | 100.0–100.0% | 2722 / 4651 | 1961.2 / 237 | 80.0 / 81.0 / 86.0 / 70.0 / 29.5 | 806/754/520 | 8/9/4 | +8 / 0 / 4100 / 0 |
| 31 (post) | `09:30:46Z` | 1806 | 9.38 (1.17) | 3.5–19.3% | 3075 / 4908 | 0.2 / 3 | 65.0 / 66.0 / 67.0 / 64.0 / 29.5 | 806/507/520 | 0/0/0 | +4 / 0 / 4100 / 0 |

---

## 6. Abgrenzung / Offene Punkte fuer Issue #44

- **Abgedeckt durch diesen Lauf:** 30-minuetiges Rest-Lastprotokoll (Phase „Load“) auf dem Produktions-Kernel `7.2.0-rc2-g84a2f73956ee` (`mb007`) mit gleichzeitiger 8-Core-CPU-Volllast und `tmpfs`+`ext4`-`fsync`/`sync`-Schreiblast (`56.99 GiB` Block-Writes, `7,222` Flushes, `0` Oops, `0` fatale Signale, `tainted=4100` konstant, `pstore` leer).
- **Weiterhin offen (Issue #44 bleibt offen):**
  - Ununterbrochene 24h-Produktionsbeobachtung auf einer durchgehenden `boot_id` (der aktuelle Boot startete `2026-12-02 08:44:06Z` nach Rueckkehr aus One-Shot-Soak #146).
  - Mehrstuendiger Praxislauf (`>= 3 h`) sowie Gegenprobe auf dem zweiten Geraet (`beyond1lte` / `MB013`).
