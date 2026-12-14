# `callaudiod` Split Playback/Capture Card Fix for Galaxy S10+ (`samsung,beyond2lte`)

Debian `trixie` packages `callaudiod` `0.1.10-1+b2` (`GPL-3.0-or-later` / `LGPL-3.0-or-later`).
On Exynos 9820 `beyond2lte`, ALSA registers the playback codec (`S10`, `snd_soc_s10_abox`) and digital microphones (`S10Mic`, `snd_soc_s10_mic`) as two separate sound cards:

- `S10` (`card 0`): speaker + earpiece ports (`mb007-s10-speaker`, `mb007-s10-earpiece`), no capture source.
- `S10Mic` (`card 1`): internal + headset microphone capture source, plus the 3.5mm headphone sink (`mb007-s10-headphones`) when `Headphone Jack` is plugged in.

Upstream `src/cad-pulse.c` required both the capture source and all output ports (including headphones) to belong to the exact same PulseAudio card index (`info->card == self->card_id`), leaving `self->source_id = -1`, `MicState = 0` (`CALL_AUDIO_MIC_UNKNOWN`), `MuteMic` returning `false`, and `S10Mic` `mb007-s10-headphones` sinks ignored during `SelectMode` / `EnableSpeaker` / jack hotplug.

## Fix (`callaudiod-split-mic-card.patch`)

- Track the split secondary card (`self->mic_card_id`) during `init_card_info()` and `PA_SUBSCRIPTION_EVENT_CARD` (`PA_PROP_DEVICE_FORM_FACTOR == "internal"` with a `PA_DEVICE_PORT_TYPE_MIC` port, excluding modem cards) and defer sink/source list queries until `init_card_info()` finishes (`eol != 0`).
- Allow `process_new_source()` to accept a non-monitor `"sound"` source on `self->mic_card_id` when the primary card `self->card_id` provides no capture source (while still preferring `self->card_id` if one appears).
- Track a secondary headphone sink (`self->alt_sink_id` / `self->alt_sink_name` / `self->alt_sink_available`) on `self->mic_card_id` across `init_sink_info()`, `PA_SUBSCRIPTION_EVENT_SINK` (`NEW` / `CHANGE` / `REMOVE`), `PA_SUBSCRIPTION_EVENT_CARD` (`NEW` / `CHANGE` / `REMOVE`), `SelectMode`, and `EnableSpeaker`:
  - Route `CALL_AUDIO_MODE_DEFAULT` and `CALL_AUDIO_MODE_CALL` (when speaker is off) to `S10Mic`'s `mb007-s10-headphones` sink whenever `alt_sink_available` is true (`PA_PORT_AVAILABLE_NO` ports do not claim default sink and do not emit spurious `no available output found!` warnings).
  - Route `EnableSpeaker(true)` to `S10`'s `mb007-s10-speaker` port and restore `S10` as default sink; route `EnableSpeaker(false)` back to `S10Mic` headphones when plugged in, or `S10` `mb007-s10-earpiece` when unplugged.
  - Restore `S10` as default sink (selecting `earpiece` in call mode or `speaker` in default mode) when `S10Mic`'s headphone sink is removed or becomes unavailable, and reset `SpeakerState` to `CALL_AUDIO_SPEAKER_OFF` when leaving a call (`SelectMode(0)`) on non-voice-profile cards.
- Subscribe to `PA_SUBSCRIPTION_EVENT_SOURCE` `CHANGE` and `REMOVE` events and `self->source_card_id` card changes, syncing `MicState` when `info->mute` changes externally.
- Handle `PA_SUBSCRIPTION_EVENT_CARD | PA_SUBSCRIPTION_EVENT_REMOVE` for `self->card_id` (alongside `self->mic_card_id`), resetting primary card/sink/port state and coalescing `init_pulseaudio_objects()` re-enumeration via `reinit_id`, and preserve `CALL_AUDIO_MODE_CALL` earpiece/speaker selection across sink re-creation (`wireplumber` restarts) without leaking `speaker_port`/`earpiece_port` or ignoring `mic_card_id` hot-plug.
- Downgrade initial `init_card_info()` empty/waiting state (`self->card_id < 0`) to `g_debug` so D-Bus activation ahead of `wireplumber` ALSA card probing does not emit a spurious `CRITICAL` before `PA_SUBSCRIPTION_EVENT_CARD` binds `S10` and `S10Mic`, and avoid logging a skip message for `S10Mic` once `self->mic_card_id` is already bound.

## Test (`test-callaudiod-split-card.c`)

Compiles against the patched `callaudiod` object files with an in-memory PulseAudio state machine covering plug/unplug, call mode, `EnableSpeaker`, `MuteMic`, port-availability flips, `S10Mic`-before-`S10` enumeration order, `PA_PORT_AVAILABLE_NO` suppression, late `S10Mic` arrival, and primary/mic card removal & re-binding across simulated `wireplumber` restarts:

```sh
cc -g -Wall -Wextra -Isrc -Ilibcallaudio -I_build/libcallaudio -I_build/data -I_build \
  $(pkg-config --cflags gio-2.0 gio-unix-2.0 glib-2.0 gobject-2.0) \
  test-callaudiod-split-card.c \
  _build/src/callaudiod.p/cad-pulse.c.o \
  _build/src/callaudiod.p/cad-manager.c.o \
  _build/src/callaudiod.p/meson-generated_.._.._data_callaudio-dbus.c.o \
  _build/src/callaudiod.p/meson-generated_.._.._libcallaudio_libcallaudio-enums.c.o \
  -o _build/test-callaudiod-split-card \
  $(pkg-config --libs gio-2.0 gio-unix-2.0 glib-2.0 gobject-2.0)
./_build/test-callaudiod-split-card -v
```

## Apply & Install

Built against Debian `trixie` `callaudiod` `0.1.10` (`libasound2-dev`, `libpulse-dev`, `libglib2.0-dev`):

```sh
patch -p1 < callaudiod-split-mic-card.patch
meson setup _build --prefix=/usr/local -Dgtk_doc=false
ninja -C _build src/callaudiod
sudo install -d -m 0755 /usr/local/bin
sudo install -m 0755 _build/src/callaudiod /usr/local/bin/callaudiod
sudo dpkg-divert --local --rename \
  --divert /usr/bin/callaudiod.distrib \
  --add /usr/bin/callaudiod
sudo ln -sfn /usr/local/bin/callaudiod /usr/bin/callaudiod
```
