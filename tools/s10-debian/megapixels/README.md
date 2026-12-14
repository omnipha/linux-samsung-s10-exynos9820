# Megapixels 2.0 camera configuration for Galaxy S10+ (`samsung,beyond2lte`)

Debian `trixie` packages `libmegapixels1` (`0.2.1-1`, `pkg-config` `1.1.0`), `libdng1` (`0.2.1-2`), and `libraw-bin` (`0.21.4-2+deb13u1`), which match `Megapixels 2.0.0-alpha2` (GPL-3.0, upstream `megapixels-org/Megapixels` tag `2.0.0-alpha2`, commit `46ada9c17f5475626d11fdab4818be5a3499b90b`). Debian's packaged `megapixels` (`1.8.3-1`) only supports 8-bit / packed 10-bit Bayer formats (`GRBG8`/`GRBG10P`), whereas `exynos9820-csis` outputs unpacked 16-bit `V4L2_PIX_FMT_SGRBG10` (`GRBG10` / `BA10`).

## Local fixes applied on `Megapixels 2.0.0-alpha2` (`/usr/local/bin/megapixels`)

See [megapixels-beyond2lte.patch](megapixels-beyond2lte.patch) for the exact diff applied on top of `2.0.0-alpha2` (`46ada9c17f5475626d11fdab4818be5a3499b90b`):

1. `src/camera.h`: set `MAX_VIDEO_BUFFERS` to `4` (down from `20`) so `vb2_dma_contig` allocations for full-res `4032x3024` / `4608x3456` frames fit within the `192 MiB` CMA pool, and add `uint64_t stream_id` to `MPBuffer`.
2. `src/camera.c`, `src/io_pipeline.h`, `src/io_pipeline.c`, & `src/process_pipeline.c`:
   - Initialize preview mode score to `-1e9f` and use floating-point area ratio so preview selects the lower-resolution `>=30 fps` mode (`2016x1512`) instead of falling back to full-resolution `4032x3024`.
   - Set `pipeline_changed = true` before `update_process_pipeline()` on both capture-mode entry and preview-mode return so `process_pipeline` updates its `mode` and `burst_length`.
   - Release blank-frame buffers (`mp_io_pipeline_release_buffer(buffer.index, buffer.stream_id)`) before returning from `on_frame()` during pipeline flush.
   - Return `false` on `EAGAIN` in `mp_camera_capture_buffer()` so `on_capture()` does not dispatch uninitialized stack `MPBuffer` values, tag `MPBuffer.stream_id` with `stream_generation` across stream restarts (`capture()`, post-capture preview restore, camera switch) to drop stale `release_buffer()` callbacks that caused `VIDIOC_QBUF error 22`, quiesce `capture_source` and stop `mp_process_pipeline_stop()` before closing/unmapping `mpcamera` and freeing `io_pipeline` in `mp_io_pipeline_stop()` (fixing `SIGSEGV`/`SIGBUS` on quit), and guard NULL `stdout` in `post_process_finished()`.
3. `meson.build` & `src/dcp.c`:
   - Set `SYSCONFDIR` with a leading `/` (`join_paths('/', get_option('sysconfdir'))`) so `/etc/megapixels/config/%s,%s.dcp` is searched cleanly.
   - Fix `find_calibration_by_model()` (upstream checked `%s.conf` in `XDG_CONFIG_HOME` and incremented `const char *fmt++` instead of indexing `paths[i]`, which walked to `"/"`, matched `access("/", F_OK)`, and left `forward_matrix_1` zeroed, disabling GLES2 viewfinder AWB in `gles2_debayer_set_shading()` and writing zero `ForwardMatrix1` into DNGs). Also add lowercase sensor-name lookup and guard `tone_curve_length == 0` in `parse_calibration_file()`.
