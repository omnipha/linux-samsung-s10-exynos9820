# Full-Resolution Camera Capture with 192 MiB CMA Pool on `beyond2lte` (#17)

Verification report for raising `CONFIG_CMA_SIZE_MBYTES` from `60` to `192` in
[`arch/arm64/configs/beyond2lte_defconfig`](../../arch/arm64/configs/beyond2lte_defconfig)
to enable full-resolution `BA10` (`4` V4L2 buffers) capture on all five
`beyond2lte` (`SM-G975F`, unit `mb007`) camera sensors.

Every statement below is labeled **in-tree** (verified in source) or
**measured** (directly observed on `mb007`).

---

## 1. Configuration Change (`in-tree`)

- `arch/arm64/configs/beyond2lte_defconfig`:
  `CONFIG_CMA_SIZE_MBYTES=60` -> `CONFIG_CMA_SIZE_MBYTES=192`
  (commit `0d6342df2` on branch `issue-17-camera-cma-192`).
- With 12 GiB DRAM restored (`MemTotal: 11655036 kB`), reserving 192 MiB
  (`196608K cma-reserved`) below 4 GiB gives enough contiguous DMA buffer space
  for 4-buffer full-resolution `BA10` queues (`~93 MiB` peak for 12 MP
  `4032x3024` at `24,385,536 B/buf`).

---

## 2. Cold-Boot & Memory Verification on `7.2.0-rc2-g0d6342df28e3` (`measured`)

Booted `7.2.0-rc2-g0d6342df28e3` (`#50 SMP PREEMPT Sat Dec 5 16:15:57 UTC 2026`):

- `dmesg` CMA reservation: `cma: Reserved 192 MiB at 0x00000000d4000000`
- `dmesg` memory line:
  `Memory: 11431900K/12470272K available (16640K kernel code, 5502K rwdata, 9032K rodata, 1664K init, 1385K bss, 834416K reserved, 196608K cma-reserved)`
- `/proc/meminfo`: `MemTotal: 11655036 kB` (`free -h`: `11.1G` total, `8.2G` available)
- `/sys/fs/pstore`: empty (`0` entries)
- `/proc/sys/kernel/tainted`: `4100`
- All 5 sensors probed cleanly at boot:
  - `s5k4ha 9-0010`: `model 0x48ab revision 0x0000` -> `/dev/video3` (`17090000.camera-csis`)
  - `s5k3p9 7-002d`: `model 0x3109 revision 0xa101` -> `/dev/video1` (`17040000.camera-csis`)
  - `s5k3j1 8-0010`: `model 0x30a1 revision 0xa101` + `s5k3m3 9-002d`: `model 0x30d3 revision 0xa301` -> `/dev/video2` (`17050000.camera-csis`)
  - `s5k2l4 6-0010`: `model 0x20c4 revision 0xa102` -> `/dev/video0` (`17030000.camera-csis`)

---

## 3. Full-Resolution Capture Results (`measured`)

Each capture requested `4` `BA10` V4L2 buffers, skipped 2 warmup frames, and
verified frame `index 2`:

| Sensor | Resolution | Frame Size (B) | Exposure / Gain | Min / Max (10-bit) | Mean ± Std | >70 (%) | SHA-256 |
| --- | --- | ---: | --- | --- | --- | ---: | --- |
| `s5k2l4` (`video0`) | `4032x3024` | `24,385,536` | `6069 / 512` | `0 / 389` | `105.469 ± 18.943` | `98.301` | `51ca15503af84839e72dbb9ba62b304e7b8409868eaa23a601451a97afd543f8` |
| `s5k3m3` (`video2`) | `4032x3024` | `24,385,536` | `1633 / 128` | `43 / 101` | `71.031 ± 3.859` | `55.232` | `641d9e2a81a974fb2d434918aae2a90d63b9a4fbb2f27f5cea6b94761bbaad66` |
| `s5k3j1` (`video2`) | `3648x2736` | `19,961,856` | `1377 / 128` | `59 / 770` | `110.111 ± 33.800` | `96.117` | `cc5de9b46010e9728f8f2c3ac3142ffe00c9972ea733a223cf1ba76f43fc229c` |
| `s5k4ha` (`video3`) | `3104x2326` | `14,439,808` | `912 / 128` | `34 / 1023` | `98.055 ± 26.627` | `90.068` | `d746c0b3bbe11fc81bdb02f84068ec8517c53dc995b02d8b0a8b12c5a26952c3` |
| `s5k3p9` (`video1`) | `2304x1728` | `7,962,624` | `1759 / 128` | `61 / 86` | `70.887 ± 3.944` | `51.225` | `1e5593c0ba673b1c20b178d10e2b958350fd1602d584fe7297dd83bd4de8ae9b` |

- `dmesg` had `0` `cma_alloc` failures, `0` `Out of memory` errors, `0` `CSIS`
  errors, and `0` `Oops` / `BUG:` / `WARNING:` / `Internal error` / `lockup`
  entries.

---

## 4. Companion Subsystem Checks (`measured`)

- `wlan0`: `UP,LOWER_UP`
- `/usr/local/sbin/s10-bt-health`: `status=healthy`, `exit_code=0`, `adapter=hci0`, `powered=yes`, `pairable=yes`
- `mb007-audio-route.service`: `active (exited)`, `status=0/SUCCESS`
- `s10-g3d-render 3`: `Mali-G76 MC12 (Panfrost)`, `206` frames in `3.01 s`, `68.4 fps`
- `/dev/watchdog0`: `state=active`, `timeout=60` (`systemd[1]` hardware watchdog)
