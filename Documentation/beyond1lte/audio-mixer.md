# Galaxy S10 (`beyond1lte`) Audio Mixer Defaults, Capture Test, and MCLK2 Investigation

This document details the ALSA mixer configuration, microphone capture verification, and MCLK2 device tree clock investigation for the Samsung Galaxy S10 (SM-G973F, `beyond1lte`).

---

## 1. Architecture and Mixer Baseline

### Audio Subsystem Architecture
- **Host Audio Engine**: Samsung Exynos 9820 ABOX audio subsystem (`18c00000.audio-probe`, `snd-soc-s10-abox`, `snd-soc-s10-mic`).
- **Codec / Audio Hub**: Cirrus Logic CS47L93 Madera codec on SPI bus 2 (`spi2.0`, ALSA card 1: `S10Mic`).
- **Speaker & Receiver Amplifiers**: Two Cirrus Logic CS35L41 digital smart amplifiers on I2C bus 38 (`hsi2c38`, ALSA card 0: `S10`):
  - `0x40`: Bottom loudspeaker amplifier (`sound-name-prefix = "Bottom"`).
  - `0x41`: Top earpiece receiver amplifier (`sound-name-prefix = "Receiver"`).

### Cold Boot Baseline
On a fresh boot without an active ALSA state file:
- `Bottom Analog PCM Volume` defaults to `0` (range 0–20).
- `Receiver Analog PCM Volume` defaults to `0` (range 0–20).
- Hardware speaker playback is completely silent despite active PCM DMA streams.
- Playback was verified owner-audible at `Bottom Analog PCM Volume = 14` (70%, +14.5 dB).
- `Receiver Analog PCM Volume` is kept at `0` (safe default: +0.5 dB baseline / muted in mixer) to prevent earpiece distortion or excessive volume near the user's ear during loudspeaker playback.
- On Card 1 (`S10Mic`), digital audio interface AIF1 transmission multiplexers (`AIF1TX1 Input 1` and `AIF1TX2 Input 1`) default to `'None'`, producing all-zero samples during capture.

---

## 2. Deliverables

The following components are provided in `Documentation/beyond1lte/`:

1. **`asound.state`**:
   Standard ALSA state configuration file containing sane mixer levels for Card 0 (`state.S10`) and Card 1 (`state.S10Mic`). When placed in `/var/lib/alsa/asound.state`, standard ALSA state daemons (`alsa-restore.service` or `/etc/init.d/alsa`) automatically restore volume and routing at boot.

2. **`beyond1lte-audio-default`**:
   Idempotent POSIX shell script supporting both systemd and OpenRC environments:
   - Sets Card 0 `Bottom Analog PCM` to `14`.
   - Sets Card 0 `Receiver Analog PCM` to `0` (safe default).
   - Routes Card 1 digital mics `IN3L` (DMIC1 / top mic) and `IN4L` (DMIC2 / bottom mic) to `AIF1TX1 Input 1` and `AIF1TX2 Input 1`.
   - Options: `--status` (inspect current levels), `--force` (reapply), `--help`.

3. **`beyond1lte-audio-default.service`**:
   Systemd oneshot service unit ordered `After=sound.target alsa-restore.service` to enforce mixer defaults post-boot.

4. **`beyond1lte-audio-default.openrc`**:
   OpenRC service script for Alpine Linux / postmarketOS OpenRC distributions.

5. **`test-beyond1lte-audio-default`**:
   Mock-based unit test suite verifying argument parsing, status output, idempotency, force reapplication, card detection, and error handling (20 assertions).

---

## 3. Installation Guide

### Systemd (as on `mb013`)
```sh
# 1. Install ALSA state file for automatic alsactl restore
sudo cp Documentation/beyond1lte/asound.state /var/lib/alsa/asound.state
sudo chmod 644 /var/lib/alsa/asound.state

# 2. Install audio default helper
sudo cp Documentation/beyond1lte/beyond1lte-audio-default /usr/local/sbin/beyond1lte-audio-default
sudo chmod 755 /usr/local/sbin/beyond1lte-audio-default

# 3. Install and enable systemd oneshot service
sudo cp Documentation/beyond1lte/beyond1lte-audio-default.service /etc/systemd/system/
sudo chmod 644 /etc/systemd/system/beyond1lte-audio-default.service
sudo systemctl daemon-reload
sudo systemctl enable beyond1lte-audio-default.service
sudo systemctl start beyond1lte-audio-default.service

# 4. Verify status
/usr/local/sbin/beyond1lte-audio-default --status
sudo systemctl status beyond1lte-audio-default.service
```

