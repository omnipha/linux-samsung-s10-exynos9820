# WSD Discovery Client (`wsdd`) for `gvfsd-wsdd`

Debian `trixie` ships `gvfs-backends` (`1.57.2-2`) with `/usr/share/gvfs/mounts/wsdd.mount` (`AutoMount=true`), which spawns `wsdd --no-host --discovery --listen ...` when opening `network:///` in `nautilus` or GTK file choosers. Debian `trixie` packages `wsdd2` (server-only) and omits the upstream `wsdd` client/API script, causing `gvfsd-wsdd` to fail with `Failed to execute child process “wsdd” (No such file or directory)`.

## Upstream Source & Install (`/usr/local/bin/wsdd`)

- **Upstream**: [`christgau/wsdd`](https://github.com/christgau/wsdd) tag `v0.9` (commit `e9325b5ce312423f9b83f7175949694097a161b2`, MIT license).
- **Binary**: `src/wsdd.py` installed to `/usr/local/bin/wsdd` (`0755`, SHA-256 `54e4a5503c029e3fbbfb774291b1e66b1cef695aa6adba9e95fe762a7bda5d0a`).

```sh
sudo install -m 0755 src/wsdd.py /usr/local/bin/wsdd
```
