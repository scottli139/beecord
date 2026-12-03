# Beecord 固件

录音手表固件，ESP-IDF 工程（目标芯片 ESP32-S3）。当前已实现录音编码与写卡、
BuzzLink BLE 同步、LVGL 手表 UI、设置持久化、电源/RTC、断电恢复和存储格式化。
完整实现状态、硬件验收和架构说明见 [`../docs/FIRMWARE.md`](../docs/FIRMWARE.md)。

## 构建前提

- [ESP-IDF](https://github.com/espressif/esp-idf) **v5.4.x**（本机开发验证 5.4.4；CI 使用 v5.4 容器）
- 首次构建需网络：组件管理器从 [ESP-IDF 组件仓库](https://components.espressif.com/)
  拉取 BSP、音频抽象层、Opus 编码器与 LVGL 相关依赖，版本见 `main/idf_component.yml`
  和 `dependencies.lock`

## 构建与烧录

```bash
. ~/esp/esp-idf/export.sh        # 按你的 IDF 安装路径调整
cd firmware
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/cu.usbmodemXXXX flash monitor    # 端口名按实际调整
```

本板无 USB-UART 桥，控制台与烧录都走 USB Serial/JTAG。运行 Beecord 固件时 USB 保持枚举，
esptool 可自动复位，日常刷机无需按键。若当前运行的是出厂固件或无法自动复位：
完全断电 → 按住 BOOT（右上侧键）上电 → 松手后重新执行 flash。

## 目录结构

| 路径 | 说明 |
|---|---|
| `main/` | 启动入口、REPL 与各子系统 |
| `main/proto/` | BuzzLink 帧编解码、分片重组与 CRC16（硬件无关纯 C） |
| `main/audio/` | ES7210 采集、Opus/Ogg/WAV、录音控制、电平与断电 journal |
| `main/storage/` | TF 卡挂载、文件索引、元数据与流式 CRC |
| `main/ble/` | NimBLE 可重复启停、按需策略、GATT 与下载推流 |
| `main/sys/` | 按键、提示音、设置/同步标记、AXP2101 与 PCF85063 |
| `main/ui/` | LVGL 页面、主题字体、熄屏与快照测试 |
| `test_host/` | macOS / Linux 宿主单测，无需开发板 |
| `tools/` | 向量转换、字体生成与字库检查 |

## 测试

```bash
make -C firmware/test_host test
```

宿主测试覆盖协议、音频、存储、设置、电源/RTC、BLE 策略和字体门禁。CI 另有
`firmware-host-test` 与 `firmware-build`。当前处于 **M5.6 收官前**：M0~M5.5 已完成，
真实场景端到端与稳定性审计仍以 [`../docs/FIRMWARE.md`](../docs/FIRMWARE.md) 的待验收清单为准。