### OpenRC (Alpine / postmarketOS)
```sh
# 1. Install ALSA state file
sudo cp Documentation/beyond1lte/asound.state /var/lib/alsa/asound.state
sudo chmod 644 /var/lib/alsa/asound.state

# 2. Install audio default helper
sudo cp Documentation/beyond1lte/beyond1lte-audio-default /usr/local/sbin/beyond1lte-audio-default
sudo chmod 755 /usr/local/sbin/beyond1lte-audio-default

# 3. Install OpenRC service
sudo cp Documentation/beyond1lte/beyond1lte-audio-default.openrc /etc/init.d/beyond1lte-audio-default
sudo chmod 755 /etc/init.d/beyond1lte-audio-default
sudo rc-update add beyond1lte-audio-default default
sudo rc-service beyond1lte-audio-default start
```

---

## 4. Microphone Capture Test (`hw:1,0`)

### Test Specification
- Hardware interface: `hw:1,0` (`card 1: S10Mic, device 0: S10 Microphones cs47l92-aif1-0`).
- Test command:
  ```sh
  arecord -D hw:1,0 -f S16_LE -r 48000 -c 2 -d 3 /tmp/capture_test.wav
  ```

### Analysis & Results
- **Unrouted Baseline**:
  - `AIF1TX1 Input 1` = `'None'`
  - `AIF1TX2 Input 1` = `'None'`
  - Result: 288,000 samples recorded, 0 non-zero samples (0.00%). All samples were zero because the digital audio interface multiplexer was unassigned.

- **Routed Capture (`IN3L` + `IN4L`)**:
  - As defined in `sound/soc/samsung/snd-soc-s10-mic.c`, DAPM routes `IN3L` to `DMIC1` (powered by `MICBIAS1A` at 1.8V) and `IN4L` to `DMIC2` (powered by `MICBIAS1B` at 1.8V).
  - Configured multiplexers:
    ```sh
    amixer -c 1 sset 'AIF1TX1 Input 1' 'IN3L'
    amixer -c 1 sset 'AIF1TX2 Input 1' 'IN4L'
    ```
  - Sample Analysis (Python `wave` / `struct`):
    - Format: Signed 16-bit Little Endian, Rate 48,000 Hz, Stereo, Duration 3.0 s.
    - Total Frames: 144,000 (288,000 total samples across 2 channels).
    - Total Non-zero Samples: **284,779 (98.88%)**.
    - Channel 1 (top mic / DMIC1 / `IN3L`): **142,583 non-zero samples (99.02%)**, min = -504, max = 191.
    - Channel 2 (bottom mic / DMIC2 / `IN4L`): **142,196 non-zero samples (98.75%)**, min = -523, max = 88.
    - Total RMS Amplitude: 75.10.
  - Driver / Hardware Verification:
    - Kernel WDMA1 capture DMA active: `/sys/bus/platform/devices/soc@0:abox-mic-card/regs`:
      `WDMA1_CTL=0x400920 STATUS=0xd00080 STR=0xe76b0000 END=0xe76c0000 PERIOD=0x1000 POINT=0xe76b0000 UAIF0_CTL=0x1000014 FMT=0x984f000 DIV=0x17f ROUTE1=0x8`
    - GPB0 pad edge transitions: `gpb0 edges: 0 1792 0 0 0 final=0x0`.

---

## 5. Investigation: MCLK2 Warning vs DT `clocks`

### Kernel Log Warning
```text
[    0.875991] madera spi2.0: Missing MCLK2, requires 32kHz clock
```

### Driver Analysis
1. Source location: `drivers/mfd/madera-core.c:489-492`:
   ```c
   madera->mclk[MADERA_MCLK1].id = "mclk1";
   madera->mclk[MADERA_MCLK2].id = "mclk2";
   madera->mclk[MADERA_MCLK3].id = "mclk3";

   ret = devm_clk_bulk_get_optional(madera->dev, ARRAY_SIZE(madera->mclk),
                                    madera->mclk);
   if (ret) {
       dev_err(madera->dev, "Failed to get clocks: %d\n", ret);
       return ret;
   }

   /* Not using devm_clk_get to prevent breakage of existing DTs */
   if (!madera->mclk[MADERA_MCLK2].clk)
       dev_warn(madera->dev, "Missing MCLK2, requires 32kHz clock\n");
   ```
