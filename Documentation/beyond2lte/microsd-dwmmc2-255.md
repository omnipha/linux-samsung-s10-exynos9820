# microSD Card Slot (`dwmmc2@13d00000`, `beyond2lte`, Issue #255)

The microSD (T-Flash) host controller (`mmc2: mmc@13d00000`) on `beyond2lte`
(`mb007`) is driven by `drivers/mmc/host/dw_mmc-exynos.c`
(`samsung,exynos7-dw-mshc-smu`, `CONFIG_MMC_DW_EXYNOS=y`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Hardware Wiring (`in-tree` + `measured`)

- **Controller**: `mmc2: mmc@13d00000` (`0x2000`, `GIC_SPI 250` -> IRQ `147`,
  64-deep FIFO, 64-bit IDMAC, `Version ID is 270a` `measured`).
- **Clocks** (`in-tree` + `measured`):
  - `biu`: `CLK_GOUT_FSYS1_MMC_CARD_I_ACLK` (`333125000 Hz` `measured`).
  - `ciu`: `CLK_GOUT_FSYS1_MMC_CARD_SDCLKIN` (`161200080 Hz` `measured`,
    `samsung,dw-mshc-ciu-div = <3>`, `40300020 Hz` bus clock `measured`).
- **Pinctrl (`&pinctrl_fsys1` / `&pinctrl_alive`)** (`in-tree`):
  - `sd2_clk` (`gpf1-0`, `FUNC_2`, `PULL_NONE`, drv `4`), `sd2_cmd` (`gpf1-1`,
    `FUNC_2`, `PULL_UP`, drv `3`), `sd2_bus1` (`gpf1-2`), `sd2_bus4` (`gpf1-3..5`).
  - `dwmmc2_cd_ext_irq` (`gpa1-5`, `FUNC_EINT`, `PULL_NONE`, drv `4`), wired as
    `cd-gpios = <&gpa1 5 GPIO_ACTIVE_LOW>`.
  - Note: `beyond2lte` uses a hybrid SIM/microSD tray (`SEC_HYBRID_SD_SLOT`),
    where `gpa1-5` is pulled LOW whenever the tray is seated, even if no
    microSD card is present in the slot.
- **Regulators (`s2mps19`)** (`in-tree` + `measured`):
  - `ldo15m` (`vmmc-supply`, `2800000..2800000 uV`, `regulator.18`).
  - `ldo2m` (`vqmmc-supply`, `1800000..2800000 uV`, `regulator.7`).
  - Fixing `ldo15m` `regulator-max-microvolt` from `3000000` to `2800000`
    (matching vendor `LDO15M`) eliminated the `vqmmc: unsupportable voltage
    range: 3000000-2800000uV` errors seen on `7.2.0-rc2-gfa2ddbde8f8c`.

---

## 2. Clean-Boot Verification (`mb007`, `7.2.0-rc2-g04d22c96cc87`) (`measured`)

Booted cleanly on `7.2.0-rc2-g04d22c96cc87` (`tainted = 4100`, `0` Oops/BUG/WARNING,
`/sys/fs/pstore` empty):

- **Host probe & CD IRQ**:
  - `vmmc: Bringing 3000000uV into 2800000-2800000uV`
  - `dwmmc_exynos 13d00000.mmc: IDMAC supports 64-bit address mode.`
  - `dwmmc_exynos 13d00000.mmc: Using internal DMA controller.`
  - `dwmmc_exynos 13d00000.mmc: Version ID is 270a`
  - `dwmmc_exynos 13d00000.mmc: DW MMC controller at irq 147,64 bit host data width,64 deep fifo`
  - `dwmmc_exynos 13d00000.mmc: Got CD GPIO` (`gpa1-5`, IRQ `148` in
    `/proc/interrupts`, count `1`).
  - Zero `vqmmc: unsupportable voltage range` errors in `dmesg`.
- **Clocks & debugfs (`mmc0`)**:
  - `gout_fsys1_mmc_card_i_aclk` = `333125000 Hz`,
    `gout_fsys1_mmc_card_sdclkin` = `161200080 Hz`.
  - `mmc_host mmc0` probed `400/300/200/100 kHz` cleanly (`Bus speed = 40300020Hz`),
    then powered down (`power mode: 0 (off)`, `no mmcblk*`) because no microSD
    card is physically inserted in the seated hybrid tray (`caps: 0x400c1045`,
    `caps2: 0x00040000`).
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, gateway `192.168.178.1` ping `2/2` (`0%` packet loss).
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `202` frames in `3.01s` (`67.0 fps`).
  - Bluetooth (`s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`.
  - Camera (`s5k2l4-capture-onboot`): `2016x1512` raw capture `rc=0` (`6096384` bytes).
  - IIO sensors: `max86915` (`iio:device1`) `in_intensity_ir_raw = 14578`;
    `sx9330` (`iio:device8`) `in_proximity0_raw = 0`, `in_proximity1_raw = 5192`.
  - Watchdog: `/dev/watchdog0` `active`, `timeout = 60`.

---

## 3. Open Physical-Card Verification

- Physical microSD card insertion/removal IRQ and block read/write I/O
  (`/dev/mmcblk*`) are not yet tested because `mb007` currently has no microSD
  card inserted in the hybrid tray.
