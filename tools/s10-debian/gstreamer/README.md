# GStreamer V4L2 M2M Encoder Fix for Galaxy S10+ (`samsung,beyond2lte`)

Debian `trixie` packages `gstreamer1.0-plugins-good` (`1.26.2-1+deb13u2`, LGPL-2.0+). On Exynos 9820 `s5p-mfc` (`/dev/video5`), hardware H.264/HEVC/VP8/MPEG4 encoding via `v4l2h264enc` (and sibling `v4l2*enc` elements) hit three issues:

1. **Multi-planar `OUTPUT` buffer plane sizing (`sys/v4l2/gstv4l2bufferpool.c`)**: `s5p-mfc-enc` returns `plane_fmt[0].sizeimage` larger than `stride * height` (256-byte MFCv13 linear buffer tail padding and 16-line macroblock height alignment, e.g. `77056` vs `76800` for `320x240` `NM12`). `gst_v4l2_object_save_format()` aligns `info->offset[1]` to `76800` (`plane_size[0]`), while `gst_v4l2_allocator_alloc_mmap()` / `reset_size()` left `mem[0]->size` at `77056`. `gst_buffer_find_memory()` therefore mapped `mem[0]` for plane 1 (`76800 < 77056`), overflowing plane 0's `mmap` (`SIGSEGV`, or `SIGILL` when corrupting an adjacent `liborc` JIT page). `gst_v4l2_buffer_pool_dqbuf()` already resized `CAPTURE` buffer memories via `obj->plane_size[i]`; extracting `gst_v4l2_buffer_pool_resize_group_planes()` and calling it on `OUTPUT` buffers in `gst_v4l2_buffer_pool_acquire_buffer()` keeps `mem[i]->size` aligned with `GstVideoMeta` offsets.
2. **Finite `OUTPUT` pool deadlock (`sys/v4l2/gstv4l2bufferpool.c`)**: `s5p-mfc` does not expose `CREATE_BUFS`, capping `pool0:sink` at `max_buffers = min_buffers` (`2`). When all pool buffers are queued in the kernel, `gst_v4l2_buffer_pool_acquire_buffer()` blocked in the base class without draining finished `OUTPUT` buffers via `VIDIOC_DQBUF`. Trying `DONTWAIT` first and draining `gst_v4l2_buffer_pool_dqbuf()` while `num_queued > 0` prevents the stall.
3. **Inline SPS/PPS header mode (`sys/v4l2/gstv4l2videoenc.c`)**: `s5p-mfc-enc` defaults `V4L2_CID_MPEG_VIDEO_HEADER_MODE` to `V4L2_MPEG_VIDEO_HEADER_MODE_SEPARATE`, emitting a standalone un-timestamped header buffer that `gst_v4l2_video_enc_loop()` consumed as frame `0`, causing frame `0`'s IDR keyframe to be dropped. Setting `V4L2_MPEG_VIDEO_HEADER_MODE_JOINED_WITH_1ST_FRAME` on open (unless overridden in `extra-controls`) keeps 1-to-1 frame/buffer matching.
4. **`v4l2deviceprovider` `/dev/v4l-subdev*` & `NULL` element assertions (`sys/v4l2/v4l2-utils.c`, `sys/v4l2/v4l2_calls.c`)**: `gst_v4l2_iterator_next()` previously yielded all `video4linux` udev nodes without checking `ID_V4L_VERSION == 2`, causing `gst_v4l2_device_provider_probe()` (triggered by `libgstuvch264.so` / `chatty --gapplication-service`) to open all 12 `/dev/v4l-subdev*` nodes with `v4l2object->element == NULL` and trigger 12 `gst_element_message_full_with_details: assertion 'GST_IS_ELEMENT (element)' failed` criticals on `VIDIOC_QUERYCAP`. Filtering `ID_V4L_VERSION == 2` in `gst_v4l2_iterator_next()` and guarding `v4l2object->element` before calling `GST_ELEMENT_ERROR` eliminates the assertions.

*(Companion kernel fix in `omnipha/linux-samsung-s10-exynos9820`: `enc_post_frame_start()` timestamp/timecode propagation, `V4L2_FIELD_NONE`, `vidioc_g_parm()` `OUTPUT_MPLANE` check, and probe/state log cleanup.)*

## Apply & Install

Built against Debian `trixie` `gst-plugins-good` `1.26.2` (`libgstreamer-plugins-base1.0-dev`, `libgudev-1.0-dev`, `libv4l-dev`):

```sh
patch -p1 < gst-plugins-good-v4l2-beyond2lte.patch
meson setup _build -Dauto_features=disabled -Dv4l2=enabled \
  -Dv4l2-libv4l2=enabled -Dv4l2-gudev=enabled -Dv4l2-probe=true \
  -Dtests=disabled -Ddoc=disabled
ninja -C _build sys/v4l2/libgstvideo4linux2.so
sudo install -d -m 0755 /usr/local/lib/aarch64-linux-gnu/gstreamer-1.0
sudo install -m 0755 _build/sys/v4l2/libgstvideo4linux2.so \
  /usr/local/lib/aarch64-linux-gnu/gstreamer-1.0/libgstvideo4linux2.so
sudo dpkg-divert --local --rename \
  --divert /usr/lib/aarch64-linux-gnu/gstreamer-1.0/libgstvideo4linux2.so.distrib \
  --add /usr/lib/aarch64-linux-gnu/gstreamer-1.0/libgstvideo4linux2.so
sudo ln -sfn /usr/local/lib/aarch64-linux-gnu/gstreamer-1.0/libgstvideo4linux2.so \
  /usr/lib/aarch64-linux-gnu/gstreamer-1.0/libgstvideo4linux2.so
```
