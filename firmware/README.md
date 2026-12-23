# Beecord 固件

录音设备固件，目标芯片 ESP32-S3。当前 2.06 为手表形态，已实现录音编码与写卡、
BuzzLink BLE 同步、LVGL UI、设置持久化、电源/RTC、断电恢复和存储格式化。
2.16 是桌面录音终端，不是手表；目前处于实机验证中。显示、触控、TF、短录音、RTC 写入、提示音调用与独立 CLI 的 BLE 同步主链路已实测，完整验收尚未完成。
完整实现状态、硬件验收和架构说明见 [`../docs/FIRMWARE.md`](../docs/FIRMWARE.md)。

## 构建前提

| 板型 | ESP-IDF | 依赖锁 |
|---|---|---|
| ESP32-S3-Touch-AMOLED-2.06 | 5.4.x，本机验证 5.4.4 | `dependencies.esp32_s3_touch_amoled_2_06.lock` |
| ESP32-S3-Touch-AMOLED-2.16 | 5.5.6 | `dependencies.esp32_s3_touch_amoled_2_16.lock` |

首次构建需网络：组件管理器从 [ESP-IDF 组件仓库](https://components.espressif.com/)
拉取所选 BSP、音频抽象层、Opus 编码器与 LVGL 相关依赖。公共依赖在
`main/idf_component.yml` 和 `boards/board_api/`，板级 BSP 只在所选
`boards/<板型>/board/idf_component.yml` 中引入。

## 2.06 构建与烧录

```bash
. ~/esp/esp-idf/export.sh        # 按你的 IDF 安装路径调整
cd firmware
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/cu.usbmodemXXXX flash monitor    # 端口名按实际调整
```

默认板型为 `esp32_s3_touch_amoled_2_06`，应用镜像为
`build/beecord-amoled-2.06.bin`。也可显式传入
`-DBEECORD_BOARD=esp32_s3_touch_amoled_2_06`。

本板无 USB-UART 桥，控制台与烧录都走 USB Serial/JTAG。运行 Beecord 固件时 USB 保持枚举，
esptool 可自动复位，日常刷机无需按键。若当前运行的是出厂固件或无法自动复位：
完全断电 → 按住 BOOT（右上侧键）上电 → 松手后重新执行 flash。

## 2.16 构建候选

先启用 IDF 5.5.6 环境，再使用独立构建目录：

```bash
. /path/to/esp-idf-5.5.6/export.sh
cd firmware
BOARD=esp32_s3_touch_amoled_2_16
BUILD_DIR="build/$BOARD"
idf.py -B "$BUILD_DIR" -DBEECORD_BOARD="$BOARD" set-target esp32s3
idf.py -B "$BUILD_DIR" -DBEECORD_BOARD="$BOARD" build
```

镜像为 `build/esp32_s3_touch_amoled_2_16/beecord-amoled-2.16.bin`，Flash 配置为 16MB，
分区表为 `boards/esp32_s3_touch_amoled_2_16/partitions.csv`。
首轮实机已打通显示、触控、TF、短录音与 RTC；独立 CLI 的 BLE 同步主链路、NimBLE host PSRAM 内存修复、KEY3 与 PWR 短按、30 秒熄屏唤醒已复验。PWR 双击未启用；PWR 长按 2.5s 关机警告（倒计时 3→2→1）与预断电落盘已随正式固件启用，并通过实机专项验收（弹出、松手取消不关机、6s 硬断电后 `pwr_inc` 不被覆盖，见 [TESTING.md](../docs/TESTING.md) §2.14）。2.16 熄屏面板低功耗（默认 Display Off + dummy draw，`screen mode` 可切换，不持久化）已随正式固件发布，仪器级纯电池功耗对照仍未测；完整 Studio 界面矩阵和稳定性验收仍未完成，
不能写成已支持，也不要把此镜像烧入 2.06。实测记录见 `docs/HARDWARE_PORT_AMOLED_2_16.md` 附录 A。

2.16 镜像包含用药提醒 W1（BuzzLink v0.6，编译宏 `BEECORD_HAS_MED`）；2.06 镜像不含用药业务代码与入口。
2.16 REPL 调试命令：`med status`、`med taken|skipped <slot> [item]`、`med snooze <slot>`，
以及 `ui page home|list|widgets|med|sync|settings|about|appearance|rec` 跳页与 `ui snap`／`ui snapusb` 抓帧。
用药功能说明见 [docs/FIRMWARE.md](../docs/FIRMWARE.md) 与 [docs/MEDICATION_PLAN.md](../docs/MEDICATION_PLAN.md)。

双板均提供 `diag history`、`diag power`、`diag export`、`diag flush` 和 `diag coredump`，
分别用于查看启动历史、4 个轮换窗口及独立事故快照、导出 JSONL、主动保存电源现场和查询／导出
Flash 崩溃转储。诊断常规每 30 秒落盘，低压（<3.6V）加密为 5 秒并对电压跨档／急跌立即取证；检测到 AXP2101
ADC 调试复用位 `ch_dbg_en` 或 ADC 使能异常会自动修复并保存修复前后样本，读数不可信时不把假电压／假电量喂给
UI 平滑与低电保护，另有 3.45V 电压低电保护停录兜底与 PWR 长按 2.5 秒关机警告与预断电异步落盘；`pwr detail` 即时读取 STATUS、
VBAT／VBUS／VSYS、逐通道有效位、DCDC／欠压保护配置、芯片／TS ADC 与 IRQ。
使用 `tools/diag_export.py` 可在同一串口会话生成完整诊断文件并打印摘要，详见
[启动历史与崩溃诊断](../docs/FIRMWARE.md#启动历史与崩溃诊断)。

每块板使用独立 `-B` 目录，sdkconfig 默认落在该目录内。已配置的目录会绑定板型，
直接换板会报错，须另建目录，避免沿用旧 Flash 与分区配置。
`managed_components/` 是 IDF 固定的项目级缓存，本地换板时可能自动移除未用组件并重新解析；
不要手工修改该目录，确定性由各板依赖锁保证。CI 使用独立容器，不共享此缓存。

## 目录结构

| 路径 | 说明 |
|---|---|
| `main/` | 启动入口、REPL 与各公共子系统 |
| `main/proto/` | BuzzLink 帧编解码、分片重组与 CRC16（硬件无关纯 C） |
| `main/audio/` | ES7210 采集、Opus/Ogg/WAV、录音控制、电平与断电 journal |
| `main/storage/` | 公共 SDMMC 挂载、文件索引、元数据与流式 CRC |
| `main/ble/` | NimBLE 可重复启停、按需策略、GATT 与下载推流 |
| `main/sys/` | 按键、提示音、设置/同步标记、启动诊断、AXP2101 与 PCF85063 |
| `main/ui/` | LVGL 页面、主题字体、熄屏与快照测试 |
| `boards/board_api/` | 显示、触控、音频、存储与板型标识的公共接口 |
| `boards/esp32_s3_touch_amoled_2_06/` | 2.06 配置与已验证驱动路径的封装 |
| `boards/esp32_s3_touch_amoled_2_16/` | 2.16 配置与板级封装；基础硬件链路验证中，尚未标为已支持 |
| `test_host/` | macOS / Linux 宿主单测，无需开发板 |
| `tools/` | REPL、诊断导出、2.16 到货日志采集、向量转换与字体工具 |

## 测试

```bash
make -C firmware/test_host test
```

宿主测试覆盖协议、音频、存储、设置、电源/RTC、BLE 策略和字体门禁。CI 另有
`firmware-host-test` 与双板 `firmware-build`。2.06 当前处于 **M5.6 收官前**：
M0~M5.5 已完成，真实场景端到端与稳定性审计仍以
[`../docs/FIRMWARE.md`](../docs/FIRMWARE.md) 的待验收清单为准。
