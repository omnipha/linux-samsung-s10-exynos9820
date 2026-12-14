# 10-Minute CPU + GPU Thermal Zones, Trips, and Throttling on `beyond2lte` (Issue #425)

Measured on **2026-12-14** on `mb007` (`SM-G975F`, `beyond2lte`) running
`7.3.8-g688f5a7911cc` (`#1 SMP PREEMPT`, `boot_id = fee23183-1fd8-404c-b6eb-e7024e2fc270`,
`tainted = 4100`). Every value below is **measured** directly from `/sys/class/thermal/`,
`cpufreq`, and `devfreq` on `mb007`.

---

## 1. Workload & Test Window (`measured`)

- **Load (`599.0 s` logged at `1.0 s` cadence, `600` samples):**
  - **CPU (`cpu0..cpu7`):** 8 pinned C arithmetic compute workers (`sched_setaffinity` on `0..7`), with all `cpufreq` OPPs unlocked (`policy0` `442–1950 MHz`, `policy4` `507–2314 MHz`, `policy6` `520–2530 MHz`, governor `schedutil`).
  - **GPU (`18500000.gpu` Panfrost):** continuous offscreen `1024×1024` fragment shader (`s10-g3d-render 600`), rendering `63,745` frames in `600.00 s` (`106.2 fps`, `Mali-G76 (Panfrost)`, `0` stderr/errors) at `702 MHz` (`devfreq` `702 MHz` residency `+600,020 ms`).
- **Cooldown (`30.0 s` post-load at `1.0 s` cadence, `30` samples).**
- **Stability:** `boot_id` unchanged, `tainted` `4100 -> 4100`, `0` new `dmesg` lines (`new_dmesg_count = 0`).

---

## 2. All 12 Thermal Zones: Idle, Load Maximums, Cooldown & Trips Fired (`measured`)

| Zone | Type | Idle (`°C`) | Load Max (`°C`) | Peak Time (`s`) | `30 s` Cooldown (`°C`) | Defined Trips (`°C`, type) | Trips Fired (first crossed `s`, samples `>=` trip) |
| --- | --- | ---: | ---: | ---: | ---: | --- | --- |
| `thermal_zone0` | `max170xx_battery` | `29.50` | `29.50` | `0.0` | `29.50` | none | none |
| `thermal_zone1` | `cpucl2-thermal` | `44.00` | **`89.00`** | `531.0` | `59.00` | `75/83/96` passive, `105` hot, `110` crit | `75 °C` (`2.0 s`, `598/600`), `83 °C` (`3.0 s`, `596/600`) |
| `thermal_zone2` | `cpucl1-thermal` | `43.00` | **`88.00`** | `582.0` | `58.00` | `75/83` passive, `105` hot, `110` crit | `75 °C` (`3.0 s`, `597/600`), `83 °C` (`41.0 s`, `557/600`) |
| `thermal_zone3` | `cpucl0-thermal` | `42.00` | **`87.00`** | `544.0` | `58.00` | `75/80` passive, `105` hot, `110` crit | `75 °C` (`3.0 s`, `597/600`), `80 °C` (`5.0 s`, `582/600`) |
| `thermal_zone4` | `g3d-thermal` | `40.00` | **`84.00`** | `542.0` | `59.00` | `88` passive, `100` hot, `110` crit | none (`4.0 °C` below `88 °C` passive trip) |
| `thermal_zone5` | `isp-thermal` | `40.00` | **`79.00`** | `512.0` | `59.00` | `100` hot, `110` crit | none |
| `thermal_zone6` | `ap-thermal` | `37.31` | **`72.74`** | `599.0` | `54.76` | `90` hot | none |
| `thermal_zone7` | `usb-thermal` | `28.55` | **`37.99`** | `599.0` | `38.04` | `90` hot | none |
| `thermal_zone8` | `wf-thermal` | `35.91` | **`48.74`** | `585.0` | `48.59` | `90` hot | none |
| `thermal_zone9` | `chg-thermal` | `34.93` | **`56.63`** | `598.0` | `50.70` | `90` hot | none |
| `thermal_zone10` | `wpc-thermal` | `30.77` | **`41.90`** | `598.0` | `41.98` | `90` hot | none |
| `thermal_zone11` | `pa-thermal` | `31.42` | **`49.15`** | `597.0` | `46.53` | `90` hot | none |

