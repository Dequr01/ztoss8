# Phase 1A: Touch Evidence (`dreamlte`)

| Item | S8+ (`dream2lte`, FTS8) | S8 (`dreamlte`, FTS9) | Where Found |
|---|---|---|---|
| I2C Bus | `hsi2c_23` (`108e0000.i2c`, `i2c-1`) | `hsi2c_23` (`108e0000.i2c`, `i2c-1`) | `exynos8895-dreamlte_common.dtsi` L1020 |
| I2C Address | `0x49` | `0x48` (live scan), `0x49` (stock DT) | Live `/dev/i2c-1` scan (`['0x48']`) |
| Compatible | `st,stmfts8` | `stm,fts_touch` (stock) / `st,stmfts9` (mainline) | `exynos8895-dreamlte_common.dtsi` L1024 |
| IRQ GPIO | `gpa1 0` (`IRQ_TYPE_LEVEL_LOW`) | `gpa1 0` (`stm,irq_type = <8200>`) | `exynos8895-dreamlte_common.dtsi` L1032 |
| Reset GPIO | None | None | `exynos8895-dreamlte_common.dtsi` |
| Supplies | `tsp_io` (`LDO34`), `tsp_avdd` (`LDO35`) | `tsp_io` (`LDO34`), `tsp_avdd` (`LDO35`) | `exynos8895-dreamlte_common.dtsi` L1035-1036 |
| Max Coords | `1439 x 2959` | `1439 x 2959` | `exynos8895-dreamlte_common.dtsi` L1034 |
| Firmware | Flash-resident | `tsp_stm/fts9cd56_dream1.fw` (flash-resident) | `dt-4.4.img` |

### Raw Live Output (from S8)
```
/dev/i2c-1 ['0x48']
[    4.973114] stmfts 1-0048: error code: 0xffffffffffff
[    4.981225] stmfts 1-0048: probe with driver stmfts failed with error -110
```
