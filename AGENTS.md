# AGENTS.md — omnipha/linux-samsung-s10-exynos9820

Repository for the Samsung Galaxy S10 series (Exynos 9820: `beyond2lte` / S10+, `beyond1lte` / S10) Linux kernel, device trees, companion userspace helpers (`tools/s10-*`), and bring-up documentation.

## Baseline & Tracking

- Track the current upstream Linux base version in `README.md` (`v7.3.8`; previous `v7.2-rc2` baseline preserved on `main-7.2`).
- Track the active rebase inventory, commit classification (`drop` / `retain` / `adapt`), replay order, and boot measurements in `Documentation/beyond2lte/kernel-7.3-rebase.md`.

## Workflow Rules

- **One issue per step.** Work rebase and feature issues sequentially; record measured results directly in the corresponding issue before closing it.
- **Pull requests only.** Never force-push or push directly to `main`.
- **Kernel rebases go only through `tools/rebase-to.sh`.** Replay retained commits with `git rebase --onto` from an official Linux tag. Never rewrite history by copying a whole source tree over another branch.
- **Drop only with upstream evidence.** Only drop a downstream commit when the target Linux tag is verified to contain that exact behavior.
- **No claim without a measurement.** Build, boot as a one-shot entry first (`tools/s10-camera/s10-install-kernel.sh` or documented one-shot boot path), and measure hardware behavior before changing defaults or promoting to `main`.
- **Keep rollback paths intact.** Preserve `safemode.conf`, keep `debian-s10.conf` untouched until one-shot verification passes, and retain the previous baseline branch and boot entry as rollback.
- **Keep device-specific changes isolated.** Shared Exynos 9820 changes live in common drivers and `exynos9820*.dtsi`; `beyond1lte`-specific wiring stays in `arch/arm64/boot/dts/exynos/exynos9820-beyond1lte.dts` (and `beyond1lte` board helpers/docs). Do not claim S10 (`beyond1lte`) support from S10+ (`beyond2lte`) measurements.
- **Respect privacy and secrets.** Never commit SSH private keys, device serials, IMEIs, MAC addresses, Wi-Fi SSIDs/PSKs, IP addresses, or unredacted proprietary blobs.

## Status docs are the single source of hardware truth

- Each phone codename owns one short `Documentation/<codename>/STATUS.md`. The README links to it and never carries its own component claims.
- Rules for the status file: header badges (model, codename, state, measured units), tables only, per-component evidence link where a deep dive exists. Each row uses one state emoji: works, partial, not measured, blocked. Section icons and a devices table stay on the README; prose analysis stays in `bringup-evidence.md` next to it.
- After any hardware verification, boot test or rollback: update the matching STATUS.md in the same change. A new kernel build without new measurements does not change the STATUS. Never write "not tested" into a model row when a sibling model was tested, and never move one model's numbers into another.
