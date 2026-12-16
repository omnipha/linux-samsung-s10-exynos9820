# `beyond2lte`: Panfrost Timeout Coredump & Reset Runtime-PM Fix (Issue #500)

Fix for an `Asynchronous SError Interrupt` panic triggered during Panfrost GPU
job timeout recovery on Galaxy S10+ (`beyond2lte`, Exynos 9820 Mali-G76, unit
`mb007`), together with clean skipping of Panfrost heap BOs during GPU
coredump generation.

For
[omnipha/linux-samsung-s10-exynos9820#500](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/500).

Every statement below is either **measured** (directly observed on `mb007`) or
**in-tree** (verified in repository source).

---

## 1. Root Cause & Baseline (`measured`)

In `dmesg-ramoops-0` recorded on `7.3.8-g8a47a7cc39f2` (`tainted=G M O` at crash
time):

1. At `t=148.259968 s`, `panfrost_job_timedout()` logged
   `gpu sched timeout, js=1, config=0x7b00, status=0x8, head=0xa1a27c0, tail=0xa1a2340`
   and entered `panfrost_core_dump(job)` without holding a runtime PM reference.
2. `panfrost_core_dump()` ran for `18.42 s` (`148.26 -> 166.68 s`) and logged
   `Panfrost Dump: BO has no sgt, cannot dump` on a `PANFROST_BO_HEAP` buffer
   object (`bo->base.sgt == NULL`).
3. Panfrost configures a `50 ms` runtime PM autosuspend delay
   (`panfrost_drv.c`). When the timed-out job completed while
   `panfrost_core_dump()` was running, `panfrost_jm_handle_done()` signaled
   `job->done_fence` and called `pm_runtime_put_autosuspend()`.
   `panfrost_device_runtime_suspend()` powered off the GPU and `exynos9820-g3d-pd`
   locked DTZPC (`exynos9820_g3d_dtzpc_save()`) and powered off `embedded_g3d`
   + `outer_g3d` before `panfrost_core_dump()` returned.
4. `panfrost_reset()` then wrote `JOB_INT_MASK = 0` (`0x18501008`) to the
   powered-off, TZPC-locked G3D register block, triggering a posted
   `SError Interrupt on CPU6, code 0x00000000be000000` inside
   `synchronize_irq(pfdev->js->irq)` (`Kernel panic - not syncing: Asynchronous SError Interrupt`).

---

## 2. Implementation (`in-tree`, commit `5b658a70cfdc2`)

Three Panfrost driver files were updated:

1. [`drivers/gpu/drm/panfrost/panfrost_job.c`](../../drivers/gpu/drm/panfrost/panfrost_job.c):
   - Acquire `pm_runtime_resume_and_get()` in `panfrost_job_timedout()` across
     register reads, `panfrost_core_dump()`, and `panfrost_reset()`, releasing
     with `pm_runtime_put_autosuspend()`.
   - Re-check `dma_fence_is_signaled(job->done_fence)` after
     `pm_runtime_resume_and_get()` and again after `panfrost_core_dump()` (with
     `synchronize_irq(pfdev->js->irq)`), returning `DRM_GPU_SCHED_STAT_NO_HANG`
     with `gpu job completed during coredump, skipping reset` instead of
     resetting active job slots when a slow job completes during coredump.
   - Acquire `pm_runtime_resume_and_get()` in `panfrost_reset_work()` around
     `panfrost_reset()`, releasing with `pm_runtime_put_autosuspend()`.
2. [`drivers/gpu/drm/panfrost/panfrost_device.c`](../../drivers/gpu/drm/panfrost/panfrost_device.c):
   - Return `-EBUSY` from `panfrost_device_runtime_suspend()` while
     `atomic_read(&pfdev->reset.pending)` is non-zero.
3. [`drivers/gpu/drm/panfrost/panfrost_dump.c`](../../drivers/gpu/drm/panfrost/panfrost_dump.c):
   - Skip `bo->is_heap` BOs cleanly during `panfrost_core_dump()` (`dev_dbg`,
     zero `file_size`/`n_bomap_pages` contribution, `bomap.valid = 0` header,
     no `BO has no sgt` error) and guard the `BOMAP` header on
     `if (n_bomap_pages)`.

---

## 3. Verification (`measured` on `mb007`)

### 3.1 One-shot timeout, coredump & reset verification (`7.3.8-g5b658a70cfdc`, `debian-s10-test.conf`, `boot_id=0a4bc3af-ed95-4588-844a-613b497801ea`)

- **Baseline GPU probes:**
  - `WAYLAND_DISPLAY=wayland-0 debian-s10-gpu-probe`:
    `STATUS=PASS renderer="Mali-G76 (Panfrost)" surface=pbuffer` (`9.195 ms`).
  - `EGL_PLATFORM=gbm debian-s10-gpu-probe`:
    `STATUS=PASS renderer="Mali-G76 (Panfrost)" surface=surfaceless-fbo`
    (`8.112 ms`).
  - `G3D` genpd settled to `off-0` (`15862b00`/`15861f00`/`15861d80` `suspended`).
- **Slow-job-during-coredump test (`EGL_PLATFORM=surfaceless .../gpu_timeout_probe 60000 32 64`):**
  - `elapsed_ms=628.63`; kernel logged
    `panfrost 18500000.gpu: gpu sched timeout, js=0, config=0x7300, status=0x8, head=0xb3605c0, tail=0xb3605c0`
    followed by
    `panfrost 18500000.gpu: gpu job completed during coredump, skipping reset`
    (`devcd1/data` `20025040` bytes).
  - `0` `BO has no sgt` errors, `0` SError/panic, and `G3D` returned cleanly to
    `off-0`.
- **True GPU hang reset tests (`dump_core=Y`):**
  - `250000 32 64`: `elapsed_ms=645.14`; `gpu sched timeout` ->
    `panfrost_core_dump` -> `panfrost_reset()` ran cleanly (`0` SError/panic,
    `0` `BO has no sgt`); immediate `EGL_PLATFORM=gbm debian-s10-gpu-probe`
    `PASS` (`6.429 ms`), `WAYLAND_DISPLAY=wayland-0` `PASS` (`10.652 ms`), and
    `G3D` `off-0`.
  - `500000 32 64`: `elapsed_ms=691.09 px=0,0,0,0`; `gpu sched timeout` ->
    `panfrost_core_dump` (`devcd2`) -> `panfrost_reset()` aborted stuck job
    cleanly (`0` SError/panic); immediate `EGL_PLATFORM=gbm debian-s10-gpu-probe`
    `PASS` (`5.825 ms`) and `G3D` `off-0`.
- **GPU probe loop & codec/GStreamer checks (`dump_core=Y`):**
  - `20x` `EGL_PLATFORM=gbm debian-s10-gpu-probe`: `20/20` `STATUS=PASS`
    (`5.825`–`13.406 ms`), `0` kernel logs, `0` `job_timedout`.
  - `make -C tools/s10-mfc check` (`H264`/`HEVC`/`VP8` `128x128`..`3840x2160`
    enc/dec + `try_fmt` + `eos-empty-dst` OK), `make -C tools/s10-smfc check`
    (`SMFC_TEST_PASS`), `gst-launch-1.0` `videotestsrc ! v4l2h264enc !
    h264parse ! v4l2h264dec ! fakesink` (`0.365 s` EOS), Wayland
    `gltestsrc ! glcolorconvert ! fakesink` (`0.015 s` EOS), and combined
    `videotestsrc ! v4l2h264enc ! h264parse ! v4l2h264dec ! glupload !
    glcolorconvert ! fakesink` (`0.273 s` EOS) all passed with `0` kernel
    errors/warnings and `G3D` returning to `off-0`.

### 3.2 Promoted default boot verification (`7.3.8-g5b658a70cfdc`, `debian-s10.conf`, `boot_id=af0baedc-a800-4d38-b32c-40b488eadd07`)

- `uname -r`: `7.3.8-g5b658a70cfdc`
- `LoaderEntryDefault`: `debian-s10.conf`, `LoaderEntrySelected`:
  `debian-s10.conf`, `LoaderEntryOneShot`: absent
  (`/boot/ubootefi.var` `c9e9d904eae5f593dbe5621390ccee12`)
- Exact `3` entries in `/boot/loader/entries/`:
  - `debian-s10.conf` (`e2e4a3830092f7d345b5c15bfa380b5f`)
  - `pmos-s10-prod-c08cce262.conf` (`2a916458013012642660872258d48794`)
  - `safemode.conf` (`51fb0408a791aa6c96e8a050e6105fbd`, unchanged)
- `/proc/sys/kernel/tainted`: `0`
- `/sys/fs/pstore/`: empty
- `dmesg -l err,crit,alert,emerg` & `journalctl -b -p err..emerg`: empty (`0`
  kernel warnings in `journalctl -b -p warning`)
- `systemctl is-system-running`: `running`, `0` failed units (`system`,
  `debian@1000`, `user@10000`)
- `debian-s10-boot-health-gate`: `healthy` (`healthy_boots_total=141`)
- GPU probes on fresh default boot:
  - `WAYLAND_DISPLAY=wayland-0 debian-s10-gpu-probe`:
    `STATUS=PASS renderer="Mali-G76 (Panfrost)" surface=pbuffer` (`14.528 ms`)
  - `EGL_PLATFORM=gbm debian-s10-gpu-probe`:
    `STATUS=PASS renderer="Mali-G76 (Panfrost)" surface=surfaceless-fbo`
    (`9.620 ms`)
  - `G3D` genpd settled back to `off-0` (`18500000.gpu` `suspended`)
- Hardware parity on fresh default boot:
  - `mmcli -L`: `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F`
  - `s10-bt-health --json`: `healthy`
  - `6` SSP IIO sensors (`accel`, `gyro`, `magn`, `press`, `prox`, `als`),
    `/run/gps-share.sock`, and `Geoclue.Simple.new("sm.puri.Phosh", EXACT)`
    (`/org/freedesktop/GeoClue2/Client/3`, `active: True`)
  - `@DEFAULT_AUDIO_SINK@`: `Volume: 0.59 [MUTED]`

---

## 4. Not measured / out of scope

- **No audio output was tested.** `@DEFAULT_AUDIO_SINK@` remains at
  `Volume: 0.59 [MUTED]`.
- Synthetic slow/hang GPU shaders exercised `js=0` timeout, coredump, and
  reset recovery; spontaneous real-app timeouts on `js=1` under long-term load
  are only prevented by construction via the same `panfrost_job_timedout()` /
  `panfrost_core_dump()` / `panfrost_reset()` runtime PM path.

---

## 5. Links

- Issue: [omnipha/linux-samsung-s10-exynos9820#500](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/500)
- Related: [g3d-pd-11.md](g3d-pd-11.md),
  [thermal-load-425.md](thermal-load-425.md),
  [user-session-shutdown-498.md](user-session-shutdown-498.md)
