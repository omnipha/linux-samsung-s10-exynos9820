# Linux 7.3 rebase

Status: prepared, not started. `main` stays on Linux 7.2-rc2 until a rebased kernel boots and is measured.

## Measured baseline

- Current `origin/main`: `5c6bea6548663fc7d9890b915553d26e26256463` (Linux 7.2-rc2).
- Official base contained by `main`: Linux `v7.2-rc2`, `8cdeaa50eae8dad34885515f62559ee83e7e8dda`.
- Repository delta above that base: 458 commits, 300 files, 0 commits behind.
- Rebase target: official Linux `v7.3.8`, `5c986616994475d0e5f56f22dfddd2fadcd2c07b` (released 2026-12-06). Linux 7.4 is still a release candidate.
- `test/rebase-7.3.5` is 285 commits behind current `main` and is not a starting point.

## Issues

| Step | Issue | Device |
|---|---|---|
| Inventory | #350 | all S10 |
| Drop upstream duplicates | #351 | all S10 |
| Replay onto v7.3.8 | #352 | all S10 |
| Boot and measure | #353 | beyond2lte |
| Verify shared result | #354 | beyond1lte |
| Promote and document rollback | #355 | all S10 |

## Rules

- Replay commits with `git rebase --onto`. Do not replace the tree by copying source.
- Keep commits separate. Drop a commit only when v7.3.8 already provides its behavior.
- Do not force-push `main`. Keep the 7.2 line and boot entry as rollback.
- Record measurements before changing the default boot entry.
- Board-specific changes stay in the matching device tree.
