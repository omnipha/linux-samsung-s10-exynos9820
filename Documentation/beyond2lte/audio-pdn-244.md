# Audio Pinconf PDN Fix on `beyond2lte` (Issue #244)

Restores `S10` (`cs35l41` speakers) and `S10Mic` (`cs47l93` / `madera`
microphones) ALSA soundcard probing on `beyond2lte` (`mb007`) by removing
unsupported `samsung,pin-con-pdn` and `samsung,pin-pud-pdn` properties from
`pinctrl_alive` and `pinctrl_cmgp` audio interrupt pins.

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Cause (`measured` + `in-tree`)

- On `7.2.0-rc2-ge24d43f1a9f7`, `/proc/asound/cards` reported
  `--- no soundcards ---` and `mb007-audio-route.service` failed with
  `start-limit-hit`.
- `dmesg` logged two pinctrl group configuration failures:
  - `samsung-pinctrl 15c30000.pinctrl: pin_config_group_set op failed for group 24`
    (`amp_int`, `gpm24-0` in `pinctrl_cmgp`), preventing `109a0000.i2c`
    (`hsi2c38`) and both `cs35l41` amplifiers (`2-0040`, `2-0041`) from probing.
  - `samsung-pinctrl 15850000.pinctrl: pin_config_group_set op failed for group 18`
    (`codec_irq`, `gpa2-2` in `pinctrl_alive`), preventing `spi2.0`
    (`cirrus,cs47l93`) from probing.
- `pinctrl_alive` and `pinctrl_cmgp` lack power-down (`PDN`) registers, and
  `samsung_pinconf_group_set()` returns `-EINVAL` when `samsung,pin-con-pdn` or
  `samsung,pin-pud-pdn` is set on those banks. The same issue had previously
  been fixed for `beyond1lte` in PR #189 (#187).

---

## 2. Device Tree Fix (`in-tree`)

- `arch/arm64/boot/dts/exynos/exynos9820-common.dtsi`: removed
  `samsung,pin-con-pdn` and `samsung,pin-pud-pdn` from `codec_irq` (`gpa2-2`,
  `pinctrl_alive`).
- `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`: removed
  `samsung,pin-con-pdn` and `samsung,pin-pud-pdn` from `amp_int` (`gpm24-0`,
  `pinctrl_cmgp`).

---

## 3. Verification on `mb007` (`7.2.0-rc2-g74e51ba6be8e`, `measured`)

- **Clean pinctrl & codec probe**: zero `pin_config_group_set op failed` lines
  in `dmesg`. Both `cs35l41 2-0040` and `cs35l41 2-0041` (`Revision: A0`) and
  `madera spi2.0` (`CS47L93 silicon revision 1`) probed cleanly.
- **ALSA soundcards**: `/proc/asound/cards` registered `0 [S10]: s10-abox - S10`
  and `1 [S10Mic]: s10-mic - S10Mic`; `aplay -l` and `arecord -l` listed both
  hardware devices.
- **Userspace ALSA config & route service**: `/etc/alsa/conf.d/50-pulseaudio.conf`
  from `alsa-plugins-pulse-1.2.12-r3` was a dangling relative symlink
  (`usr/share/alsa/alsa.conf.d/50-pulseaudio.conf` missing its leading `/`),
  causing `amixer` / `arecord` / `mb007-audio-route` to fail on config parse.
  After repointing it to `/usr/share/alsa/alsa.conf.d/50-pulseaudio.conf`,
  `mb007-audio-route.service` succeeded (`status=0/SUCCESS`) and
  `mb007-audio-route --check` passed for both `S10` and `S10Mic`.
- **Capture-only test (no audio playback)**:
  `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 2` captured `96,000` frames
  (`384,000` bytes) with non-zero ambient PCM (`ch0_rms=45.30`,
  `ch1_rms=64.88`). No speaker playback test was run.
- **`madera` runtime PM**: `spi2.0` transitioned to `suspended`, survived a
  second `arecord` capture and re-suspended cleanly with zero
  `vdd_codec_1p2` / `unbalanced disables` warnings in `dmesg`.
- **Companion subsystems on `7.2.0-rc2-g74e51ba6be8e`**:
  - `MemTotal`: `11655036 kB` (`12 GiB` DRAM active)
  - `wlan0`: `UP`, gateway ping `2/2` packets (`0%` loss)
  - GPU (`Mali-G76 MC12 (Panfrost)`): `s10-g3d-render 3` -> `188 frames` in
    `3.01s` (`62.5 fps`)
  - MFC (`s5p-mfc`): `s10-mfc-test` passed all 6 H.264/HEVC (`128x128`,
    `1920x1080`, `3840x2160`) encode+decode checks
  - DRM (`19030000.display-controller`): `connected`
  - `watchdog0`: `active` (`60 s`), `cpuidle` C2 active on `cpu0`
  - `/sys/fs/pstore`: empty; zero Oops/BUG/WARNING in `dmesg`.
