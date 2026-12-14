# `libcamera` `simple` Pipeline & SoftISP for Galaxy S10+ (`samsung,beyond2lte`)

Debian `trixie` packages `libcamera` `0.4.0-7` (`LGPL-2.1-or-later`). The upstream `SimplePipelineHandler` (`src/libcamera/pipeline/simple/simple.cpp`) uses an explicit `supportedDevices[]` list, so `exynos9820-csis` (`/dev/media0`–`/dev/media3`) was ignored and `cam`, `libcamerasrc`, PipeWire (`libspa-0.2-libcamera`), and GNOME `snapshot` saw zero cameras.

## Patches

1. **`libcamera-softisp-stop-fix.patch`** (upstream `libcamera` `LGPL-2.1-or-later` commits `9bc8b6a573a6`, `b72d78947557`, `ba4715ffedea`, `cd32e069ecf2`, `72a890e11ada`, `86ffaf936dc6`, `ebe53fdbe64e`, and `8c30369119f4`):
   - Makes `SoftwareIsp` inherit `Object` so its signals dispatch on the `CameraManager` thread, tracks `queuedInputBuffers_` / `queuedOutputBuffers_` across `SoftwareIsp::queueBuffers()` and `stop()`, adds `Thread::dispatchMessages(..., Object *receiver)` and public `Thread::removeMessages()`, and drains/cancels in-flight SoftISP buffers before `PipelineHandler::stop()` asserts `queuedRequests_.empty()`.
   - Fixes `pipewire` crashing with `SIGABRT` (`FATAL default pipeline_handler.cpp:375 assertion "data->queuedRequests_.empty()" failed in stop()`) when `snapshot` or a PipeWire `libcamera` stream disconnects mid-frame.
2. **`libcamera-softisp-awb-lut-fix.patch`** (adapted from upstream `libcamera` `LGPL-2.1-or-later` commits `4ec1d75fdda9`, `d3e76fe1d1fb`, `0201e11f276d`, `6a7fe29a1870`, `07240afa12d2`, `d5d00b9`, `1102a9685460`, `7d650a23d168`, and `852ffae2a01a`):
   - **`src/libcamera/software_isp/debayer_cpu.cpp`**: pass window-relative `y - window_.y` (and `yEnd - window_.y`) to `stats_->processLine0()` / `stats_->processLine2()`, fixing zero-pixel SoftISP stats on cropped output sizes such as `640x480` (`window_.y = 516 >= 480`) and missed bottom rows on `1920x1080`.
   - **`src/libcamera/software_isp/swstats_cpu.{h,cpp}`**: normalize 10-bit/12-bit unpacked `sumR_`/`sumG_`/`sumB_` to 8-bit scale in `finishFrame()` (`sumShift_ = 2` for 10-bit unpacked `BA10`/`SGRBG10`) so RGB sums match the 8-bit `yHistogram` and `blackLevel`.
   - **`src/ipa/simple/algorithms/awb.cpp`**: use `uint64_t(0)` in `std::accumulate`, subtract `blackLevel * nPixels` equally from `sumR_`, `sumG_`, `sumB_` (one sample per superpixel, not `offset/4` and `offset/2`), clamp against `uint64_t` underflow, and skip gain updates on pitch-dark/empty frames (`mean <= 0.2`) instead of driving AWB gains to `4.0`.
   - **`src/ipa/simple/algorithms/blc.cpp`**: initialize default `blc.level` fallback to `16` and guard `total == 0` in `BlackLevel::process()`.
   - **`src/ipa/simple/algorithms/lut.cpp`**: apply black-level subtraction before AWB channel gains (`black level -> gains -> gamma`, `gamma = 1.0 / 2.2`) so `blackLevel` pixels remain `(0, 0, 0)` regardless of R/B gains instead of turning bright magenta when AWB gains exceed `1.0`.