2. Device Tree schema:
   `Documentation/devicetree/bindings/mfd/cirrus,madera.yaml` specifies:
   - `clocks`: Up to 3 clocks (`mclk1`, `mclk2`, `mclk3`).
   - `clock-names`:
     - `"mclk1"`: High quality audio reference clock.
     - `"mclk2"`: Always-on 32kHz clock.
     - `"mclk3"`: Secondary reference clock.

### Device Tree State (`arch/arm64/boot/dts/exynos/exynos9820-beyond1lte.dts`)
- In `cs47l93: codec@0`:
  No `clocks` or `clock-names` properties are declared.
- `devm_clk_bulk_get_optional` successfully returns 0 with `mclk[MADERA_MCLK2].clk = NULL`.
- The driver issues `dev_warn()` to inform the user that no 32kHz clock was supplied via DT.

### Clocking Architecture & Functional Impact
- **Graceful handling**: Later in `madera_dev_init()` (`drivers/mfd/madera-core.c:717`), `clk_prepare_enable(madera->mclk[MADERA_MCLK2].clk)` is called. The CCF safely handles a `NULL` `struct clk *`, returning `0`.
- **Runtime SYSCLK**: Audio streaming does not rely on `MCLK2`. In `snd-soc-s10-mic.c:239-245`, capture clocks the codec using internal FLL1 locked to `AIF1BCLK` (1.536 MHz BCLK supplied by ABOX UAIF0):
  ```c
  snd_soc_component_set_pll(codec->component, MADERA_FLL1_REFCLK,
                            MADERA_CLK_SRC_AIF1BCLK, 1536000, 49152000);
  snd_soc_component_set_sysclk(codec->component, MADERA_CLK_SYSCLK_1,
                               MADERA_CLK_SRC_FLL1, 49152000, SND_SOC_CLOCK_IN);
  ```
- **Platform Clock Support**: On Samsung Exynos 9820, 32kHz sleep clocks originate from the S2MPS19 PMIC / RTC crystal. However, the mainline Exynos 9820 clock tree currently does not model or export an S2MPS19 32kHz clock provider node to DT.
- **Conclusion**: The MCLK2 warning is **benign**. It documents the absence of a DT clock provider, but does not affect codec initialization, audio playback, or capture.

---

## 6. Post-Reboot Verification (`mb013`, 2026-12-01)

Environment: `mb013` (SM-G973F, `beyond1lte`), fresh operator-initiated boot running kernel `7.2.0-rc2-g9d36288c3cee #1 SMP PREEMPT Mon Nov 30 20:06:46 CET 2026 aarch64`, `systemd 262`. Installed `/usr/local/sbin/beyond1lte-audio-default` and `/etc/systemd/system/beyond1lte-audio-default.service` verified byte-identical to repository copies via `cmp`; `/var/lib/alsa/asound.state` persisted across shutdown/boot by `alsa-restore.service` with the expected defaults (`Bottom Analog PCM Volume = 14`, `Receiver Analog PCM Volume = 0`, `AIF1TX1 Input 1 = IN3L`, `AIF1TX2 Input 1 = IN4L`).

Measured without any manual mixer steps after boot:

### Boot Service Execution and Mixer State
- Boot `dmesg` audio probe:
  - `cs35l41 2-0040` and `2-0041`: `Cirrus Logic CS35L41 (35a40), Revision: A0`.
  - `s10-abox-asoc`: `S10 speaker card registered (RDMA0 -> SIFS1 -> UAIF1 -> 2 x CS35L40)` (Card 0: `S10`).
  - `s10-mic-test`: `capture test card: CS47L93 -> UAIF0 -> NSRC0 -> WDMA1` (Card 1: `S10Mic`).
  - `[    1.105345] madera spi2.0: Missing MCLK2, requires 32kHz clock` followed by `[    1.112907] madera spi2.0: CS47L93 silicon revision 1`.
- Boot service ordering (`journalctl -b` & `systemctl show`):
  - `alsa-restore.service`: `ActiveState=active`, `SubState=exited`, `Result=success`, `ExecMainStatus=0` (`2026-12-01 22:59:13 CET`).
  - `beyond1lte-audio-default.service`: `ActiveState=active`, `SubState=exited`, `Result=success`, `ExecMainStatus=0` (`2026-12-01 22:59:13 CET`–`22:59:14 CET`); logged all four controls already at target values (`0 changes made`).
- Live mixer status (`/usr/local/sbin/beyond1lte-audio-default --status` and `amixer -c 0 contents`):
  - `Bottom Analog PCM Volume`: `14` (target: `14`; Digital PCM `817` / `0 dB`).
  - `Receiver Analog PCM Volume`: `0` (target: `0`; Digital PCM `817` / `0 dB`).
  - `AIF1TX1 Input 1`: `IN3L` (target: `IN3L`).
  - `AIF1TX2 Input 1`: `IN4L` (target: `IN4L`).

