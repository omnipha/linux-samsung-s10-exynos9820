# `gsd-power` Ambient Brightness Guard for `samsung,beyond2lte`

`deck` (`0.59.0`, imported from Phosh `0.59.0`) implements adaptive backlight control in `PhoshBrightnessManager` + `PhoshAutoBrightnessBucket`, targeting GNOME 49+ where `gsd-power` no longer drives screen backlights or ambient light sensors.

On Debian `trixie` (`gnome-settings-daemon 48.1-1`), `gsd-power` still reads `org.gnome.settings-daemon.plugins.power ambient-enabled`, claims `net.hadess.SensorProxy`, and writes `/sys/class/backlight/s10-panel/brightness` directly. When `ambient-enabled` is `true`, `gsd-power` fights `deck`'s `PhoshBrightnessManager` and overwrites `s10-panel` back to `83%..99%` (`212..252/255`) in dim indoor light (`43..58 lux`), defeating `deck`'s bucket curve and Quick Settings slider offset.

`libbeyond2lte-gsd-no-ambient.so` is preloaded only into `org.gnome.SettingsDaemon.Power.service` via `/etc/systemd/user/org.gnome.SettingsDaemon.Power.service.d/10-beyond2lte-no-ambient.conf` (`ConditionUser=!user`). It returns `FALSE` when `gsd-power` reads `ambient-enabled` on `org.gnome.settings-daemon.plugins.power`, leaving `idle-dim`, `org.gnome.SettingsDaemon.Power.Screen`, and UPower policy intact while giving `deck` sole ownership of ALS auto-brightness and keeping the toggle synchronized across `deck` Quick Settings, `phosh-mobile-settings`, and `gnome-control-center`.

## Build, Test, and Install

```sh
make -C devices/samsung-beyond2lte/power test
sudo make -C devices/samsung-beyond2lte/power install
systemctl --user daemon-reload
```
