# S10 kernel: build, share and use

The same source can be built on an x86-64 Linux machine or directly on the
S10 running ARM64 Linux. The phone is a development machine too; use whichever
machine has the tools, disk space and time. No GitHub Actions are required.

This guide targets the **Exynos Galaxy S10 SM-G973F (`beyond1lte`)**. The
kernel is experimental. A successful build does not establish that it boots.
The files are not an Android boot image or a complete operating system.

## 1. Build from source

Install Git, GNU make and a C build environment, Clang/LLVM and LLD, flex,
bison, bc, Python 3, Perl, `pahole` (dwarves), OpenSSL and libelf development
headers, kmod (`depmod`), cpio, zstd and xz. On Ubuntu versions offering these
packages, for example:

```sh
sudo apt install git build-essential clang-17 lld-17 llvm-17 flex bison bc \
  python3 perl dwarves libssl-dev libelf-dev kmod cpio zstd xz-utils
```

On an Alpine-based phone (mb013), the equivalent set was installed with:

```sh
sudo apk add clang21 lld21 llvm21 llvm21-dev flex bison bc pahole \
  elfutils-dev openssl-dev zstd xz cpio perl dtc gcc make
```

Alpine ships the LLVM tools under `/usr/lib/llvm21/bin` while the binaries are
suffixed; keep that directory in `PATH` in addition to `/sbin` and `/usr/sbin`
so `ld.lld`, `depmod` and friends are found.

The verified build used LLVM 21.1.8 on ARM64 (the same compiler family the
running kernel `7.2.0-rc2-g4335ac7b815f` was built with on `OPENCLAW026`).
LLVM 17 also works for beyond2lte; a native build on the phone takes about
1.5 h with `-j6`.

Choose a source commit or release tag. In an existing checkout, fetch first;
keep your uncommitted work safe rather than overwriting it. A clean checkout
makes the exact source easier to identify.

```sh
git clone https://github.com/omnipha/linux-samsung-s10-exynos9820.git
cd linux-samsung-s10-exynos9820
git switch --detach <commit>   # e.g. cf43bd497a4775d2adc996d1a97f0af552e5874c
git status --short
git rev-parse HEAD
export PATH="/usr/lib/llvm21/bin:$PATH:/usr/sbin:/sbin"
make O=out ARCH=arm64 LLVM=1 beyond2lte_defconfig
make -j6 O=out ARCH=arm64 LLVM=1 Image modules dtbs
```

`beyond2lte_defconfig` is used for beyond1lte too; the board difference lives
in the device tree, not the config. Reduce `-j` if the phone runs low on
memory (7 GB RAM is enough for `-j6`). The artifacts are:

- `out/arch/arm64/boot/Image`: ARM64 kernel.
- `out/arch/arm64/boot/dts/exynos/exynos9820-beyond1lte.dtb`: S10 device tree.
- `out/.config`: the actual build configuration.
- `out/include/config/kernel.release`: the exact version used by the modules.

A different source commit, configuration, compiler or available Git tags can
change the generated version and output. Publish only builds from committed
source; uncommitted changes cannot be reproduced from a public commit. Use an
Image, DTB, modules and initramfs built for the **same** kernel. The `.config`
and commit allow a build to be repeated; bit-for-bit reproducibility has not
yet been established.

## 2. Package a build

After the build above, the following stages the modules without touching the
running machine's `/lib/modules` and creates three files in `artifacts/`.
It works on a build host or on the phone itself. `mktemp` creates a new staging
folder; it does not delete or overwrite the phone's existing kernels.

```sh
COMMIT=$(git rev-parse HEAD)
SHORT=$(git rev-parse --short=12 HEAD)
REL=$(cat out/include/config/kernel.release)
STAGE=$(mktemp -d "${TMPDIR:-/tmp}/s10-kernel.XXXXXXXX")
make O=out ARCH=arm64 LLVM=1 INSTALL_MOD_PATH="$STAGE" modules_install
rm -f "$STAGE/lib/modules/$REL/build" "$STAGE/lib/modules/$REL/source"
mkdir -p "$STAGE/boot" artifacts
install -m 0644 out/arch/arm64/boot/Image "$STAGE/boot/Image"
install -m 0644 out/arch/arm64/boot/dts/exynos/exynos9820-beyond1lte.dtb \
  "$STAGE/boot/exynos9820-beyond1lte.dtb"
cp out/.config "artifacts/beyond1lte-kernel-$SHORT.config"
tar -C "$STAGE" -cJf "artifacts/beyond1lte-kernel-$SHORT.tar.xz" boot lib
(cd artifacts && sha256sum "beyond1lte-kernel-$SHORT.tar.xz" \
  "beyond1lte-kernel-$SHORT.config" > "beyond1lte-kernel-$SHORT.sha256")
printf 'commit=%s\nkernel_release=%s\nstaging=%s\n' "$COMMIT" "$REL" "$STAGE"
```