3. **`libcamera-exynos9820-beyond2lte.patch`**:
   - **`src/libcamera/pipeline/simple/simple.cpp`**:
     - Registers `{ "exynos9820-csis", {}, true }` in `supportedDevices[]` with `swIspEnabled = true`, enabling CPU SoftISP (`debayer_cpu` + `IPASoftSimple` AE/AWB/BLC) over `/dev/udmabuf` (accessible to the active seat user via Debian's `70-uaccess.rules`).
   - **`src/ipa/libipa/camera_sensor_helper.cpp`**:
     - Adds `CameraSensorHelperS5kCis` (`blackLevel_ = 4096` for 10-bit black pedestal `64`, `AnalogueGainLinear{ 1, 0, 0, 32 }` matching `S5K_GAIN_MIN = 0x20` `1.0x` in `s5k-cis.c`) and registers all five `s5k-cis` sensors (`s5k2l4`, `s5k3j1`, `s5k3m3`, `s5k3p9`, `s5k4ha`).
   - **`src/libcamera/sensor/camera_sensor_properties.cpp`**:
     - Adds `unitCellSize` and `sensorDelays` (`{ 2, 2, 2, 2 }`) for `s5k2l4`, `s5k3j1`, `s5k3m3`, `s5k3p9`, and `s5k4ha`.
   - **`src/libcamera/software_isp/software_isp.cpp`**:
     - Removes `DmaBufAllocator::DmaBufAllocatorFlag::CmaHeap` from `SoftwareIsp::SoftwareIsp()` (`SystemHeap | UDmaBuf` only) so SoftISP processed output buffers allocate from `/dev/dma_heap/system` or `/dev/udmabuf` rather than exhausting the `192 MiB` CMA pool (`/dev/dma_heap/reserved`) needed by `exynos9820-csis` raw V4L2 buffers (e.g., `4604x3456-ABGR8888` `63.6 MiB`/frame on `s5k3p9`).
4. **`libcamera-softisp-af.patch`** (`LGPL-2.1-or-later`, SoftISP lens & contrast autofocus):
   - **`include/libcamera/ipa/soft.mojom` & `src/libcamera/software_isp/software_isp.{h,cpp}` & `src/libcamera/pipeline/simple/simple.cpp`**: extracts `CameraLens` (`V4L2_CID_FOCUS_ABSOLUTE`) limits (`focusMin`, `focusMax`, `focusDefault`) from `sensor->focusLens()` into `IPALensInfo`, passes them to `IPASoftSimple::{init,configure}()`, and connects `IPASoftEventInterface::setLensPosition` -> `SimpleCameraData::setLensPosition()` -> `CameraLens::setFocusPosition()`.
   - **`include/libcamera/internal/software_isp/swisp_stats.h` & `src/libcamera/software_isp/swstats_cpu.{h,cpp}`**: accumulates central-ROI (`[width/4..3*width/4) × [height/4..3*height/4)`) normalized 8-bit horizontal squared green gradient (`focusGradient_`), sum (`focusSum_`), and count (`focusCount_`) inside the existing line-stats loop.
   - **`src/ipa/simple/algorithms/af.{h,cpp}`, `ipa_context.h`, `soft_simple.cpp`, & `data/uncalibrated.yaml`**: registers `controls::AfMode`, `controls::AfTrigger`, and `controls::LensPosition` (`0..10` dioptres) only when a `CameraLens` is present (`s5k2l4`, `s5k3j1`, `s5k3m3`, omitted on fixed-focus `s5k3p9` and `s5k4ha`), implements `AfModeManual`, `AfModeAuto`, and `AfModeContinuous` with black-level-adjusted dark-frame safety parking (`netLuma < 8.0 -> focusDefault`), `1`-frame settle, coarse-to-fine contrast hill-climbing, and sustained-defocus re-trigger.
5. **`libcamera-softisp-metadata.patch`** (adapted from upstream `libcamera` `LGPL-2.1-or-later` commits `4e343af7dfbb` and `fb9908158644`):
   - **`include/libcamera/ipa/soft.mojom` & `include/libcamera/internal/software_isp/software_isp.h` & `src/libcamera/software_isp/software_isp.cpp` & `src/ipa/simple/soft_simple.cpp`**: removes the empty-`ControlList` drop in `IPASoftSimple::processStats()`, emits `metadataReady(frame, metadata)` across `IPASoftEventInterface` and `SoftwareIsp::metadataReady`.
   - **`src/libcamera/pipeline/simple/simple.cpp`**: adds `SimpleFrames` (`SimpleFrameInfo`) request/metadata tracking and `SimpleCameraData::tryCompleteRequest()` / `metadataReady()` so completed `Request::metadata()` carries IPA algorithm metadata (`AfState`, `LensPosition`) while safely bypassing `metadataRequired` on `FrameError`/`FrameCancelled` paths during `stopDevice()`.
6. **`s5k-simple-ipa.yaml`**:
   - Baseline SoftISP IPA tuning file (`BlackLevel`, `Af`, `Awb`, `Lut`, `Agc`, matching `uncalibrated.yaml`) installed as `s5k2l4.yaml`, `s5k3j1.yaml`, `s5k3m3.yaml`, `s5k3p9.yaml`, and `s5k4ha.yaml` under `/usr/local/share/libcamera/ipa/simple/` so `IPAProxy` does not emit `Configuration file '<sensor>.yaml' not found` warnings (`Af` becomes a no-op on sensors without `CameraLens`).
7. **`52-beyond2lte-camera.conf`**:
   - WirePlumber `monitor.libcamera.rules` drop-in installed to `/etc/wireplumber/wireplumber.conf.d/52-beyond2lte-camera.conf` so all five sensors carry distinct descriptions (`Rear Camera (Main)`, `Rear Camera (Ultrawide)`, `Rear Camera (Telephoto)`, `Front Camera`, `Front Camera (Secondary)`) and `s5k2l4` (`Rear Camera (Main)`) is selected as the default PipeWire camera (`priority.session = 900`).

## Apply, Build & Install

Built against Debian `trixie` `libcamera` `0.4.0-7` (`libyaml-dev`, `libgnutls28-dev`, `python3-jinja2`, `python3-ply`, `libdrm-dev`, `libjpeg-dev`, `libtiff-dev`, `libyuv-dev`, `libevent-dev`, `libgstreamer-plugins-base1.0-dev`):

```sh
git apply libcamera-softisp-stop-fix.patch
git apply libcamera-softisp-awb-lut-fix.patch
git apply libcamera-exynos9820-beyond2lte.patch
git apply libcamera-softisp-af.patch
git apply libcamera-softisp-metadata.patch
meson setup _build --prefix=/usr/local --libdir=lib/aarch64-linux-gnu \
  -Dgstreamer=enabled -Dtracing=disabled -Dpycamera=disabled \
  -Dqcam=disabled -Dtest=false -Dv4l2=false -Ddocumentation=disabled \
  -Dpipelines=simple -Dipas=simple
ninja -C _build -j6
sudo ninja -C _build install
for s in s5k2l4 s5k3j1 s5k3m3 s5k3p9 s5k4ha; do
  sudo install -m 0644 s5k-simple-ipa.yaml "/usr/local/share/libcamera/ipa/simple/${s}.yaml"
done
sudo ldconfig
sudo dpkg-divert --local --rename \
  --divert /usr/lib/aarch64-linux-gnu/gstreamer-1.0/libgstlibcamera.so.distrib \
  --add /usr/lib/aarch64-linux-gnu/gstreamer-1.0/libgstlibcamera.so
sudo ln -sfn /usr/local/lib/aarch64-linux-gnu/gstreamer-1.0/libgstlibcamera.so \
  /usr/lib/aarch64-linux-gnu/gstreamer-1.0/libgstlibcamera.so
```