### Unattended Audible Playback Verification (Acoustic Loopback)
To verify physical audible output from the bottom loudspeaker after reboot without manual mixer changes, a 1.5 s 1000 Hz stereo sine tone (`S16_LE`, 48,000 Hz, -10.5 dBFS / 0.30 full scale, 10 ms fade-in/out) was played via `aplay -D hw:0,0` during a simultaneous 3.0 s capture via `arecord -D hw:1,0` (0.6 s pre-tone lead-in, 1.5 s active tone, ~0.9 s post-tone tail):

- `aplay -D hw:0,0` exited `0`; `arecord -D hw:1,0` exited `0`; zero new `dmesg` errors or warnings.
- Windowed Goertzel 1000 Hz magnitude (adjacent reference bins 800 Hz / 1200 Hz) and RMS:

| Window | Channel | RMS | Peak | Goertzel @ 1000 Hz | Goertzel @ 800 / 1200 Hz |
| --- | --- | ---: | ---: | ---: | ---: |
| Pre-tone lead-in (0.15–0.45 s) | Ch1 (`DMIC1` / `IN3L`) | 353.28* | 457 | 0.07 | 0.14 / 0.11 |
| Pre-tone lead-in (0.15–0.45 s) | Ch2 (`DMIC2` / `IN4L`) | 343.34* | 432 | 0.15 | 0.20 / 0.13 |
| Active 1000 Hz tone (0.85–1.85 s) | Ch1 (`DMIC1` / `IN3L`) | **1224.30** | **1995** | **1723.73** | 0.09 / 0.10 |
| Active 1000 Hz tone (0.85–1.85 s) | Ch2 (`DMIC2` / `IN4L`) | **88.27** | **265** | **65.51** | 0.08 / 0.05 |
| Post-tone tail (2.40–2.85 s) | Ch1 (`DMIC1` / `IN3L`) | 18.79 | 43 | 0.01 | 0.04 / 0.03 |
| Post-tone tail (2.40–2.85 s) | Ch2 (`DMIC2` / `IN4L`) | 16.00 | 31 | 0.02 | 0.01 / 0.01 |

*\*Initial lead-in broadband RMS reflects normal DMIC power-on DC settling while narrowband 1000 Hz energy remains at noise floor.*

- Across a 500–2000 Hz frequency sweep (50 Hz steps) on Ch2 during playback, 1000 Hz was the dominant spectral peak (`65.51` vs next highest `0.58` at 650 Hz, >110×). Ch1 showed >84 dB narrowband 1000 Hz SNR (`1723.73` vs `0.09`/`0.10` adjacent bins) and Ch2 showed >58 dB SNR, confirming physical audible speaker output without manual mixer steps.

### Unattended Standalone Capture Verification (`hw:1,0`)
- Command: `arecord -D hw:1,0 -f S16_LE -r 48000 -c 2 -d 3` (exit `0`, no manual mixer step).
- Results: 144,000 frames (288,000 samples), **286,137 / 288,000 non-zero samples (99.35%)**:
  - Ch1 (`DMIC1` / `IN3L`): **142,887 / 144,000 non-zero (99.23%)**, min = `-437`, max = `159`, RMS = `77.70`.
  - Ch2 (`DMIC2` / `IN4L`): **143,250 / 144,000 non-zero (99.48%)**, min = `-495`, max = `135`, RMS = `98.18`.
  - Total RMS: `88.53`.
- Active ABOX WDMA1 capture DMA confirmed via `/sys/bus/platform/devices/soc@0:abox-mic-card/regs`: `WDMA1_CTL=0x400921 STATUS=0x80500078 STR=0xe76b0000 END=0xe76c0000 PERIOD=0x1000 POINT=0xe76b0000 UAIF0_CTL=0x1000016 FMT=0x984f000 STATUS=0x0 DIV=0x17f ROUTE1=0x8 SPUM0=0x0 BANK=0x2000400 PIN=0x22220`.

### Script and Unit Checks
- `sh -n` clean on `beyond1lte-audio-default`, `beyond1lte-audio-default.openrc`, and `test-beyond1lte-audio-default`.
- `./Documentation/beyond1lte/test-beyond1lte-audio-default`: **20 passed, 0 failed**.
- `systemd-analyze verify /etc/systemd/system/beyond1lte-audio-default.service`: exited `0`; both `alsa-restore.service` and `beyond1lte-audio-default.service` enabled.