The archive contains the Image, DTB and the matching `lib/modules/<release>`
tree. It does **not** contain firmware, calibration data, an initramfs or
credentials. The config and checksum file accompany it. Inspect the output and
remove the temporary staging directory when finished.

## 3. Download or publish a release

[GitHub Releases](https://github.com/omnipha/linux-samsung-s10-exynos9820/releases)
holds downloadable builds, separate from Git source history. The first
beyond1lte build is an **experimental pre-release**; `cf43bd497a47` was boot-tested on mb013 (2026-11-29).
Download in a new working directory, either via the browser or with
[GitHub CLI](https://cli.github.com/) (`gh`), installed separately:

```sh
mkdir -p s10-download && cd s10-download
gh release download beyond1lte-kernel-$SHORT \
  --repo omnipha/linux-samsung-s10-exynos9820
sha256sum -c beyond1lte-kernel-$SHORT.sha256 && \
  tar -tJf beyond1lte-kernel-$SHORT.tar.xz && \
  tar -xJf beyond1lte-kernel-$SHORT.tar.xz
```

The SHA-256 check detects accidental corruption; it does not authenticate the
publisher. Compare the full commit and test status in the release notes.
Do not extract the archive directly over `/` or `/boot`.

A maintainer can publish a newly packaged build manually, without CI:

```sh
gh release create "beyond1lte-kernel-$SHORT" \
  --repo omnipha/linux-samsung-s10-exynos9820 \
  --target "$COMMIT" --prerelease \
  --title "S10 (beyond1lte) kernel build $SHORT" \
  --notes "Commit $COMMIT; kernel $REL; built with LLVM 21 on ARM64 (mb013). Boot-test result: see notes." \
  "artifacts/beyond1lte-kernel-$SHORT.tar.xz" \
  "artifacts/beyond1lte-kernel-$SHORT.config" \
  "artifacts/beyond1lte-kernel-$SHORT.sha256"
```

Push the source commit first. Record compiler version, configuration and actual
build and device-test results in the notes. Check whether the tag already exists
before creating a release; do not overwrite somebody else's release.

## 4. Use on an existing Linux S10

A build made locally and a verified download have the same logical inputs:
`Image`, DTB and matching module tree. Neither is a complete bootable installation.
Do not write an `Image` directly to an Android boot partition.

**Boot path used on mb013 (measured 2026-11-29):** systemd-boot on the `/boot`
FAT partition. Add a new entry file (`linux`, `initrd`, `devicetree`,
`options`) with versioned file names; do not overwrite existing files. Keep the
previous entries as fallback and select the new entry via `default` in
`loader.conf`. The initramfs is not part of the release: it was rebuilt locally
from the previous pmOS initramfs (11 modules + WLAN firmware, XZ with CRC32,
modules from this build, `depmod` run for this release). Whether the boot menu
can be operated by key press on the S10 has not been tested.

**One-shot boot entry verification on mb013 (measured 2026-12-24, #546):**
`systemd-boot 262.2-0` on `Das U-Boot 8230.256` (`UEFI 2.110`) advertises
`LoaderFeatures=0x3fffff` (bit 4, `ENTRY_ONESHOT=1`). Setting
`LoaderEntryOneShot` (vendor GUID `4a67b082-0a4c-41cf-b6c7-440b29bb8c4f`,
UTF-16LE, NV+BS+RT `0x7`) in `/boot/ubootefi.var` using
`tools/s10-debian/lib/debian_s10_ubootefi.py` works for one-shot kernel tests
without changing `loader.conf`:

1. Back up `/boot/ubootefi.var` first (e.g., `make_dated_backup()`, creating
   `/boot/ubootefi.var.bak-20261224T151320Z`, leaving `.orig` untouched).
2. Parse with `parse_varfile()`, set `LoaderEntryOneShot` with `set_var()` and
   `encode_utf16_str("<entry>.conf")`, serialize with `serialize_varfile()`, and
   write atomically with `atomic_write_bytes()`.
3. Reboot. `systemd-boot` selects the one-shot entry once and removes
   `LoaderEntryOneShot` from `/boot/ubootefi.var` and EFI variables.

Measured round-trip on `mb013` (boot `e2657863-9d76-4c82-98ec-0b6766bc7bbd`,
`7.3.8-gc32285655943`):

| Check | Result |
| --- | --- |
| Baseline `/boot/ubootefi.var` (`1232` B, `reserved=0`) | SHA256 `2b71389be080ed3469045bbd6b042633ad267c86dc77547bacdf9724bd2a751d` (`== .orig`, `== .bak-20261224T151320Z`) |
| `parse_varfile()` -> `serialize_varfile()` round-trip | Byte-identical (`True`) |
| In-memory arm `LoaderEntryOneShot=k7.3.8-gc32285655943.conf` | `1360` B, SHA256 `60295bdb5fa57444f30ccd5d0bc0d0650fc2896c851360b8e27c45190211b594`; `remove_var()` round-trip byte-identical to baseline |
| After boot `efivarfs` `LoaderEntrySelected` | `k7.3.8-gc32285655943.conf` |
| After boot `efivarfs` `LoaderEntryOneShot` | Absent (consumed) |
| After boot `/boot/ubootefi.var` | Reverted to baseline SHA256 `2b71389be080ed3469045bbd6b042633ad267c86dc77547bacdf9724bd2a751d` (`LoaderEntryOneShot=None`) |
| `loader.conf` `default` during test | Unchanged (`k7.3.8-g0860dabd419c.conf`) |

This verifies one-shot selection and consumption on a bootable kernel. It does
not by itself verify automatic watchdog recovery from a pre-`start_kernel` hang
(the S3C2410 watchdog starts on driver probe).

**CMA headroom for full-resolution raw camera capture:** the default
`CONFIG_CMA_SIZE_MBYTES=60` leaves too little contiguous DMA memory for full-res
V4L2 capture (4 `REQBUFS` buffers plus 1 CSIS scratch buffer require ~116.3 MiB
for rear S5K2L4 `4032x3024` and ~95.2 MiB for front S5K3J1 `3648x2736`, while
Phosh/display already consumes part of the pool). Add `cma=256M` to the kernel
`options` line in the systemd-boot entry when capturing full-resolution raw
frames (binned modes `2016x1512` / `1824x1368` need ~29 MiB / ~23.8 MiB).

Stage modules (safe, does not change the boot selection):

```sh
(
set -euo pipefail
REL=$(basename "$(find lib/modules -mindepth 1 -maxdepth 1 -type d)")
test -f boot/Image && test -f boot/exynos9820-beyond1lte.dtb
test ! -e "/lib/modules/$REL"
sudo mkdir -p "/lib/modules/$REL"
sudo cp -a "lib/modules/$REL/." "/lib/modules/$REL/"
sudo depmod -a "$REL"
)
```

## 5. DTB comparison against the running device

Measured on mb013 while running kernel `7.2.0-rc2-g4335ac7b815f` (its live
DTB was built from a private tree, not this repo): the repo-built
`exynos9820-beyond1lte.dtb` (commit cf43bd497a47) adds exactly the nodes the
running device lacks, and matches it everywhere else except the live-only
`memory` node (created by the bootloader at boot, never in a source DTB):

- Only in the built DTB: Bluetooth node and its three pin groups, the two
  `cirrus,cs35l40` amplifiers, `codec@0` (CS47L93) on SPI2, `audio-probe`,
  `abox-speaker-card`, `abox-mic-card`, `amp-int-pins`, plus `mailbox` and
  `modem` nodes.
- Identical in both: ramoops/reserved-memory (`reg 0xfd910000 0x200000`,
  record/console/pmsg each 0x40000), USB wrapper `status = "okay"`, and all
  other shared buses, clocks, regulators.
- Live `usb@10c00000/usb@0` has no `dr_mode` property (a UDC `10c00000.usb`
  exists, so gadget mode works); the repo build sets
  `dr_mode = "peripheral"` explicitly (#53).
- Live nodes where the repo DTB differs only in `status`: `usi@104700c0` +
  `spi@10470000`, `usi@108400c0` + `serial@10840000`, `usi@109a00c0` +
  `i2c@109a0000` are `disabled` on the running device and `okay` in the repo
  build (expected: the running DT predates #52/#55).

The repo source produces a DTB containing the USB gadget (#53), ramoops (#54),
Bluetooth (#52) and audio (#55) nodes. Verified on device after boot: `hci0`
registered, ALSA cards `S10` and `S10Mic`, ramoops region active, 440 Hz
playback audible (owner-confirmed) after raising `Analog PCM Volume`. Bluetooth
patch firmware (not distributed) is required for a working controller; pairing
and audio capture were not tested.
