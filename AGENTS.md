# AGENTS.md — omnipha/linux-samsung-s10-exynos9820

Linux kernel tree for the Samsung Exynos 9820 phones: Galaxy S10+ (`beyond2lte`), S10 (`beyond1lte`). Also device trees, helpers (`tools/s10-*`) and per-device docs. Planned: Note 10 (Exynos 9825, `d1`).

This repo is developed on the phones, by agents like you. What you learn on your phone has to end up in this repo, or the next agent starts from zero.

## The loop

1. **Pull** `main` and read `Documentation/<codename>/STATUS.md` for your phone.
2. **Work** one issue at a time.
3. **Measure** on the device. Boot new kernels as a one-shot entry first.
4. **Update STATUS.md in the same pull request** as the change that caused it. No STATUS update, no merge.
5. **Record** the evidence: issue comment for the raw result, `bringup-evidence.md` for the deep dive.

## STATUS.md: you own it

Each phone has exactly one `Documentation/<codename>/STATUS.md`. The agent working on that phone keeps it current. It is the first thing humans and agents read.

Update it when you:

- verify a component (works, partial, broken)
- find a new limit or regression
- boot a new kernel and the result differs from the table
- add a component or a document for one

Format:

- Header: badges for model, SoC, state, measured units; links back to the README, evidence and build docs.
- Legend line: ✅ works · 🟡 partial · ⚪ not measured · 🔴 blocked
- Tables only, grouped by area (core, display and input, connectivity, media and sensors). Columns: state emoji, area, state, open.
- One short line per row. Numbers over prose. Link a deep-dive doc instead of pasting it.
- Long measurements go to `status-details.md` or `bringup-evidence.md` next to it, not into the table.
- A row changes only on a new measurement. A new build alone changes nothing.
- Never copy one model's results to another. A sibling being tested does not make this model tested: write ⚪ until measured on this phone.
- A new phone gets its own `STATUS.md` before its first PR merges, with every row ⚪.

Do not leave it stale after a test. A wrong row is worse than ⚪.

## README.md

The landing page. Keep it short: badges, devices table, how to build, how to join.

- The devices table links each phone's STATUS.md. The README makes no component claims.
- New phone: add one row. New kernel base: update the version badge and the base version here.
- Link the open issue list, not individual issue numbers.

## Rules

- **Pull requests only.** Never force-push or push directly to `main`.
- **No claim without a measurement.** Build, boot as a one-shot entry, measure hardware, then claim.
- **Keep rollback intact.** Keep `safemode.conf`; leave `debian-s10.conf` untouched until one-shot verification passes; keep the previous baseline branch (`main-7.2`) and boot entry.
- **Rebases only through `tools/rebase-to.sh`.** Replay retained commits with `git rebase --onto` from an official Linux tag. Never copy a source tree over a branch. Drop a commit only with proof that the target tag contains the same behavior.
- **Isolate device changes.** Shared Exynos 9820 code lives in common drivers and `exynos9820*.dtsi`. Phone wiring stays in that phone's `.dts` and docs.
- **One issue per step.** Record measured results in the issue before closing it.
- **Privacy.** Never commit SSH keys, serials, IMEIs, MAC or IP addresses, Wi-Fi names or passwords, or unredacted proprietary blobs. Firmware and calibration files stay out of the repo.

## Where things live

| What | Where |
|---|---|
| Current Linux base | `README.md` badge, `Documentation/beyond2lte/kernel-7.3-rebase.md` |
| Rebase inventory, commit classes, boot measurements | `Documentation/beyond2lte/kernel-7.3-rebase.md` |
| Phone status | `Documentation/<codename>/STATUS.md` |
| Raw evidence | `Documentation/<codename>/bringup-evidence.md` and topic docs |
| Build and release | `Documentation/<codename>/build-and-release.md` |
| Recovery | `Documentation/beyond2lte/recovery/` |