4. `src/state.h`, `src/process_pipeline.h`, `src/io_pipeline.c`, `src/process_pipeline.c`, & `src/main.c` (`ak7374` VCM contrast autofocus & UI focus state):
   - Propagate `.exposure.min`, `.focus.min`, and `.can_af_trigger` through `mp_state_io`, `mp_state_proc`, and `mp_state_main`; keep `state_io` values synchronized when `process_pipeline` updates `V4L2_CID_FOCUS_ABSOLUTE`/`EXPOSURE`/`GAIN`/`DIGITAL_GAIN`; reset `manual_req` on camera switches (`run_camera_switch_action()`) and avoid clobbering `init_controls()` values during `camera_changed`.
   - Fix `start_focus()` (previously wrote boolean `1` to `V4L2_CID_FOCUS_ABSOLUTE`, moving `ak7374` to `0`/`1`, and blocked `V4L2_CID_AUTO_FOCUS_START`), `update_controls()` (checked `!state_io.gain.manual_req` for `V4L2_CID_FOCUS_AUTO` and let `main.c`'s uninitialized `focus.value_req = 0` slam the VCM to `0` on every auto frame), and `open_focus_controls()` (use `state.focus.min` instead of `0`).
   - Replace the broken contrast AF in `src/process_pipeline.c` (unsigned subtraction `(y - last_y)^2` wrapped to garbage, hardcoded range `200..1023` exceeded `ak7374`'s `0..511`) with signed 2D central-ROI gradient sharpness, dark-luma guard (`avg_luma < 8.0` parks at `af_default_pos`), coarse-to-fine sweep over `[focus.min .. focus.max]` (`coarse_step = range / 16`, `fine_step = coarse_step / 4`), `mp_process_pipeline_focus()` tap-to-focus (`has_auto_focus_start`), and throttled continuous re-lock checks.

5. `mpegize.py` (`/usr/local/libexec/megapixels/mpegize.py`, GPLv2+):
   - Fix `sa_read()` audio caps from `U16LE` to `S16LE` (matching `movie_audio_rec` `PA_SAMPLE_S16LE` / `.48000-s16le-stereo.sa`), guard empty initial audio/video paths, and cast frame `buffer.duration` to `int`.
   - Remove the `10 MiB` `file.read()` truncation limit in `sa_read()`, `grw_read()`, and `jpeg_read()` (allowing `>10 MiB` `2016x1512` `RGBA` / `2304x1728` `RGB` `.grw` frames) and slice `rgb_data[:i]` before the `\0` footer.
   - Prefer hardware `v4l2h264enc` (`extra-controls="c,frame_level_rate_control_enable=1,video_bitrate=4000000" ! h264parse`) in `pipeline_264enc()` before `x264enc`/`openh264enc` (since `x264enc` is not installed and `openh264enc` fails with `cmInitParaError` at `2016x1512`), and add a GStreamer `message::error` bus handler so pipeline errors exit cleanly instead of hanging.
6. `data/debayer.vert`, `data/debayer.frag`, & `src/zbar_pipeline.c` (unpacked 16-bit LE RAW10 preview & QR/barcode support):
   - `data/debayer.frag`: unpack little-endian 16-bit byte pairs for `FMT_{BGGR,GBRG,GRBG,RGGB}10` (`(low * 255.0 + high * 65280.0) / 1023.0`, adapted from `butztill/s10-linux` `patches/megapixels-unpacked-raw10.patch`, GPL-3.0-only, with bounds clamping and `top_right_uv`/`bottom_left_uv` vertex swap correction), clamp post-matrix RGB to `[0.0, 1.0]`, and guard `pow()` against non-positive inputs. This fixes the highlight rainbow wrap-around, false color casts, and broken software AE/AWB/AF stats across all four `s5k-cis` sensors.
   - `data/debayer.vert`: switch shader precision from `mediump` (`fp16` on Panfrost, which quantized `uv.x / pixel_size.x` past `1024` pixels and caused vertical Bayer-parity striping) to `highp` (`fp32`).
   - `src/zbar_pipeline.c`: decode unpacked `V4L2_PIX_FMT_S{BGGR,GBRG,GRBG,RGGB}10` (`uint16_t >> 2`) into `Y800` for live ZBar QR/barcode scanning instead of dropping preview frames as unsupported.
7. `src/process_pipeline.c` (`save_dng()` unpacked RAW10 + stride):
   - When `v4l_pixfmt` is unpacked `10`/`12`-bit Bayer (`S{BGGR,GBRG,GRBG,RGGB}{10,12}`), set `dng.bit_depth = 16` while keeping the `10`/`12`-bit `WhiteLevel` (`1023`), and call `libdng_set_stride(&dng, width_to_bytes + padding)` (requires `libdng >= 0.2.2`).

## `libdng` `0.2.2` stride fix (`/usr/local/lib/aarch64-linux-gnu/libdng.so.1.2.0`)

Debian `trixie` packages `libdng1` (`0.2.1-2`), whose `libdng_write_with_thumbnail()` advances the input buffer by `width` bytes per row regardless of pixel bit depth, scrambling multi-byte raw frames (`SGRBG10` at `4032x3024` has `8064` bytes/row). Install upstream `megapixels-org/libdng` tag `0.2.2` (`438df53`, MIT license) with `--prefix=/usr/local --libdir=lib/aarch64-linux-gnu` and run `sudo ldconfig` (`meson test` `4/4 OK`).

## Calibration profiles (`.dcp`)

[gen-dcp.py](gen-dcp.py) generates neutral colorimetric baseline DNG Camera Profile files (`samsung,beyond2lte,{rear,front,wide,tele}.dcp`) using CIE Illuminant A (`17`) / D65 (`21`) `ColorMatrix1`/`2`, D50 `ForwardMatrix1`/`2`, and an sRGB-like `ProfileToneCurve` (`[0.0, 0.0, 0.25, 0.54, 1.0, 1.0]`). Note: per-sensor ColorChecker target calibration remains open.

## Install

```sh
sudo install -d -m 0755 /etc/megapixels/config
sudo install -m 0644 samsung,beyond2lte.conf /etc/megapixels/config/samsung,beyond2lte.conf
sudo python3 gen-dcp.py --output-dir /etc/megapixels/config
sudo install -m 0644 ../udev/90-beyond2lte-camera-flash.rules /etc/udev/rules.d/
sudo udevadm control --reload
sudo udevadm trigger --subsystem-match=leds --action=change
megapixels-configlint /etc/megapixels/config/samsung,beyond2lte.conf
```

`Rear`, `Wide`, and `Tele` configure `FlashPath: "/sys/class/leds/s2mpb02:strobe";`, which requires `CONFIG_LEDS_CLASS_FLASH=y` and `devm_led_classdev_flash_register()` in `s10-s2mpb02` plus `90-beyond2lte-camera-flash.rules` so users in the `video` group can write `flash_strobe`.

## `libmegapixels` lens & media-node fix (`/usr/local/lib/aarch64-linux-gnu/libmegapixels.so.1`)

Debian `trixie` packages `libmegapixels1` (`0.2.1-1`), whose `find_media_node()` in `src/parse.c` mutates `camera->lens_path` before checking whether the candidate `/dev/media*` node contains the requested `SensorDriver` (leaking `Front`'s `ak7374` `/dev/v4l-subdev7` onto fixed-focus `Wide` `s5k3p9`), and ignores `MEDIA_LNK_FL_ANCILLARY_LINK` when multiple `MEDIA_ENT_F_LENS` entities share `/dev/media2` (giving `Tele` `s5k3m3` `Front`'s `/dev/v4l-subdev7` instead of `ak7374 14-000f` `/dev/v4l-subdev9`).

See [libmegapixels-beyond2lte.patch](libmegapixels-beyond2lte.patch) applied on top of upstream `megapixels-org/libmegapixels` (`1f86f248a835bd1cf92752a1a7cac471d65a403e`, GPL-3.0+), installed to `/usr/local/lib/aarch64-linux-gnu/libmegapixels.so.1` (`--libdir=lib/aarch64-linux-gnu`):
- `Rear` (`s5k2l4`): `/dev/v4l-subdev2` (`ak7374 14-000c`)
- `Front` (`s5k3j1`): `/dev/v4l-subdev7` (`ak7374 15-000c`)
- `Wide` (`s5k3p9`): no lens (`NULL`)
- `Tele` (`s5k3m3`): `/dev/v4l-subdev9` (`ak7374 14-000f`)
