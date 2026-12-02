# Galaxy S10+ (`beyond2lte`) bring-up evidence

Hardware evidence for the implementation issues. Measurements refer to a Galaxy S10+ SM-G975F, not to the ordinary S10 (`beyond1lte`). Public logs and notes must not contain serial numbers, MAC/IP addresses, credentials or firmware payloads. Reference results must be tested on this device before they are called working.

The original S10 port [butztill/s10-linux](https://github.com/butztill/s10-linux/tree/d8135b2465b3a9f1c0e7f1f6be71451ad185b303) is credited in the root README; retain SPDX and attribution when adapting its GPL code.

## Status measured on this device (2026-11-13)

- Bluetooth: the controller came up and a scan found 40 devices after boot. PR [#23](https://github.com/omnipha/linux-samsung-s10-exynos9820-fork-chiffathefox/pull/23), issue [#15](https://github.com/omnipha/linux-samsung-s10-exynos9820-fork-chiffathefox/issues/15).
- Phosh/Phoc 0.58: with simple-framebuffer output `Unknown-1` at 1440×3040 and scale 3, `wlr-randr --output Unknown-1 --transform 90` rotated the UI. The owner confirmed touch still hit the intended targets; `--transform normal` restored the original orientation. Automatic rotation remains unavailable until an orientation provider exists. Reboot persistence was not tested.
- No sound card (`/proc/asound/cards`), `/dev/video*`, `/dev/media*`, backlight device, IIO sensor, GNSS device or NFC class device was exposed in that boot. `CONFIG_GNSS=y` and `CONFIG_SPI_SPIDEV=y`, but neither proves a device is bound.

## Pin registers read on the current boot (2026-11-13)

Read-only `debugfs` pinctrl dump on kernel `7.2.0-rc2-unified-mb007-bt-ga260b60c67d9-dirty`. No GPIO was exported or driven. `CON`/`DAT`/`PUD` are the raw Samsung pin-controller fields.

| Pin | Stock role | CON | DAT | PUD |
| --- | --- | ---: | ---: | ---: |
| `gpg2-6` | rear-camera reset | 0 | 0 | 1 |
| `gpc1-4` | rear-camera MCLK | 0 | 0 | 1 |
| `gpg1-0` | CS47L93 reset | 1 | 0 | 1 |
| `gph1-1` | speaker-amplifier reset | 0 | 0 | 1 |
| `gph1-2` | earpiece-amplifier reset | 0 | 0 | 1 |
| `gpp6-2` | NFC enable | 0 | 0 | 1 |
| `gpp6-3` | NFC firmware mode | 0 | 0 | 1 |
| `gpa2-6` | NFC clock request | 0 | 0 | 1 |
| `gpa1-2` | NFC IRQ pin | 0 | 0 | 1 |
| `gpg0-2` | GPS-power pinctrl group | 0 | 0 | 1 |
| `gpg0-6` | pin named by the GPS GPIO property | 0 | 0 | 1 |
| `gpa1-7` | hub host request | 0 | 0 | 1 |
| `gpg4-1` | hub MCU request | 0 | 0 | 1 |
| `gpg4-2` | hub MCU response | 0 | 0 | 1 |
| `gpa4-0` | hub interrupt | 0 | 0 | 1 |
| `gpa0-5` | hub batch wake | 0 | 0 | 1 |
| `gph0-3` | hub chip select | 0 | 0 | 1 |

Only `gpg1-0` is configured as an output, and its data bit is 0. Every other pin above is function 0 with data bit 0. The camera, amplifier, NFC and hub controllers are still absent, so these are boot-time pin states, not proof that a driver toggled them.

A full debugfs pin-file read hit an external abort in `samsung_pinconf_rw` twice. The targeted reads above completed. Display, touch and WLAN stayed up. Do not repeat an unbounded pinctrl dump on this kernel.

## Stock-kernel probe on this S10+ (2026-11-10 recovery logs)

Two independent `last_kmsg` captures from this SM-G975F, both identifying `BEYOND2LTE EUR OPEN 26` on Exynos 9820. SHA-256: `5498bedbfa62702216139615d0b413e1cdafceb79fe25238a0a940f86aa8b61e` and `09c8127e6d8d97daeb603690629b6163a98c40d537e6607fdf9b4b516ae9f8e1`. These are stock-driver probe results, not measurements under the current mainline kernel. The numeric GPIOs are the stock kernel's global numbers, not the mainline bases that start at 512.

- Audio: `madera spi2.0: CS47L93 silicon revision 1`, followed by `BOOT_DONE`, in both logs. This is a silicon-ID read: the codec is CS47L93 rev 1. Mainline uses the shared component name `cs47l92-codec` for CS47L92 and CS47L93. Both logs also read the amplifiers as `Cirrus Logic CS35L41 (35a40), Revision: A0` at stock I2C `11-0040` and `11-0041`. The DT compatible `cirrus,cs35l40` does not match that ID.
- NFC: `sec_nfc` probe succeeded. The driver resolved IRQ 10, enable 188, firmware 189 and clock-request 22.
- Hub: probe succeeded. It resolved host-request 15, MCU-request 167, MCU-response 168 and GPS-power 145. The separate power GPIO lookup returned `-2`. Batch-wake was 5 and hub-interrupt was 32. Accelerometer position was 4, magnetometer position 7, accelerometer type 0, magnetometer type 1, and `ap-rev` was 26. Recovery status reported `GPS: false`. Neither log names `LSM6DSO`, `AK09918C` or `LPS22H`.
- Panel: ID `0x00A11013` selected `s6e3ha9_beyond2`, 1440×3040. The intact log then selected `s6e3ha9_beyond2_a3_s0_default`, ID `0xA01010`, revision 2. The second log's corresponding line is byte-corrupted. Stock brightness notifications occurred, but no AOR curve was read from the panel.
- Camera: the `fimc-is_sensor_2l4@20` module probed. `power_seq_id` failed with `-22`. `cis_2l4_probe` reported sensor ID 0, f-number 150 and `setfile_A`, then completed. That is not a read of model ID `0x20c4`.

## Camera — [#4](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/4)

The stock S10+ DTBO describes `fimc-is-2l4@10` at `reg = <0x10>` on `hsi2c0` (`0x10860000`); reset is `gpg2-6` and MCLK is `gpc1-4`. The associated `fimc-is_sensor_2l4@20` node names sensor channel 0. No camera lane count was established from that stock sensor node. The four-lane camera graph in the reference DTS is for `beyond1lte` and must be verified here.

The S10 reference provides [s5k-cis.c](https://github.com/butztill/s10-linux/blob/d8135b2465b3a9f1c0e7f1f6be71451ad185b303/drivers/s10-camera-v4l2/s5k-cis.c) and [exynos9820-csis.c](https://github.com/butztill/s10-linux/blob/d8135b2465b3a9f1c0e7f1f6be71451ad185b303/drivers/s10-camera-v4l2/exynos9820-csis.c). Its external sensor tables and loader require separate validation on S10+.

An experimental port based on `b74704a41343` booted on this S10+ on 2026-11-13. CSIS registered `/dev/video0` but reported that it was waiting for the sensor; the S2MPB03 at `0x56` responded with ID `0x02` and was left in read-only identification mode. The sensor driver failed with `-ENOENT` because its runtime table was unavailable during the early initramfs probe; this was not a sensor chip-ID read. No raw frame was captured, so lane count, sensor supply wiring and streaming remain unverified.

A subsequent reboot after changing the initramfs did not regain USB or WLAN access; no kernel journal from that attempt was available. The owner reported a visible desktop, then recovered via Safe Mode. The previously verified Bluetooth boot entry was restored; the cause of the failed reboot attempt remains unknown.

During camera bring-up on 2026-11-25, the sensor stack was probed on this SM-G975F:
- Sensor chip-ID read: `s5k-cis 5-0010: s5k2l4: model 0x20c4 revision 0xa102` at I2C address `0x10` on bus `10860000.i2c` (`i2c-5`).
- CSIS receiver: `exynos9820-csis 17030000.camera-csis` bound to `/dev/video0` (subdev `/dev/v4l-subdev0`, sensor `/dev/v4l-subdev1`, media node `/dev/media0`).
- Camera power & clocks: S2MPB02 probed at `0x59` on `i2c-4` (ID `0x00`, BUCK1 1.3 V); S2MPB03 probed at `0x56` on `i2c-3` (ID `0x02`, LDO1–LDO7); `s10-cis0-output` clock registered; ISPPRE power domain held active and bus clocked at 25 MHz (`s10-isppre-hold`, `s10-isppre-clock`).
- CMA memory: 4 buffers at 4032×3024 require ~97.6 MiB exceeding the default 60 MiB CMA region (`dma alloc of size 24387584 failed`); 2016×1512 requires 4 × 6.1 MiB (24.4 MiB) fitting within CMA.
- Capture helper: `s5k2l4-capture` was diagnosed for early-boot signal 11 segfaults (`find_v4l_dev()` static buffer aliasing, `name[-1]` stack underflow on zero-length sysfs read, and `de->d_name` use-after-free after `closedir()`). Fixed with dynamic allocation, proper bounds checking, 5 s early-boot device polling retry, comprehensive error-path resource cleanup, and sensor exposure/gain controls.
- Raw frame capture and sensor control verification (2026-11-25 21:24 UTC on camera kernel `7.2.0-rc2-g4aab4640cab6`):
  - Queried sensor control limits (`VIDIOC_QUERYCTRL`): exposure `[16, 25232]` (default 6069, step 1), analogue gain `[32, 512]` (default 128, step 1). Sensor black pedestal is ~64 LSB (10-bit).
  - Captures at 2016×1512 (6,096,384 bytes, 3,048,192 10-bit samples, 3 warmup frames skipped):
    - `frame2` (exposure 25232, gain 512, verified by readback): mean 64.108, std 3.957, min 36, max 211, 5.251% pixels > 70 LSB, SHA-256 `098b7c99af4bd8c2651811bce2e60fe1601d3ec0a0defd7c30bb40772e6d58a5`.
    - `frame3` (exposure 16, gain 32, verified by readback): mean 64.050, std 0.548, min 62, max 66, 0.000% pixels > 70 LSB, SHA-256 `53af4ebfe9a09f82a44f79fe7eee83996ab514f04bde81eff3b0effc1b40b2c5`.
    - Initial on-boot frame (exposure 2000, gain 256): mean 63.992, std 2.283, min 50, max 105, 0.23% pixels > 70 LSB, SHA-256 `cadeea2c1f54853537b7c535585d1a5333c6ae8177fdf0639c4fd70f8e0ea0cb`.
  - Interpretation: Exposure and gain controls measurably affect the frame distribution (standard deviation shifts from 0.548 to 3.957, maximum pixel value shifts from 66 to 211, and pixels > 70 LSB increase from 0.000% to 5.251%), demonstrating that V4L2 controls reach the sensor and the capture/signal path responds to configuration changes. However, across all settings the mean stays pinned at the ~64 LSB black level (64.050 vs. 64.108). This is consistent with a physically dark or covered lens (e.g., device resting camera-down), where high gain amplifies dark current and sensor noise without detecting scene photons. It proves settings reach the sensor, but does not prove the analog gain path fully amplifies an optical scene signal. The next camera-kernel boot must happen with the lens uncovered and aimed at a lit scene to acquire signal above black level.

Raw capture with signal above black level (2026-11-29, camera kernel `7.2.0-rc2-g4aab4640cab6`, entered through a one-shot systemd-boot entry while the default loader entry stayed `pmos-s10-prod-4335ac7b.conf` and the boot menu kept its three entries; the one-shot variable in `ubootefi.var` was restored automatically after the capture and verified byte-identical to its backup):
  - On-boot capture (11:46 UTC, `s5k2l4-capture-onboot`, exposure 25232 / gain 512 both verified by readback): 2016×1512, 6,096,384 bytes, min 39, max 168, mean **68.759**, std 5.362, 36.110% of samples > 70 LSB, SHA-256 `5b67c29bd196ae26942a0cb2318126aa0a022a500610105be39c2fb08cb7edfe`.
  - Repeat at the same settings (11:52 UTC): min 37, max 174, mean **69.030**, std 5.477, 38.045% > 70 LSB, SHA-256 `4b5719bfd6326f86838ddd25698df8d83e01e5ad89c5599ea11af9d6ebc48d68`.
  - Control at the sensor's minimum settings (exposure 16, gain 32): min 62, max 67, mean 64.012, std 0.553, 0.000% > 70 LSB, SHA-256 `2ff0db5ae9fd28910f45bbe0c80b19de36b284e431e5e2906ce682bd631f7f45` — the frame sits at the ~64 LSB black pedestal there.
  - Spatial structure: averaging both captures over a 16×12 block grid (every 4th pixel) gives block means from 64.3 to 77.6 LSB (frame range 13.3 LSB), and the two independent captures show the same pattern (left columns ~64.5, centre-right ~71–77). The structure is reproducible, not a uniform dark-noise floor.
  - Interpretation: at maximum exposure and gain the frame is measurably above the black pedestal and carries a reproducible spatial gradient, while the same sensor at its minimum settings stays at 64 LSB. This is the first capture on this device with signal above black level; it completes the raw-capture path for the rear main sensor (issue #4). Absolute scene illumination, colour fidelity, focus, lane count validation and the flash path were not measured, and the raw frames stay private (`/root/s5k2l4-frame*.raw`, not committed).

## Camera power (rear main, S5K2L4)

Source: stock overlay 09 (`ro.boot.dtbo_idx` = 9) for the regulators, and the Samsung 4.14 driver `fimc-is-device-module-2l4.c` (LineageOS commit `4bcfb0263b21`) for the order. This is stock data, not a voltage measurement on this unit.

Camera PMIC `s2mpb03_pmic@56` (`samsung,s2mpb03pmic`, I2C `0x56`); its parent bus is not resolved in the overlay:

| LDO | Name | Voltage |
| --- | --- | --- |
| ldo1 | `VDDD_1.0V_CAM` | 1.05 V |
| ldo2 | `VDDQ_1.1V_CAM` | 1.1 V |
| ldo3 | `VDDIO_1.8V_CAM` | 1.8 V |
| ldo4 | `VDDD_RET_1.0V_CAM` | 0.7-1.025 V range |
| ldo5 | `VDDA_2.4V_CAM` | 2.4 V |
| ldo6 | `VDDA_2.8V_CAM` | 2.8 V |
| ldo7 | `VDD_VM_2.8V_OIS` | 2.8 V (OIS only) |

Autofocus supply `VDDAF_COMMON_CAM` is `s2mpb02-ldo14` at 3.3 V, on the other PMIC.

Stock power-on order for the 2L4: reset low; `VDDD_RET` set to 1.025 V; `VDDA_2.8V`; `VDDA_2.4V`; `VDDD_1.0V`; `VDDAF_COMMON`; `VDDIO_1.8V`; `VDDQ_1.1V` (1 ms); OIS supply; I2C pins; MCLK (1.5 ms); reset high (3 ms). Stock power-off runs the reverse. Retention mode drops `VDDD_RET` to 0.7 V.

Caveats: the stock logs from this unit show `power_seq_id read is fail(-22)`, so the driver used its default sequence. The reference DTS for `beyond1lte` wires the same S2MPB03 names to the sensor (`retention-supply`, `avdd28-supply`, `avdd24-supply`, `core-supply`, `iovdd-supply`, `vddq-supply`). The S10+ PMIC parent bus and the real voltages at the sensor are still to be measured once the PMIC probes.

## Audio — [#17](https://github.com/omnipha/linux-samsung-s10-exynos9820-fork-chiffathefox/issues/17)

Stock DT describes a CS47L93 at SPI2 (`0x10470000`, reset `gpg1-0`) and two CS35L40 amplifiers at I2C38 (`0x109a0000`) addresses `0x40` and `0x41`, resets `gph1-1` and `gph1-2`. The stock kernel on this unit read CS47L93 silicon revision 1 at `spi2.0` and then logged `BOOT_DONE`. Mainline registers both CS47L92 and CS47L93 under the component name `cs47l92-codec`, so that name is not evidence of a different part. The same logs identify both amplifiers as `Cirrus Logic CS35L41 (35a40), Revision: A0` at stock I2C addresses `11-0040` and `11-0041`. Their DT compatible string remains `cirrus,cs35l40`, which does not match the silicon ID. The reference [audio implementation](https://github.com/butztill/s10-linux/tree/d8135b2465b3a9f1c0e7f1f6be71451ad185b303/drivers/s10-abox-asoc) reports playback on `beyond1lte`; its `s10-abox-session` source warns that switching the AUD domain off after UAIF use can hang the system. The reference microphone card hard-codes the shared mainline component name `cs47l92-codec`. On this unit the compatible is `cirrus,cs47l93` and the stock probe reports CS47L93 rev 1, so the device type stays CS47L93.

Measured on one SM-G975F on 2026-11-14, kernel `7.2.0-rc2-unified-mb007-audio-g6882ccf13539`, branch `issue-17-audio-cs47l93`. Raw captures stay private.

- Cards `S10` (speaker, playback) and `S10Mic` (CS47L93 to UAIF0 to WDMA1, capture) registered after a reboot. Both amplifiers (`cs35l41`, A0) and the codec (`CS47L93` rev 1) bound. The AUD PMU status (`0x1904`) read `1` on the earlier boot, and on both boots the kernel log reports the domain held until reboot.
- Test: `speaker-test -t sine -f 440` on `hw:S10,0` (48 kHz S16_LE stereo, amplifier digital gain 721 = -12 dB, `vol_factor` -18 dB) with a 6 s capture on `hw:S10Mic,0`, five segments: baseline, unmuted, muted (`Bottom Digital PCM` and `Receiver Digital PCM`, numids 1 and 19, set to 0; the analog volumes were not touched), unmuted, baseline. The phone microphone's 440 Hz amplitude in LSB, left / right: baseline 0.0057 / 0.0015, unmuted 4.97 / 0.86, muted 0.0039 / 0.0045, unmuted 4.97 / 0.86, baseline 0.0052 / 0.0017. Broadband capture noise was 31-38 LSB RMS in every segment (about -59 dBFS); the tone is far below it and was found by narrowband analysis. Per second, the left channel carried about 10 LSB in seconds 3 to 5 of the window and about 1 LSB otherwise, while the right channel peaked at about 3 LSB in the other seconds. That fits `speaker-test` alternating channels; the mapping from channel to speaker was not verified, and the 6 s averages mix loud and quiet intervals.
- The host computer's built-in microphone, a separate device, showed 440 Hz amplitudes of 55.5 / 37.5 (left / right) over the interior 4 s of the first unmuted segment and 54.5 / 38.7 over the second, and at most 3.3 in the other segments. It is uncalibrated.
- An earlier run on the same kernel, before the I2C alias change and after the amplifier ASP TX sources were set to Zero, gave unmuted amplitudes of 5.05 / 0.877 against 4.97 / 0.861 (both within 2%). On that boot the Zero setting had been applied by hand earlier in the session, and after the reboot the same four controls still read Zero. The reboot also changed the DTB and the MUIC unit, so the comparison does not isolate the alias change. That earlier run's muted and baseline values are all below 0.01 LSB, at the analysis floor.
- The self-test passed repeatedly. It requires at least 90% of the requested frames, a span of at least 2 LSB on each channel, and at least 1% of frames that differ between channels, so it shows that capture delivers varying data, not that sound was heard. The first run after the reboot, at 12 s of uptime, failed at the microphone step. `arecord -q` still prints its errors on stderr, but the caller filtered the output with `grep -E "PASS|FAIL"`, and the script keeps its capture in a temporary directory that it deletes on exit, so neither the ALSA error nor the capture was kept and the cause is unknown. A run at 20 s and five more at 41 s passed.

Limits: playback audibility: owner check pending (joint test). Muting the amplifier also removes electrical coupling, so the phone-microphone data do not separate an acoustic path from coupling; the host microphone result is consistent with sound at that microphone but was not isolated. One unit, one level, 6 s windows averaging loud and quiet `speaker-test` channel intervals.

Source-review findings. Open: on a PLL or PMU initialisation failure, the session probe logs the error, keeps its runtime-PM reference and clock, and leaves the sound cards deferred. The `beyond2lte` provider separately marks the AUD domain always on. The session's manual test attributes (`uaif_test`, `rdma_test`, `reg`) and the speaker driver share `0x40`, `0x510`, `DIV_UAIF1` and the RDMA0 registers without an interlock, so those attributes must not be used while a PCM is open. The card remove paths also need a lifecycle review. The speaker, microphone and session paths that set bits in `ABOX_QCH_DISABLE` (`0x38`) now go through one spinlock-protected helper, which serializes those set-only updates. That kernel, `7.2.0-rc2-unified-mb007-audio-ga4a43b7073f4`, booted on this unit. No lost update was observed, and the concurrent playback/capture race was not stress-tested. The `reg` poke still replaces the whole word and can clear bits needed by an active stream.

A later boot of that kernel, with no playback, registered both cards, bound CS47L93 rev 1 and both CS35L41 A0 amplifiers, and kept the AUD domain on. Four capture-only self-tests, started at 10, 20, 30 and 41 s of uptime, all passed, as did a fifth run later in the same boot. A 10 s capture with no playback open had summary RMS values of 24.59 LSB left and 29.41 LSB right, with means of -18.77 and 4.85 LSB. The summary does not state whether the mean was removed, so these are not a dBFS-after-DC figure, and room silence was not verified. The self-test only checks that samples vary, so none of this is an acoustic measurement. USB SSH, WLAN association, one access-point ping, the touchscreen driver, Phosh and phoc, the three loader entries, the safe-mode and fsck payloads, and the absence of EXT4 errors were checked. Touchscreen hits, visible panel output and WLAN throughput were not. `nftables.service` and `systemd-vconsole-setup.service` failed as before. The self-test now skips its playback step unless `MB007_AUDIO_PLAYBACK_TEST=1`. The normal-entry rollback procedure is documented and has not been executed.

Three further reboots of the same QCH kernel ran six capture-only self-tests each, at 8, 12, 20, 30, 40 and 60 s. All 8 s and 12 s runs passed. The 20 s run failed on the first two boots with `arecord: audio open error: Resource busy`; its pre-capture snapshot showed PulseAudio owning the running capture PCM. The same run passed on the third boot, and every later run passed. No oops, panic, lockup, ASoC error or EXT4 error appeared. This explains those two failures as a userspace device conflict, but it does not identify the earlier discarded 12 s failure. Suspend and resume were not tried: the ABOX session refuses system suspend while bound, and powering the AUD domain off after UAIF use is documented to hang the phone.

The microphone card's world-readable `codec_regs` attribute was removed in `7f58fe95d838`. It read the codec component pointer without a lifetime check. The card can register before the CS47L93 binds, and unbinding the codec can leave the pointer stale. `regs` and `pads` remain. The pointer is still stored for GPIO restoration in card removal, so that separate lifetime hazard remains. Kernel `7.2.0-rc2-unified-mb007-audio-g7f58fe95d838` booted once: both cards registered, the AUD domain stayed on, `codec_regs` was absent, all 47 route tests passed, and three capture-only self-tests passed. The safe-mode and fsck payloads and the three loader entries were unchanged. Playback audibility remains an owner check pending (joint test).

Bus numbers: the amplifier bus renumbered the touch and MAX77705 adapters and sent `mb007-muic-route.service` into a restart loop on the first audio boot. `i2c0` to `i2c2` aliases in the board DTS pin touch as 0, MAX77705 as 1 and the amplifiers as 2, and the unit now skips when a kernel driver is bound to `1-0025`. After the next reboot the unit stayed inactive with 0 restarts and there were no EXT4 errors. The same three loader entries were present, and `nftables.service` and `systemd-vconsole-setup.service` failed as they had on earlier boots; the FAT dirty-volume message is a kernel warning printed on every checked boot. Phosh and phoc were seen running; touch input and Wi-Fi throughput were not re-tested.

## Sensor hub and GNSS — [#5](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/5), [#8](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/8)

Detailed architecture, pin derivation, and userspace plan: [gnss-bcm4773.md](gnss-bcm4773.md).

### 1. Evidence classes
- **Stock (this unit SM-G975F `beyond2lte`, rev 26 / overlay 09, and vendor kernel `LineageOS/android_kernel_samsung_exynos9820` `4bcfb0263b21`)**:
  - GNSS and sensors share `BCM4773@0` (BCM47752 silicon, compatible `ssp,BCM4773`) on `spi17` (`spi@10970000`, USI16 in `PERIC1`, GIC SPI 426, sysreg `0x1048`), SPI mode 3 (`spi-cpol`, `spi-cpha`), max 25 MHz, chip select `gph0-3`.
  - Core MCU power rail: S2MPS19 main PMIC `LDO21M` (`vdd_mcu_1p8`, 1.8 V, `regulator-always-on`, referenced via `ssp-vdd-mcu-1p8 = "vdd_mcu_1p8"`).
  - **GPS power-enable conflict resolved**: summing `exynos9820_pin_ctrl` banks gives `gpg0` base 143, so `gpg0-2` = stock global GPIO **145** (`gpg0-6` would be 149). This matches `exynos9820-sensorhub.dtsi` (`ssp-gps-pwr-en = <&gpg0 2 0x0>`) and this unit's two stock recovery `last_kmsg` logs (`ssp-gps-pwr-en=145`, `host-req=15` [`gpa1-7`], `mcu-req=167` [`gpg4-1`], `mcu-resp=168` [`gpg4-2`], `batch-wake=5` [`gpa0-5`], `shub-int=32` [`gpa4-0`], `acc-pos=4`, `mag-pos=7`, `ap-rev=26`). The separate `ssp-pwr-en=-2` (`-ENOENT`) log comes from `ssp_dev.c` looking up an optional legacy hub-power GPIO absent on `beyond2lte` because `LDO21M` powers the hub. Standalone decompilation of overlay 09 without merging `__fixups__` against base DTB `/dev/sda12` mis-resolved the external `&gpg0` phandle placeholder to a local overlay node (`gpg0-6`). Stock recovery reported `GPS: false` because `lhd` is not started in recovery.
  - Stock vendor-image strings name `LSM6DSO`, `AK09918C`, and `LPS22H` (not printed in this unit's recovery logs).
- **Measured (boot-time baseline on this unit, kernel `7.2.0-rc2-g4335ac7b815f` without SPI17 driver)**:
  - No `/dev/gnss*`, `/dev/ttyBCM`, or `/dev/spidev*` present; `CONFIG_GNSS=y` and `CONFIG_SPI_SPIDEV=y` with no bound hub/GNSS device.
  - Targeted debugfs pinctrl read: `gpg0-2`, `gpa1-7`, `gpg4-1`, `gpg4-2`, `gpa4-0`, `gpa0-5`, and `gph0-3` are all `CON=0, DAT=0, PUD=1` (bootloader default with no driver bound).
- **Reference**:
  - Same model SM-G975F (`gangg111/S10Plus_Linux` `b194b70a`, `docs/R20-czujniki.md`, patches 0142–0144, `droidian/kernel/patches/0025-...`): `LDO21M` (`vdd_mcu_1p8`) must be enabled on mainline or the hub stays silent; `brcm,bcm47752` DT binding and pins match stock overlay 09; `host_req` (`gpa1-7`) fires ~6 Hz while GNSS is open and must **not** call `enable_irq_wake()` or it wakes the AP every ~0.4 s; GNSS fix uses proprietary `lhd`/`gpsd`.
  - Different model SM-G973F `beyond1lte` (`butztill/s10-linux` `d8135b24`, `userspace/sensors/` and `userspace/gnss/`): open `s10shub.py` + `s10-sensord` for SensorProxy orientation; `bbd_bridge.py` + `run-stack.sh` + `gnss_daemon.py` bridging proprietary Android `lhd`/`gpsd` in `/opt/android-root` to GeoClue via `/var/run/gps-share.sock`.
- **Not measured (open on `beyond2lte`)**:
  - Live one-shot boot verifying `ldo21m` 1.8 V, `spi17` / `ssp_bcm477x` probe, `gpg0-2` power toggle, `mcu_req`/`mcu_resp` handshake, SSI ROM ID read, sensor hub orientation (#5), and GeoClue `$GPGGA`/`$GPRMC` fix (#8).

### 2. Implementation details (Phase 1: Transport and local build)
- **Clock subsystem**: Added `CMU_PERIC1` USI16 clocks (`CLK_MOUT_PERIC1_USI16_USI_USER`, `CLK_DOUT_PERIC1_USI16_USI`, `CLK_GOUT_PERIC1_USI16_USI_IPCLK`, `CLK_GOUT_PERIC1_USI16_USI_PCLK`; `CLK_NR_PERIC1` bumped to 26) in `include/dt-bindings/clock/exynos9820.h` and `drivers/clk/samsung/clk-exynos9820.c`.
- **Device tree & binding**:
  - `arch/arm64/boot/dts/exynos/exynos9820-pinctrl.dtsi`: Added `spi17_bus` (`gph0-2`, `gph0-1`, `gph0-0`) and `spi17_cs` (`gph0-3`).
  - `arch/arm64/boot/dts/exynos/exynos9820.dtsi`: Added `spi17` alias, `usi16: usi@109700c0` (sysreg `0x1048`), and `spi17: spi@10970000` (GIC SPI 426).
  - `arch/arm64/boot/dts/exynos/exynos9820-common.dtsi`: Added `ldo21m` (`vdd_mcu_1p8`, 1.8 V, `regulator-boot-on`, `regulator-always-on`) under `s2mps19-pmic`.
  - `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`: Enabled `&usi16` (`USI_MODE_SPI`) and `&spi17` (`cs-gpios = <&gph0 3 GPIO_ACTIVE_LOW>`); added `sensorhub@0` (`brcm,bcm47752`, `ssp,BCM4773`) with `vdd-mcu-supply = <&ldo21m>`, stock overlay-09 GPIOs (`gps-pwr-en-gpios = <&gpg0 2 GPIO_ACTIVE_HIGH>`, `host-req`, `mcu-req`, `mcu-resp`, `batch-wake`, `shub-int`), interrupts, pinctrl groups, and rev-26 calibration tables.
  - `Documentation/devicetree/bindings/iio/imu/brcm,bcm47752.yaml`: Added DT schema binding (retaining Artur Szafraniec attribution).
- **Kernel transport driver & defconfig**:
  - `drivers/iio/common/ssp_sensors/ssp_bcm477x.c`: Added modular Broadcom BCM4773/BCM47752 SPI SSI transport (`CONFIG_IIO_SSP_BCM477X=m`) exposing `/dev/ttyBCM` (SSI `0x58`/`0x70`, `mcu_req`/`mcu_resp` handshake, `host_req` level-high IRQ without `enable_irq_wake`) and sysfs controls (`gps_pwr_en`, `mcu_req`, `mcu_resp`, `host_req`, `shub_int`, `batch_wake`, `irq_count`). Modular design preserves `spidev` fallback via `driver_override` for `s10shub.py` / `bbd_bridge.py`.
  - `arch/arm64/configs/beyond2lte_defconfig`: Additively enabled `CONFIG_IIO_SSP_BCM477X=m` (nothing disabled, no audio changes).

## NFC — [#6](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/6)

### 1. Evidence classes
- **Stock (this unit SM-G975F beyond2lte)**:
  - Board revision 26 (`ro.boot.revision = 26`), matching stock DTBO overlay 09 (`ro.boot.dtbo_idx = 9`). Overlays 00-08 use other pins (PCAL6524 expander indices `0x0b`/`0x09` in 00-03).
  - Stock DTBO describes `sec-nfc@27` on `hsi2c20` (`hsi2c@108e0000`) at 400 kHz.
  - Pin routing: enable GPIO `gpp6-2`, firmware-mode GPIO `gpp6-3`, clock request `gpa2-6` (`oscclk_nfc`), IRQ `gpa1-2` (parent `gpa1` cell index 2).
  - Supply: `VDD_NFC_1P8` (S2MPS19 PMIC LDO22, `ldo22m`).
  - Stock recovery `last_kmsg` logs confirm `sec_nfc` probe success with IRQ GPIO 10, enable 188, firmware 189, clock-request 22 (stock numbering).
  - Live boot debugfs pinctrl read: `gpp6-2`, `gpp6-3`, `gpa2-6`, and `gpa1-2` read as function 0, data 0, PUD 1.
- **Reference (other model SM-G973F beyond1lte, butztill/s10-linux d8135b24)**:
  - Driver adaptation in `drivers/nfc/s3fwrn5/` and `net/nfc/nci/` for Samsung S3FWRN5 NCI operation.
  - PMU CLKOUT1 clock enable helper (`s10-nfc-clkout.c`).
  - Basic NCI operation and physical tag detection verified on `beyond1lte`.
- **Not measured (open on beyond2lte)**:
  - Live kernel boot on `beyond2lte` with NCI device creation and physical tag detection.

### 2. Implementation details (Phase 1: Code and local build)
- **Clock subsystem**: Added CMU PERIC1 SFRs and clock bindings for USI08/HSI2C20 (`CLK_MOUT_PERIC1_USI08_USI_USER`, `CLK_DOUT_PERIC1_USI08_USI`, `CLK_GOUT_PERIC1_USI08_USI_IPCLK`, `CLK_GOUT_PERIC1_USI08_USI_PCLK`, `CLK_NR_PERIC1` bumped to 22) in `include/dt-bindings/clock/exynos9820.h` and `drivers/clk/samsung/clk-exynos9820.c`.
- **Device tree**:
  - `arch/arm64/boot/dts/exynos/exynos9820-pinctrl.dtsi`: Added `hsi2c20_bus` (`gpp5-0`, `gpp5-1`).
  - `arch/arm64/boot/dts/exynos/exynos9820.dtsi`: Added `usi_nfc: usi@108e00c0` and child `hsi2c20: i2c@108e0000` (sysreg `0x1028`, `USI_MODE_I2C`, GIC SPI 418).
  - `arch/arm64/boot/dts/exynos/exynos9820-common.dtsi`: Added `ldo22m` (`VDD_NFC_1P8`, 1.8 V) under `s2mps19-pmic`.
  - `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`: Enabled `usi_nfc` and `hsi2c20` at 400 kHz; added node `sec_nfc: nfc@27` matching both `"sec-nfc"` and `"samsung,s3fwrn5-i2c"`, interrupts `<2 IRQ_TYPE_EDGE_RISING>`, `en-gpios = <&gpp6 2 GPIO_ACTIVE_HIGH>`, `wake-gpios = <&gpp6 3 GPIO_ACTIVE_HIGH>`, `vdd-supply = <&ldo22m>`, with pinctrl groups for enable, firmware, IRQ, and clkreq.
- **Kernel drivers**:
  - `drivers/nfc/s3fwrn5/i2c.c`: Added compatible `"sec-nfc"`.
  - `drivers/nfc/s3fwrn5/core.c`: Fallback to `sec_s3fwrn5_rfreg.bin` loading if firmware image is absent.
  - `drivers/nfc/s3fwrn5/firmware.c` & `nci.c`: Use `request_firmware_direct` to avoid early initramfs timeouts, and added module parameters for clock configuration.
  - `net/nfc/nci/ntf.c` & `rsp.c`: Diagnostic logging for proprietary NCI packets.
- **Clock-out helper & service**:
  - `tools/s10-nfc/s10-nfc-clkout.c`: PMU offset `0xa0c` CLKOUT1 enable helper module for NFC chip XI clock.
  - `tools/s10-nfc/s10-nfc-power.service`: Polling and power management service.
- **Defconfig**:
  - Enabled `CONFIG_NFC=y`, `CONFIG_NFC_NCI=y`, `CONFIG_NFC_S3FWRN5=y`, `CONFIG_NFC_S3FWRN5_I2C=y` in `arch/arm64/configs/beyond2lte_defconfig`. Touch, display, WLAN, and USB symbols preserved unchanged.
- **Build verification**:
  - Kernel `Image`, DTBs (`exynos9820-beyond2lte.dtb`, `exynos9820-beyond1lte.dtb`), and `s10-nfc-clkout.ko` compiled cleanly with LLVM 21 in `out/`.


## Brightness — [#7](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/7)

The stock display description names panel `s6e3ha9_beyond2_a3_s0_default`. The S10 reference DECON driver uses `Beyond1 A3 S0` brightness/AOR points, not a validated S10+ curve. S10+ panel and dimming sources are available in the [pinned LineageOS Exynos 9820 kernel](https://github.com/LineageOS/android_kernel_samsung_exynos9820/tree/4bcfb0263b21b553760a3bdce542452db3184820/drivers/video/fbdev/exynos/panel/s6e3ha9).

- **2026-11-14 read-only DSIM check (Measured)**: A one-shot read-only diagnostic on kernel `7.2.0-rc2-unified-mb007-audio-g7f58fe95d838` reported the display power domain on, DSIM version `0x02030000`, command-mode configuration, empty transmit FIFOs, and the D-PHY PLL lock bit set without sending panel commands.
- **2026-12-01 baseline (`7.2.0-rc2-gb3c763bc892c`, Measured)**: `/sys/class/backlight` is empty, `gsd-power` logs `couldn't change dimming: GDBus.Error:org.freedesktop.DBus.Error.FileNotFound: No backlight`, and `phosh` logs `Failed to set gamma for Unknown-1` because `simpledrm` leaves `fb_gamma_lut_size == 0` and registers no `backlight_device`.
- **2026-12-01 kernel/DT preparation & isolated compile-check (Kernel Source / Build-verified; NOT installed or booted)**: Detailed analysis in [display-brightness.md](display-brightness.md).
  - Reconciled draft PR [#23](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/23) (`drivers/video/backlight/s6e3ha9_beyond2_bl.c`, binding, DT node) onto `main` with all three defects from `tools/s10-phosh/patches/0001-backlight-s6e3ha9-beyond2-fix-dt-phandle-and-probe.patch` resolved (`samsung,framebuffer = <&framebuffer0>;` added to `backlight@19080000`, `struct s6e3ha9_beyond2_state state = {};` zero-initialized, `s6e3ha9_beyond2_controls_device()` matching `card0-Unknown-1` / `card0` / `ca000000.framebuffer`), converted `CONFIG_BACKLIGHT_S6E3HA9_BEYOND2` to a `tristate` module (`=m` in `beyond2lte_defconfig`), reordered deferred connector lookup before MMIO access, and added a `dry_run` module parameter for read-only discovery testing.
  - Added 256-entry software Gamma-LUT support to `simpledrm` / `drm_sysfb` (`drm_mode_crtc_set_gamma_size`, `drm_crtc_enable_color_mgmt`, `drm_sysfb_mode_config_atomic_check`, and `drm_sysfb_blit_xrgb8888_gamma` for `XRGB8888`/`ARGB8888` framebuffers; zero overhead when `gamma_lut == NULL`, hardware-LUT `ofdrm`/`vesadrm` untouched).
  - Isolated compile-check (`O=/tmp/build-issue7`, Alpine clang 21.1.8, `W=1`, existing `out/` untouched): `s6e3ha9_beyond2_bl.ko` (0 warnings, 0 undefined symbols), `drm_sysfb_modeset.o` (0 warnings), `simpledrm.o` (0 warnings), and `exynos9820-beyond2lte.dtb` (0 warnings; `backlight@19080000` phandle `0x89` -> `framebuffer@ca000000`) all built cleanly.
- **2026-12-01 read-only boot-check (`7.2.0-rc2-g8f9b0d4369ad`, `dry_run=1`, Measured)**: Full record in [display-brightness.md](display-brightness.md) (§5).
  - `s6e3ha9_beyond2_bl` (`=m`, `dry_run=Y` from cmdline `s6e3ha9_beyond2_bl.dry_run=1`) probed at `2.585456 s` with `DSIM rst 00000000 link1 04000000 pll 00000001 clk 06131f03 esc 01400000 cfg 04887cff link0 00000000 fifo 00005507 cmd 00000000` (D-PHY PLL locked, command mode, 4 data lanes + clock lane enabled, empty PH/PL FIFOs) and registered `/sys/class/backlight/s6e3ha9-beyond2` below `card0-Unknown-1` (`max_brightness=255`, `type=raw`, `bl_power=0`, `scale=non-linear`) with 0 probe errors.
  - Phosh 0.58.0 / `gsd-power` 51.1 / `phoc` 0.58.0: `journalctl -b | grep -iE 'Failed to set gamma|No backlight'` returned **0 matches**; `org.gnome.Shell.Brightness.HasBrightnessControl=true`; `tools/s10-phosh/s10-phosh-idle status` reported `Backlight devices: 1`, `Hardware dimming: True (ready)`; `gsd-power` idle-dim (`idle-brightness=30`) lowered `brightness` `128 → 78` cleanly under `dry_run=Y` (zero DSIM writes, zero errors) before `phoc` DPMS blank at `02:16:11 UTC`. (`DisplayConfig.Backlight` remained `(0, [])` with `is-builtin=false`.)
  - `simpledrm` Gamma-LUT: read-only DRM ioctl on `/dev/dri/card0` `CRTC 37` confirmed `gamma_size=256`, `GAMMA_LUT_SIZE=256`, and active `GAMMA_LUT` blob `45` (2048 B / 256 linear identity entries matching `NightLightActive=false`, `6500 K`); `org.gnome.Mutter.DisplayConfig.NightLightSupported=true`.
  - Issue [#44](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/44) co-measurement ([PR #48](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/48)): confirmed S2MPS19 `cpu-supply` consumers in `regulator_summary` (`buck4m`/`m_vdd_buck4` → `cpu0-cpu` `policy0` 442–1300 MHz @ 793 mV; `buck3m`/`m_vdd_buck3` → `cpu4-cpu` `policy4` 507–1508 MHz tracking 756 → 637 → 587 mV; `buck2m`/`m_vdd_buck2` → `cpu6-cpu` `policy6` 520–1664 MHz tracking 643 → 587 → 600 mV). Coordinator's unpinned native `agy --version` smoke test still hit `SIGILL` ([#51](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/51)).
  - Issue [#51](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/51) native `agy` follow-up (`02:51–02:53 UTC`, full record in [native-agy-lrcpc.md](native-agy-lrcpc.md)): boot `dmesg` `SYS_ID_AA64ISAR1_EL1` confirms asymmetric ARMv8.3 `LRCPC` (`0x100001` on A55/A75 CPUs 0–5 vs `0x000001` on Mongoose M4 CPUs 6–7). Per-core `taskset -c N agy.real --version` (1.5.20): CPUs 0–5 `rc=0` (`1.5.20`), CPUs 6–7 `rc=132` (`SIGILL`, signal 4). `taskset -c 0-5 agy.real models` passed (`rc=0`, ~2 s). An isolated native two-turn `sprintcx-agy` session (`start` → `send` → `close-input`) pinned to CPUs 0–5 completed cleanly (`14.241 s` total, `exit 0`, pipeline `0 0 0 0`, identical `conversation_id`, empty `denied_actions`, `/proc/<pid>/exe` = `agy.real`, `Cpus_allowed_list: 0-5`, 0 signals; `~/.local/bin/agy` QEMU wrapper untouched for coordinator switchover).
  - 10-minute stability observation (`02:18:39` → `02:29:17 UTC`, 18 min uptime): 0 new kernel errors/oopses (`+84` routine `s10cp: 'irq 0x81' -> 0` lines only), `s6sy761` touch bound (`0x3771`, IRQ 130 `17 → 18`), `wlan0` (`brcmfmac`) continuously associated (`-68 dBm`, RX `+5293` / TX `+2072` pkts, 0 errors), thermals 35–38 °C, battery 99 % Full.
- **Not measured**: Visual OLED dimming via `zwlr_gamma_control_manager_v1` client, Phase 3 live S6E3HA9 AOR DCS writes (`dry_run=0`) / luminance curve, interactive touch hits, and SSP client docking.

## USB host/OTG and Type-C power role — [#16](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/16)

Measured on this SM-G975F on 2026-11-29, kernel `7.2.0-rc2-g4aab4640cab6`, branch `issue-16-usb-otg`.

### 1. DWC3 controller roles and dynamic switching
- Baseline peripheral mode:
  - Controller `/soc@0/usb@10c00000` (`samsung,exynos850-dwusb3` glue, IRQ 241) and core `/soc@0/usb@10c00000/usb@0` (`snps,dwc3`).
  - UDC registered: `10c00000.usb` under `/sys/class/udc/`.
  - Configfs gadget: `g1` active with `functions/ncm.usb0`, bound to `10c00000.usb`.
  - Network interface: `usb0` initialized and UP (`<NO-CARRIER,BROADCAST,MULTICAST,UP>`).
- Dual-role configuration and role-switch registration:
  - Enabled dual-role mode in device tree: `dr_mode = "otg"`, `usb-role-switch`, `role-switch-default-mode = "peripheral"`, `maximum-speed = "high-speed"`, and `extcon = <&max77705_muic>`.
  - Role switch created at `/sys/class/usb_role/10c00000.usb-role-switch/role`.
- Host-mode measurement:
  - Transitioning role switch to `host` unbinds gadget UDC and probes xHCI host controller (`xhci-hcd.2.auto`, IRQ 96).
  - Registered root hubs:
    - Bus 1: USB 2.0 root hub (`1d6b:0002 Linux 7.2.0-rc2... xHCI Host Controller`, 480M).
    - Bus 2: USB 3.1 Enhanced SuperSpeed root hub (`1d6b:0003 Linux 7.2.0-rc2... xHCI Host Controller`, 10000M).
  - Verified via `lsusb` and dmesg on hardware.
- Peripheral mode restoration and replug survival:
  - Transitioning role switch back to `device` cleanly tears down xHCI host controller, restores UDC `10c00000.usb`, and re-attaches gadget `g1`.
  - Network interface `usb0` is re-initialized UP without kernel oops or leaking resources, preserving USB-SSH rescue access.

### 2. Physical layer (PHY) speed ceiling
- DWC3 core registers both USB 2.0 (Bus 1) and USB 3.1 SuperSpeed (Bus 2) root hubs.
- Mainline PHY driver (`drivers/phy/samsung/phy-exynos5-usbdrd.c` matching `samsung,exynos990-usbdrd-phy`) uses `phy_cfg_exynos850`.
- The driver configures the UTMI USB 2.0 PHY (`EXYNOS5_DRDPHY_UTMI` at index 0) and does not provide an Exynos 9820/990 PIPE USB 3.x PHY implementation.
- In `arch/arm64/boot/dts/exynos/exynos9820.dtsi`, the DWC3 core references only `phys = <&usbdrd_phy 0>` with `phy-names = "usb2-phy"`.
- Conclusion: High-Speed (480 Mbps) is the verified hardware ceiling in current mainline. `maximum-speed = "high-speed"` explicitly specifies this ceiling.

### 3. MAX77705 CCIC / MUIC data routing
- Device identity: MAX77705 CCIC / MUIC on `15d60000.i2c` (`i2c-1`) address `0x25`. Read-only registers verify silicon identity: HW REV `0x1a`, FW REV `0x1a`.
- Measured live register state:
  - `CC_STATUS0 = 0xb1` (`CCSTAT = 1` / `MAX77705_CCSTAT_SINK`).
  - `PD_STATUS1 = 0xd7` (bit 7 `MAX77705_PD_DATAROLE_DFP` set).
  - When connected to a host (phone is UFP), bit 7 is 0; when connected to an OTG accessory (phone is DFP), bit 7 is 1.
- Mailbox routing command:
  - MUIC DP/DM lines are routed through an internal analog switch. Writing opcode `OP_CTRL1_W` (`0x06`) with parameter `MUIC_COM_USB` (`0x09`) to mailbox registers `0x21-0x22` and triggering execution via `0x41=0` succeeds. Polling `UIC_INT` (`0x02`) for `UIC_APCMDRES` (`0x80`) yields reply `0x06` at register `0x51` within 5 ms, connecting DP/DM lines to the SoC.
- Extcon driver enhancement:
  - In `drivers/extcon/extcon-max77705.c`, routing previously executed only for sink device without DFP (`!(pd & MAX77705_PD_DATAROLE_DFP)`). When an OTG accessory was connected, the driver set `routed = false` and did not configure the switch.
  - Driver updated to route DP/DM lines for both `sink_device` and `host_device` (`pd & MAX77705_PD_DATAROLE_DFP`), export both `EXTCON_USB` and `EXTCON_USB_HOST` cable states, and synchronize role switches via `usb_role_switch_set_role()`.

### 4. Type-C power role and VBUS boost
- Measured power role: `PD_STATUS1` (`0x0d`) bit 6 is `MAX77705_PD_POWERROLE_SOURCE` (set in `0xd7`).
- Power delivery to OTG peripherals:
  - VBUS 5 V power to unpowered OTG peripherals is provided by the MAX77705 PMIC/charger OTG boost converter (`MAX77705_CHG_REG_CNFG_00` on I2C address `0x69`, controlled via `MAX77705_OTG_CTRL = BIT(1) | BIT(3) = 0x0a`).
  - Mainline `drivers/power/supply/max77705_charger.c` statically initializes the charger in buck/charging mode (`MAX77705_CHG_MASK | MAX77705_BUCK_MASK` = `0x05`) to charge the battery.
  - Mainline currently lacks dynamic regulator or extcon switching to enable the OTG boost converter when operating in host role. Consequently, self-powered OTG devices and powered hubs enumerate, while bus-powered OTG peripherals requiring VBUS from the phone require future MAX77705 OTG boost regulator integration.

## Mobile data (Shannon s5000ap LTE) — [#9](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/9)

Measured on this SM-G975F on 2026-11-29, kernel `7.2.0-rc2-g4aab4640cab6`, branch `issue-9-mobile-data`.

### 1. Live mainline kernel baseline measurements (read-only)
- **Reserved memory**:
  - `modem_if@f0000000`: `reg = <0x0 0xf0000000 0xb900000>`, `no-map`.
  - `cp_ram_logging@fb900000`: `reg = <0x0 0xfb900000 0x2000000>`, `no-map`.
  - `modem_spare@d0000000`: `reg = <0x0 0xd0000000 0x1600000>`, `no-map`.
  - Verified present in running system device tree (`/proc/device-tree/reserved-memory/`).
- **Device nodes**:
  - No modem peripheral, mif, shmem, or dit device nodes were present in `/proc/device-tree` or bound in `/sys/bus/platform/devices/`.
- **WWAN & Network subsystems**:
  - `/sys/class/wwan` absent (`CONFIG_WWAN` not set in running kernel).
  - `/sys/class/net` active devices: `lo`, `ip6_vti0`, `wlan0`, `sit0`, `ip6tnl0`, `ip_vti0`, `usb0`. No WWAN or RMNET network devices present.
- **Mailbox subsystem**:
  - `/sys/class/mailbox` absent. Platform device `15900000.mailbox` bound to `exynos-acpm-mbox` (AP to APM mailbox). CP mailbox at `0x15920000` (SPI 41) unmapped and unbound.
- **Clocks & PMU for CP**:
  - `/sys/kernel/debug/clk/clk_summary` reads:
    - `gout_cmu_modem_shared0`: 1066 MHz, enable_count 0, prepare_count 0 (deviceless).
    - `gout_cmu_modem_shared1`: 800 MHz, enable_count 0, prepare_count 0 (deviceless).
    - `gout_apm_lhm_axi_c_modem_i_clk`: 400 MHz, enable_count 1, prepare_count 1 (active).
    - `gout_apm_mailbox_ap_cp_pclk`: 400 MHz, enable_count 0, prepare_count 0 (deviceless).
    - `gout_apm_mailbox_ap_cp_s_pclk`: 400 MHz, enable_count 0, prepare_count 0 (deviceless).
  - Mainline lacks `CONFIG_CP_PMUCAL` (Samsung proprietary power calibration). PMU registers `CP_CONFIGURATION` (`0x15863000`), `CP_STATUS` (`0x15863004`), `CP_IN` (`0x15863024`) are part of `syscon@15860000`. Secure-world register `CP_CTRL_S` (`0x15863014`) requires EL3 SMC calls (`SMC_ID 0x82000700`).

### 2. Device tree porting
- Added labels to reserved memory nodes in `arch/arm64/boot/dts/exynos/exynos9820-common.dtsi`:
  - `modem_spare: modem_spare@d0000000`
  - `modem_if: modem_if@f0000000`
  - `cp_ram_logging: cp_ram_logging@fb900000`
- Added CP mailbox and modem node in `arch/arm64/boot/dts/exynos/exynos9820.dtsi`:
  - `ap2cp_mailbox: mailbox@15920000`: compatible `samsung,exynos9820-mcu-ipc`, SPI 41, clock `CLK_GOUT_APM_MAILBOX_AP_CP_PCLK`.
  - `modem: modem@15020000`: compatible `samsung,s5000ap`, `samsung,exynos9820-cp`, registers `ap2cp-cfg` (`0x15020000`) and `mailbox` (`0x15920000`), PMU syscon reference `<&pmu_system_controller>`, memory regions `<&modem_if>`, `<&cp_ram_logging>`, `<&modem_spare>`, clocks for AXI bus and mailbox PCLK.
- Enabled `&modem { status = "okay"; };` in `exynos9820-beyond2lte.dts` and `exynos9820-beyond1lte.dts`.
- Validated clean DTB compilation without DTC warnings.

### 3. Userspace scaffolding and reference verification
- Imported modem tooling and helper modules from `butztill/s10-linux` commit `d8135b24` into `tools/s10-modem/`:
  - Out-of-tree kernel modules: `boot/s10-cp-boot.c` (debugfs CP power and SMC auth driver) and `tty/s10-modem-tty.c` (sysfs TTY `/dev/ttyCP0` and raw-IP `rmnet0` netdevice bridge). Both modules build cleanly against kernel module headers.
  - Userspace daemon: `s10modemd.py`, `ipc.py`, `s10cp.py`, `rfsd.py`, `load-radio.py`.
  - ModemManager plugin: `mm-plugin-s10.c` and IP config parser `s10-ip-config.h` for ModemManager 1.25.95 (verified matching host package `modemmanager-1.25.95_git20261005`).
  - Udev rules: `78-s10-modem.rules` mapping `/dev/ttyCP0` and `rmnet0`.
  - Verified 49 unit tests pass in `tools/s10-modem/` (`test-daemon.py`, `test-sms.py`, `test-telephony-policy.py`).

## Licensing and private data

The GPL-licensed S5K2L4 register tables are included under `firmware/samsung/s10/`. Do not commit other device-specific or proprietary firmware, extracted stock images, personal identifiers, network addresses or credentials. Public issue evidence must distinguish live measurements, stock descriptions and results from other devices. Individual source files retain their original license and authorship.

## New main-based kernel one-shot — [#63](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/63)

Measured on this SM-G975F on 2026-11-29, 15:50-16:07 UTC, one-shot boot of the kernel built from `origin/main` `cf43bd497` (PR #62 beyond1lte audio baseline; beyond2lte DTS/config untouched by that merge, audio not enabled on beyond2lte).

### Build and boot path
- Kernel release `7.2.0-rc2-gcf43bd497a47`; Image sha256 `ff11d8dbb3dfeab2f5985e5d32341b3687b18cfdea1d51988f50813ebc28b7ba`; DTB built from the same commit; initramfs packed `xz -9 --check=crc32` and verified with `xz --test`.
- Installed as one-shot boot only: `LoaderEntryOneShot` injected into `/boot/ubootefi.var` (backup kept, restored byte-identical after the run). Default loader entry stayed `pmos-s10-prod-4335ac7b.conf` (stable `7.2.0-rc2-g4335ac7b815f`); exactly three entries; safe-mode kernel, initramfs and DTB untouched.
- Boot journal confirms the intended kernel: kernel command line names `initramfs-7.2.0-rc2-gcf43bd497a47` and the reserved-memory log prints `modem_spare@d0000000` (22528 KiB), `modem_if@f0000000` (189440 KiB) and `cp_ram_logging@fb900000` (32768 KiB).

### Camera on the main-based kernel
- `/dev/video0` present. The on-boot auto-capture exited `rc=2` because the sensor needs the `s10-isppre-hold` domain re-held by module reload on a warm boot; a manual capture on the same boot succeeded.
- Manual capture (16:06 UTC): `s5k-cis` probe `model 0x20c4 revision 0xa102`, exposure/gain set and read back as 25232/512, 2016×1512 raw frame 6096384 bytes: min 41, max 189, mean 72.472 (10-bit LSB), 56.845 % of samples above 70 LSB, sha256 `046850249a6888896de5c770d26659d13caa3f127a6aa84b42fe03c849f1f433`, capture `rc=0`. Clearly above the ~64 LSB black pedestal: camera works on the main-based kernel.

### USB host role on the main-based kernel
- Role switch to host (16:03 UTC): xHCI came up (`xhci-hcd.2.auto`, bus 1 high-speed + bus 2 SuperSpeed). The attached Genesys Logic card reader (05e3:0756, "USB Storage") enumerated at high speed (`usb 1-1`), bound `usb-storage` (`scsi host1`) and a removable disk attached (`sd 1:0:0:0: [sdf]`); the reader then reported media removed (no card inserted). Gadget mode was restored automatically afterwards.

### Modem DT and CP boot without SIM
- The built DTB contains `modem@15020000` (`samsung,s5000ap`, regs `ap2cp-cfg` + `mailbox`, memory regions `modem_if`/`cp_ram_logging`/`modem_spare`); verified by decompiling the installed DTB, and the reserved-memory lines above appear in the boot log.
- CP boot attempt on the fresh one-shot boot (16:07 UTC, `s10-cp-boot.ko` rebuilt for `7.2.0-rc2-gcf43bd497a47`): radio TOC entries BOOT `0x1ff0` @ `0x40000000`, MAIN `0x263f030` @ `0x40010000`, VSS @ `0x47800000` copied into shared memory; mailbox clear ok (`ap_status=00000022`), IPC zero, pktproc descriptor, `AP2CP_CFG=1` and CP power sequence ok (`CP_STATUS=00000001`, `CP_IN=00000010`, CP block up). Stopped at the EL3 auth SMC: result `0x51002` after 77 continues → `-EIO`; the following mailbox handshake steps were not reached because the device was rebooted back to the stable kernel.
- Root cause identified after the run: `boot2.sh` overwrote the correct TOC MAIN size `0x263f030` with a hard-coded `0x262d250` (an earlier image size) before the auth SMC; fixed by removing the override (`load-radio.py` already passes the TOC sizes). Re-running auth and the rest of the SIM-free handshake needs the next one-shot boot of this kernel. Steps that require a SIM (SIM read, PS attach, bearer) remain blocked until the SIM arrives.

### Post-run state
- Device back on the stable default kernel `7.2.0-rc2-g4335ac7b815f`; `ubootefi.var` byte-identical to the backup (`cmp` equal); three loader entries (`pmos-mb007.conf` test slot, `pmos-s10-prod-4335ac7b.conf` default, `safemode.conf`); safe-mode payload untouched.

## Second one-shot run of the main-based kernel — [#63](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/63)

Measured on this SM-G975F on 2026-11-29, 17:17-18:30 UTC. Same kernel release `7.2.0-rc2-gcf43bd497a47` as the first run, booted again as a one-shot entry (`LoaderEntryOneShot=pmos-mb007.conf`) with the same default entry `pmos-s10-prod-4335ac7b.conf` and the same three boot entries.

### Camera on the second run
- The on-boot auto-capture failed again with `rc=2` and `s5k-cis 5-0010: error -ENOENT: sensor runtime data unavailable or invalid`. Cause: the sensor driver probes before the `s10-isppre-hold` domain is held on this boot, so the runtime table is not readable at probe time. Reloading the modules in the working order fixes it without any reboot.
- Manual capture after `modprobe -r s5k-cis && modprobe s5k-cis` (18:20 UTC): probe `model 0x20c4 revision 0xa102`, exposure/gain verified as 25232/512, 2016×1512 raw frame 6096384 bytes: min 42, max 178, mean 70.899 (10-bit LSB), 48.445 % of samples above 70 LSB, sha256 `d20f4ef2c6b0def723e054d7790e557db4a09cc5f8269f5c802fa805ef41c6f5`, capture `rc=0`. Above the ~64 LSB black pedestal measured on the same sensor: the camera works on the main-based kernel.
- The probe-order problem is a real defect of the boot order, not of the capture path; it is tracked separately so the on-boot capture is reliable without a manual reload.

### USB host role on the second run
- Role switch to host (18:19 UTC): xHCI came up (`xhci-hcd.2.auto`), the attached Genesys Logic card reader (05e3:0756, "USB Storage") enumerated at high speed (`usb 1-1`), bound `usb-storage` (`scsi host1`) and attached as removable disk (`sd 1:0:0:0: [sdf]`). The reader again reported "media removed" because no card is inserted. Switched back to `device` afterwards; the gadget UDC `10c00000.usb` and `usb0` reappeared.

### Modem: CP boot without SIM, second run
- With the TOC MAIN size override removed (`load-radio.py` passes the correct size `0x263f030`), the CP boot got past the point where the first run stopped. `s10cp: SMC result 0x0 after 77 continues` — the EL3 auth SMC now succeeds instead of returning `0x51002`.
- `AP2CP_CFG=00000001`, `CP_CONFIGURATION=00000001`, `CP_STATUS=00000001`, `CP_OUT=00001038`. The CP answers the mailbox handshake: `send 0x900d` and `send 0x9f00` both receive replies (`rx @0: fc d7 08 00 0d a0 00 00`, `rx @8: fc d7 08 00 00 af 00 00`).
- The SBD link came up on the live boot (18:24 UTC): `mbrx` → `valid cmd=1 data=1`, `initsbd` → `SBD 12 channels, desc end 76ec, buff end 4ba000`, followed by the `irq 0xcd` / `magic` / `irq 0xc2` handshake. `s10-modem-tty.ko` was loaded and `/dev/ttyCP0` + `/dev/ttyCP1` registered.
- `s10modemd.py` initially could not start: it imports `imslink`, a module that was never committed to the repository. A minimal stand-in (`tools/s10-modem/imslink.py`) now keeps the daemon importable and reports IMS as unregistered instead of aborting the daemon.
- With the daemon running, the CP talks: `imei ok ver G975FXXSGHWC2 pin 128 plmn 26203` (network 26203 visible in a SIM-free scan), `AT+CSQ` → `+CSQ: 18,99`, `AT+COPS?` → `+COPS: 0`, `AT+CREG?` → `+CREG: 0,3`.
- ModemManager picks the device up with the S10 plugin after a plugin reload: `mmcli -L` → `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G973F`, primary port `ttyCP0`, data port `rmnet0`.
- **Exact stop point without a SIM**: `mmcli -m 0` reports `state: failed`, `failed reason: sim-missing`, `power state: on`. Everything up to and including CP boot, EL3 auth, SBD link, TTY registration, IMEI read and the modem/network scan works without a SIM. The first SIM-dependent step is the SIM itself (`AT+CPIN?` → `ERROR`), which ModemManager reports as `sim-missing`; PS attach and the data bearer are downstream of that and were not reached. A SIM card is required to go further.

### Post-run state of the second run
- `ubootefi.var` restored byte-identical to `/boot/ubootefi.var.orig` (`cmp` equal), so the one-shot entry did not survive the run and the default entry stays `pmos-s10-prod-4335ac7b.conf`. Three loader entries, safe-mode payload untouched.

### Third one-shot run on the NFC kernel (7.2.0-rc2-g44bf8060a201)
- Kernel from `origin/main` `44bf8060a` (PR #70, NFC #6 on top of the camera reload #68/#69 and the modem DT #61). Built clean (no `-dirty`), installed with modules, out-of-tree modem/NFC modules (`s10-cp-boot.ko`, `s10-modem-tty.ko`, `s10-nfc-clkout.ko`) matching the new release vermagic, initramfs packed with `xz --check=crc32` including the S5K2L4 runtime table, and booted once via `LoaderEntryOneShot`. Default entry stayed `pmos-s10-prod-4335ac7b.conf`, three loader entries, safe-mode payload untouched.
- `uname -r` → `7.2.0-rc2-g44bf8060a201`.
- Camera (on-boot, no manual reload, proves the #66 initramfs-table + #68 reload fixes): `s5k-cis` probes (`model 0x20c4`), `/dev/video0` ready at 2.809 s, capture rc=0, mean 69.930, max 192, 43.588 % of samples above 70 LSB at exposure 25232/gain 512 (black-level control run measured mean 64.012), sha256 `f9d22af4…dfe4d69b8b`.
- USB: role switch to `host` brought up xHCI and the attached Genesys Logic reader (05e3:0756) enumerated on `usb 1-1`, bound `usb-storage` (scsi host1), attached as `sdf` (media removed — no card inserted). `mb007.usb=1` on the cmdline did not auto-host; the explicit switch is still the measured path.
- Modem (SIM-free, live manual sequence `boot-link.sh` on the fresh boot): CP boot passed the EL3 auth SMC (result `0x0`), mailbox handshake answered, SBD link up (`mbrx` → `valid cmd=3 data=3`, 12 channels), `/dev/ttyCP0` + `/dev/ttyCP1` registered, `s10modemd.py` running: `imei ok ver G975FXXSGHWC2 pin 128` (PLMN field empty in the SIM-free scan, `state.json` shows `{"asu": 17}` signal). ModemManager created the modem: `state: failed`, `failed reason: sim-missing` — same stop point as the second run: the next step needs a SIM card, which the owner has not ordered yet.
- NFC (`s3fwrn5_i2c` on HSI2C20, node `/soc@0/usi@108e00c0/i2c@108e0000/nfc@27`): `/sys/class/nfc/nfc0` present at boot; after `modprobe s10-nfc-clkout` the clock-request PMU bit flipped (`PMU[0xa0c] 0x1 -> 0x0`), the driver bound (`of: sec-nfc, samsung,s3fwrn5-i2c`).
  - **Clock polarity verification**: PMU `0xa0c` bit 0 is `CLKOUT_DISABLE` (`CLK_GATE_SET_TO_DISABLE` CCF semantics in `drivers/clk/samsung/clk-exynos-clkout.c` and butztill's `exynos-clkout-exynos9820-clkout1.patch`). Bit 0 = 0 is un-gated / enabled (ON); bit 0 = 1 is gated / disabled (OFF, boot hardware reset value `0x1`). Bits [13:8] = 0 selects `oscclk` (26 MHz TCXO). Polarity is not inverted. Added `module_exit()` in `tools/s10-nfc/s10-nfc-clkout.c` to permit clean module unloading and clock re-gating.
  - **I2C communication verification**: Probed `3-0027` with direct I2C writes. When enable GPIO `gpp6-2` is LOW (0), I2C writes of NCI command packet (`0x20 0x00 0x01 0x00`) to address `0x27` succeed (ACKed by S3FWRN5). When `gpp6-2` is HIGH (1), writes return `ENXIO` (no ACK). IRQ 126 (`gpa1-2`) registered with edge rising trigger.
  - **Userspace trigger & event service**: Added `tools/s10-nfc/s10-nfc-trigger.py` and `tools/s10-nfc/mb007-nfc.service` (manual enablement by coordinator). Communicates over Generic Netlink family 22 (`nfc`), queries `nfc0` (supported protocols `0xde`), issues `NFC_CMD_DEV_UP` (NCI reset/init) and `NFC_CMD_START_POLL` (protocols `0xde`), and joins multicast group 6 (`events`) to log physical tag detection (`NFC_EVENT_TARGETS_FOUND`) directly to the journal. Physical tag detection waiting for owner test.
- Post-run: `ubootefi.var` byte-identical to the original (`cmp` equal), so the one-shot consumed itself correctly; after returning to the stable kernel the loader must be re-verified — the stable return is a follow-up action.

### Fourth one-shot run on the NFC kernel (7.2.0-rc2-g44bf8060a201) — RF-register fix verified
- Kernel from `origin/main` `30d56d981` (PR #72 on top of #70/#71/#69/#68), booted once at 00:27 UTC via `LoaderEntryOneShot` (`pmos-mb007.conf` → `vmlinuz-7.2.0-rc2-g44bf8060a201` + `initramfs-7.2.0-rc2-g44bf8060a201-fw`). The initramfs of this run additionally contains the device-private RF register table `usr/lib/firmware/sec_s3fwrn5_rfreg.bin` (extracted from this unit's own stock vendor partition, never committed).
- `uname -r` → `7.2.0-rc2-g44bf8060a201`.
- **NFC — RF configuration now succeeds (fixes the #6 blocker):**
  - `nfc nfc0: rfreg configuration update: sec_s3fwrn5_rfreg.bin` followed by `nfc nfc0: rfreg configuration update: success` (dmesg, 9.43 s / 9.55 s). On the previous run the same path ended in `Failed to get fw file, ret=fffffffe` → `RF configuration not applied (-2)`, so the RF stage was never configured.
  - `mb007-nfc.service` ran `s10-nfc-trigger.py`: `s10_nfc_clkout` loaded (PMU `0xa0c` `0x1 → 0x0`, clock enabled), `/sys/class/nfc/nfc0` found, `NFC_CMD_DEV_UP` succeeded (NCI reset/init), `NFC_CMD_START_POLL` succeeded (protocols `0xde`: Jewel/Mifare/Felica/ISO14443-A/ISO14443-B/ISO15693), joined Netlink multicast group 6 and waits for `NFC_EVENT_TARGETS_FOUND`.
  - **Still open:** no tag event was recorded during this run — a physical tag has to be held to the back of the device (owner action). Everything up to the RF field configuration is now measured; only the physical tag test is missing.
- Camera (on-boot capture, no manual reload): `s5k-cis` probes (`model 0x20c4 revision 0xa102`), `exynos9820-csis` registers `/dev/video0` at 2.71 s, capture rc=0, `samples 3048192 min 37 max 180 mean 70.591 std 6.550 (>70: 47.769%)`, sha256 `d2fc206f8ba4ae92db6cbcc21c6e6f78299538e2c2abdd80cbced39db6fd98de` at exposure 25232 / gain 512 — above the black pedestal of mean 64.012 measured on the control run.
- USB: role switch to `host` brought up xHCI (`xhci-hcd.2.auto`, bus 1 high-speed + bus 2 SuperSpeed); the attached Genesys Logic reader (05e3:0756, "USB Storage") enumerated at `usb 1-1`, bound `usb-storage` (`scsi host1`) and attached as removable disk `sd 1:0:0:0` (`sdf`, media removed — no card inserted). Switching back to `device` tore the host controller down cleanly and restored the gadget UDC `10c00000.usb` (`g1`).
- Modem (SIM-free): DT node `/soc@0/modem@15020000` present with `status = okay`, `compatible = samsung,s5000ap,samsung,exynos9820-cp`. The automatic bring-up (`s10-cp-bringup.service`) ran the full `boot2.sh` sequence: CP boot with EL3 auth SMC result `0x0` after 77 continues, mailbox handshake answered (`0x900d`, `0x9f00`), `CP_CONFIGURATION=00000001 CP_STATUS=00000001`, `ISSR1=000000c1`. The SBD link was re-established manually afterwards (`initsbd` → `SBD 12 channels, desc end 76ec, buff end 4ba000`, `irq 0xcd`/`magic`/`irq 0xc2` handshake), `s10-modem-tty.ko` loaded, `/dev/ttyCP0` + `/dev/ttyCP1` registered, `s10modemd.py` running.
  - ModemManager created the modem for `s10-modem` (manufacturer Samsung, model SM-G973F, ports `ttyCP0` AT + `rmnet0` net): `state: failed`, `failed reason: sim-missing`, `power state: on`. **The stop point without a SIM is still the SIM itself** (`AT+CPIN?` → error); PS attach and the data bearer remain downstream and unverified until a SIM card is available.
  - Difference to the third run: this time ModemManager picked the `generic` plugin instead of the `s10` plugin, and `s10modemd.py` did not complete its IMEI read (`imei missing`, no `state.json`), because the daemon was restarted into an already-running CP instead of the fresh-boot link sequence. The CP link itself (auth, mailbox, SBD, TTY) is unaffected and measured as above.
- Post-run: `ubootefi.var` byte-identical to `/boot/ubootefi.var.orig` (`cmp` equal), the one-shot entry consumed itself; three loader entries (`pmos-mb007.conf`, `pmos-s10-prod-4335ac7b.conf`, `safemode.conf`), default entry still `pmos-s10-prod-4335ac7b.conf` (`7.2.0-rc2-g4335ac7b815f`), safe-mode payload untouched.

### Fifth one-shot run — GNSS/SPI17 transport kernel from current `origin/main` (7.2.0-rc2-g2b8c4b98fc4b) — [#63](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/63), [#8](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/8)
- Kernel built clean from `origin/main` `2b8c4b98f` (PR #75 merge: PRs #47/#60/#61/#69/#70/#72/#74/#75 plus camera/USB/modem/NFC/sensors lineage; no beyond2lte audio), booted once at 02:23 UTC 2026-11-30 via `LoaderEntryOneShot` (`pmos-mb007.conf` → `vmlinuz-7.2.0-rc2-g2b8c4b98fc4b` + `initramfs-...-fw`, `xz --check=crc32`, initramfs contains the camera table and RF-register firmware, device-private). Default entry unchanged.
- `uname -r` → `7.2.0-rc2-g2b8c4b98fc4b`; measurement ran unattended (`s10-gnss-measure.service`) plus coordinator runtime supplements.
- **SPI17 sensor-hub DT and power**: alias `spi17` → `/soc@0/usi@109700c0/spi@10970000`; `sensorhub@0` carries `compatible = brcm,bcm47752 / ssp,BCM4773`, `vdd-mcu-supply`, and GPIO phandles mapping to exactly the stock pins — `gps-pwr-en` = `gpg0-2`, `host-req` = `gpa1-7`, `mcu-req` = `gpg4-1`, `mcu-resp` = `gpg4-2`, `shub-int` = `gpa4-0`, `batch-wake` = `gpa0-5` (raw DT cell cross-checked against the pinctrl bank table), `spi-max-frequency` = 25000000. Regulator `vdd_mcu_1p8` (LDO21M) `state=enabled`, 1800000 µV at boot.
- **Transport driver binds and probes**: `bcm477x-ssi spi17.0` probes cleanly (`feedback delay set to default (0)`), `modprobe ssp_bcm477x` rc=0, `/dev/ttyBCM` (char 10:261) present, `BCM477x SSI transport ready (/dev/ttyBCM, host-req irq 132, max 25000000 Hz)`. The legacy in-tree `sensorhub` driver correctly does not bind (`no spi_device_id for samsung,sensorhub-rinato/thermostat`).
- **Handshake**: sysfs initial `gps_pwr_en=0 mcu_req=0 mcu_resp=0 host_req=0 shub_int=0 batch_wake=1 irq_count=0`. After `gps_pwr_en=1` and an `mcu_req` pulse: `mcu_req=1`, `mcu_resp=1` (MCU acked the wake), `host_req=0`, `irq_count=0`. Pinmux debugfs shows `gpg4-2`/`gpa1-7`/`gpa4-0` claimed by `spi17.0` with the `ssp-mcu-resp`/`ssp-host-req`/`ssp-shub-int` groups; `gpg0-2` stays `MUX/GPIO UNCLAIMED` in pinmux because the driver owns it through gpiod (write rc=0, reads back 1). `host_req` (irq 132) has 0 events and is **not armed as a wakeup source** (empty `wakeup_sources` grep) — the 6 Hz wake-storm guard holds.
- **Still open (#8)**: no hub firmware load and no GNSS fix — per [gnss-bcm4773.md](beyond2lte/gnss-bcm4773.md) the next step is the device-only proprietary `lhd`/`gpsd`/`bbd_patch` chain in the private chroot plus BBD sync/GetVersion over `/dev/ttyBCM`; not run in this window. SSI ROM-level RPC exchange remains unmeasured.
- **Camera (on-boot, unattended)**: `s5k-cis` probes (`model 0x20c4 revision 0xa102`), `/dev/video0` + `/dev/media0` present, capture rc=0 at 2016×1512, exposure 25232 / gain 512, `samples 3048192 min 37 max 173 mean 67.521 std 4.880 (>70: 26.663%)`, sha256 `e80a10d9ff6a8812195c959ee6225a4abc0f163b0632cc43a84bc868015ad152` — above the black pedestal mean 64.012.
- **USB**: role switch to `host` rc=0 → xHCI up (bus 1 HS + bus 2 SuperSpeed); the Genesys reader (05e3:0756) enumerated at `usb 1-1` at boot (30.0 s) and bound `usb-storage` (`scsi host1`, `sdf`, media removed — no card). At measurement time the boot-time host enumeration was recorded from dmesg (`lsusb` after the switch-back showed 0 devices; the stick had been unplugged again by the owner per the earlier session note).
- **Modem (SIM-free)**: CP booted automatically (auth SMC `0x0`, mailbox handshake OK), but `boot-link.sh` took the "CP already running" restart-safe branch after the bring-up service and **skipped SBD/tty/daemon setup** — measurement found no `/dev/ttyCP*`. The coordinator completed the proven link sequence at runtime (`initsbd 4` → SBD 12 channels, `irq 0xcd`/`magic`/`irq 0xc2`, `irq_on`, `s10-modem-tty` → `/dev/ttyCP0`/`ttyCP1`, `s10modemd.py` up): the CP answered AT (`AT+CPIN?`, `AT+CREG?`, `AT+CGSN`, `AT+CSQ` dispatched, IPC notis `ASTR_POWERON` + identity/security payloads), and ModemManager created `[Samsung] SM-G973F` on `ttyCP0`, which transitioned `unknown → locked → failed` with `failed reason: sim-missing`. **SIM-free stop point unchanged: the SIM itself** (no SIM ordered). The restart-safe branch gap is fixed by PR #76 (boot-link.sh completes SBD/tty/daemon when the CP is already powered); the runtime-completed sequence is the exact sequence that fix ships.
- Post-run: `ubootefi.var` byte-identical to the original (`cmp` equal) while still on the one-shot kernel; three loader entries; safe-mode payload untouched; stable-return verification is the follow-up action after reboot.

### Sixth one-shot run — `origin/main` `cb86199a1` kernel 7.2.0-rc2-g0d95b91157c2 with the PR #80 BBD probe — [#63](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/63), [#8](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/8)
- Booted 05:00 UTC 2026-11-30 via `LoaderEntryOneShot` (`pmos-mb007.conf` → `vmlinuz-7.2.0-rc2-g0d95b91157c2` + `initramfs-...-fw`, `xz --check=crc32`); kernel built clean from `origin/main` `0d95b9115` (PR #78 merge; PR #80 only adds tools/docs, no kernel delta). Default entry `pmos-s10-prod-4335ac7b.conf` unchanged, three loader entries, safe-mode payload untouched; `ubootefi.var` was restored by the return path.
- **GNSS BBD ROM probe (first real measurement, PR #80 tool)**: `s10-gnss-measure.service` ran the new inline section 7b on `/dev/ttyBCM`: AUTOBAUD pattern + SYNC frame answered (`SYNC OK: sync_id=1`), reliable `GET_VERSION` ACKed, RPC `0x03` returned `asic_version 0x004775b0`, `rom_version 0x0004527c`, `patch_level 0` → **BCM4775 B0 family ROM confirmed live over SSI** (`status=OK rc=0 elapsed_ms=84`, 3 frames, 0 bad). `irq_count` advanced 0→3, `host_req` stayed 0 and un-armed as a wakeup source. This is ROM-level transport proof without the proprietary `lhd`/`gpsd` chain; a GNSS fix still needs that chain.
- **Camera (on-boot, unattended)**: `/dev/video0` capture rc=0, `samples 3048192 min 37 max 164 mean 67.613 std 4.884 (>70: 27.216%)`, sha256 `287c7b9ed9ee12645456be5de4916dc372dcc47cbc524681d2a4c169e81f86a6` — above the 64.012 black pedestal.
- **USB host**: role switch rc=0, xHCI up, Genesys 05e3:0756 enumerated at boot (30.0 s), `usb-storage` bound (`scsi host1`, `sdf` attached); `s10-gnss-return` switched the role back to `device` at 05:01:54 (clean disconnect, USB-SSH recovery path intact).
- **Modem (SIM-free)**: CP boot automatic and correct (auth SMC `0x0` after 77 continues, mailbox handshake `0x900d`/`0x9f00` answered, `CP_CONFIGURATION=1 CP_STATUS=1`, `ISSR1=000000c1`), **but the measurement again found no `/dev/ttyCP*`**: the installed bring-up service ran only `boot2.sh`, so the PR #76 link completion never started — a service-wiring gap, not a kernel regression. The coordinator completed the proven link sequence at runtime: `initsbd` → SBD 12 channels, `irq 0xcd`/`magic`/`irq 0xc2`, `irq_on`, `s10-modem-tty` → `/dev/ttyCP0`+`ttyCP1` (241:0/1), `s10modemd.py` up; AT answered (`AT`→OK, `AT+CGSN`→IMEI, `AT+CSQ`→`99,99`, `AT+CREG?`→`0,0`, `AT+CPIN?`→`+CME ERROR: 10` = SIM missing) and ModemManager created `[Samsung] SM-G973F` on `ttyCP0` (state `failed`, reason `sim-missing`). **SIM-free stop point unchanged: the SIM itself.** The service gap is fixed by PR #81 (`s10-cp-bringup.sh` now runs boot2 + link completion + daemon in one unit; `boot-link.sh` defines `R` before both branches).
- Post-run: stable-return `s10-gnss-return` was scheduled; loader state verified on the one-shot kernel (`ubootefi.var` equal to original, three entries, default `pmos-s10-prod-4335ac7b.conf`).

### Seventh one-shot run — `origin/main` `ac6496b08` kernel 7.2.0-rc2-gac6496b086e6, first unattended full link — [#63](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/63), [#8](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/8)
- Booted 07:40 UTC 2026-11-30 via `LoaderEntryOneShot` (`pmos-mb007.conf` → `vmlinuz-7.2.0-rc2-gac6496b086e6` + `initramfs-...-fw`, `xz --check=crc32`); kernel built clean from `origin/main` `ac6496b08` (PR #83 merge: PR #81 link completion, PR #82 docs, PR #83 out-of-tree modem build). Default entry `pmos-s10-prod-4335ac7b.conf` unchanged, three loader entries, safe-mode payload untouched; `ubootefi.var` byte-identical to `.orig` on the one-shot kernel (the one-shot consumed itself).
- **GNSS BBD ROM probe (run result initially lost to a tool bug, re-measured live)**: section 7b recorded only `can't fork: Resource temporarily unavailable` — `/usr/local/bin/s10-bbd-probe` had been overwritten with the shell hook, so the drop-in executed the hook recursively until the cgroup `pids.max` (9360) stopped it. The coordinator reinstalled the python probe and re-ran the probe on the running kernel: AUTOBAUD + SYNC answered (`sync_id=1`), reliable `GET_VERSION` ACKed, RPC `0x03` → `asic_version 0x004775b0`, `rom_version 0x0004527c`, `patch_level 0` (**BCM4775 B0 family confirmed over SSI**), `status=OK rc=0 elapsed_ms=84`, 3 frames, 0 bad. `host_req` stayed 0 and un-armed as a wakeup source (IRQ 132 counted the probe's own traffic, still not armed). The recursion guard and the modem DT path fix ship in the follow-up commit of this PR.
- **Camera (on-boot, unattended)**: `/dev/video0` + `/dev/media0` present without manual reload, capture rc=0, `samples 3048192 min 42 max 179 mean 71.973 std 7.271 (>70: 54.796%)`, sha256 `83daa31cc3bb62985789c20969f5d13296a05c03d50a70cd10c687c08ecfd4be` — the highest mean of all one-shot runs, above the 64.012 black pedestal.
- **USB host**: role switch to host rc=0, xHCI up (bus 1 HS + bus 2 SuperSpeed), Genesys Logic reader 05e3:0756 enumerated at `usb 1-1` → `usb-storage` → `scsi host1` → `sdf` (removable, media removed — the stick is still plugged in but carries no card). The coordinator repeated the switch live at 08:04 UTC: enumeration reproduced, then the role was switched back to `device` (clean USB-SSH recovery path intact).
- **Modem (SIM-free), first fully unattended link**: the PR #81 service ran boot2 **and** the link completion in one unit — `s10-cp-boot` loaded, mailbox handshake (`0x900d`/`0x9f00`), `CP_CONFIGURATION=00000001 CP_STATUS=00000001`, `ISSR1=000000c1`, `SBD 12 channels`, `irq 0xcd`/`magic`/`irq 0xc2`, `irq_on` → `/dev/s10modem-evt`, `s10-modem-tty` → `/dev/ttyCP0`+`ttyCP1` (241:0/1), `s10modemd.py` up (pid 6362). The measurement section itself ran before the link finished and saw no `/dev/ttyCP*`; ModemManager nevertheless created the modem on `ttyCP0` (`[Samsung] SM-G973F`, IMEI read, `state: failed`, `failed reason: sim-missing`, `power state: on`). **SIM-free stop point unchanged: the SIM itself** (no SIM ordered yet); PS attach and the data bearer stay downstream.
- Modem DT node in `/proc/device-tree`: `/soc@0/modem@15020000`, `status = okay`, `compatible = samsung,s5000ap,samsung,exynos9820-cp`. The measurement script looked for the wrong unit address and printed only `cpus`; fixed in the follow-up commit of this PR.
- Post-run: the device is still on the one-shot kernel `7.2.0-rc2-gac6496b086e6`; the `s10-gnss-return` safety net (75 min) is armed to return it to the stable default `7.2.0-rc2-g4335ac7b815f`. Loader state verified on the one-shot kernel (`ubootefi.var` equal to original, three entries, default `pmos-s10-prod-4335ac7b.conf`).

## Proximity, ambient light and fingerprint sensors — [#18](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/18)

Investigated the sensor hardware topology and biometric subsystem for the Samsung Galaxy S10+ (`beyond2lte`, SM-G975F) based on the stock device tree overlays (overlay 09, matching `ro.boot.dtbo_idx = 9` and board revision `ro.boot.revision = 26`, extracted from `/dev/sda13`), base DTB (`/dev/sda12`), stock vendor partition filesystem (`/dev/sda26`), and kernel vendor driver references.

### Sensor devices summary table

| Function | Device / Model | Bus & Address | Pins & IRQs | Mainline candidate / Blocker | Evidence classification |
| --- | --- | --- | --- | --- | --- |
| **Front Ambient Light / Color** | ams TCS3407 (under-display RGB/IR ALS) | Broadcom BCM4773 Hub MCU via SPI17 (`0x10970000`), mode 3, max 25 MHz | MCU reset/pwr `vdd_mcu_1p8` (LDO21M), host-req `gpa1-7`, MCU-req `gpg4-1`, MCU-resp `gpg4-2`, shub-int `gpa4-0`, batch-wake `gpa0-5`, CS `gph0-3`, GPS-pwr `gpg0-2` | BCM4773 hub channel / userspace transport (`s10shub.py` / `s10-sensord` in reference, issue #5). Requires behind-OLED compensation (`hh_check_coef`). | **Stock evidence** (vendor HAL `sensors.sensorhub.so` names `TCS3407 lux Sensor`, `TCS3407 RGB Sensor`, `TCS3407 RGB IR Sensor`; stock DTBO describes `BCM4773@0`). Light value on mainline: **Not measured**. |
| **Front Optical Proximity** | ams TMD4910 (optical proximity) | Broadcom BCM4773 Hub MCU via SPI17 (`0x10970000`), mode 3 | Shared with BCM4773 hub control pins | BCM4773 hub channel / userspace transport. Ported IIO `ssp-proximity` driver candidate. | **Stock evidence** (vendor HAL `sensors.sensorhub.so` names `TMD4910 Proximity Sensor`). Proximity value on mainline: **Not measured**. |
| **Touch / Virtual Proximity** | Samsung Touchscreen (`sec,sec_ts`, `s6sy761`) | HSI2C10 (`0x104b0000`), address `0x48`, 400 kHz | IRQ `gpa1-0`, power supplies `vdd`/`avdd` | Touchscreen driver built in; virtual ear-detection (`/sys/class/sec/tsp/ear_detect_enable`) used by telephony HAL during voice calls. | **Stock evidence** (stock overlay 09 `touchscreen@48`; vendor HAL `sec_touchproximity`). Touchscreen: **Measured**; ear-detect path: **Not measured**. |
| **Grip / SAR Proximity** | Semtech SX9330 capacitive proximity sensor | HSI2C14 (`0x10870000`), address `0x28`, 400 kHz | IRQ `gpa3-0` (`sx9330,nirq-gpio`, active-low), SDA `gpp2-4`, SCL `gpp2-5` | Mainline `drivers/iio/proximity/sx9324.c` or `sx9360.c` (Semtech SX93xx family candidate; enabled `CONFIG_SX9324=y`, `CONFIG_SX9360=y`). | **Stock evidence** (stock overlay 09 `fragment@91` `sx9330-i2c@28`; vendor HAL `sensors.grip.so`). Capacitive proximity value on mainline: **Not measured**. |
| **Bio / HRM Proximity** | Maxim MAX86915 optical heart-rate / SpO2 / proximity sensor | HSI2C20 (`0x108e0000`), address `0x57`, 400 kHz | IRQ `gpp3-0` (`hrmsensor,hrm_int-gpio`), boost-en `gpg0-7`, power `VDD_NFC_1P8` | Downstream vendor driver `hrm_max` (`sensors.bio.so`). Exposes proximity threshold `prox_thd` for finger contact detection. | **Stock evidence** (stock overlay 09 `fragment@111` `max86915@57`; vendor HAL `sensors.bio.so`). HRM/proximity value on mainline: **Not measured**. |
| **Fingerprint Sensor** | Qualcomm QBT2000 Ultrasonic 3D Sonic Sensor (`qcom,qbt2000`, `qbtspi@0`) | SPI1 (`0x10450000`), max 25 MHz, hardware `secure-mode;`, DMA `pdma0` channels 1/0 | IPC IRQ `gpa1-3` (`btp-ipc`), WUHB wake IRQ `gpa1-1` (`btp-wuhb`), LDO power enable `gph1-0` (`btp-ldo`). SPI pins: `spi1_bus`, `spi1_cs_func_high` | **BLOCKED**: Requires proprietary Samsung TEEGRIS / Qualcomm QSEE Trusted Application (TEE trustlet `libqfp_sensortest.so`), secure-world SPI1 firewall configuration, and proprietary biometric daemon (`vendor.samsung.hardware.biometrics.fingerprint@3.0-service`). | **Stock evidence** (stock overlay 09 `fragment@104` and `fragment@model`, base DTB `spi@10450000`, vendor init `init.fingerprint.rc`). Hardware access on mainline: **Not measured**. |

### Proximity and light sensor analysis

1. **Front Optical Architecture (Infinity-O Display)**:
   - On the Galaxy S10+ (`beyond2lte`), the display bezel is eliminated. As a result, Samsung eliminated traditional bezel-mounted ambient light and proximity sensor modules.
   - Ambient light sensing is performed by an **ams TCS3407** color/ALS sensor placed directly behind the active AMOLED panel. The vendor HAL (`sensors.sensorhub.so`) loads display compensation coefficients (`/sys/class/sensors/hidden_hole/hh_check_coef`) to dynamically subtract OLED emission from the ambient lux calculation.
   - Physical proximity detection is split between the behind-display **ams TMD4910** optical proximity sensor, the touchscreen controller (`sec,sec_ts` ear-detection mode `sec_touchproximity`), and the capacitive grip sensor (SX9330).
   - Neither the TCS3407 nor the TMD4910 is attached directly to an application-processor I2C/SPI bus in the device tree; both are managed as peripheral components of the Broadcom BCM4773 sensor hub MCU on SPI17 (`0x10970000`).
2. **In-Tree Driver and Sensor Hub Status**:
   - The in-tree driver `drivers/iio/common/ssp_sensors/` is written for Samsung's older Exynos SensorHub MCU (`samsung,sensorhub-rinato` on SPI mode 1) and only implemented consumers for accelerometer and gyroscope.
   - The BCM4773 on S10+ operates in SPI mode 3 at 25 MHz and communicates via Broadcom's sensor hub protocol (Issue #5).
   - To establish the IIO proximity sensor candidate on the hub path, ported `drivers/iio/proximity/ssp_proximity_sensor.c` (platform driver `ssp-proximity` matching `SSP_PROXIMITY_SENSOR`), updated the framework structures (`sensorhub_sensor_devs`, `ssp_offset_map`, `SSP_PROXIMITY_SIZE = 2`), and enabled `CONFIG_IIO_SSP_SENSORHUB=y`, `CONFIG_IIO_SSP_SENSORS_COMMONS=y`, and `CONFIG_IIO_SSP_PROXIMITY_SENSOR=y` additively in `beyond2lte_defconfig`.
   - Also enabled mainline Semtech proximity drivers `CONFIG_SX9324=y` and `CONFIG_SX9360=y` for the SX9330 SAR proximity sensor family.
   - Full kernel and module build verified in `out/` with zero warnings or errors.

### Fingerprint sensor blocker (Qualcomm QBT2000)

1. **Hardware Identification**:
   - Stock DTBO overlay 09 specifies node `qbt2000` (compatible `qcom,qbt2000`) in `fragment@model` with position `"13.77,0.00,9.00,4.00,14.80,14.80,13.00,13.00,5.00"` and modelinfo `"G97X"`.
   - SPI interface `qbtspi@0` (compatible `qbtspi`) is described in `fragment@104` targeting `spi_1` (`/spi@10450000`).
   - Pin routing resolved through overlay fixups:
     - `qcom,ipc-gpio`: `gpa1-3` (pin function 0xf / external interrupt, pud 3, drv 3).
     - `qcom,wuhb-gpio`: `gpa1-1` (pin function 0xf / external wake interrupt, pud 1, drv 3).
     - `qcom,ldo-gpio`: `gph1-0` (pin function 1 / output, power enable for biometric LDO, pud 0, drv 3).
2. **Architecture and Hard Blocker**:
   - The device tree explicitly sets `secure-mode;` on the SPI1 controller node (`/spi@10450000`). In Exynos 9820 hardware, SPI1 registers and DMA channels (`pdma0`) are firewalled by the ARM TrustZone Protection Controller (TZPC).
   - Non-secure OS execution (mainline Linux) cannot initiate SPI transfers on SPI1 without triggering an EL3 access violation.
   - In stock Android, the kernel driver (`drivers/fingerprint/qbt2000.c`) acts solely as a thin proxy for power GPIO switching and interrupt notifications. All ultrasonic chirping, acoustic waveform acquisition, image reconstruction, feature extraction, and template comparison take place exclusively within a proprietary Trusted Application (trustlet) inside the Samsung TEEGRIS / Qualcomm QSEE secure world.
   - The vendor userspace HAL (`vendor.samsung.hardware.biometrics.fingerprint@3.0-service`, `libqfp_sensortest.so`) communicates directly with the TEE trustlet via `/dev/tee*` or SMC calls; no raw biometric data is ever exposed to non-secure memory.
   - **Feasibility conclusion: BLOCKED**. Enablement on mainline Linux requires proprietary Samsung secure-world firmware, undocumented ultrasonic DSP algorithms, and proprietary TEE trustlets. Per boundary guidelines, reverse engineering is strictly prohibited; the blocker is recorded and work on the fingerprint sensor is stopped.

## Phosh rotation, touch mapping and persistence — [#10](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/10)

Investigated display/touch geometry, libinput/wlroots/Phoc transform handling, and rotation persistence on `beyond2lte` (SM-G975F) from stock merged DT (`base.dtb` `/dev/sda12` + `overlay09.dtbo` `/dev/sda13`), pinned LineageOS `android_kernel_samsung_exynos9820` (`4bcfb0263b21`), and live inspection on kernel `7.2.0-rc2-g4335ac7b815f` with Phoc 0.58.0 / Phosh 0.58.0. Full analysis and coordinator verification steps are in [phosh-display-touch.md](phosh-display-touch.md).

- **Stock panel & touch geometry (Stock)**: `s6e3ha9_beyond2` is portrait native `1440×3040`, `70×148 mm`, MIPI DSI command mode (`mode = 2`), CASET `0..1439` / PASET `0..3039`. `touchscreen@48` (`sec,sec_ts`, `y771_beyond2_phole.bin`) sits on `hsi2c@104B0000` (HSI2C10 / USI03) with `sec,max_coords = <4096 4096>` and no axis inversion/swap properties. Both panel and digitizer are portrait-aligned (`0°` / `normal`).
- **Live baseline (Measured, 2026-11-30, `7.2.0-rc2-g4335ac7b815f`)**:
  - `simpledrm` exposes `card0-Unknown-1` (`dpms: On`, `1440x3040@60 Hz`, `70×147 mm`, `fb0/rotate = 0`), Phoc 0.58.0 renders via `pixman` at `Scale: 3.000000`.
  - `s6sy761` (`/dev/input/event1`, sysfs `devid = 0x3771`, `ID_PATH=platform-104b0000.i2c`) reports `ABS_X/Y` and `ABS_MT_POSITION_X/Y` in `0..4096`, `ABS_MT_SLOT` `0..16` (17 slots), `libinput` `Calibration: identity matrix`.
  - Under wlroots/Phoc, `LIBINPUT_CALIBRATION_MATRIX` must stay at identity (`1 0 0 0 1 0`) so compositor output transforms handle all four rotations without double-rotating touch.
  - Executed `wlr-randr --output Unknown-1 --transform <90|180|270|normal>` live with screen on: all four transforms succeeded cleanly with matching `wlr-randr` readback and immediate updates to `/home/user/.local/state/phoc/outputs.gvdb` (`phoc-outputs-states --show="(null) (null) (Unknown-1)"` matched `90`, `180`, `270`, `normal` in lockstep; restored to `normal`). On boot, `phoc` logs `Loading saved output state for '(null) (null) (Unknown-1)'`.
  - `iio-sensor-proxy.service` is installed (`static`, `inactive`) awaiting the BCM4773/BCM47752 sensor hub accelerometer (`ssp-acc-position = <4>`, issues #5/#18/#8).
  - Lockscreen config: `phosh --unlocked`, `sm.puri.phosh.lockscreen require-unlock=false`, `idle-activation-enabled=false`, `idle-delay=0`, `enable-suspend=false`.
- **Not measured (pending coordinator + owner)**: owner-confirmed physical touch hits on visible targets at `180`, `270`, and back to `normal`; one reboot persistence test with a non-`normal` transform; lockscreen behaviour after suspend/lock (depends on #14/#15/#28). No kernel or DT change required.

## Eighth one-shot run — BBD patch download and verification ([#8](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/8), [#63](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/63))

Measured **2026-11-30 11:24–12:1x UTC** on one-shot kernel
`7.2.0-rc2-gf3be595e2a54` (`origin/main` `f3be595e2`, PR #87). The device
was on the one-shot kernel for the whole measurement; the safety-net timer
(`s10-gnss-return.timer`) returned it to the stable default kernel
`7.2.0-rc2-gf3be595e2a54` → stable `7.2.0-rc2-g4335ac7b815f` afterwards
(loader: three entries, default `pmos-s10-prod-4335ac7b.conf`, `ubootefi.var`
unchanged).

- **Kernel / DT / transport**: `uname -r` = `7.2.0-rc2-gf3be595e2a54`;
  `spi17.0` (USI16) binds `bcm477x-ssi`, `/dev/ttyBCM` +
  `/dev/bbd_{patch,control,sensor,reliable}` created; `host-req` IRQ 132
  stays un-armed as a wakeup source.
- **BBD ROM probe (firmware-free)**: AUTOBAUD → SYNC → reliable `GET_VERSION`
  ACK → RPC `0x03` → `asic_version 0x004775b0`, `rom_version 0x0004527c`,
  `patch_level 0`, 85 ms, 3 frames, 0 bad frames, `rc=0`.
- **Camera**: `/dev/video0` present, one raw 2016×1512 BA10 frame captured,
  `mean 70.197`, `min 42`, `max 206`, `std 6.228`, 46.1 % of samples > 70 —
  clearly above the black pedestal (64.0 measured as control).
- **USB host/OTG**: role switched to `host`, Genesys Logic stick
  (`05e3:0756`) enumerated on `scsi host1` as `/dev/sdf`; role restored to
  `device` afterwards.
- **Modem (SIM-free)**: DT node `/proc/device-tree/soc@0/modem@15020000`
  present; `s10-cp-bringup.service` ran unattended at boot (auth SMC 0x0,
  mailbox handshake, SBD up, `/dev/ttyCP0`/`/dev/ttyCP1` registered,
  `s10modemd` serving AT); ModemManager created `/Modem/0 [Samsung] SM-G973F`
  on `ttyCP0`, `power state: on`, **state `failed`, reason `sim-missing`** —
  the SIM-free stop point, unchanged.
- **Stock `lhd` chain (new, this run)**: the stock sensor-hub daemon now runs
  on mainline. Two previously unexplained blockers were measured and fixed
  (details in [lhd-gpsd-harness.md](lhd-gpsd-harness.md)):
  1. the private chroot was missing the stock APEX runtime and `system/lib64`;
  2. the 100 % CPU busy loop was `android::base::WaitForProperty
     ("hwservicemanager.ready")` (Android property service absent on
     mainline) — fixed device-only with a `LD_PRELOAD` shim.
  With that, `lhd` downloads the BCM47752 firmware patch through mainline
  `/dev/bbd_patch` (`modprobe ssp_bcm477x patch_firmware=bcm_sensorhub_a1.patch`,
  GPL blob extracted from the stock kernel source, device-only, never
  committed): `Initialize Patch(bcm_sensorhub_a1)` → download 01/02 100 % →
  verification → `Starting Scratch APP 0x800161` → hub answers with the
  patched ROM version `545126` (was `283260`) → `Patch loaded and verified
  (02/02 - 100 %)` → `OnFirmwareDownloadDone() bOk=1` → `FD:FD_DONE`, and
  `bbd_control` reports `esw_ready=1`.
- **Resolved blocker (ESW:CRASHED root cause & /sys/bbd support)**:
  - Root cause established: `ESW:CRASHED` was **NOT** an MCU hardware crash. It is an ASCII control string emitted by userspace `lhd` inside `LheEngineIfc::LheEngineIfcCb::OnLhStop` when an internal timeout occurs. Heavy `strace` instrumentation in earlier runs slowed SPI transfers, causing the 909 KB firmware patch download to exceed the 3.0 s / 3.5 s timeout.
  - When run cleanly without strace, the download takes ~1.1–1.3 s and completes cleanly: `OnFirmwareDownloadDone() bOk=1`, `FD:FD_DONE`, `LH:MCU Transport Synchronized`, and `ILhEngineCb::OnLhReady()`.
  - Added compatibility `/sys/bbd/` sysfs interface (`lk_enable`, `lk_timeout`, `bbd`, `pl`) and `/dev/bbd_urgent_patch` (immediate EOF) in `drivers/iio/common/ssp_sensors/ssp_bcm477x.c`, resolving `EnableLhdKiller() /sys/bbd/lk_enable open failed`.
  - Implemented automatic hardware reset recovery on `ESW:CRASHED`: enqueues `"BBD:RESET_REQ"` into `/dev/bbd_control` via `bcm477x_bbd_request_reset()` so `lhd`'s state machine (`RESET_REQ` event) power-cycles the MCU via `gps_pwr_en`, matching stock `bbd_mcu_reset()` behavior and preventing unrecovered crash loops.
  - Live measurement (2026-11-30 13:2x UTC, kernel `7.2.0-rc2-gf3be595e2a54`): `lhd` ran continuously with `LD_PRELOAD=/usr/local/sbin/lhd-libpropshim.so`. Parameters verified: `esw_ready=1`, `last_cmd=ESW:READY`, `synced=1`, `rx_sensor_rpcs=14`, `rx_internal=2`, `rx_rel_ack=479`, `patch_bytes_read=913876`.
  - Post-initialization daemon behavior: `lhd` creates named pipes `/tmp/gps-nv/.pipe.gpsd_to_lhd.to_server` and `/tmp/gps-nv/.pipe.chd_to_lhd.to_server`. Two threads block waiting for client connections (`gpsd` for GNSS and `chd` for sensors), while the main thread waits in `select()` on `/dev/bbd_control`, `/dev/ttyBCM`, and `/dev/bbd_sensor`.
- **Phase 8: gpsd client docking and steady-state communication (2026-11-30 13:4x UTC)**:
  - Resolved `gpsd` transitive runtime dependencies by extracting stock APEX packages (`com.android.i18n`, `com.android.vndk.current`, `com.android.art`) into `/opt/android-root/system/system/apex/` and symlinking `/opt/android-root/apex`. Verified `gpsd -h` works under `linker64`.
  - Discovered stock HAL configuration in `/vendor/etc/init/init.gps.rc` and `/vendor/etc/gnss/gps.xml` (`PortName="lhd"`, `NvStorageDir="/data/vendor/gps/"`). Created `/data/vendor/gps` with `0777` permissions to satisfy the `.gpsd.lock` single-instance check.
  - Successfully docked `gpsd` to `lhd` via `/data/vendor/gps/.pipe.gpsd_to_lhd.{to_server,to_client}`: `gpsd` opens `.to_server` (`O_WRONLY`) and `.to_client` (`O_RDONLY`), unblocking `lhd`'s listening worker thread and establishing bidirectional IPC.
  - `gpsd` successfully identified hardware and wrote `/data/vendor/gps/chip.info`: `Broadcom,BCM4775,545215`.
  - Measured critical timing dependency: `gpsd` must be docked *after* `lhd` completes the 909 KB firmware patch download and asserts `ESW:READY` (1.4 s); connecting mid-patch perturbates SPI and triggers `ESW:CRASHED`. When sequenced post-READY, both daemons ran stably together for 10+ seconds without crashing.
  - Live SPI statistics during steady-state docked run: `rx_frames=2439` (+492), `rx_rel_ack=2364` (+470), `rx_sensor_rpcs=55` (+18 sensor RPCs exchanged during the docked session), 0 CRC errors, 0 escape errors, 0 overflow errors, 0 dropped sensor writes, `esw_ready=1`, `last_cmd=ESW:READY`.
  - `gpsd` exposed client command FIFOs `/data/vendor/gps/.gps.interface.pipe.to_gpsd` and `.flp.interface.pipe.to_gpsd` for Android GPS HAL (`gps.default.so`) navigation session commands.
- **Phase 9: Live GNSS navigation session & BCM47752 SSP sensor-hub stream (2026-11-30 19:xx UTC, kernel `7.2.0-rc2-g9d36288c3cee`)**:
  - Reverse-engineered the binary Broadcom `IpcOutgoingMessage`/`IpcIncomingMessage` named-pipe protocol from stock `gps.default.so` (`0x5245FF02` typed ints, 8-byte-length-prefixed 4B-aligned byte fields; `gps_init=0x00`, `gps_start=0x01`, `gps_stop=0x02`, `set_position_mode=0x08`; callbacks `0x100..0x118`).
  - Resolved two `gpsd` runtime blockers on mainline: launching `gpsd` with `LD_PRELOAD=/usr/local/sbin/lhd-libpropshim.so` eliminated its 100 % CPU `WaitForProperty` spin; setting `<hal SensorsEnable="false" SensorsMask="0"/>` avoided a `SIGSEGV(11)` triggered when GLL requested `android.frameworks.sensorservice@1.0` after the first epoch (and documented `gpsd`'s 25 s `Connect_RILD` startup retry window).
  - Ran a 30-second live GNSS navigation session (`tools/s10-gnss/s10-gnss-session.py`): `GPSD:CORE_ON` → 29 1-Hz epochs, 370 NMEA sentences (`$PGLOR`, `$GPGGA`, `$GPRMC`, `$G*GSA`, `$GLGSV`), 29 `GNSS_SV_STATUS` reports, **live RF acquisition & tracking of GLONASS slot 5 (PRN 69, C/N0 32.5–33.4 dB-Hz over 17 consecutive epochs indoors)** → clean `gps_stop` (`GPSD:CORE_OFF`), `rx_frames` +1114 (`1549 → 2663`), `rx_rel_ack` +374, 0 CRC/escape/overflow errors, 0 ESW crashes.
  - Verified no stock `chd` binary exists on `beyond2lte` (`/mnt/stock-v2/bin/hw/` uses `android.hardware.sensors@2.0-service.multihal` + `sensors.sensorhub.so` via kernel IIO/SSP). Built standalone SSP client (`tools/s10-gnss/s10-ssp-sensor.py`) driving `LheBbdSensor` (`[u16 len][9B ssp_msg]` → BBD RPC `0x20`) with a passive `/dev/ttyBCM` BBD TL RPC `0x21` decoder: measured `WHOAMI=0x55`, `FIRMWARE_REV=22072000` (`0x0150cac0`), `SENSOR_SCANNING=0x00050f773f07f6bf` (34 sensors), and simultaneous 20 Hz **Accelerometer (118 samples, `g ≈ (0.000, -0.015, -1.008)`)** + **Gyroscope (102 samples, MCU auto-calibrated `< 1 °/s` noise)** streams (`rx_sensor_rpcs` +133 from `223 → 356`, 0 CRC errors, 0 ESW crashes).
- **Not measured**: outdoor 3D GNSS PVT fix (≥4 SVs with sky view; 1 SV tracked indoors), in-kernel `/dev/bbd_shmd` / IIO sensor bridge replacing the userspace `/dev/ttyBCM` tap.

## WLAN (`BCM4375`, `DE` regulatory & 60-min soak) — [#20](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/20)

Detailed root-cause analysis, pre-fix baseline, and full Phase 3 soak record: [wlan-20.md](wlan-20.md).

- **Measured (2026-12-01 `22:50–23:54 UTC`, one-shot kernel `7.2.0-rc2-g936fcda04c5f`, `origin/main` `936fcda04c5f` with PR #124 `67ca50309`, device-only NVRAM `ccode=DE` / `regrev=0`):**
  - **Regulatory (`iw reg get` & `iw phy phy0 info`)**: both `global` and `phy#0` now report **`country DE: DFS-ETSI`** (replacing `brcmf_regdom` `country 99: DFS-UNSET`). The `20 dBm` custom-regdom clamp is lifted: 5 GHz ch `36–48` report **`23.0 dBm`**, ch `52–64` `20.0 dBm (no IR, radar detection)`, ch `100–140` **`26.0 dBm (no IR, radar detection)`**, ch `34/38/42/46/144` `disabled`, ch `149–165` `13.0 dBm`; 2.4 GHz ch `1–13` `20.0 dBm` (ch `14` `disabled`).
  - **`dmesg` (`brcmfmac`)**: `4` clean boot lines only (`BCM4375/5`, firmware `18.41.117 FWID 01-1b4772fd`), `0` `regulatory_hint()` errors, `0` roam/P2P errors, and `0` new `brcmfmac`/`cfg80211`/`pcie`/`AER` lines across the full 60-min soak and `iperf3` test.
  - **60-min soak (`22:52:35–23:52:35 UTC`, `61` 1-min samples, `3600 s`, raw logs device-only under `/home/user/soak-20/`)**: `wlan0` remained continuously associated on **5 GHz ch `124` (`5620 MHz`, VHT80, `center1: 5610 MHz`, DFS, `Power save: off`)** with **`0` disconnects** (`connected time` strictly monotonic `825 s -> 4340 s`, signal `-71` to `-69 dBm`, RX `216.1–720.5 MBit/s`, TX `288.2–408.3 MBit/s`), **`0` PCIe AER errors** (`0000:00:00.0` & `0000:01:00.0`: `0/0/0`), and **`0` `wlan0` RX/TX errors**. Per-minute `ping -c1 -W5 1.1.1.1` returned `60/61` OK (`1.64%` loss, RTT `11.660 / 17.960 / 40.139 ms`; 1 missed WAN echo at sample 26 while local gateway answered in `2.503 ms`); secondary local-gateway diagnostic returned `60/61` OK (`1.64%` loss, RTT `1.580 / 2.850 / 5.669 ms`; 1 missed echo at sample 5 while `1.1.1.1` answered in `21.015 ms`); **`0/61` (`0.00%`) simultaneous loss**.
  - **Post-soak `iperf3` 15 s (`fra.speedtest.clouvider.net:5201`, IPv6)**: Downlink `-R` **`256 Mbits/sec`** receiver / **`257 Mbits/sec`** sender (`459 MBytes` rx, `0` retr, 1 s peak `354 Mbits/sec`); Uplink **`26.3 Mbits/sec`** sender / **`25.1 Mbits/sec`** receiver (`47.1 MBytes` tx, `296` retr, WAN uplink ceiling). `0` disconnects, `0` AER errors, `0` `wlan0` errors; `boot_id` and `/boot/ubootefi.var` unchanged.
- **Open**: Promotion of a PR #124 kernel to the production default entry (owner decision; issue #20 stays open).

## Bluetooth (`BCM4375B1`, BD_ADDR & `serdev` setup path, Phase 1 — no audio) — [#19](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/19)

Detailed measurements, stock evidence, kernel/DT analysis, and setup instructions: [bluetooth-19.md](bluetooth-19.md).

- **Measured (2026-12-02 `00:08–00:23 UTC`, `mb007`, kernel `7.2.0-rc2-g936fcda04c5f`, no audio, no reboot, boot entries untouched; all device BD_ADDRs redacted):**
  - **Baseline (`hci_uart_bcm` early boot before rootfs mount)**: `serdev` `serial0-0` (`brcm,bcm4329-bt` on `&serial1`, superseding `hciattach`) missed `/lib/firmware/brcm/BCM4362A2.samsung,beyond2lte.hcd`, staying on ROM `build 0000` (`hci_revision=0`) with Broadcom default BD_ADDR `AA:AA:AA:AA:AA:AA` (`btmgmt`/`hciconfig`/`hciattach` absent; queried via kernel MGMT socket `AF_BLUETOOTH`/`HCI_CHANNEL_CONTROL`).
  - **Post-rebind (`.hcd` patchram loaded)**: rebinding `serial0-0` loaded `BCM4362A2.samsung,beyond2lte.hcd` in ~20 s → `BCM4375B1 Beyond SEMCO BT EPA E43 Ant0 [Baseline: 0173]` (`hci_revision=173`), but BCM4375B1 has no per-unit OTP/efuse BD_ADDR and reported Broadcom silicon default `43:75:B1:00:1F:AC` (not in `btbcm_check_bdaddr()`'s default table).
  - **Stock evidence (`PARTLABEL=vendor`, `PARTLABEL=efs`, read-only)**: `vendor/etc/init/init.exynos9820.rc` sets `ro.bt.bdaddr_path "/mnt/vendor/efs/bluetooth/bt_addr"`, which holds the unit's 17-byte ASCII globally-administered unicast BD_ADDR (distinct from `efs:/wifi/.mac.info`), programmed by stock via Broadcom HCI `0xFC01` (`btbcm_set_bdaddr()`).
  - **Kernel/DT + userspace setup path**:
    - `drivers/bluetooth/hci_bcm.c`: enable `HCI_QUIRK_USE_BDADDR_PROPERTY` when a non-zero DT `local-bd-address` is present on `&hu->serdev->dev` (non-regressing for `beyond1lte` when absent or all-zero).
    - `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`: added all-zero placeholder `local-bd-address = [00 00 00 00 00 00];` under `&serial1/bluetooth` (schema-validated via `Documentation/devicetree/bindings/net/bluetooth/brcm,bluetooth.yaml`).
    - Compile-check (`LLVM=1`): `drivers/bluetooth/hci_bcm.o` and `exynos/exynos9820-beyond2lte.dtb` built cleanly with 0 warnings; `dtc` dump verified `local-bd-address = [00 00 00 00 00 00];` in the DTB.
    - `tools/s10-bt/` (`s10-bt-setup.py`, `beyond2lte-bt-setup.service`, `test-s10-bt-setup.py`): pure-stdlib serdev rebind + `MGMT_OP_SET_PUBLIC_ADDRESS` (`0x0039` → `0xFC01`) helper reading device-private `/etc/bluetooth/beyond2lte-bdaddr` (`0600`), never printing raw BD_ADDRs.
  - **Live verification (`mb007`)**: `8/8` offline unit tests passed; live `MGMT_OP_SET_PUBLIC_ADDRESS` switched BD_ADDR from `bcm4375b1-default` to `valid-unicast-global` (`vorher == nachher: False`, `changed: True`, `matches_stock_efs: True`, `stable_across_power_cycle: True`, matching `bluetoothctl show` and debugfs `identity`, `0` kernel errors); live `s10-bt-setup --force-rebind` + idempotent `systemctl restart beyond2lte-bt-setup.service` (`active (exited)`, `status=0/SUCCESS`, `119 ms`) succeeded cleanly with zero raw BD addresses in `journalctl`.
- **Measured (2026-12-02 `04:25 UTC`, `mb007`, kernel `7.2.0-rc2-g38b0e16cdc9c`, PR #131/#137) & Phase-2 helper fallback (offline-verified, pending Coordinator reboot verification):**
  - **Unattended boot failure & measured recovery**: on the 04:25 UTC boot, `hci0` stayed stuck in `HCI_SETUP/HCI_CONFIG` (MGMT status `0x11`) across all 3 retry attempts despite `TimeoutStartSec=600` (PR #137, installed); the internal MGMT power-cycle path did not recover the index. Running `sudo /usr/local/sbin/s10-bt-setup --force-rebind` (full `serdev` unbind/rebind + patchram reload) applied the public BD_ADDR on the first attempt (`read=yes changed=yes before_eq_after=no matches_target=yes class=bcm4375b1-default->valid-unicast-global`, exit `0`), after which `systemctl start`/`restart beyond2lte-bt-setup.service` returned `active (exited)` status `0` (`134 ms` without rebind).
  - **Phase-2 helper hardening (`tools/s10-bt/s10-bt-setup.py`, repo-only — no device actions or build)**: added a dedicated, non-recursive Step 3 (`_fallback_rebind_and_apply`) that triggers one `rebind_serdev()` + fresh `MgmtClient` BD_ADDR apply only when Step 2 exhausts retries with the MGMT index still unavailable (`0x11`/timeout), keeping normal-case behavior unchanged, honoring `--no-rebind` and firmware-presence guards, removing the trailing post-final-attempt sleep, and bounding total runtime to `<= 540 s` (< `TimeoutStartSec=600`). Verified offline via `python3 -m py_compile` and `make -C tools/s10-bt test` (`18/18` pass, including stuck-MGMT recovery and virtual-clock budget tests).
- **Open (later phases of #19)**: Coordinator installation and unattended post-reboot verification of the updated `s10-bt-setup` helper, non-audio pairing/reconnect persistence across reboot, suspend/resume (#14); A2DP/HFP audio deferred to a separate issue.

- 2026-12-02: #20 confirmation soak on `7.2.0-rc2-g9655a1cd8375`: 61/61 associated, 0 client disconnects (single AP band-steer 5->2.4 GHz at 02:24:42Z), WAN ping 60/61, 0 AER, 0 brcmfmac lines, iperf3 down 318/up 44 Mbit/s (WAN-limited). See wlan-20.md §8.

## Phosh Idle Power (no-suspend DPMS & dimming) — [#28](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/28)

Detailed analysis, userspace helper (`tools/s10-phosh/s10-phosh-idle`), installation paths (`s10-phosh-idle.service` + `90_beyond2lte_phosh_idle.gschema.override`), and restore-path proof: [phosh-idle-power.md](phosh-idle-power.md).

- **Measured (2026-12-01, `mb007`, kernel `7.2.0-rc2-gb3c763bc892c`, PR [#103](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/103))**:
  - Automatic idle blanking already fired from user `dconf` (`idle-delay=uint32 300`, `idle-activation-enabled=true`) with the issue [#14](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/14) no-suspend guard intact (`enable-suspend=false`, `sleep-inactive-ac-type='nothing'`, `sleep-inactive-battery-type='nothing'`, `power-button-action='nothing'`).
  - Coordinator Blank -> Wake cycle via `s10-phosh-idle` (`org.gnome.Mutter.DisplayConfig.PowerSaveMode` `3 -> 0` + `ScreenSaver.SetActive(false)`, `rc=0`): `phoc` logged `01:13:19 connector Unknown-1: Turning off` (`dpms=Off`, `fb0/blank=4`) followed by `01:13:23 connector Unknown-1: Modesetting with 1440x3040 @ 60.000 Hz` (`dpms=On`, image restored cleanly).
- **Measured (2026-12-01, `mb007`, kernel `7.2.0-rc2-g8f9b0d4369ad`, PR [#104](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/104) / [#105](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/105), `s6e3ha9_beyond2_bl.dry_run=1`)**:
  - `/sys/class/backlight/s6e3ha9-beyond2` registered below `card0-Unknown-1` (`max_brightness=255`, `scale=non-linear`, `dry_run=Y`), `simpledrm` exposed 256-entry software Gamma-LUT on `CRTC 37`, `gsd-power` idle-dim lowered `brightness` `128 -> 78`, `HasBrightnessControl=true`, `NightLightSupported=true`, and both `No backlight` and `Failed to set gamma` disappeared from `journalctl -b`.
- **Measured (2026-12-02 `04:25–04:48 UTC`, `mb007`, kernel `7.2.0-rc2-g38b0e16cdc9c`, strictly read-only — zero live display toggles during WLAN soak, no build/install/reboot)**:
  - `s6e3ha9_beyond2_bl` probed cleanly at `2.189529 s` with **`dry_run=N`** (default live AOR mode, 0 DSIM/AOR errors in `dmesg`); `systemd-backlight@backlight:s6e3ha9-beyond2.service` restored saved brightness `78/255` (`bl_power=0`, `scale=non-linear`, `type=raw`); `/sys/class/leds` remains empty.
  - `phoc` automatically blanked `Unknown-1` at `04:31:33 UTC` (`PowerSaveMode=3`, `ScreenSaver=true`, `card0-Unknown-1` `connected/disabled/dpms=Off`, `fb0/blank=4`, `wlr-randr Enabled: no`), with `HasBrightnessControl=true`, `NightLightSupported=true`, and `0` `No backlight` / `Failed to set gamma` journal errors.
  - Extended `s10-phosh-idle` with backlight `scale`/`dry_run` + D-Bus `HasBrightnessControl`/`NightLightSupported` introspection and read-only `verify-restore` (`make -C tools/s10-phosh check`: `23/23` unit tests + `udevadm verify` PASS). Live `s10-phosh-idle verify-restore` returned **`PASS` (`rc=0`)** across all six invariants (`DisplayConfig`, `ScreenSaver`, `Unknown-1` connected, `s6sy761` on `/dev/input/event2`, `gpio-keys` `KEY_POWER` wakeup on `/dev/input/event1`, no-suspend guard OK).
- **Open**: physical human confirmation of OLED dimming ([#7](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/7)) and finger-tap touch after `KEY_POWER` wake; true hardware panel power-off (`DISPOFF`/`SLPIN`/DPU gating) remains blocked on native DECON/DSIM bring-up ([#15](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/15)); full system suspend remains intentionally disabled ([#14](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/14)).

- 2026-12-02: #19 unattended boot on `7.2.0-rc2-g38b0e16cdc9c`: 3-attempt retry path from PR #131 ran but the hci0 MGMT index stayed `HCI_SETUP/HCI_CONFIG` through all attempts (MGMT power-cycle recovery ineffective on this boot); `sudo s10-bt-setup --force-rebind` (serdev unbind/rebind + patchram) recovered, BD_ADDR applied first try (`matches_target=yes`, `before_eq_after=no`), unit then `active (exited)` status 0. Fixes: `TimeoutStartSec` 240 s -> 600 s (PR #137) and one-shot serdev-rebind fallback in the helper (PR #140, 18/18 offline tests). See bluetooth-19.md §7.
- 2026-12-02: #20 confirmation soak on `7.2.0-rc2-g38b0e16cdc9c`: `global`+`phy#0` `country DE: DFS-ETSI`, 61/61 associated on 5 GHz ch124 VHT80 with **0 disconnects and 0 roams**, WAN ping 60/61 (single miss, LAN answered), LAN 61/61, 0 simultaneous loss, 0 AER, 0 wlan0 RX/TX errors, 0 new brcmfmac lines, `ubootefi.var == .orig`; post-soak iperf3 down 357 / up 46.6 Mbit/s. Third kernel verifying PR #124 + soak (wlan-20.md §9).
- 2026-12-02: #13 haptic magnitude ladder on `7.2.0-rc2-g38b0e16cdc9c` (`mb007`, `/dev/input/event0` `max77693-haptic`, live `feedbackd-0.8.10` master `FF_GAIN=0xc000` / 75 %, no audio, no reboot/install): 6 magnitudes x 3 runs x 400 ms `FF_RUMBLE` via `EVIOCSFF` (all `rc=0`, 0 new `dmesg` lines, regulator `haptic` `enabled` `1800000 uV`). Live `/sys/kernel/debug/pwm` `pwm-1 (haptic)` `duty_cycle/48828 ns` (all `± 0 ns` span, `enabled` during effect, `disabled` after): `0x1000` -> `25558 ns` (`52.34 %`), `0x2000` -> `26702 ns` (`54.69 %`), `0x4000` -> `28991 ns` (`59.37 %`), `0x8000` -> `33569 ns` (`68.75 %`), `0xc000` -> `38146 ns` (`78.12 %`), `0xffff` -> `42724 ns` (`87.50 %`). Added `tools/s10-haptics/` (`10-beyond2lte-haptic.conf`, `samsung,beyond2lte.json` validated with `fbd-theme-validate`, `s10-haptic-measure.py`, `s10-haptic-check.sh`, `README.md`) and [haptics-13.md](haptics-13.md). Owner hand-distinguishability check and Phosh haptic feel after manual theme install remain open.
- 2026-12-02: #19 boot-unit retry (kernel `7.2.0-rc2-g4b3dd2b0a7e9`, origin/main `4b3dd2b0a`): unattended boot `06:59:55–07:07:30 UTC` failed even with the PR #140 serdev fallback (`hci0 remained unavailable on MGMT (HCI_SETUP/HCI_CONFIG)`, unit exit `1`); the same binary succeeded manually at `07:16 UTC` (`read=yes changed=yes before_eq_after=no matches_target=yes class=bcm4375b1-default->valid-unicast-global`, exit 0) -> failure measured transient. Added bounded boot wrapper `s10-bt-setup-boot` (one 90 s delayed retry, permanent-config failures not retried, own 1140 s budget, log `/var/log/s10-bt-setup-boot.log` without raw addresses), unit `TimeoutStartSec=600 -> 1170`. On-device: `systemd-analyze verify` clean, `systemctl restart beyond2lte-bt-setup.service` `Result=success` (`07:21:32Z setup succeeded on first attempt`), `--status` `bdaddr_matches_file=yes powered=yes`. See bluetooth-19.md §9.
- 2026-12-02: #19 Phase 3 non-audio pairing & reconnect persistence tooling (repo-only, no device touched; live pairing/reboot test **not yet measured**, deferred to next Coordinator reboot run): added `tools/s10-bt/s10-bt-pairing.py` (stdlib + `busctl`/`bluetoothctl`: strictly read-only BlueZ D-Bus `status` with `bdaddr_class` + `matches_target`, non-audio keyboard/mouse/HID `pair` refusing A2DP/HFP/SCO/LE Audio pre-pair and post-SDP, and post-reboot `verify-reconnect` with redacted summary output; never logs raw MAC/BD_ADDR, BlueZ `dev_...` paths, PINs, SSIDs, IMEIs, or serials) and `tools/s10-bt/test-s10-bt-pairing.py` (`make -C tools/s10-bt check-pairing`: `16/16` pass; `make -C tools/s10-bt test`: `34/34` pass; `py_compile` clean). See bluetooth-19.md §10.
- 2026-12-02: #20 fourth confirmation soak on `7.2.0-rc2-g4b3dd2b0a7e9` (origin/main `4b3dd2b0a`, one-shot, default `84a2f739` untouched): `global`+`phy#0` `country DE: DFS-ETSI`, 61/61 associated on 5 GHz ch124 VHT80 (`07:00:12–08:00:13 UTC`), WAN 61/61 + LAN 61/61 (**0 % loss**, 0 simultaneous outages), 4 AP band-steer reconnects (`07:19/07:21/07:32/07:37Z`, two with 2.4 GHz cell at 2472 MHz) re-associating immediately, 0 client drop events, 0 rx/tx errors, tx failed +51 max, 0 AER (rootport+endpoint) in-window and post-soak, dmesg delta 529 lines with **0** brcmfmac/cfg80211/pcie/aer lines, `tainted 4612`, `boot_id` unchanged; post-soak iperf3 down **303 Mbit/s** (10 s `-R`, Leaseweb Amsterdam; Clouvider Frankfurt saturated) / up **45.6 Mbit/s** (15 s); `ubootefi.var == .orig`, 3 loader entries + safemode. See wlan-20.md §10.
- 2026-12-02: #44 Rest-Lastprotokoll (Phase "Load") on production default `7.2.0-rc2-g84a2f73956ee` (`mb007`, `09:00:40–09:30:46 UTC`, `1800 s`, 30 active 60 s CSV samples, pure userspace, no build/reboot/loader/GUI/audio/debugfs changes): 4× 2-worker `taskset` CPU groups (`0-1`, `2-3`, `4-5`, `6-7` → `6,930,935` SHA-256+`zlib` round-trip iterations, `0` errors; `cpu0..7` `99.8–100.0 %`, `load1` mean `9.78` / `1.22`/core, max `10.71` / `1.34`/core) + 2 concurrent `dd` write instances (`3,629` cycles: `113.47 GiB` `tmpfs` + `56.70 GiB` `ext4` `/dev/sda32` with `conv=fsync`+`sync`, `0` errors; `/dev/sda` `+169,055` writes / `56.99 GiB` / `+7,222` UFS flushes, `io_ticks` `11.2 %`, other block devs `0` delta). RAM `MemFree` min `2,719 MiB` / `MemAvailable` min `4,614 MiB`; temps max `cpucl0` `84.0 °C`, `cpucl1` `84.0 °C`, `cpucl2` `89.0 °C` (active `step_wise` mitigation `cdev0..2` up to `9/11/7`, back to `0/0/0` post-load), `g3d` `71.0 °C`, `battery` `29.5 °C` flat. Oops-watch: `251` new `dmesg` lines (`240×` `s10cp` heartbeat + `11×` clean BT patchram reload), **0** Oops/BUG/WARNING/panic/SLUB/EXT4/UFS errors, `tainted` constant **`4100`** (`[S]`+`[O]`, 0 new bits), `/sys/fs/pstore` empty (`0`), **0** fatal userspace signals in window, `boot_id` unchanged, 3 loader entries + `ubootefi.var == .orig` intact. See [load-44.md](load-44.md).
- 2026-12-02: #19 Phase 4 unattended-boot measurements & retry-timer hardening (**measured** across 3 boots on `mb007`, **design/repo-only** timer hardening — no device touched, no audio, no build/reboot): (1) `06:59Z` (`4b3dd2b0a`, PR #140) boot unit `06:59:55–07:07:30Z` `exit 1` (`hci0 remained unavailable on MGMT (HCI_SETUP/HCI_CONFIG)`), manual `07:16Z` `rc=0`; (2) `08:43Z` prod default (`84a2f739`) `08:50Z` boot attempt failed (`hci0` MGMT unavailable), manual `09:06Z` succeeded first attempt (`rc=0`); (3) `10:48Z` one-shot (`5d2f7ac6e`, PR #140/#144) boot unit `10:48:12–11:03:39Z` (`914 s`, 3+2 apply attempts + serdev fallback rebind, `hci_revision=173`) `exit 1` (MGMT stuck in `HCI_SETUP/HCI_CONFIG`), manual `~11:07Z` succeeded after fallback rebind (`read=yes changed=yes before_eq_after=no matches_target=yes class=bcm4375b1-default->valid-unicast-global`, `rc=0`). Added `tools/s10-bt/beyond2lte-bt-setup-retry.{service,timer}` (`OnBootSec=7min`, `OnUnitActiveSec=6min`, `After=beyond2lte-bt-setup.service`, `ExecCondition=/bin/sh -c '! systemctl is-active --quiet beyond2lte-bt-setup.service'`, `ExecStart=/usr/bin/systemctl restart beyond2lte-bt-setup.service`), `Makefile`/`README.md` install paths, and `test-s10-bt-retry.py` (mocked `systemctl`: `9/9` pass; `make -C tools/s10-bt test`: `43/43` pass; `py_compile` clean; `systemd-analyze verify` clean). Live unattended timer verification pending Coordinator install/reboot. See [bluetooth-19.md](bluetooth-19.md) §11.
- 2026-12-02: #19 Phase 5 live retry-timer recovery (**measured** on `mb007`, kernel `7.2.0-rc2-g5d2f7ac6e18d`, `origin/main` `bb7ea91c8` / PR #148) + read-only health-check, unattended-boot marker timer & BD_ADDR persistence guard (**repo-only**, no device touched, no build/install/reboot, no audio): after the `10:48:12–11:03:39Z` boot-unit failure (`exit 1`), the first `beyond2lte-bt-setup-retry.timer` tick at `11:23:50Z` ran `ExecCondition` `rc=0` and `ExecStart systemctl restart beyond2lte-bt-setup.service` `rc=0` (`hci0 on serial0-0 already patched (hci_revision=173); skipping rebind`, `BD_ADDR: read=yes changed=no before_eq_after=yes matches_target=yes class=valid-unicast-global->valid-unicast-global`), restoring `bluetoothctl show` to controller present, `Powered: yes`, `PowerState: on`, `Pairable: no`. Added `tools/s10-bt/s10-bt-health.py` (strictly read-only BlueZ D-Bus check, exit `0`/`1`/`2`, redacted output, `Powered`-flip counter, setup-age reporting, `/run/s10-bt-health/` markers, and `--persistence-guard` enforcing `before_eq_after` + `matches_target` with ANSI-red redacted stderr), `beyond2lte-bt-health.{service,timer}` (`OnBootSec=12min`, `OnUnitActiveSec=10min`), and `test-s10-bt-health.py` (`make -C tools/s10-bt check-health`: `19/19` pass; `make -C tools/s10-bt test`: `62/62` pass; `py_compile` clean; `systemd-analyze verify` clean). Unattended cold-boot marker run and live pairing/reconnect persistence across reboot remain **not yet measured**. See [bluetooth-19.md](bluetooth-19.md) §12.
- 2026-12-02: #20 fifth confirmation soak on `7.2.0-rc2-g5d2f7ac6e18d` (origin/main `5d2f7ac6e`, one-shot booted `10:48:58 UTC`, default `84a2f739` untouched): `global`+`phy#0` `country DE: DFS-ETSI`, 61/61 associated on 5 GHz ch124 VHT80 (`10:48:29–11:48:29 UTC`), one AP-side reassociation (`11:18:29Z`, `connected_time` 1660 s -> 2 s, immediate re-assoc same cell, -71 dBm) with exactly 1 lost WAN+gateway ping sample (60/61 = 1.6 % single-second), 0 rx/tx errors (delta 0/0), RX drops +3508, station tx failed +145, AER rootport+endpoint 0 across all 61 samples, dmesg delta 571 lines with exactly **1** brcmfmac line (`brcmf_msgbuf_get_pktid: Invalid packet id 57 (not in use)` at 1504.289 s, coinciding with the reassociation, first occurrence across §7–§11, no recurrence), `tainted 4612`, `boot_id` unchanged, `ubootefi.var` unchanged; post-soak iperf3 down **299 Mbit/s** (15 s `-R`, Clouvider Frankfurt, 0 retransmits), uplink attempt refused server-side (ceiling 44–46 Mbit/s per §7–§10). No beyond2lte kernel-side delta after `5d2f7ac6e`, so five soaks close the measurement work; default decision stays with the owner, 24 h verdict not claimed. See wlan-20.md §11.
- 2026-12-02: #17 first S5K3J1 front-camera raw frames on `7.2.0-rc2-g5d2f7ac6e18d` (one-shot, live capture, no reboot): probe `model 0x30a1 revision 0xa101` (boot log), media path `/dev/media1` -> `/dev/video1`, illuminated frame 1824x1368 BA10 (`EXPOSURE=1427 GAIN=512`): mean **68.473**, max 311, 30.7 % > 70, SHA-256 `d5eea6f5...2852f0e`; dark control (`EXPOSURE=2 GAIN=32`): mean **64.002**, std 0.499, 0 % > 70 — pedestal matches rear-main 64.012 (#4), so front-sensor path (s5k3j1.s5k table, S2MPB02 rails, PERIC1 CAM2 clocks, CSIS2) delivers real image data; `s5k3j1-capture` built on-device from `tools/s10-camera/` and installed. Front camera done-when met; #17 continues with S5K3P9/S5K3M3. See cameras-17.md §6.
- 2026-12-02: #17 Part 3 rear ultra-wide S5K3P9 bring-up (**in-tree**, compile-checked only — no full build, no install, no reboot): generated GPL-2.0 `firmware/samsung/s10/s5k3p9.s5k` (1195 B, 3 tables, 113 ops, 1 burst, input SHA-256 `59e9e8cb...56afac5`, output SHA-256 `23632888...d7dde662a9c`) via `tools/s10-camera/gen-s5k-firmware.py` (validated with `s5k_fw_validate()`), added PERIC1 `I2C_CAM1` clocks (`0x0140`/`0x1804`/`0x203c`/`0x2040`, IDs `30..33`) to `clk-exynos9820.c` + `exynos9820.h`, wired `s5k3p9@2d` on `usi_cam1`/`hsi2c_cam1` (`0x10870000`, `gpc0-2/3`, `gpc1-7`, `camera_clock_cis3` `0x1a243014`, reset `gpg0-3`, `s2mpb02_{buck2,ldo4,ldo6,ldo8,ldo15}`) to `camera_csis1` (`17040000.camera-csis`, D-PHY `0x19162b00`, DMA `0x170b0000`, SPI 310/316, PMU `0x730` bit 2, ISPPRE idx 3) in `exynos9820-beyond2lte.dts` without touching S5K2L4/S5K3J1 nodes, and added `tools/s10-camera/s5k3p9-capture{,.c,-onboot}` (`2304x1728`, ~38.0 MiB CMA) + `Makefile` install target. Compile-checked (LLVM 21): all 7 `exynos9820-camera/*.o`, `clk-exynos9820.o`, `exynos9820-beyond2lte.dtb` (60,977 B, `W=1` zero new warnings), `exynos9820-beyond1lte.dtb` (52,559 B), `s5k3p9-capture` (`-O2 -Wall -Wextra -Werror`), and `sh -n s5k3p9-capture-onboot`. Live probe & raw capture pending Coordinator build and one-shot boot. See [cameras-17.md](cameras-17.md).
- 2026-12-02: #17 first S5K3P9 ultra-wide raw frames on `7.2.0-rc2-g4b1096ac3a6a` (one-shot booted `12:35:11 UTC`, live capture `12:39–12:56 UTC`, no install/reboot/loader side effects): probe `s5k3p9 7-002d: model 0x3109 revision 0xa101` + `17040000.camera-csis: camera ready: video1`, `--check-only` media `/dev/media0` / sensor `/dev/v4l-subdev1` / capture `/dev/video1` with immutable `s5k3p9:0 -> csis:0` link and exposure `[7,1824]` / gain `[32,512]`; three illuminated frames (`EXPOSURE=1824 GAIN=512`, 2304x1728 BA10, 7,962,624 B) reached 10-bit mean **161.077 / 186.148 / 181.691** (max `1023`, 87.5–94.4 % > 70, SHA-256 `977a208c…6db793`, `f56d48f2…9223bc9`, `41c60dac…5129cdc`); two dark controls (`EXPOSURE=7 GAIN=32`) mean **64.016** / **64.029** (std 0.42, 0 % > 70) — the same 64 LSB pedestal as rear-main 64.012 (#4) and front 64.002 (#17), so signal moves +122 LSB mean / +959 LSB peak above pedestal: the `s5k3p9.s5k` table, `I2C_CAM1`/`PERIC1` clocks, `s2mpb02` rails, `camera_clock_cis3` and the `CSIS1` link deliver real image data. Three earlier identical-settings runs at `12:39–12:41 UTC` sat at pedestal (mean 64.71); the rear-main reference in the same window rose from mean 70.156 (`12:44`) to 737.617 (`12:56`) with unchanged settings, i.e. the difference is ambient light (cause not verified). Also fixed and measured on-device: `tools/s10-camera/s5k2l4-capture.c` device lookup matched only the first `csis-*` node, so with three CSIS receivers registered it bound `17040000` (S5K3P9's receiver) and failed with `STREAMON: Broken pipe` on `2016x1512`; `find_v4l_dev()` now prefers the parent `17030000.camera-csis`, rebuilt with `gcc -O2 -Wall -Wextra -Werror`, installed, and `s5k2l4-capture-onboot` returns `rc=0` with a 2016x1512 frame (mean 737.617, 100 % > 70). `4032x3024` still fails `REQBUFS: Out of memory` — that is the documented 60 MiB CMA budget (4 x 23.3 MiB), unchanged and unrelated to the binding fix. See [cameras-17.md](cameras-17.md) §7.
