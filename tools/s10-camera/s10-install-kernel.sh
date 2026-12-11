#!/bin/sh
# Install a built beyond2lte kernel, modules, OOT helpers, initramfs, and loader entry.
# Usage:
#   sudo s10-install-kernel.sh <release> <repo-root> [entry-name]
#
# Safety invariants:
# - Never modifies safemode.conf, loader.conf, or /boot/ubootefi.var.
# - Normalizes /usr/lib/modules permissions so non-root tools can inspect modules.
# - Always packs initramfs via s10-pack-initramfs (keeping hci_uart out of early initramfs).
#
# SPDX-License-Identifier: GPL-2.0
set -eu

REL=${1:?usage: s10-install-kernel.sh <release> <repo-root> [entry-name]}
REPO=${2:?usage: s10-install-kernel.sh <release> <repo-root> [entry-name]}
ENTRY=${3:-debian-s10-test.conf}

[ "$(id -u)" -eq 0 ] || { echo "must run as root" >&2; exit 1; }

case "$ENTRY" in
    */*|""|safemode.conf|pmos-s10-prod-*.conf)
        echo "refusing unsafe loader entry name: $ENTRY" >&2
        exit 2
        ;;
    *.conf) ;;
    *) ENTRY="$ENTRY.conf" ;;
esac

REPO=$(cd "$REPO" && pwd)
OUT_DIR=${OUT_DIR:-$REPO/out}

if [ "$REL" = "auto" ] && [ -r "$OUT_DIR/include/config/kernel.release" ]; then
    REL=$(cat "$OUT_DIR/include/config/kernel.release")
fi

if [ -r "$OUT_DIR/include/config/kernel.release" ]; then
    BUILT_REL=$(cat "$OUT_DIR/include/config/kernel.release")
    if [ "$BUILT_REL" != "$REL" ]; then
        echo "release mismatch: requested '$REL', built '$BUILT_REL'" >&2
        exit 1
    fi
fi

IMAGE="$OUT_DIR/arch/arm64/boot/Image"
DTB="$OUT_DIR/arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dtb"
PACK_INITRAMFS=${S10_PACK_INITRAMFS:-"$REPO/tools/s10-camera/s10-pack-initramfs"}

[ -f "$IMAGE" ] || { echo "missing kernel Image: $IMAGE" >&2; exit 1; }
[ -f "$DTB" ] || { echo "missing DTB: $DTB" >&2; exit 1; }
[ -x "$PACK_INITRAMFS" ] || { echo "missing executable s10-pack-initramfs: $PACK_INITRAMFS" >&2; exit 1; }

if [ -d /usr/lib/llvm21/bin ]; then
    PATH="/usr/lib/llvm21/bin:$PATH"
    export PATH
fi

mkdir -p /boot/dtbs/exynos /boot/loader/entries
install -m 0700 "$IMAGE" "/boot/vmlinuz-$REL.tmp"
mv -f "/boot/vmlinuz-$REL.tmp" "/boot/vmlinuz-$REL"
install -m 0700 "$DTB" "/boot/dtbs/exynos/$REL.dtb.tmp"
mv -f "/boot/dtbs/exynos/$REL.dtb.tmp" "/boot/dtbs/exynos/$REL.dtb"

make -C "$REPO" O="$OUT_DIR" ARCH=arm64 LLVM=1 INSTALL_MOD_PATH=/usr modules_install

OOT_EXTRA="/usr/lib/modules/$REL/extra"
install -d -m 0755 "$OOT_EXTRA"
for mdir in "$REPO/tools/s10-modem/boot" "$REPO/tools/s10-modem/tty" "$REPO/tools/s10-nfc"; do
    [ -f "$mdir/Makefile" ] || continue
    make -C "$OUT_DIR" M="$mdir" ARCH=arm64 LLVM=1 KBUILD_MODPOST_WARN=1 modules
    for ko in "$mdir"/*.ko; do
        [ -f "$ko" ] || continue
        install -m 0644 "$ko" "$OOT_EXTRA/"
    done
done

depmod -a "$REL"
chmod 0755 /usr/lib/modules
chmod -R u+rwX,go+rX,go-w "/usr/lib/modules/$REL"

INITRD_TMP="/boot/initramfs-$REL-fw.tmp"
S10_INITRAMFS_OUT="$INITRD_TMP" "$PACK_INITRAMFS" "$REL" /usr/lib/modules
chmod 0700 "$INITRD_TMP"
mv -f "$INITRD_TMP" "/boot/initramfs-$REL-fw"

DEFAULT_CONF="/boot/loader/entries/debian-s10.conf"
if [ -r "$DEFAULT_CONF" ]; then
    OPTIONS=$(sed -n 's/^options //p' "$DEFAULT_CONF" | head -1)
fi
if [ -z "${OPTIONS:-}" ]; then
    OPTIONS="console=tty0 loglevel=7 fbcon=font:TER16x32 vconsole.font=ter-u32n vconsole.font_scale=2 pmos_boot_uuid=F314-0336 pmos_root_uuid=431ab7da-21bd-4b59-bc12-9688bf5ba12a pmos_rootfsopts=defaults pmos_rootsubdir=var/lib/machines/debian-s10 mb007.usb=1 mb007.muic=1 pstore.compress=none pstore.kmsg_bytes=131072 ramoops.ecc=1"
fi

if [ "$ENTRY" = "debian-s10.conf" ]; then
    SORT_KEY="90-debian-s10"
else
    SORT_KEY="92-${ENTRY%.conf}"
fi

ENTRY_PATH="/boot/loader/entries/$ENTRY"
cat > "${ENTRY_PATH}.tmp" <<EOF
title S10 Debian trixie arm64 ($REL)
sort-key $SORT_KEY
linux vmlinuz-$REL
initrd initramfs-$REL-fw
devicetree dtbs/exynos/$REL.dtb
options $OPTIONS
EOF
chmod 0700 "${ENTRY_PATH}.tmp"
mv -f "${ENTRY_PATH}.tmp" "$ENTRY_PATH"

echo "installed release=$REL entry=$ENTRY_PATH"