---

## 3. Cooling Devices & Active Throttling Seen (`measured`)

| Cooling Device | Type | `max_state` | Idle State | Max Throttle State | First Throttle (`s`) | Throttled Samples | `total_trans` Δ | `scaling_max_freq` / `max_freq` (Idle -> Min Under Load -> Cooldown) |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| `cooling_device0` | `cpufreq-cpu0` | `12` | `0` | **`12`** | `4.0` | `596/600` | `+1,395` | `1950 -> 442 -> 1950 MHz` |
| `cooling_device1` | `cpufreq-cpu4` | `16` | `0` | **`7`** | `7.0` | `593/600` | `+2,739` | `2314 -> 1586 -> 2314 MHz` |
| `cooling_device2` | `cpufreq-cpu6` | `18` | `0` | **`8`** | `3.0` | `597/600` | `+3,044` | `2530 -> 1560 -> 2530 MHz` |
| `cooling_device3` | `devfreq-18500000.gpu` | `8` | `0` | **`0`** | — | `0/600` | `0` | `702 -> 702 -> 702 MHz` |

---

## 4. Selected Load & Cooldown Milestones (`measured`)

| `t` (`s`) | Phase | `cpucl2` | `cpucl1` | `cpucl0` | `g3d` | `isp` | `ap` | `chg` | `cdev0..3` | `max_freq` (`cpu0/4/6/gpu` MHz) |
| ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | :---: | :---: |
| `0.0` | `load` | `44.0` | `46.0` | `45.0` | `40.0` | `41.0` | `37.33` | `34.95` | `0,0,0,0` | `1950 / 2314 / 2530 / 702` |
| `5.0` | `load` | `82.0` | `81.0` | `81.0` | `61.0` | `56.0` | `51.88` | `37.31` | `5,0,2,0` | `1300 / 2314 / 2340 / 702` |
| `10.0` | `load` | `84.0` | `79.0` | `78.0` | `66.0` | `63.0` | `56.55` | `39.01` | `4,4,3,0` | `1456 / 1898 / 2236 / 702` |
| `30.0` | `load` | `85.0` | `81.0` | `80.0` | `72.0` | `68.0` | `62.88` | `43.67` | `6,6,4,0` | `1157 / 1690 / 2080 / 702` |
| `60.0` | `load` | `85.0` | `83.0` | `82.0` | `75.0` | `71.0` | `65.07` | `46.69` | `8,6,5,0` | `949 / 1690 / 1976 / 702` |
| `120.0` | `load` | `87.0` | `85.0` | `84.0` | `77.0` | `73.0` | `67.43` | `49.23` | `10,6,5,0` | `650 / 1690 / 1976 / 702` |
| `300.0` | `load` | `87.0` | `85.0` | `85.0` | `80.0` | `76.0` | `70.18` | `52.99` | `11,6,6,0` | `546 / 1690 / 1820 / 702` |
| `480.0` | `load` | `88.0` | `86.0` | `86.0` | `82.0` | `78.0` | `71.84` | `55.37` | `12,7,7,0` | `442 / 1586 / 1664 / 702` |
| `540.0` | `load` | `88.0` | `87.0` | `86.0` | `83.0` | `79.0` | `72.32` | `56.02` | `11,7,7,0` | `546 / 1586 / 1664 / 702` |
| `599.0` | `load` | `89.0` | `87.0` | `87.0` | `84.0` | `79.0` | `72.74` | `56.63` | `12,6,8,0` | `442 / 1690 / 1560 / 702` |
| `605.0` | `cooldown` | `71.0` | `70.0` | `69.0` | `69.0` | `70.0` | `65.36` | `55.37` | `0,0,0,0` | `1950 / 2314 / 2530 / 702` |
| `629.0` | `cooldown` | `59.0` | `58.0` | `58.0` | `59.0` | `59.0` | `54.76` | `50.70` | `0,0,0,0` | `1950 / 2314 / 2530 / 702` |

- `step_wise` held all three CPU clusters in passive mitigation (`87–89 °C` peaks, `>= 7 °C` below `96 °C` `big-hotplug` and `>= 16 °C` below `105 °C` hot), kept GPU at `702 MHz` (`84 °C` peak < `88 °C` `g3d-passive`), and released all `cpufreq` limits (`cdev = 0,0,0,0`) within `5 s` of load stop.
