# WirePlumber Overrides (`beyond2lte`)

- [10-beyond2lte-rt.conf](10-beyond2lte-rt.conf) -> `/etc/wireplumber/wireplumber.conf.d/10-beyond2lte-rt.conf`
  Direct RTKit scheduling fallback (`rtportal.enabled = false`).
- [51-beyond2lte-audio.conf](51-beyond2lte-audio.conf) -> `/etc/wireplumber/wireplumber.conf.d/51-beyond2lte-audio.conf`
  ALSA card profile-sets (`mb007-s10.conf` / `mb007-s10-mic.conf`, `api.alsa.use-ucm = false`).
- `scripts/` -> `/usr/local/share/wireplumber/scripts/`
  Overrides Debian `trixie` `wireplumber` (`0.5.8-2`, MIT) Lua scripts via `XDG_DATA_DIRS` precedence (`/usr/local/share` before `/usr/share`) so PipeWire `Stream/*` nodes without `media.type` do not emit Lua runtime tracebacks:
  - `scripts/lib/common-utils.lua`: `cutils.getDefaultNode()` returns `nil` when `properties["media.type"]` is unset instead of concatenating `nil`.
  - `scripts/lib/linking-utils.lua`: guards `properties["media.type"]` in `canLink()` and nil `def_id`/`def_node_id` in `checkFollowDefault()` and `findDefaultLinkable()`.
  - `scripts/linking/find-best-target.lua` and `scripts/linking/find-media-role-target.lua`: return early when `si_props["media.type"]` is unset before constructing `Constraint { "media.type", "=", ... }`.
  - `scripts/node/filter-forward-format.lua`: returns `nil` in `findAssociatedLinkGroupNode()` when `si_props["media.type"]` is unset.

## Install

```sh
for f in lib/common-utils.lua lib/linking-utils.lua \
         linking/find-best-target.lua linking/find-media-role-target.lua \
         node/filter-forward-format.lua; do
  sudo install -D -m 0644 "scripts/$f" "/usr/local/share/wireplumber/scripts/$f"
done
systemctl --user restart wireplumber.service
```
