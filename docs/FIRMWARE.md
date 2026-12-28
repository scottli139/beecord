# Beecord 固件

录音设备固件：ESP32-S3 上采集编码、TF 卡存储、经 BuzzLink 协议（BLE）同步到电脑。
当前 2.06 为手表形态；2.16 为桌面摆件／桌面录音终端，不套用手表交互定位。
当前发布版本：**0.5.9 / build 640**（2026-12-23；BuzzLink v0.6，支持 Studio 辅助的签名 A/B 更新；Studio 配套保持 0.5.4 / build 17）。2.16 保留硬件预览标识；设备不自行联网更新。
2026-12-18：修复 2.16 用药提醒熄屏后仍显示但按钮无响应：熄屏黑层置顶覆盖浮层并禁用触摸，提醒事件到达时重新点亮并恢复触摸；2.06 同步重建至 0.5.2 / build 614，不含用药业务代码与入口。双板已从 0.5.1 完成真实 BLE OTA 到 0.5.2 / build 614，设备验签、首启健康与既有录音保留通过。
2026-12-17：修复 2.16 底部导航将按钮下标误当页面枚举的问题，避免设置进入同步、同步进入用药；设置、同步与开启蓝牙已通过实机点击确认。
2026-12-17：2.16 用药提醒（W1，BuzzLink v0.6）已随本版发布（后端、设备 UI、Studio 页面与实机验收）；
2.06 不编入 med 业务代码、无入口。详见下文“用药提醒（W1）”与 [MEDICATION_PLAN.md](MEDICATION_PLAN.md) §12.6–§12.8。
M0（骨架/协议层/宿主单测）、M1（到货自检：Flash 实测 32MB、自定义分区表、USB 控制台、
SDMMC 双卡实测）、M2（音频采集：ES7210 → 混单声道 → WAV 写 TF 卡 + 串口 REPL 录控）、
M3（编码封装：Opus 定点编码 → Ogg 写卡，8MB PSRAM 启用）、M4（BuzzLink BLE 服务：
NimBLE GATT + 全命令 + 下载流，Beecord Studio 端到端验收通过）已完成。M5 已落地
表盘与录音 UI、按键/提示音、现场保护、设置与同步标记持久化、电源/RTC 和自动对时；
四页数据接真、设置持久化与存储格式化（M5.5）已完成，通过实机 snapshot、CLI、Studio BLE
及格式化取消/成功/busy/失败重试验收。BLE 按需/常开与完整射频启停已实现，并完成 100+ 次启停、
自动窗口/空闲休眠和真实下载验证；同步中禁关已在 2.16 实机命中通过（2.06 未单测，见 [TESTING.md](TESTING.md) §2.28），Studio 休眠界面与仪器功耗 A/B 待专项验收。
下一步 M5.6 真实会议场景收官与剩余 RTC／功耗专项；三轮长录和一轮任务栈／内存／LVGL 审计已完成，结果见下。
双板正式固件升级链已于 2026-12-14 验收：2.06 与 2.16 均完成 `factory build 610 → ota_0 build 611`，
设备验签和首启健康通过；2.06 另通过正式 Studio 0.4.2 成功确认、12 条录音元数据不变及样本三方 CRC 复核。
长期总线、触控和电源稳定性仍按各板验收记录单独跟踪，详见[固件 OTA 计划](FIRMWARE_OTA_PLAN.md)。

## 硬件支持状态

| 板型 | 状态 | 说明 |
|---|---|---|
| ESP32-S3-Touch-AMOLED-2.06 | **已落地，持续验收** | 本文当前构建命令与实测参数均以此板为准；M5.6 尚未收官 |
| ESP32-S3-Touch-AMOLED-2.16 | **硬件预览** | 桌面录音终端，非手表；IDF 5.5.6／BSP 2.0.1；显示、触控、TF、录音、RTC、提示音、实体键、格式化和线上升级已实测；69 分钟长录下载与完整解码通过，线上 OTA 已完成 `0.5.9/640 → 0.5.10/641` 实机升级与数据保留验收（升级后运行槽 `ota_1`）。共享 I²C／PMIC／PWR 间歇异常与长期稳定性仍未关闭，首启健康通过不等于长期验收通过 |

2.16 的硬件差异、ESP-IDF 5.5 门槛、480×480 原型门槛和验收矩阵见
[2.16 适配计划](HARDWARE_PORT_AMOLED_2_16.md)。桌面端候选交互见
[2.16 桌面 UX（核心已确认）](ux-desktop-2.16.md) 与 [480×480 原型](prototype/desktop-2.16.html)。
**两块板分别构建和上传独立 bin，不共用镜像。**

## 构建前提与版本

- [ESP-IDF](https://github.com/espressif/esp-idf) **v5.4.x**（本机开发验证 5.4.4；CI 固定 `espressif/idf:v5.4.4` 容器）
- 首次构建需网络：组件管理器自动从 [组件仓库](https://components.espressif.com/) 拉取
  BSP 与音频抽象层。公共依赖见 `main/idf_component.yml` + `boards/board_api/`，
  板级依赖见所选 `boards/<板型>/board/idf_component.yml`。
- 两块板分别使用 `dependencies.<完整板型>.lock`，不共用依赖解析结果。
- 2.16 使用 IDF **5.5.6**，2.06 默认仍为 5.4.x；过渡期 CI 分别构建，不静默统一基线。
- 升级探针已用 **IDF 5.5.6** 通过 2.16 最小 BSP 构建和 2.06 独立副本全量构建。2.06 已完成一轮 5.5.6 实机核心链路验证：664.38 秒长录、BLE 下载、Studio 同步与实机删除通过；随后累计 2108.54 秒的加长验证又复现 RTC 计数器／读取异常，因此默认构建与 CI 仍保持 5.4.x，详见 [2.16 适配计划](HARDWARE_PORT_AMOLED_2_16.md)。

## 2.06 构建与烧录

```bash
. ~/esp/esp-idf/export.sh        # 按你的 IDF 安装路径调整
cd firmware
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/cu.usbmodemXXXX flash monitor    # USB-C 直连，端口名按实际调整
```

默认板型仍为 2.06，镜像为 `build/beecord-amoled-2.06.bin`。板级抽层后宿主全量测试和
2.06 目标构建通过；本轮结构性修改的实机回归仍须单独记录，不能复用旧固件结果。

- 本板**无 USB-UART 桥**：USB-C 直连 ESP32-S3 原生 USB，控制台与烧录都走 **USB Serial/JTAG**
  （`sdkconfig.defaults` 已配 `CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y`）。
- 本固件运行期保持 USB 枚举，esptool 可自动复位进下载模式，日常刷机**无需按键**。
- 若板子当前跑的是出厂固件（运行期关闭 USB、系统看不到设备），需先进强制下载模式：
  关机（PWR 长按 ~6s）→ **按住 BOOT（右上侧键）再插 USB 上电** → 松手后执行 flash。
  下载模式下屏幕黑屏属正常。

## 2.16 构建候选

使用 IDF 5.5.6 和独立构建目录：

```bash
. /path/to/esp-idf-5.5.6/export.sh
cd firmware
BOARD=esp32_s3_touch_amoled_2_16
BUILD_DIR="build/$BOARD"
idf.py -B "$BUILD_DIR" -DBEECORD_BOARD="$BOARD" set-target esp32s3
idf.py -B "$BUILD_DIR" -DBEECORD_BOARD="$BOARD" build
```

产物为 `build/esp32_s3_touch_amoled_2_16/beecord-amoled-2.16.bin`。板级显示/触控/音频封装、
16MB Flash 配置和独立分区表均已进入真实 C/C++ 编译与链接；30 个桌面核心场景已实现为
`main/ui/desktop/` 真实固件页面（2.16 构建经 `BEECORD_BOARD` 选择桌面 UI 源，2.06 保持手表
页面不变），并经 `firmware/sim/` 宿主 LVGL 仿真逐场景截图自检（命令与边界见
[`firmware/sim/README.md`](../firmware/sim/README.md)）。2026-12-10 已开始实机验证：显示、触控、
TF 挂载、OGG 短录、RTC 写入与提示音调用已打通；触控中断、局部刷新对齐、列表重建和 LVGL 栈
问题均有实测记录。实体键基础操作、69 分钟长录、存储格式化与正式线上升级已验收；共享 I²C／PMIC／PWR
间歇异常与长期稳定性仍未关闭，因此保留“硬件预览”，不得将 OTA 首启通过写成长期稳定版。详见[适配计划附录 A](HARDWARE_PORT_AMOLED_2_16.md#附录-a2026-12-10-到货首轮实测与修复)。

板型选择只发生在构建期，不做运行期探测。每块板使用独立 `-B` 目录，sdkconfig 默认位于该目录；
若试图在已配置的目录换板，构建会报错，防止旧 Flash／分区配置混入新镜像。

## 2.06 Flash 与分区表

Flash 实测 **32MB**。自定义分区表 `partitions.csv`：

| 分区 | 类型 | 大小 | 用途 |
|---|---|---|---|
| nvs | data | 24KB | 配置/状态 |
| phy_init | data | 4KB | RF 校准 |
| factory | app | 4MB | 固件本体（不做 OTA） |
| coredump | data | 64KB | 崩溃转储（开发期调试） |
| storage | data(fat) | 1MB | 录音索引等少量持久数据（录音本体在 TF 卡） |

其余空间预留。上表是 `partitions.csv` 的旧版单 factory 布局；既有设备须经 USB 一次性迁移后才能使用 OTA。

签名 A/B 版本使用 `partitions_ota.csv`，适配 2.06 的 32MB 与 2.16 的 16MB Flash。NVS／PHY 偏移不变，
`factory`（0x10000，4MB）只作 USB 过渡与救援，`ota_0`（0x410000，4MB）和 `ota_1`（0x810000，4MB）
存放相互切换的应用，`otadata` 位于 0xC10000（8KB），`coredump` 位于 0xC12000（64KB），
`storage` 位于 0xC30000（1MB）。OTA 只写非活动槽，经签名验证和首启健康检查后确认，失败回滚；
清单使用签名应用 BIN，USB 救援使用含 bootloader、分区表和初始 OTA 数据的合并 BIN，两者不能混用。
详见[固件 OTA 计划](FIRMWARE_OTA_PLAN.md)与[发布镜像](RELEASE_MIRRORS.md)。

## 熄屏与面板低功耗（2.16 本地诊断版 build 621 起）

- **基础熄屏层（全板型不变）**：纯黑 LVGL 覆盖层置顶 + 触摸 indev 停用，`screen_pwr_is_off()` 语义不变，
  AMOLED 黑像素不发光；无操作超时仍由 settings 的 `screen_off` 控制（0 为永不自动熄屏），不持久化任何低功耗模式设置。
- **面板低功耗模式（当前仅 2.16，`board_display_low_power_supported()=true`）**：熄屏时通过板级接口先开启
  `esp_lv_adapter_set_dummy_draw()`（LVGL 渲染旁路，bridge flush 直接 `flush_ready` 返回，**不向物理 SPI 面板发帧**），
  再执行官方面板命令。**刻意不暂停 LVGL worker**：这样 `msg_pump`（UI 消息泵）继续运行，PWR 按键唤醒消息、
  长按 2.5s 关机警告、低电自动停录、OTA/下载进度更新等照常实时处理，唤醒时无消息积压二次翻转问题；dummy draw
  使用固定私有缓冲（首次约 1 行 480 像素内部 RAM 后永久复用，不重复分配）。面板 SPI 在 dummy draw 下零流量，
  因此随后下发面板低功耗命令不会与 DMA flush 并发冲突。
- **三种运行时模式**（`screen mode [0|1|2]` 调试切换，**不持久化**，重启默认 **2**）：
  - `0`＝仅纯黑覆盖层（基线对照）；
  - `1`＝dummy draw + 官方 `esp_lcd_panel_disp_sleep(true)`（CO5300 SLPIN + `DSTBON` Deep Standby，省电潜力大，
    但驱动恢复走硬件 GPIO reset + 全量 init 命令表，实测亮屏命令耗时约 **1.4 秒**，偏慢）；
  - `2`＝dummy draw + 官方 `esp_lcd_panel_disp_on_off(false/true)`（`0x28/0x29` 关／开面板显示扫描，**默认模式**；
    实测熄屏平均约 39ms、亮屏平均约 25ms，与纯黑层基线手感一致）。
- **板级原子接口与失败熔断**：`board.h` 提供 `board_display_low_power_supported()`、`board_display_dummy_draw_set()`、
  `board_display_panel_sleep_set()`、`board_display_panel_display_set()`（调用方须持 LVGL 锁，内部幂等记录状态）。
  `screen_pwr` 在唤醒时先恢复面板命令、再隐藏黑层、最后关 dummy draw 触发全屏重绘（首帧即正常桌面）。
  进入失败在内部回滚 dummy draw；进入或唤醒任一步失败置 `s_lp_fused` 熔断（本启动内退回纯黑层熄屏，不自动重试深睡），
  保证屏幕始终可正常显示与唤醒。切换模式时若当前处于熄屏会先恢复亮屏再改模式。
- **2.06 与仿真边界**：2.06（`esp_lvgl_port` 架构）与宿主仿真器对应接口返回 `false`／`ESP_ERR_NOT_SUPPORTED`，
  `screen_pwr` 只走原纯黑层路径（模式 1/2 不可设）。2.06 后续参考 2.16 效果单独适配。
- **第二阶段熄屏功耗收敛评审稿**：在模式 0/2 A-B-A 电压曲线证明底噪主导后，后续按
  [熄屏待机功耗收敛方案](LOW_POWER_PLAN.md) 分 PR0（BSP 去硬断言与音频句柄生命周期修复）→ P0（仪器 mA 基线与 PM 锁观测）→
  P1（LVGL 熄屏事件化暂停与空闲麦下电）→ P2（`PM_ENABLE` + DFS/Tickless 灰度）推进，限 2.16 先行、不改 PMIC 保护与充电参数。

## 音频初始化去硬断言与句柄单例（build 634 内部诊断版，非公开发布）

- **2.16 关闭 BSP 硬断言宏（`CONFIG_BSP_ERROR_CHECK=n`）**：2.16 `sdkconfig.defaults` 配置该项为 `n`（2.06 本阶段保持默认 `y` 不变）。
  微雪 BSP 的 `bsp_err_check.h` 在 `y` 时把 `BSP_NULL_CHECK` 展开为 `assert`、`BSP_ERROR_CHECK_RETURN_NULL` 展开为
  `ESP_ERROR_CHECK`（整机 abort）；改为 `n` 后，`bsp_audio_codec_microphone_init`（ES7210）与 `bsp_audio_codec_speaker_init`
  （ES8311）在瞬时 I²C NACK/分配失败时改为返回 `NULL`，`bsp_i2c_init`/`bsp_audio_init` 失败也返回错误码/`NULL`，由板级封装限次重试。
  背景与 633 刷机时首启 panic 复盘见 `TESTING.md` §2.20、§2.21。
- **麦克风句柄单例复用（`buzz_audio.c`）**：BSP `bsp_audio_codec_microphone_init` 每次调用都会新建 `i2c_ctrl`/`es7210`/`codec_dev`
  三块对象（并不幂等分配），反复调用会泄漏并使 `buzz_recorder` 缓存的旧句柄失效。现改为进程生命周期常驻单实例：
  - 仅首次 `buzz_audio_open_mic` 创建一次（创建失败 20ms 间隔最多 3 次重试），后续 close/open 复用**同一 `esp_codec_dev_handle_t` 指针**；
  - `buzz_audio_open_mic` 幂等（已打开时直接成功返回不重复 open）；`open` 或 `set_in_gain` 任一步失败先调 `esp_codec_dev_close`
    回滚（清掉上游 `esp_codec_dev_open` 部分失败残留的 `input_opened=true` 与已使能 I²S RX），间隔 20ms 限次重试共 3 次，全败返回 `ESP_FAIL`；
  - 记忆最近一次生效增益 `s_mic_gain_db`（`buzz_audio_set_in_gain` 更新），重开恢复该值而不是写死默认 33dB；关着时调 `set_in_gain`
    更新记忆值下次 open 生效（从未创建实例仍返回 `ESP_ERR_INVALID_STATE`）；
  - `buzz_audio_deinit_mic` 兼容入口改为仅 close 不 delete（原 delete 既不释放子接口又会让 `buzz_recorder` 句柄悬空，且函数无调用方）；
  - 模块内 `s_mic_mux` 互斥保护开关/增益并发；`buzz_audio_get_diag` 导出 `hwOpen`、记忆增益与 create/open/close/失败计数。
  - PR0 阶段麦克风仍保持开机常开（不做空闲下电；空闲关麦属 P1b）。
- **扬声器句柄单例与互斥（`beep_play.c`）**：原 `play_tones` 每次播音都新建 `spk`（含 `es8311`/`i2c_ctrl`/`gpio_if`）且从不释放
  （`esp_codec_dev_delete` 也只 free 外层 `codec_dev` 不释放子接口），实测 633 每播一次提示音内部 RAM 固定泄漏约 **220 B/次**。
  现改为常驻单实例：
  - 仅首次创建一次（失败 20ms 间隔最多 3 次），后续每次提示音只做 `esp_codec_dev_open` → `set_out_vol` → 原样前导静音/正音/音间静音/收尾静音 →
    `esp_codec_dev_close`（`close` 内 ES8311 会关 PA，不留功放常开底噪；播放时序与包络参数完全未改）；
  - 新增 `s_spk_mux` 串行化多任务调用（`beep_task`、控制任务、提醒任务、REPL `beep`）；任何 `open`/`set_out_vol`/写 DMA 失败都在统一出口
    `esp_codec_dev_close` 清理半开状态（修复原先 `ESP_RETURN_*` 提前返回时不 close 的缺陷），所有出口配对释放互斥锁；
  - `open`/`set_out_vol` 失败同样 close 回滚 + 20ms 间隔最多 3 次重试；`s_players_active` 原子计数导出 `beep_is_busy()`（有提示音在播或排队等锁时为真）；
  - `beep_play_get_diag` 导出 create/open/openFail/playErr/busy 计数与句柄缓存状态。提示音事件、音调表、默认音量 60 与 `beep_is_enabled` 静音语义不变。
- **诊断 REPL `am`（两板均可用，不持久化任何配置）**：`am [status]` 打印麦/扬声器上述计数与内部堆余量/最小水位；
  `am miccycle <1..2000>` 在录音空闲且无固件忙时执行 N 次麦 close→open 循环压测（每轮复查录音仍空闲否则中止，结束兜底确保麦打开并打印统计）。

## 熄屏电源策略 FSM 与 `pm` 观测骨架（build 635 P0 内部诊断版，非公开发布）

- **P0 纯观测不改功耗**：本阶段引入纯逻辑状态机 `main/sys/lpm_policy.c`（零 ESP 依赖，宿主单测）与设备胶水 `main/sys/lpm_service.c`，
  P0（build 635）当时编译可执行能力为 `0`、启动默认档位为 `0`（且 `CONFIG_PM_ENABLE` 仍未开启），`pm` 切换只改 RAM 不写 NVS、不触碰外设。
  自 build 636（见下一节）起 P1a 接入 bit0 LVGL 暂停执行器，2.16 默认 `pm mode 1`；写 NVS 仍从不发生。
- **状态与输出语义**：逻辑状态按输入分组为 `ACTIVE`（亮屏非忙）/ `BUSY`（录音含暂停、起录 `CUE_WAIT`、BLE 窗口运行或连接、OTA、浮层活动任一成立）/
  `LP_PREP`（熄屏非忙）/ `LP_TICKLESS`（需 `mask` 含 bit2 且编译开了 `PM_ENABLE` + `TICKLESS_IDLE` 才进入，P0 永不进入）。
  输出含 `lvglPauseWant`、`micCloseAllow`（含 3s 冷却计时与提示音/起录避让）、`cpuMax`/`noLS` 期望锁状态、`tickless`；另有连续 3 次开麦失败熔断簿记与 `clearfuse`。
- **REPL `pm` 命令（全部 RAM 态、不持久化，重启回默认 `reqMode=0`）**：
  - `pm` / `pm status`：打印 `reqMode`（最近请求的档位 `0/1/2` 或 `custom`）、`effMask`（经 `cap` 裁剪后的实际策略掩码）、`cap`（本固件允许执行位）、
    逻辑 `state`、`pmCompiled`，以及 `out`/`in` 各布尔量、熔断状态与麦/扬声器 create/open/close/fail 计数；
  - `pm summary`：单行简版摘要；`pm mode <0|1|2>`：设预设请求档（`0`=0x00 全关硬回退、`1`=P1 位、`2`=P1+P2 位，实际 `effMask` 再与 `cap` 相与）；
  - `pm mask <hex>`：设自定义原始位掩码（bit0 LVGL 暂停 / bit1 熄屏关麦 / bit2 轻睡，`reqMode` 按原始值是否等于预设显示 `0/1/2/custom`）；
  - `pm clearfuse`：清除空闲关麦熔断簿记（P1b 起有实际作用）。
- **只读输入查询接口**：`ui_rec_is_cue_wait()`（`rec_intent` `CUE_WAIT` 状态）、`ui_toast_is_visible()`（持 LVGL 锁读隐藏位）、
  `screen_pwr_is_overlay_active()`（持 LVGL 锁汇总 toast、`ui_ota_overlay_is_visible` 与桌面 `desk_overlay_is_blocking`）、
  `screen_pwr_is_lvgl_off_paused()`（P0 恒 false，P1a 由暂停实现维护）。sim 桌面/手表均 `-Werror` 编译通过。

## 熄屏 LVGL worker 事件化暂停（build 636 P1a 内部诊断版，非公开发布）

- **默认与适用范围**：P1a 在 2.16 上实现 build 级可执行能力 `cap` 动态检测（`board_display_lvgl_pause_supported()`，2.16 为 `0x01`，2.06 为 `0` 完全不接入），
  默认启动档位改为 **`pm mode 1`**（RAM 态，不持久化，重启默认 `reqMode=1`、2.16 上 `effMask=0x01`）。bit1（空闲关麦）与 bit2（P2 轻睡）在 P1a 未接执行器，`cap` 自动裁掉。
  2.06 虽然共享 `screen_pwr`/`lpm_service` 代码，但板级钩子 `board_display_lvgl_pause_supported()` 返回 `false`，worker 永不暂停、行为与基线一致。
- **机制（只用适配器公开 `esp_lv_adapter_pause(0)` / `esp_lv_adapter_resume()`，`auto_sleep` 保持关闭）**：
  - 板级钩子（`board.h` 新增 `board_display_lvgl_pause_supported` / `board_display_lvgl_pause_from_worker` / `board_display_lvgl_resume_worker`，
    sim `sim_board.c` 与 2.06 返回 `false`）：暂停钩子内部调 `esp_lv_adapter_pause(0)`（在 worker 内非阻塞分支，同时停掉 LVGL 1ms tick `esp_timer`），恢复钩子调 `esp_lv_adapter_resume()`；
  - `screen_pwr` 持有 `s_lvgl_gate` 互斥锁与本地标志 `s_lpm_lvgl_pause_allowed` / `s_lvgl_off_paused`（`s_off` 改 volatile 供跨任务无锁读）：
    - **暂停唯一入口**：2.16 桌面 `desk_task.c` 的 `msg_pump` 排空循环末尾调 `screen_pwr_on_msg_pump_drained(s_msg_q)`——worker 上下文、屏幕熄屏流程已同步执行完之后；
      锁外先算 `ovly`（持 LVGL 锁查 `ui_toast_is_visible`/`ui_ota_overlay_is_visible`/`desk_overlay_is_blocking`），再非阻塞拿 `s_lvgl_gate`，gate 内复查纯布尔谓词
      `lpm_policy_should_pause_lvgl(allow, s_off, queue_empty, ovly, already_paused)`（`uxQueueMessagesWaiting(s_msg_q)==0` 在 gate 内现查）→ 调板级 pause → 置 `s_lvgl_off_paused=true`。
      **gate 内绝不拿 LVGL 锁**，锁图严格单向无环；
    - **唤醒路径三条全部接好**：① `ui_msg_post`（`desk_task.c`）在 `xQueueSend` 成功后调 `screen_pwr_kick_lvgl()`；② `screen_pwr_set_on(true)` 在恢复序列完成后（`s_off` 已置 false 并释放 LVGL 锁后）
      调 `screen_pwr_kick_lvgl()`（覆盖提醒等直接调 `screen_pwr_set_on(true)` 的路径）；③ `screen_pwr_set_lvgl_pause_allowed(false)`（`pm mode 0` 或 `pm mask` 清 bit0）立即 kick 恢复 worker；
    - `kick` 持 gate（超时 20ms 后兜底直接调幂等 resume，宁可多唤醒一次不丢唤醒）：若 `s_lvgl_off_paused` 则调板级 resume 并清标志、计 `resumeCnt`、记录 `s_lvgl_resume_ts_us` 供精确延迟统计。
  - 策略刷新时机：`lpm_service` 在 `power_poll_task` 既有 **1s 节拍**调 `lpm_service_background_tick()`（复用既有任务、不新建周期任务、不做额外 I²C，仅同步策略布尔状态与允许位）
    以及 `pm` 命令/查询时立即刷新；因此 `screen off` 后 worker 在最晚约 1s 的电源节拍内进入暂停（实测进入时间 ~0.99s）。暂停期间 `off_monitor`/`msg_pump` 等 LVGL 定时器均不再触发，
    `pwr_key`（100ms FreeRTOS 任务）、`power`（1s）、`rtc`（1s）、`med`（1s）FreeRTOS 任务保持原周期不动；后台 `ui_msg`（如 1Hz `UI_MSG_SRC_PWR` 电量更新）到达即唤醒 worker 处理后再暂停。
- **诊断输出与命令（只读或 RAM 测试）**：
  - `pm` / `pm status` 新增 `lvglLp:` 行：`allow`、`paused`、`pauseCnt`、`resumeCnt`、`skipCnt`（gate 内谓词未过次数）、`kickCnt`、`lastWakeUs`（最近一次 resume→下一次 `msg_pump` 排空入口间隔 µs）、
    `pumpCalls`（`msg_pump` 排空末尾调用总次数）、`earlyOff`（熄屏后允许位尚未由 1s 刷新置位时的提前返回计数）、`gateTO`（kick 等 gate 超时兜底次数）；
  - `pm trace`：打印最近 32 条 `PAUSE`/`RESUME`/`ALLOW_0`/`ALLOW_1`/`ALLOW_0_KICK`/`KICK_TIMEOUT` 事件的时间戳与相邻间隔（`ms`），环形缓冲 32 条；
  - `pm ping [1..500]`（默认 50）：需 `pm mode 1` 且板支持 LVGL 暂停；自动熄屏并在测后恢复原屏幕开关状态，测试 worker 处于暂停态下连续 N 次 kick→`msg_pump` 排空往返：
    通过无锁 seqlock 槽（最近 8 个 `resume` 序号槽）按精确 `resume` 序号配对读取 `wakeUs`，与外部自然 1Hz kick 重叠的轮次不计样本并稍后重试，轮间留 60ms 静置；
    输出 `done`、重叠重试数 `mergedRetry`、失败/超时数 `failOrTimeout`、熄屏丢失数 `scrOffLost` 与 `resume-to-pump ms`（min/mean/p50/p95/max）。

## 熄屏空闲麦下电与无损重开（build 637 P1b 内部诊断版，非公开发布）

- **默认与范围（仅 2.16）**：2.16 可执行能力 `cap` 为 `LPM_MASK_LVGL_PAUSE | LPM_MASK_MIC_IDLE_CLOSE`（`0x03`），默认 RAM 档仍为 `pm mode 1`，
  故 **2.16 默认 `effMask=0x03`**（熄屏 LVGL worker 事件化暂停 + 熄屏空闲 3s 麦下电同时生效；自 build 637 起 2.16 `pm mode 1` 的有效掩码由 `0x01` 变为 `0x03`）。
  bit2（P2 轻睡）未开放（`cap` 不含 bit2，`pm mask`/`pm mode 2` 会被裁掉 bit2）。2.06 的 `exec_cap_mask()` 为 `0`、默认有效掩码为 `0`，麦与 LVGL 均保持原行为。
- **关麦条件与执行器（电平幂等，经 `s_mic_mux` 串行）**：
  - `lpm_policy` 的 `mic_allow_idle_close` 为真需同时满足：熄屏非忙（`LP_PREP` 或 `LP_TICKLESS`，无 BLE 窗口/OTA/浮层活动）、`recorder_idle`（暂停态不算闲）、
    非 `CUE_WAIT` 起录中、`!beep_busy()`、**连续满足上述空闲条件满 3s 冷却**、未熔断、且策略 `mask` bit1 开启。`beep_busy` 或打扰消除后重新计满 3s；
  - `buzz_audio_policy_mic_sync(allow_idle_close, reopen_closed)`（`buzz_audio.c` 内持 `s_mic_mux` 复查；自 build 639 起拆成双参数，见下节）：
    - `allow=true`：仅当麦当前开、`s_mic_hold_cnt == 0` 且 `!beep_is_busy()` 时执行 `esp_codec_dev_close`（`es7210_stop` 关 ADC/MIC 偏置/时钟 + I²S RX 关断），
      常驻句柄指针保留不变，置 `s_mic_was_idle_closed = true`；close 异常时记错误计数并保守尝试重开恢复；
    - `allow=false` 且 `reopen_closed=true`（亮屏、`pm mode 0`、清 bit1 或熔断后）：**只把“被策略空闲关闭的麦”（`wasIdleClosed=true` 且仍关着）恢复 `open`**，不干预其它关闭原因；
      `allow=false` 且 `reopen_closed=false`（熄屏冷却或切档窗口）保持现状不动。开麦成功即清 `wasIdleClosed` 并恢复记忆增益。
  - 执行时机：`power_axp` `power_poll_task` 每 1s 开头先跑纯刷新 `lpm_service_background_tick()`（更新策略与 LVGL 允许位，不做麦 I²C），
    在本轮 PMIC 采样、轨守护、NVS 落盘与 UI 消息投递**全部完成之后**于循环末尾调用 `lpm_service_mic_actuator_tick()` 执行麦状态同步；
    若本轮发生了关/开切换则给共享总线补 `60ms` 静置恢复窗口再进入下一轮（避免本任务 ES7210 I²C 序列紧贴自身下一拍 PMIC 读取）。
    2.16 的 `POLL_TASK_STACK` 由 4096 提至 **6144B** 以容纳 codec/I²S/I²C 调用栈（2.06 保持 4096B 不变；实测 `power` 任务栈最小剩余约 3.5KB）。
- **重开双保险与 `hold` 防竞态（保证任何起录路径不读已关的麦）**：
  - 新增起录占用引用计数 `s_mic_hold_cnt` 与互斥锁 `s_mic_mux` 配对：`buzz_audio_mic_acquire_for_start()` 在同一锁内 `hold_cnt++` 并同步确保开麦成功
    （关着则走 PR0 的 `close` 回滚 + 20ms×3 限次重开 + 恢复 `s_mic_gain_db`），失败自动回滚 `hold_cnt` 不泄漏；`release` 递减且有 0 下限保护。
  - **`buzz_recorder_start`（`buzz_recorder.c`）在投递 `REC_CMD_START` 之前调用 `acquire`**（UI `exec_start_rec` 与 REPL `rec start` 仅有的两条起录路径全部覆盖），
    收到开工 ack 后（采集任务在发 ack 前已置 `s_state=RECORDING`）调 `release`；入队失败/超时/失败分支均先 `release` 再返回错误，所有路径 `hold` 归零配对。
  - **`beep_task` 起录提示音预热**（`ui_rec.c` `req.kind==1` 分支，`#ifdef ESP_PLATFORM` 保护、sim 不编译此调用）：在 `beep_play` **之前**先调幂等 `buzz_audio_open_mic(&pre_mic)`
    （此时扬声器未开无共享 I²S `set_fmt` 冲突；预热后紧接起录提示音播放，保持开机已验证的“麦先开 2ch → 提示音后开 1ch”顺序），播完发 `CUE_DONE`，
    `exec_start_rec` 内 `buzz_recorder_start` 的 `acquire` 命中已开快路径不重复重开。预热约 30ms，远小于 `rec_intent` 的 4s `CUE_TIMEOUT`；`beep` 关闭档也在同点预热。
- **熔断与可观测性**：
  - `buzz_audio` 记录 `consec_round_fails`（连续失败的 `mic_open_hw_locked` 轮次数，每轮内部最多 3 次尝试；任意一轮开麦成功或已开健康即清零）；
    `lpm_service` 每次刷新以它为单一事实源同步 `s_policy.mic_consec_fail` 与 `mic_idle_fused`（阈值 `LPM_MIC_FAIL_FUSE_THRESHOLD = 3`）：达到 3 轮连续失败即熔断空闲关麦
    （策略 `mic_allow_idle_close` 恒 false，不再自动关麦），可用 REPL `pm clearfuse` 清除（同时清硬件计数与策略熔断并重新起 3s 冷却）。`pm mode 0` 也自动清熔断。
  - `buzz_audio_diag_t` 新增 `hold_cnt`、`wasIdleClosed`、`idleClose`/`idleCloseErr`、`idleReopen`、`roundFailTot`、`consecRoundFail` 以及**设备内精确开麦耗时**
    `lastOpenMs`/`maxOpenMs`（用 `esp_timer_get_time()` 测量实际执行 `mic_open_hw_locked` 的硬件 open 流程耗时，幂等命中已开不刷新）；`pm status` 以 `micLp:` 行输出全部字段。
  - 新增诊断时间线 `am i2c`：同时输出 `buzz_audio` 最近 48 条麦硬件会话事件（`CLOSE_B/CLOSE_E/OPEN_B/OPEN_OK/OPEN_FAIL` 毫秒时间戳）与 `power_axp` 最近 48 条 `read_regs`
    失败事件（精确毫秒、阶段 `st=1` 首读失败 / `2` 探活失败或 ID 不符 / `3` 重试失败、原始 `esp_err_t` 错误码或 ID 不符值），两组共用 `esp_timer` 时钟可合并排序还原总线现场，帮助排查 2.16 既有间歇 I²C 异常。
  - 新增 REPL `settings beep [on|off]`：无参数或仅 `beep` 查询运行态与 NVS 态；`on|off` 与 `buzz_cmds` 设置更新同路径（`settings_set_u8` 持久化 + `beep_set_enabled` 立即生效）。
  - `pm clearfuse` 可用；`pm mode 0` 立即把已暂停 LVGL worker 恢复运行并把被策略关闭的麦立即重开恢复常开（实测生效无延迟）。

## P2 轻睡门禁关闭与按键/TX 低功耗改进（build 639 内部诊断版，非公开发布）

- **P2 bit2 轻睡已门禁关闭（触发安全门禁后主动关闭）**：build 638 在 `keyd` 事件化后首次真正进入 `esp_light_sleep_start()` 时，
  2.16 的 USB Serial/JTAG 在首拍轻睡即与主机断链且后续连续 `SET_ADDRESS` 失败、Mac 放弃端口，设备侧 USB 控制器在总线复位后也无法应答 EP0（实测与日志见 [TESTING.md](TESTING.md) §2.25）。
  按既定“轻睡唤不醒/串口无法恢复即关闭并回退默认档”门禁：
  - `lpm_service.c` 定义 `LPM_P2_LIGHT_SLEEP_GATE_OPEN 0`，`exec_cap_mask()` 不含 `LPM_MASK_PM_TICKLESS`（bit2），2.16 可执行 `cap=0x03`。
  - 所有档位（`pm mode 0/1/2` 与任意 `pm mask`）的 `effMask` 均只可能含 bit0/bit1，`out.pm_tickless_active` 恒为 `false`，`esp_pm_configure` 恒为 `{240,240,false}`（`cfgLS=0`，绝不进入真轻睡）；
    `pm autotest` 因 `has_p2_cap==false` 安全拒绝并返回错误，不进入 `mode 2` 轻睡。
  - 2.16 build 639 内部诊断构建的 `sdkconfig.defaults` 曾保留 `CONFIG_PM_ENABLE=y`、`CONFIG_FREERTOS_USE_TICKLESS_IDLE=y`、`CONFIG_PM_PROFILING=y` 供 `pm locks`／`pm idlestat` 观测；
    **正式版 build 640 起已从 `sdkconfig.defaults` 移除这三项**（恢复 `PM_ENABLE`／`TICKLESS_IDLE`／`PM_PROFILING` 均未开，`main/CMakeLists.txt` 也不再链入 `--wrap=vApplicationSleep`／`--wrap=esp_light_sleep_start`），
    `LPM_P2_LIGHT_SLEEP_GATE_OPEN=0` 门禁常量保留双保险；`cap` 仍为 `0x03`（bit0/bit1 与 PM 编译开关无关），默认 RAM 档 `pm mode 1`（`reqMode=1 effMask=0x03 cfgLS=0`），`pm locks` 输出未编译 PM 提示分支。2.06 始终保持 `CONFIG_PM_ENABLE` 关闭。
- **熄屏空闲 TX 通道幂等静默（`--wrap` 捕获，无 BSP 分叉、不动依赖锁）**：
  - 根因：BSP `bsp_audio_init` 开机即 `i2s_channel_enable(tx)`，其 `APB_FREQ_MAX` `pm_lock` 在纯关麦后引用计数仍为 1（`pm locks` 实测 TX 锁 `Active(count)=1`、`Time(%)=100%`），把 PM 卡在 `APB_MAX`。
  - 2.16 `board/CMakeLists.txt` 链入 `-Wl,--wrap=i2s_channel_enable`，`board.c` 的 `__wrap_i2s_channel_enable` 在每次真实 `enable` 时用 `i2s_channel_get_info` 判断 `dir==I2S_DIR_TX` 记录 TX 句柄并转发 `__real`；
    `board_audio_quiesce_idle_tx()` 先查 `is_enabled`，仅在使能态调 `i2s_channel_disable`（由 IDF 自身释放 `pm_lock`），避免重复 disable 刷驱动错误日志。
  - `buzz_audio_policy_mic_sync` 在 `allow_idle_close` 分支内、`hold==0 && !beep_is_busy()` 时对空闲麦幂等调用；`idle_tx_quiesce_ok`（`pm` 的 `txQuiesce`）只在本次新关麦且静默成功时递增，与 `idleClose` 保持 1:1。
  - 2.06 `board_audio_quiesce_idle_tx` 为空实现返回 `ESP_OK`。曾试 BSP 本地组件覆盖，但组件管理器会把 `type: local` 本机绝对路径写入 `dependencies.*.lock` 并污染 `direct_dependencies`，已放弃并完整还原 lock（两板 lock 文件 `git diff` 为空）。
- **麦同步双参数消除切档/冷却误重开**：
  - 原 `lpm_service_set_mode`/`set_mask` 重置 `mic_idle_armed` 后 `mic_allow_idle_close` 短暂变 false，执行器 `policy_mic_sync(false)` 会把已空闲关闭的麦立即重开，约 3s 冷却后再关（白白多一轮 ES7210/I²C 开关并推迟低功耗进入）。
  - 现 `buzz_audio_policy_mic_sync(bool allow_idle_close, bool reopen_closed)` 三态语义：允许关（复查 hold/beep）/ 恢复 `wasIdleClosed` 麦开 / 保持现状不动；`lpm_service` 仅在亮屏或 bit1 关闭（如 `mode 0`）时传 `reopen_closed=true`。
- **`keyd` GPIO 按键事件化空闲唤醒（消除 10ms 常驻轮询阻断 tickless）**：
  - 根因：`keyd_poll` 原固定 `vTaskDelayUntil(10ms)`，在延迟链表上永远表现为 `xNextTaskUnblockTime == xTickCount + 1`（实测 6 帧快照全部 `wakeRelTicks=1`），导致两核 `prvGetExpectedIdleTime` 恒 `<3` tick（实测 `>=3` 次数为 0），tickless 轻睡从 M5.2 起从未真正发生。
  - 新增纯逻辑 `keyd_is_quiescent()`（`state==IDLE && !stable_down && same_cnt>=debounce_samples`）与 `same_cnt` 255 饱和（不回绕）；`keyd_poll` 在状态机未收敛（按下/消抖/双击窗口/长按中）保持 **10ms** 轮询，全部收敛后挂起在 `ulTaskNotifyTake(pdFALSE, 200ms)`。
  - 仅对实际轮询 GPIO 键（`enabled` 且非 PMIC 路径 PWR；2.16 为 KEY3 `GPIO18`，2.06 为 BOOT `GPIO0` 与 PWR `GPIO10`）配置 `GPIO_INTR_ANYEDGE` 边沿中断，`vTaskNotifyGiveFromISR` 立即唤醒采样；采样前不清新到通知、非收敛期清陈旧通知，采样期间到达的边沿计数会让紧随的 `ulTaskNotifyTake` 立即返回，不丢按键边沿；200ms 超时兜底防丢边沿并定期巡检。
  - GPIO ISR 服务已由其它驱动注册时（`KEYD_GPIO_ISR_SVC_FN` 指向的 IDF 官方注册函数返回 `ESP_ERR_INVALID_STATE`）容错复用（源码用 token paste 拼接该官方标识符以避免英文单词子串误伤隔离检查）；ISR 服务或句柄挂载失败仅告警并退化为 200ms 空闲巡检，不阻塞启动。
  - **2.06 边界**：`keyd` 与 `buzz_audio` 共享代码在 2.06 同步编译通过且宿主单测通过，但按既定约束**未刷 2.06 设备**（2.06 设备仍跑原固件）。
- **纯计数诊断命令（不插改变 PM 流程的钩子）**：
  - `pm locks`（`esp_pm_dump_locks` 锁计数、`Mode stats` 与 `Sleep stats`）；`pm timers`（`esp_timer_dump` 活跃定时器）。
  - `pm idlestat`：通过链接器 `--wrap=vApplicationSleep` 与 `--wrap=esp_light_sleep_start` 只做原子计数与时间差累加后原样转发（2.16 `main/CMakeLists.txt` 在 `PM_ENABLE` 且 `TICKLESS_IDLE` 时链入），输出 `idleStat: vsCalls/vsMinT/vsMaxT/vsSumT lsCalls/lsOk/lsErr/lsLastErr/lsSumUs/lsMaxUs`，可直接测量 `vApplicationSleep` 调用率与 `esp_light_sleep_start` 真实睡眠总微秒。
  - `pm minfreq <80|160>` 仅设 RAM 目标值（bit2 门禁关闭期间不改变运行 `esp_pm_configure`）；`pm mode 0` 仍可作无重启硬回退恢复 LVGL 与麦常开。
- **构建与刷机状态（重要边界）**：build 639（`FW_VERSION "0.5.9"` / `FW_BUILD 639`）已通过宿主 38 套件与先 2.06 后 2.16 串行签名构建；
  2.16 BIN（`0x2d1000` 字节）SHA-256 `47bc71f021ee1b1621eb3801a4eec661beb9e91e1c664331fd969e2fa38182c6`，2.06 BIN SHA-256 `0796b0fcc981cad380278a32221e1b03892a5b06e674de5f17c6107d58e0995d`。
  **build 639 已于 2026-12-23 早晨刷入 2.16 `ota_0` 并通过上机验收**：用户物理断电重上电恢复 USB Serial/JTAG 与清零 `medmute` 后刷入（`Hash of data verified`，启动 `fw=0.5.9/639 board=2.16`）。
  实测 `cap=0x03`、各档 `effMask≤0x03` 且 `cfgLS=0`、`pm autotest` 拒绝执行、10s 窗口 `esp_light_sleep_start` 调用增量 0；熄屏 3.93s 进入 `LP_PREP`（LVGL 暂停 + 空闲关麦），`txQuiesce` 与 `idleClose` 1:1、两把 `i2s_driver` `APB_FREQ_MAX` 锁 `count=[0,0]`；切档不误重开麦、`mode 0` 硬回退 0.30s 恢复、`pm ping` 3/3 通过；关麦态 `rec toggle` 3/3 起停成功且测试文件全删净；连续 3 次唤醒后 `ui snapusb` 均完整解码 691,254 B 且读图无花屏；窗口内零新增复位、轨 `drift=0`、`saveErrors=0`、设置复原、`medmute=0`、默认 `pm mode 1` 静置。详见 [TESTING.md](TESTING.md) §2.25.8。
  2.06 设备未刷（仍跑原固件），共享 `keyd`/`buzz_audio` 改动在 2.06 上仅做编译与宿主测试验证。归档基线 build 637（BIN SHA `4b5d4ffb91a243e7823b3fa56283fabd2e47fa11fca1d996c4678e55af54f628`）仍保留在 `build/fw-history/b637/` 可随时回刷。

## DCDC 电压轨守护与共享 I²C 稳定性（2.16，内部诊断版 build 624～627，非公开发布）

- **事故背景（18:36 欠压掉电锁死）**：设备插着 USB 充电（VBUS≈4.95V、VBAT≈3.87V、CC 充电态）、BLE 高速连续同步多个录音
  （DLE 251B、MTU 247）时，在熄屏进入模式 2（`disp_on_off`）约 0.5s 后开始下载大文件时打印 `E BOD: Brownout detector
  was triggered`，随后整板彻底掉电黑屏约 5 分半；期间短按 PWR、拔插 USB 均不能唤醒，最终靠“长按 PWR 10～15s 松开再短按”
  恢复 `POWERON` 开机（证据 `build/bod-incident-20261222-184200/`）。BOD 后 `pmicOff`（`0x21`）仍为旧的 `0x01`，
  旧规则因此漏封存 `pwr_inc`，已由 `pwroff_exp` 标记修复（见下节）。
- **DCDC1 被错写拉低的实锤**：干净冷启动（boot 132）时 `0x80..0x86` 为 `0F 00 12 28 46 64 00`（DCDC1=`0x12`=3.3V），
  在一次串口打开引发的 `USB_UART_CHIP_RESET` 后的下一启动中变为 `7F 68 10 28 46 64 00`（`0x80=0x7F`、`0x81=0x68`、
  **`0x82=0x10` 即 DCDC1 被改为 3.1V**），且跨后续热复位一直保持（`0x82` 等属 PMIC System Reset 域，只由 PMIC 断电／POR 恢复
  EFUSE 默认）。同次启动读 `0x50` 却返回 `0x82` 起的数据（`10 28 46 64...`）并返回成功码，直接证明 I²C 从机地址指针／读写
  状态与主机错位后把后续字节写进了 PMIC 配置寄存器。官方原理图确认 **DCDC1 = `VCC3V3`**，同时给 ESP32 `VDD3P3`（经磁珠到
  `P3V3`）与 AMOLED 排线 11、15 脚供电；3.1V 运行会把 3.3V 轨裕量削去 200mV。18:36 事故当次 DCDC1 尚为 3.3V，说明 3.3V 下
  的电源瞬态与总线错写是两个并存风险点。
- **保护阈值“卡点”放大锁死**：当前固件 BOD 为 `CONFIG_ESP_BROWNOUT_DET_LVL=7`（ESP32-S3 约 **2.44V**），而 AXP2101 DCDC1
  的 85% 欠压关机阈值在 3.3V 设定下为 **2.805V**（去抖 `0x81[1:0]=00` 为最短 60µs，`0x23=0x3F` 开启 UVP/OVP）。一旦 3.3V 轨深跌，
  PMIC DCDC UVP 会抢在 SoC BOD 自愈重启之前触发并关掉全部电源轨锁存；VBUS 保持连接或短拔插不会触发 VBUS 低→高自动上电。
  **build 627 未改 BOD 等级、`0x23` 保护开关或充电参数**，待守护与总线修复后的压测数据再单独评审是否调整。
- **IDF 5.5.6 I²C 错误路径放大机制（应用层缓解，不改动工具链）**：
  - NACK 在驱动内返回 `ESP_ERR_INVALID_STATE(259)`，而 NACK 日志是 `ESP_LOGD`，INFO 级别下完全静默；
  - 出错恢复 `s_i2c_hw_fsm_reset(bus, false)` 在 S3 上只写 `fsm_rst=1`，不清中断状态位、不发 STOP／不清从机状态即释放锁；
    NACK 分支还会重复调用两次 `trans_start`，在 731 行关中断 mask 后可能遗留挂起中断，下一笔事务 715 行打开中断时立即触发，
    随后 `s_i2c_send_commands` 的 `xQueueReset` 又抹掉对应队列事件，导致在持 `bus_lock_mux` 状态下空等满超时（~100ms）才失败——
    表现为成簇的 `259` 失败、~80～100ms 总线停顿，以及 1Hz RTC 被连带拖出 `ESP_ERR_TIMEOUT`。
  - **应用层对策（build 627）**：
    - PMIC 读失败后做 **20ms 真实退避**（注意 100Hz FreeRTOS tick 下 `pdMS_TO_TICKS(3)` 会被取整成 **0 tick**，不能用 3ms 当延时），
      再读芯片 ID 寄存器 `0x03` 并校验值必须为 `0x4A`（确认地址/指针/ACK 对齐），成功后才重试一次原读；仍失败直接返回错误并计数，
      **写寄存器接口 `write_reg` 不做自动重试**；
    - `sample_once` 的 4 次基础读与 `read_diag_group` 各组之间插入 10ms（1 tick）STOP→START 间隔，消除零间隔背靠背突发；
    - `rtc_pcf` 的 I²C 超时由 100ms 放宽到 **300ms**（仅 5.5.6 上不调用 `i2c_master_bus_reset` 的行为不变），容忍个别恢复占用；
    - 2.16 触控 SCL 曾在 build 626/627 试降至 100kHz（求与 PMIC 同速），实机验证 CST9217 驱动在该速率下频繁
      `Read data failed` 并触发触控硬件复位、点击不灵；**build 628 已退回 BSP 默认 400kHz**（`BOARD_TOUCH_SCL_SPEED_HZ`），
      退回后触控测试窗口内 `CST9217` 失败/复位计数为 0；上述轨守护、防误写与探活退避可缓解共享总线异常、降低电源轨被错写与崩溃风险，但不能消除全部间歇错误。
- **DCDC 基线守护（build 626 起）**：纯逻辑在 `power_guard`（`power_guard_dcdc_cfg_expected`／`power_guard_dcdc_cfg_bad`），
  基线为 `0x80..0x85 = {0x0F, 0x00, 0x12, 0x28, 0x46, 0x64}`（DCDC1～4 使能、DCDC1～4 电压 3.3/0.9/1.2/1.8V）。
  在 `power_axp_start` 启动快照前执行一次，并在 `power_poll_task`（内部 SRAM 栈）每 10s 检查（修复未成功时退避到 30s）。
  发现字节不符时不立即写：隔 20ms 重读须与首次完全一致、仍不符，且 `STATUS1` 满足 `(st1 & 0x90) == 0x10`，才按基线只写差异项、
  逐项读回校验、任一步失败即停；每次确认漂移并尝试恢复时落一条 `saveReason=state` 现场留证并打 `ESP_LOGW` 计数（`drift/fixOk/fixFail`）。
  实机验证：曾在 3.1V 异常态下刷入后启动自动恢复 `0x82=0x12`（3.3V），后续多次 USB 热复位与压测中保持 `0F0012284664`。
- **新增只读诊断 REPL 命令（build 625～627）**：
  - `pwr reg <hex_addr> [count 1..32]`：只读对照输出逐字节单读（`ONE`）与块读（`BLK`）结果；
  - `pwr detail`：在原有多行输出末尾追加 `I2C_DIAG firstErr=<首次失败> recoverOk=<探活后重试成功> resyncFail=<探活/ID校验失败>`；
  - `pwr mon [period_ms 5..1000] [duration_s 1..300]` / `pwr mon stop`：后台独立低优先级任务（栈 4096 内部 SRAM）直吐
    `PMON <t_ms> <vbat_mv> <vbus_mv> <vsys_mv> <st1> <st2> <reg34> <err>` 到 USB 控制台，**不阻塞 REPL、不写寄存器、不落 flash**，
    可随时用 `pwr mon stop` 提前停止，结束输出 `PMON_SUM` 最小电压与 I²C 统计。串口直吐可在设备掉电瞬间保留最后电压轨迹；
  - `pwr rails`（只读检查并打印漂移/修复计数）与 `pwr rails fix`（立即执行一次带确认的守护恢复；在 console 任务内部 SRAM 栈执行）。
- **TF 卡 1Hz 电源曲线记录 `pwr slog` 与内存提醒抑制（build 630～632，仅 2.16 提醒联动）**：
  - `pwr slog <name> [duration_s 10..1200]` / `pwr slog stop` / `pwr slog`（查状态）：在内部 SRAM 栈低优先级任务里以 **1Hz** 写
    `/sdcard/PL_<name>.CSV`（`name` 仅允许 `[A-Za-z0-9_-]` 1..23 字符，防路径穿越），列：
    `t_ms,up_ms,st1,st2,vbat_mv,vbus_mv,vsys_mv,reg34,scr_off,err`（`st1` bit5 为 `VBUS good` 位，用于精确切分纯电池段；
    `scr_off` 为 `screen_pwr_is_off()`；`err` 记录 ADC/STATUS 读错误位）。结束或停止打印 `PSLOG_DONE`。
    **每行必须 `fflush(f)` 后紧跟 `fsync(fileno(f))`**：FatFs 仅在 `f_sync`（`fflush` 不会触发）时把目录项文件大小与首簇链写回磁盘；
    只调 `fflush` 时若中途 USB 复位／掉电（未执行 `f_close`），磁盘目录项仍为 `size=0`，`get` 读回 0 字节（实机踩坑验证；
    加 `fsync` 后专门做过记录途中硬复位不 `f_close` 测试，成功读回中断前全部行）。
  - 写 SD 走 FATFS/SDMMC，不关闭内部 SPI flash cache、不依赖 NVS 容量与 12 样本环形窗口；跑完插回 USB 后用 REPL
    `get PL_<name>.CSV`（base64）导出完整曲线。纯电池段筛选条件为 `st1 & 0x20 == 0`（`VBUS good=0`，对应 `st1≈0x18`、
    `st2≈0x55` 放电态），个别 `err!=0` 读失败行在统计斜率时剔除而不切碎时间段。
  - **提醒抗干扰（仅 RAM、零持久化）**：`pwr slog` 启动时自动把 `med_service_diag_set_suppress(true)` 置位，并在任务结束
    （含提前 `stop`）时恢复原值；重启同样清零。置位期间 `desk_med` 不显示提醒浮层、不调用 `screen_pwr_set_on(true)` 亮屏，
    `med_service` 不播提醒提示音，**完全不改变提醒状态机、次数、计划或事件/NVS 记录**。另提供 `pwr medmute [on|off]`（仅 2.16
    `BEECORD_HAS_MED` 编译）供手动查看/开关；宿主 `med_service.c` 内聚实现符号，`sim_backend.c` 补空桩，2.06 经宏守卫无依赖。
- **压测期串口监听要点**：macOS 打开 `/dev/cu.usbmodem*` 会产生一次 `USB_UART_CHIP_RESET`（DTR/RTS 由系统默认拉高），
  因此监听必须**一次打开、长开不重开**；若用于掉电重连场景，守护脚本应在端口消失重枚举后先等 **≥10s** 让首次 `POWERON`
  完成启动落盘（实测 `diag_esp_record_boot` 在约 4.6s 才写记录，等 4s 时开串口在 4.51s 触发 USB 复位，恰在落盘前 0.1s 把首次
  `POWERON` 重启掉，只留 `reset=11` 记录）再打开，并容忍 `Device not configured`/`SerialException` 循环重试；主机写日志文件应长开句柄，避免每读一块就开关文件在
  外置盘上产生几十毫秒停顿反压 USB 读取（本地参考脚本在 `build/` 下，不入库）。

## 启动历史与崩溃诊断

- 每次启动在 RTC／PMIC 就绪后向 NVS `bee_diag:boots` 追加一条记录，保留最近 16 次。
  记录包含启动序号、ESP 复位原因、AXP2101 `PWRON/PWROFF`、RTC 本地时间与 OS、
  最近可信 UTC 时刻、固件版本／构建号／启动槽、板型、电池电压／百分比／充电态及各读取错误码。
  存储格式带版本、逐条 CRC32 和持久化序号；坏记录单独隔离，16 条满后覆盖最老记录。
- 电源现场使用 NVS `bee_diag:pwr_a..pwr_d` 保存 4 个轮换启动窗口，`pwr_inc` 独立保存事故快照。
  每个窗口最多 12 个样本。常规每 30 秒采集并落盘完整电源样本；电池未充电且 VBAT <3.6V 时进入低压跟踪，
  完整采样缩短为每 5 秒；VBAT 跨越 4.0/3.8/3.7/3.6/3.5/3.4V 档位、单次下跌 ≥50mV、电压低电确认或
  ADC 调试位异常也会触发加密采样。强制落盘（`saveReason=lowvolt`）最小间隔 5 秒，超出最小间隔的样本
  仍进入 RAM 窗口。充放电／电量／有效电压（变化 ≥80mV）／温度／录音／BLE／IRQ／STATUS／DCDC／保护配置／
  错误变化参与常规事件判定（事件最小间隔 30 秒）。`diag flush` 可显式保存当前窗口；2.16 PWR 键由独立的
  100ms 轮询任务跟踪 `0x49` 低 4 位中断状态（每次读后清除读到的状态位，按实测按下沿 `0x02`、1.5s 长按 `0x04`、
  松手沿 `0x01`、短按位 `0x08` 判定），按住满 2.5 秒投递关机警告事件（`KEYD_EVENT_LONG_PRESS_4_5S` 槽位），
  显示“即将关机…”倒计时（3→2→1，窗口 3.5 秒覆盖到 6s 硬件断电）并经 `power_axp_request_power_flush()` 异步
  请求电源轮询任务（内部 SRAM 栈）立即执行 `diag flush`；警告后松手投递 `KEYD_EVENT_WARN_CANCEL` 立即收起
  警告层不关机。**LVGL 任务栈位于 PSRAM（`0x3c...`），禁止在 LVGL 任务上下文直接调用 `diag_esp_flush_power()`
  或 NVS 写入**——Flash 写关 Cache 会触发 `esp_task_stack_is_sane_cache_disabled()` 断言 panic（已实机 core dump
  证实并修复为异步请求）。`ESP_RST_POWERON` 后先把最近一个旧窗口复制到 `pwr_inc`（自内部诊断版 build 624
  起，是否人为正常关机改由一次性 NVS 标记 `bee_diag:pwroff_exp` 判定：2.5s 长按警告由电源任务异步写入 1，
  警告后松手取消写 0，启动消费后清零；`pmicOff` 属 POR 域，欠压／BOD 掉电后会残留旧人为关机的 `0x01`，
  不能再作为跳过依据），仅在 `is_poweron && !expected_manual_poweroff` 时封存事故快照，再创建当前窗口；
  USB 复位不会覆盖事故快照。事故快照保留的是最后一次已成功落盘的现场，
  突然断电后的 RAM 数据无法追加。格式 v3 带逐窗口／逐条 CRC32、样本序号和保存原因，可读取既有 v2 窗口，
  事故封存时升级为 v3；写失败保留原事故快照并标错。**落盘失败可观测性与即时重试（build 633 起）**：
  `persist` 仅在 `write_slot` 成功后才把 `saves`/`last_saved_uptime_s`/`last_save_reason` 留在 RAM（失败回滚到上次成功快照），
  使后续样本仍按“距上次成功落盘”间隔判断、在下一条样本立即重试而不是失败后空等 30s，写成功时整窗 blob 一次补齐中间样本；
  另累计本启动写失败次数（含事故快照写失败），在 `diag power` 文本行与 `diag export` 的 `powerHistory` JSON 输出为
  `saveErrors`（与仅反映最近一次结果的 `saveOk` 并列，重启重新计数但已持久化到 NVS 的样本不丢）。二进制 v3 格式不变。
- 每个电源样本包含 RTC 本地时间与运行时长、VBAT／VBUS／VSYS、全部 ADC 原始字节、逐通道有效位、
  ADC 调试通道选择、PMIC 芯片温度／TS、ESP32-S3 独立温度、STATUS1/2 原始值、VBUS 在位状态、
  AXP 读写错误、IRQ 使能／状态、录音状态、BLE／存储／熄屏状态和内部堆余量。样本同时保存 `0x22..0x24`
  （关机／DCDC 欠压保护）与 `0x80..0x86`（DCDC 开关和电压）；保留位异常、调试复用位 `ch_dbg_en` 非零、
  通道未启用、超量程及运行中 VSYS／芯片温度零值均标记无效，原始值仍保留。
  启动配置保存启动瞬间原始 `0x20..0x27`、`0x80..0x86`、`0x50..0x57`、IRQ 和初始化前 `adc_ctrl`
  （固件不在内存快照中覆盖启动原值）。PWRON／PWROFF 为只读寄存器，只快照不写入；不改保护阈值（`0x22..0x24`）
  或充电参数；除 ADC 配置自修复、PWR IRQ 配置/清位外，另有下述 DCDC 基线守护在确认漂移时恢复 `0x80..0x85`；
  PWR 初始化只清 PWR 对应 IRQ 位。
  TS 只有在电池热敏电阻与测量链实际可用时才能解释为电池温度。
- **ADC 测量配置自恢复与读数守卫**（内部诊断版 `0.5.9 / build 619` 起，非公开发布版本）：
  AXP2101 `0x34` bit7:6 与 `0x36` bit6 是 ADC 调试复用位 `ch_dbg_en`，非零会把 ADC 输入复用锁在调试档，
  造成 VBAT／电量读数冻结（实机曾因此恒显 4157mV／100%，而真实电池仅剩约 3%）。固件在启动时、1Hz 轮询
  读取 `0x34` 时及周期诊断采样时检查 `0x30`（目标 `0x1D | (原值 & 0x02)`，保留 TS 位）和 `ch_dbg_en` 位，
  发现异常后须先经确认（build 626 起：1Hz 路径要求连续 2 拍 `0x34` 调试位异常，所有路径进入写前都立即重读
  `0x30/0x34/0x36` 复核仍异常且全部读成功），再写 `0x30`、`0x34`、`0x36` 并逐项读回校验，**任一步失败立即中止
  后续寄存器写入**（不动 DCDC 电压和保护配置），失败按 5 秒（前三次）后 30 秒退避。修复前后样本均追加到 RAM 窗口，
  仅修复后样本以 `force_save` 一次性落盘（`saveReason=repair`，build 626 起由两次 NVS 写降为一次），修复后样本带
  `ADC_REPAIRED` 标志（`flags` bit13，`0x2000`）。1Hz 基础采样遇到调试位非零、电压越界（<2600 或 >4600mV）或百分比 >100 时，
  不把该值喂给 EMA 平滑或 `<10%` 低电状态机；I²C 读取失败仍保持上次显示，芯片连续返回不可信值满 3 拍才将
  UI 电量置为未知（`--`）。逐通道有效位中的 VBAT／TS 同步要求 `0x34` bit7:6、`0x36` bit6 为零。
- **3.45V 电压低电保护兜底**：电量计百分比未按电池建模时可能失真，除原 `<10%`（连续 3 拍）低电判定外，
  增加放电态（未充电）有效 VBAT 连续 8 拍（约 8 秒）<3.45V 触发一次 `POWER_EVT_LOW_ON` 的电压兜底，迟滞
  释放为回升 ≥3.65V 连续 5 拍或插 USB 充电。该事件复用 UI 低电处理：仅在录音／暂停会话中自动保存停止
  并提示，空闲时不弹窗不关机；诊断侧以 `saveReason=lowvolt` 落盘（受 5 秒最小强制间隔约束）。
- **周期 PWR 中断与 JSON 导出**：周期诊断样本检查 `0x41` 的 PWR 长／短按使能位（bit2/3），若被异常清掉
  则标记按键 IRQ 未就绪并走原有冷却重配流程。`diag export` 的 `powerSample` JSON 增加自描述 `slot`
  字段（可与 `powerWindow.slot` 精确对应，避免事故槽与轮换槽 `bootSeq` 相同时混淆），`saveReason` 新增
  `lowvolt` 和 `repair`；启动记录的 `batteryValid` 同样要求 `0x34` 高两位为零。
  `tools/diag_export.py` 导出完成后自动打印最近 `POWERON` 启动来源、事故快照末段样本及当前最新样本摘要。
- REPL `diag history` 查看启动历史，`diag power` 查看电源窗口，`diag export` 输出全部 JSONL，
  `pwr detail` 即时读取完整电源／温度通道与 `I2C_DIAG` 统计，另有只读的 `pwr reg`、`pwr mon`、`pwr rails [fix]`、
  写 TF 卡的 `pwr slog` 与 RAM 提醒抑制的 `pwr medmute`（见上节）。打开 USB 串口会产生一次 `USB_UART_CHIP_RESET`，
  导出结果因此多出一条当次 USB 复位记录和对应的新轮换窗口；独立事故快照不参与轮换。
- 崩溃转储使用既有 64 KB `coredump` 分区，格式为 ELF + CRC32；保留崩溃任务及最多 12 个
  其他任务，使用 1792 B 独立内部 RAM 转储栈。`diag coredump` 查看摘要，
  `diag coredump base64` 导出。任务看门狗仍沿用只告警配置，不把告警改为自动重启。
- 在仓库根目录可用同一串口会话导出全部诊断：

  ```bash
  python3 firmware/tools/diag_export.py /dev/cu.usbmodemXXXX /tmp/beecord-diag
  python3 "$IDF_PATH/components/espcoredump/espcoredump.py" info_corefile -t raw \
    -c /tmp/beecord-diag/coredump.elf \
    firmware/build/<构建目录>/beecord-amoled-<板型>.elf
  ```

  输出包括 `boot-history.jsonl`（启动、电源窗口及逐样本 JSONL）、`power-detail.txt`、
  `coredump-summary.txt`，有有效转储时另有 `coredump.elf`。ELF 必须与产生该转储的固件匹配。
- `BEECORD_DIAG_TEST_COMMANDS=ON` 仅用于故障注入构建，额外开放 `diag clear`、`diag fill`、
  `diag crash` 和 `diag coredump erase`；默认 `OFF` 不开放故障注入或历史清除，
  `diag flush` 仅保存当前电源现场。

## 目录结构

```
firmware/
├── CMakeLists.txt / sdkconfig.defaults / partitions.csv
├── dependencies.<完整板型>.lock   # 每块板独立的依赖解析结果
├── boards/
│   ├── board_api/                 # 公共板级接口与 codec/LVGL 依赖
│   ├── esp32_s3_touch_amoled_2_06/ # 2.06 sdkconfig、BSP/显示/触控封装
│   └── esp32_s3_touch_amoled_2_16/ # 2.16 sdkconfig、16MB 分区表、候选驱动封装
├── main/                         # 固件应用（idf.py build 的 main 组件）
│   ├── main.c                    # 启动入口：NVS/设置 → SD/音频 → RTC → BLE → UI/电源 → REPL
│   ├── fw_version.h              # FW_VERSION 单点定义（main 与 INFO 应答共用）
│   ├── console_cmd.c             # USB REPL：rec/ls/get/gain/quality/settings/pwr/rtc/ble/diag 等
│   ├── proto/                    # BuzzLink 协议层：硬件无关纯 C，宿主可测
│   │   ├── buzz_proto.h/.c       #   帧格式常量 + 编解码 + 字节流解析
│   │   ├── buzz_reasm.h/.c       #   FRAG 分片重组
│   │   ├── med_json.h/.c         #   零 malloc 嵌套 JSON 扫描器（med 长 payload）
│   │   └── crc16.h/.c            #   CRC-16/CCITT-FALSE（帧 CRC 与文件 CRC 共用）
│   ├── med/                      # 用药提醒（仅 2.16 构建，BEECORD_HAS_MED）：模型/存储/协议/服务/NVS 适配
│   ├── metronome/                # W5 机械风节拍器（仅 2.16，BEECORD_HAS_METRONOME）：模型/预合成 PCM 音序/服务/运行时/NVS 适配
│   ├── sys/pwrw_*                # W2 电源与诊断（仅 2.16，BEECORD_HAS_PWR_WIDGET）：供电/复盘/体检/导出纯逻辑与 ESP 桥接、日志环、后台状态机
│   ├── audio/                    # ES7210 采集、Opus/Ogg/WAV、录音控制、电平与断电 journal
│   ├── storage/                  # 公共 SDMMC 挂载 + file_index 枚举/分页/元数据/流式 CRC
│   ├── sys/                      # 按键/提示音、settings+sync_marks（NVS）、AXP2101、PCF85063
│   ├── ble/                      # NimBLE 可重复启停、按需策略、GATT、协议服务、TIME_SET、下载推流
│   └── ui/                       # LVGL 页面/浮层、主题字体、熄屏与快照测试
│       ├── desktop/              # 2.16 桌面页面（五页导航，含吃药打卡、节拍器、电源状态与汉诺塔四卡及二级页；BEECORD_BOARD 构建期二选一）
│       └── fonts/                # 思源黑体/Montserrat 子集（含桌面 18b 标题与品牌字）
├── sim/                          # 2.16 桌面宿主 LVGL 仿真器（SDL 窗口 + 无头场景截图，见 sim/README.md）
└── test_host/                    # 宿主单测（详见下节）
```

## 宿主单测（无需开发板）

```bash
make -C firmware/test_host test          # 本机 clang；CI 用 `make CC=gcc`（ubuntu）
```

- 覆盖帧编解码与协议向量、字节流/分片重组、CRC16、Ogg/Opus/WAV、rec_pipe 真编解码
  roundtrip、buzz_server、file_index；M5 新增 keyd/beep、rec_meter/journal、settings/
  sync_marks（值域/损坏数据/写失败/LRU）、power（平滑/迟滞/阈值）与 rtc（BCD/闰年/
  epoch/时区/本地窗口）硬件无关用例，另有全量 UI 字体字符门禁；M5.5 增加设备快照/generation、
  格式化状态转换、0 字节过滤与全量快照索引、sync_marks 清空及持久化失败用例；2026-12-16 增加
  sync_marks 上限下调后的装载迁移用例（超上限截断／回写／写失败／旧最坏 blob／恰好上限）；BLE 策略覆盖
  按需窗口、连接/空闲、异常断连重试、启停失败重试、常开与模式切换。
- 本机除默认 clang 外，可用 `make -C firmware/test_host CC=gcc-16 test` 跑真 GCC；
  macOS 名为 `gcc` 的命令通常是 Apple clang 别名，不能当作 GCC 回归。
- **会话向量回放**：与 Mac 侧 XCTest 共享同一份 JSON（`buzzlink-vector/1` schema），
  由 `tools/vector2c.py` 生成 C 表对拍——机制见 [TESTING.md](TESTING.md) §3
- **Ogg 对拍**：测试产出的 `.ogg` 由独立校验器 `tools/ogg_check.py` 逐页复核
  CRC32（含坏页反向验证）
- roundtrip 用例依赖系统 libopus（本机 `brew install opus`；CI 装 `libopus-dev`），
  无库时跳过并打印提示；CI 必装不允许静默跳过
- CI：`firmware-host-test`（ubuntu + gcc）与 `firmware-build` 双板矩阵；后者分别使用
  `espressif/idf:v5.4.4` 与 `espressif/idf:v5.5.6`，各自上传独立构建日志

## 技术栈与版本

| 模块 | 选型 | 状态 |
|---|---|---|
| 框架 | 2.06：ESP-IDF v5.4.x；2.16：ESP-IDF 5.5.6 | 2.06 已用；2.16 可构建，过渡期分别入 CI |
| 2.06 板级支持 | `waveshare/esp32_s3_touch_amoled_2_06` 2.0.0 | ✅ 依赖锁定，已实机使用 |
| 2.16 板级支持 | BSP 2.0.1 + `esp_lv_adapter` 0.6.4 + CST9217 2.0.0（实测兼容 CST9220） | 显示／触控／PMIC／音频初始化已实测；完整硬件验收未完成 |
| 音频抽象 | `espressif/esp_codec_dev` ~1.5 | ✅ 2.06 已用（ES7210 采集，解析 1.5.11） |
| UI | LVGL 9.6.0~1；2.06 使用 `esp_lvgl_port` 2.9.0，2.16 使用 `esp_lv_adapter` | 2.06 已用；2.16 已完成首轮实机页面与触控验证，仍须覆盖全部状态 |
| Ogg 封装 | 手写 `ogg_writer`（本仓 `main/audio/`，约 300 行） | ✅ 已实现 + 宿主单测 |
| 音频编码 | `esphome/micro-opus` ^0.3.6（定点模式，16kHz 单声道 VBR ~44kbps） | ✅ M3 已用（解析 0.3.6） |
| PSRAM | 8MB octal（80MHz，caps_alloc） | ✅ 双板已实测；2.16 的 LVGL 栈为 16KB PSRAM、LVGL 对象/文本/样式堆与 NimBLE host 动态分配均使用 PSRAM |
| 存储 | FATFS + SDMMC 1-bit；公共挂载逻辑 + 板级引脚配置 | ✅ 双板已挂载实卡；2.16 实卡格式化与 69 分钟长录下载／完整解码已通过，长录稳定性门槛未通过 |
| BLE | NimBLE（MTU 247，IDF 内置组件） | ✅ 2.06 已用（GATT 服务 + 全命令 + 下载流） |

## 里程碑路线图

| 里程碑 | 内容 | 验收 |
|---|---|---|
| **M0 环境与骨架** | 工程骨架 + 协议层 + Ogg 封装 + 宿主单测 + CI | ✅ 已完成（2026-10-18） |
| **M1 到货自检** | `esptool.py flash_id` 实测 Flash（32MB）并定分区表；出厂固件自检；骨架刷机 + USB 控制台启动验证 | ✅ 已完成（2026-10-19） |
| **M2 音频采集** | BSP + esp_codec_dev 初始化 ES7210，录 PCM/WAV 到 TF 卡 | ✅ 已完成（2026-10-19）：Mac 播放正常、30min soak 无错、宿主单测绿 |
| **M3 编码封装** | Opus 定点编码（micro-opus）+ PSRAM 启用 + `rec_pipe` 管线接 `ogg_writer` 写卡 | ✅ 已完成（2026-10-19）：ffplay 播放正常、时长精确、页 CRC 双对拍全过、30min soak 无错、WAV 回归通过 |
| **M4 BuzzLink BLE 服务** | NimBLE GATT + 全命令 + 下载流 | ✅ 已完成（2026-10-20）：Studio 列文件/查信息/下载/CRC 验收全通过（含 9.7MB 全量落库），实测吞吐 42~54KB/s |
| **M5 端到端联调** | 录音→同步→Studio 全链路 + 表盘 UI + 按需 BLE | **M5.1~M5.5 已完成**；M5.6 真实场景、性能与稳定性验收尚未收官 |
| **M6 打磨** | 持久化索引、功耗、吞吐与长期稳定性优化 | 后续按验收结果立项 |
| **2.16 桌面适配专项** | 独立桌面 UX、480×480 原型、IDF 5.5 / BSP、独立镜像与双板回归 | **验证中**：首轮实机基础链路与短录音已通过，触控／刷新／列表／LVGL 栈问题有修复记录；NimBLE host PSRAM 修复及独立 CLI 的 BLE 主链路已复验；KEY3 与 PWR 短按、30 秒熄屏唤醒、PWR 长按 2.5s 警告／松手取消／6s 硬断电已通过；PWR 双击仍未启用；下一步完整 Studio 界面矩阵、长录与稳定性验收 |
| **2.16 小组件与桌面工具** | 已上屏：吃药打卡（W1）、机械风节拍器（W5）、电源状态与诊断（W2，纳入 0.6.2 固件）、汉诺塔（W4）；W3 水平仪仍未开发 | 生产固定显示第五项“小组件”导航；0.6.2 起小组件页为四卡纵向滚动（吃药打卡 → 节拍器 → 电源状态 → 汉诺塔，页头 `4 项`），首页 H1 与全部小组件卡仅 2.16，2.06 不排期，见 [小组件专项规划](WIDGETS_AMOLED_2_16.md) |

## 设备文件删除（BuzzLink v0.4，2026-12-07）

- 固件实现 `FILE_DELETE_REQ/RESP`：白名单裸文件 ID、音频 `unlink` 主提交、sidecar 与同步标记清理、
  CRC 缓存按 ID 失效；重复删除返回 ok，录音／下载／格式化保护返回 4009，存储错误返回 4500。
- 每条删除增量修正设备列表、待同步数、容量和 generation，不做逐条全卡重扫。Beecord Studio 负责串行批量
  编排、混合选择、整批确认、真实进度与断连 LIST 对账；手表端删除入口暂缓。
- 实机已验收 20+ OGG/WAV 混合删除、删除中主动断连与重连不续删、Mac 原件逐字节不变、下载／录音 busy、
  幂等重删和路径穿越拒绝；本轮新增样本全部清理，既有录音保持不变。无卡删除已实测 4500，INFO
  容量为 0；旧固件 4003 由 Sim 兼容用例覆盖，未回刷旧固件。

## 已同步标记上限下调（2026-12-16）

- `SYNC_MARKS_MAX` 由 256 下调到 **96**（`main/sys/sync_marks.h`）。原因：整表重写需要新旧 blob 并存，
  256 项（8,450 B）在 24 KB NVS 分区里实测写不进去（设备日志 `sync mark add failed (-2)`），
  实测过程与数据见[用药专项 §12](MEDICATION_PLAN.md)。下文 M5.4 历史条目里的"256 项 LRU"是当时值。
- **装载迁移**：旧固件写入的 >96 项 blob 结构合法时保留最新 96 项并回写，不整份丢弃；结构非法仍按既有
  规则视为空且不回写。装载／编码 scratch 缓冲按旧上限 256 项（8,450 B）保留以容纳旧 blob，写入侧收敛到
  96 项（≈3.2 KB）；运行态集合 `s_names` 由 8,448 B 降到 3,168 B。
- **语义影响**：仅设备端"待同步"计数与列表徽标——`LIST_RESP`／`FILE_INFO_RESP` 不暴露 `synced`，
  Studio 不消费设备标记（按本机录音库判断是否已下载）。被 LRU 淘汰的旧文件在设备端重新显示为未同步，
  不会触发 Studio 重新下载。
- 宿主单测新增 5 项迁移用例：超上限截断保留最新项、迁移回写且二次启动不再迁移、迁移写失败保留运行态、
  旧最坏 blob（8,450 B）可装载、恰好上限不触发写回。
- 验证：宿主全量（27 个测试程序 0 失败）与两板目标构建（2.06 IDF 5.4.4／2.16 IDF 5.5.6）通过；
  2.16 实机复测通过——新固件 `sync marks loaded: 0/96`、旧 256 项（8,450 B）blob 装载迁移为 `96/96`、
  满容量整表重写成功且 NVS 无 Invalid 条目；内部 RAM 空闲较旧固件增加约 5.6 KB。

## 用药提醒（W1，BuzzLink v0.6，仅 2.16；已随 0.5.0 发布）

> 状态（2026-12-24 更新）：P1–P5 已完成，W1 已随固件 0.5.0 发布，P5 端到端验收见 [MEDICATION_PLAN.md](MEDICATION_PLAN.md) §12.6–§12.8；
> 0.5.11 起小组件入口升级为 W1 贴纸卡并新增汉诺塔贴纸卡（本节下文“小组件页只显示 W1 吃药卡”为 W1 首版描述）；2.06 不编入 med 业务代码、不增加入口；`BEEP_EVT_MEDICATION` 实机听辨仍待用户确认。
> 设计与验收口径以 [MEDICATION_PLAN.md](MEDICATION_PLAN.md) 与 [BUZZLINK.md](BUZZLINK.md) §8.8 为准。

- **协议与能力**：`INFO.med = {"supported":true}`；控制通道新增 `0x60..0x6B`（`MED_STATE/PLAN_SET/PLAN_GET/EVENTS/ACK/EVENT_PUT` 及响应），
  `MED_PLAN_SET` 允许 10 s 超时（含持久化）；计划摘要为 32 位 FNV-1a 规范序列化。med 使用独立第二入向重组器
  （4096 B 缓冲 + 24 位分片位图，仍放内部 RAM），超限/超片回 ERROR 4130；in-payload 错误 4601（版本冲突）、
  4603（`time_untrusted` 等）、4009（OTA 忙）、4500（存储失败）、4000（畸形/超限）。旧固件无 `INFO.med` 时客户端
  不发送任何 `MED_*`；极端兜底为静默超时而非 ERROR。
- **存储与代际**：NVS 命名空间 `bee_med`，键 `plan`/`meta`/`rem`/`d<YYYYMMDD>`（≤15 字符）；事件按本地日期分片，
  今日分片永不淘汰，保留 3 个历史日分片；独立 `meta` 保存 `storeEpoch/nextSeq/ackedSeq/dropped/oldestSeq`。
  分片损坏视为该日无记录并计诊断；`meta` 损坏计数归零且 `storeEpoch` 递增（实机以 NVS `bee_med:meta` 损坏注入验证）。
  共享 `sync_marks` 上限已下调为 96（装载迁移见上节）。`med_store_t`、服务状态与 med 快照全部位于 PSRAM，
  `med` 任务栈 6 KB；2.16 静态 DIRAM 174,963 B（51.19%），`.bss` 52,752 B；2.06 无 med 业务符号。
- **服务与时间护栏**：1 Hz tick 负责提醒/稍后/错过（到点首次 + T+10/20/30 最多 4 次；稍后 10 分钟不增计数、
  不顺延 `due+60min`；到 `due+60` 自动写 `missed`，`updatedAt` 固定为边界时刻、`auto=true`）。`settings_time_context_t`
  扩展 `last_trusted_epoch_ms` 并兼容旧 4 B blob；启动回退与运行中 `ΔRTC/Δuptime` 偏差 >10 分钟标记时间可疑，
  暂停提醒并让 PUT 返回 4603；`TIME_SET` 清除可疑并重推当前本地日。**RTC 1Hz 快照缓存同步（2026-12-17）**：
  `rtc_pcf_write` 成功后立即在临界区提交新时间并带写入代号，丢弃在途旧读回，避免 `TIME_SET` 后缓存滞后
  触发时间护栏误判（实机复现）及表盘时钟短暂滞后；该修复为共享 RTC 驱动，2.06 DIRAM 增加 16 B。
- **录音协同**：录音/暂停期间提醒可亮屏显示但不播提示音，打卡只写内存并显示“未落盘”（`unsavedCount`）；
  停止录音后补写并只提示一次静默“有待处理的用药提醒”，不自动打卡、不重放历史提醒。
  `BEEP_EVT_MEDICATION` 为两声 60 ms/880 Hz 轻提示，遵守提示音总开关；`beep_medication_playable()` 判定静音。
- **设备 UI 与调试**：2.16 固定五项导航（桌面／录音／小组件／同步／设置）；小组件页自 0.6.2 起显示吃药打卡、节拍器、电源状态、汉诺塔四张卡（旧文“只显示 W1 吃药卡”为 W1 首版描述）；吃药打卡页含主/逐项/回改三视图、今日列表（含停用/已移除补充行）、补登/回改确认、
  未落盘/时间可疑/时间变化状态与医疗声明。提醒层挂 `layer_top` 且 z 序低于系统/OTA 浮层，遇停止确认、
  格式化、低电、OTA 明确阻塞不覆盖；动态文案用 13 px 2 bpp `ui_font_med13`，导航与提示图标为
  24×24/2 px 线框并缓存于 PSRAM。REPL 提供只读 `med status`（不打印药品名）与测试动作
  `med taken|skipped <slot> [item]`／`med snooze <slot>`（回改需显式 item；整时段只作用于未终态项）；
  `ui page widgets|med` 可切页；独立 CLI `tools/buzzlink_cli.py med state|plan-get|plan-set|events|ack|put`。
  W1 落地时仿真 64 个场景（其中 27 个 med，另含 P3 外观页与保存失败场景）与 9 条 med 操作流通过；当前 `ui_sim` 共 90 个场景（含贴纸卡、多卡列表与汉诺塔场景）。
- **验证与限制**：宿主 `make -C firmware/test_host test`（32 个程序，含 `test_med_model/proto/store/store_esp/service`）全绿；
  2.16（IDF 5.5.6）与 2.06（IDF 5.4.4）目标构建通过；2.06 实机冒烟（刷机/启动/录音/BLE 开关/下载三方 CRC，
  `INFO` 无 `med` 字段）通过；P5 实机完成计划/冲突/ACK 纪律/`storeEpoch` 重置（`MedicationLiveTests` 四阶段）、
  提醒/稍后/打卡/回改、RTC 跳变与启动回退可疑、长时间录音打卡、掉电未落盘与隐私审计，记录见 MEDICATION_PLAN §12.8。**限制保留**：2.16 共享 I²C／PMIC／RTC 的间歇异常
  与长期可靠性尚未关闭（验收中曾观察到一次 RTC 写入失败与一次电源 STATUS2 读取错误，重试/后续采样恢复）；
  设备不自行联网检查或下载固件；AI 纪要未实现；提示音听辨待用户确认；未覆盖长期反复重写 NVS 磨损。

## 里程碑补充（M5.4，2026-10-30）

- settings NVS：质量/增益/提示音/熄屏时间启动应用并持久化，亮度仅存值待背光方案；非法值回默认。已同步标记在 DL_END 成功后写入，256 项 LRU，重启保留。
- AXP2101 1Hz 采样：EMA 显示平滑、真实电量/充电态上表盘和 INFO；未充电且原始样本连续 3 次 <10% 时停止活动录音并反馈，另有 3.45V 电压兜底保护；2.06 PWR 4.5s 显示关机警告层，2.16 PMIC 路径长按 2.5s 显示关机警告、松手取消。
- 协议 v0.2：TIME_SET（0x42/0x43，`epochMs`+`utcOffsetMin` → 本地日历写 RTC，frame version 不变）；PCF85063 驱动（OS 标志防御、写后读回校验、失败尽力恢复起振）；REPL `rtc` / `rtc set`；`tools/buzzlink_cli.py time` 独立对时验收。
- RTC 初始化在 BLE 之前（客户端连接窗口内 TIME_SET 无竞态）；表盘真实时钟（1Hz 时钟服务 + HH:MM:SS/月日周几；未对时显 "--:--:--"+"未对时"）。
- Studio：连接 INFO 后、LIST 前自动对时（失败降级不阻断同步）。

## 里程碑补充（M5.5，2026-11-22，已完成）

- `ui/device_model` 提供 generation 快照，后台唯一生产者复用 Buzz 服务任务；扫卡、设置写入和格式化
  不阻塞 LVGL。本地服务与 BLE 初始化解耦，蓝牙失败时列表、设置和格式化仍可运行。
- 表盘小件、录音列表、同步页和设置页均接真实状态；列表只创建 8 个可见行并随滚动复用，
  避免全量行对象耗尽内部 RAM。共享/后台/UI 三份快照经 `EXT_RAM_BSS_ATTR` 放 PSRAM，
  DMA 显示缓冲仍在内部 RAM。
- 列表与协议 LIST 过滤 0 字节录音；显式 FILE_INFO 的 0 字节兼容应答不变。启动只清理符合录音命名
  规则的 0 字节普通文件，其他文件和目录不动。
- 设置行通过 LVGL 点击事件提交后台循环切换并持久化；同步页显示当前文件入队进度，DL_END 后才
  更新 ✓/待同步数。格式化采用候选/确认/执行/失败状态机，只有显式确认才允许带格式化参数重挂载。
- 已过：Clang/GCC 宿主全量、字体门禁、目标构建、四页与滚动 snapshot、设置重启保持、ABORT 不标记、
  新录音 CLI 三方 CRC、Studio 真 BLE 三条录音入库；格式化取消/成功/busy/无卡失败/插卡重试
  均通过，重试后录音与下载正常。
- **2026-12-09 长录与稳定性审计**：三轮真实环境 OGG 长录分别为 30:28.80（纯净 `00be45e`）、
  55:32.48（诊断固件）、65:34.64（诊断 + I²C 补拍修复），均完成实机 BLE 下载、独立文件 CRC、
  Ogg 全页校验与解码时长核对。三轮都是当前环境音，不计作真实会议场景验收。
- 录制中 internal free 约 97–108KB、PSRAM free 约 8.15MB，未见泄漏趋势，LVGL 无运行错误。
  `ui_rec` 停录路径在 3072B 栈配置下测得最低余量仅 132／168B，现已提高到 4096B；新增由
  `CONFIG_FREERTOS_USE_TRACE_FACILITY` 门控的 `tasks` 控制台命令，供后续水位复核，默认构建不注册。
- RTC／AXP 的 1Hz 巡检改用相对延时，避免 I²C 长阻塞后的无间隔补拍；自然故障下补拍突发由 R2 的
  4 次降为 R3 的 0 次。共享 I²C 根因未关闭：仍出现无效日历，R3 还发生日寄存器 09→28 的合法但错误
  跳变并通过现有校验。异常现场未用重新对时掩盖，需继续做硬件与合理性防御评审。
- CLI、Studio 与 BuzzLinkSim 已处理 DL_CHUNK 的 u16 序号回绕；Studio 新增 65,539 块回归测试。
  Studio 超大文件的实机端到端验收仍待执行。超过约 20MB 文件的 30s 冷 CRC `DL_BEGIN` 超时边界
  也仍未修复，本轮以既有热缓存重试完成 22.2MB 下载。

## 录音身份与起录元数据（BuzzLink v0.3，2026-11-22 主链路已落地）

- `recordingID` 是跨卡、跨设备的逻辑录音身份；设备文件 `id` 继续用于下载寻址。
  INFO 新增完整 `deviceID`，LIST/FILE_INFO 新增可选 recordingID、起录 UTC 毫秒、原始 UTC 偏移和
  `timeQuality`；frame version 不变，旧客户端忽略新字段。
- TIME_SET 成功后以单个 4 字节 NVS 设置项保存偏移与已对时标志；起录时冻结快照，会话中再次对时
  不回改元数据。录音时长继续使用会话单调计时，不用 RTC 差值。
- FAT LFN heap 已启用。file_index 在缺失/损坏 sidecar 时回退旧格式，不让音频消失；可信时间按
  新→旧排序，未知时间组保留文件名倒序。
- 协议索引取消固定 128 项截断：仅在非实时 buzz 服务任务重建时经注入 realloc/free 扩容，
  目标侧落 PSRAM；OOM 显式报错。音频采集、BLE 回调和 LVGL 渲染路径仍不动态分配。
  手表 UI 的最新 128 条快照只是渲染窗口，不再限制协议 total 与分页。
- Studio `meta.json` schema 2 以 `rid:<recordingID>` 去重；旧记录使用设备 ID + fileID，并识别
  历史 deviceName 来源键。显式设备时间优先于文件名解析，导入时间不冒充录制时间。
- 该阶段已通过 Clang/GCC 宿主全量、目标构建与 Xcode 应用构建；实机 OGG/WAV
  录制→BLE 元数据→三方 CRC→Studio 隔离库入库通过，异常复位恢复后 recordingID/起录时间
  保留，恢复文件可下载且 Ogg 页 CRC 全过。格式化物理场景已在 M5.5 授权卡上验收；
  手动时间与转写等 UITest 后续已补齐，当前测试规模与门禁口径见 [TESTING.md](TESTING.md)。

## 架构详述

以下按已落地实现记录；未完成的 M5.6 能力不作超前承诺：

### 录音管线（采集 → Opus → Ogg → TF 卡）

**M3 全链路已落地**：双麦 → ES7210（I2S Slave，16kHz/16bit/立体声）→ 软件混单声道 →
`rec_pipe`（帧切片 → Opus 定点编码 → `ogg_writer` Ogg 封装）→ 页回调 `fwrite` 写 `/sdcard`。
WAV 格式保留并存（`rec start wav`）。

- **初始化**（`buzz_audio`）：`bsp_audio_codec_microphone_init()`（BSP 2.0.0 内部幂等完成
  I2C/I2S）→ `esp_codec_dev_open(16k/16bit/2ch)` → `esp_codec_dev_set_in_gain(33.0)`。
  增益为上板扫频定案：24dB 电平偏低、36dB 近讲削顶，33dB 远近兼顾（0-37.5dB 可调）。
- **采集**（`buzz_recorder`，FreeRTOS 任务 prio 5 / 栈 8KB / 4KB 读缓冲 = 64ms 音频）：
  `esp_codec_dev_read`（内部 1000ms 超时，只回状态码）→ L/R 交错 int16 混单声道
  `(int32)(l+r)/2` 就地写回 → 按格式分发到 `rec_pipe`（Ogg）或 `wav_writer`（WAV）。
  非 OK 读取计数、连续 10 次失败中止上报。
- **Opus 编码**（`opus_enc` 薄包装，opaque 句柄）：`opus_encoder_create(16000, 1,
  OPUS_APPLICATION_AUDIO)` + 44kbps VBR + complexity 5。micro-opus 组件以**定点模式**构建
  （`CONFIG_OPUS_FLOATING_POINT=n`：S3 上浮点 SILK 编码慢 4~6 倍无法实时，官方 benchmark 结论）；
  编码器 state 与 120KB pseudostack 经组件默认配置落 PSRAM（M3 起启用 8MB octal PSRAM）。
  目标侧链 micro-opus、宿主侧链系统 libopus，同码两编故整条管线可宿主 roundtrip。
- **Ogg 会话**（`rec_pipe`，硬件无关零 malloc）：init 写 RFC 7845 头两页（OpusHead BOS 独占
  首页、OpusTags 各占一页）；feed 跨读块攒 320 采样（20ms）帧切片后编码，
  granule 48kHz 域首包 960、逐帧 +960，preskip=312 仅头声明；页缓冲 4KB（约 28 包/页），
  页满经回调写卡（码率 ~5.6KB/s，写频 ~1.8 次/s，远低于 WAV 的 8 次/s）；finish 丢弃不足
  一帧的尾采样（<20ms），末包带 EOS flag 封页（空会话则产空 EOS 页）。
  单任务直写沿用 M2 结论：编码耗时（定点 SILK 16kHz 单声道）与写页阻塞远小于 64ms 读节奏。
- **双格式、逻辑身份与文件名**：`buzz_recorder_start(buzz_rec_fmt_t)` 选 Ogg（默认）/WAV。
  每次起录生成 UUIDv4 recordingID 与同主文件名 `.json` sidecar；RTC 有效时文件名为
  `REC_YYYYMMDD_HHMMSS_XXXX`，无效时使用无日期 UUID 派生名，不再使用递增序号。
  sidecar 保存起录 UTC 毫秒、原始 UTC 偏移和 `timeQuality`；采集前写入并 flush。
  正常封尾时再写 `audioSize`／`audioCrc16`：OGG 逐页、WAV 逐 PCM 块增量计算，WAV 关闭时
  拼接最终文件头，避免长文件同步下载前再次预读。旧文件和异常恢复截断后尺寸不符的文件
  仍走全文件扫描回退；串口 `fileinfo <id> persist` 仅显式迁移已有有效身份的 sidecar。
  元数据失败优先保全录音，该文件按旧格式降级，旧 `REC_%04d` 文件仍可枚举与下载。
- **录控**（`console_cmd`，USB Serial/JTAG 串口 REPL，提示符 `beecord> `）：
  `rec start [ogg|wav]` / `rec stop`、`ls`（含卡容量）、`get <文件> [字节数]`（base64 串口导出，
  免读卡器取文件，实测 ~46KB/s）、`gain <dB>`（运行期调增益）、`ble`（模式/生命周期/窗口/连接/
  MTU/订阅查询）、`ble on|off`（异步完整启停射频，便于功耗 A/B 与压力回归）。
  按键开录路径先播开始提示音再启动采集（约 430ms 后计时），停止路径先封包关文件再播停止提示音，
  两者均不写入录音；REPL `rec toggle` 走功能键同一控制路径用于回归，`rec start` 是开发直录入口，
  不播放开始提示音。
- **握手协议**：start 在会话开始（文件打开后）即回应答，stop 收会话收尾应答（含统计进日志）；
  start 前清空应答队列防陈旧 ack。REPL 侧先做状态预检给出中文提示。
- **M2.4 实测修正**：①REPL 创建前不能再调 `esp_console_init`（`esp_console_new_repl_*` 内部
  已含，重复初始化报 `ESP_ERR_INVALID_STATE`）；②串口脚本须 `dtr=False` 并等待提示符同步，
  否则开端口触发的复位会吞掉命令。
- **现场保护（M5.3，v0.3 修复）**：录音中每 5s 先 `fflush + fsync` 音频，再写确认位置到 journal；
  异常断电后开机先按 journal 恢复，再清理无 journal 的 0 字节孤儿。journal 统一存挂载点相对
  文件名并兼容旧完整路径，避免重复拼接；恢复音频继续关联起录 sidecar。首个 journal 落盘前断电
  仍可能留下 0 字节孤儿文件，其清理/列表过滤归 M5.5。

### BuzzLink BLE 服务实现

**M4 全链路已落地**：NimBLE GATT 服务 + BUZZLINK.md 全命令 + 下载流，Beecord Studio
端到端验收通过（扫描/连接/INFO/LIST 翻页/FILE_INFO/下载三方 CRC/ABORT/断连恢复/
录音互斥）。协议唯一依据 [BUZZLINK.md](BUZZLINK.md)。

- **分层**：`buzz_ble_policy`（硬件无关按需状态机）+ `buzz_ble`（身份、NimBLE/host/controller
  可重复启停、广播/事件）→ `buzz_gatt`（服务表/写回调/notify）→
  `buzz_server`（**硬件无关**协议服务层：帧重组/分发/分片/ERROR 封装，宿主单测覆盖）→
  `buzz_cmds`（胶合：FreeRTOS 队列 + 服务任务 + 控制通道命令）→ `buzz_dl`（下载状态机 + 推流泵）。
- **线程模型**：GATT 写回调在 NimBLE host 任务内只把字节推入定长队列（8×260B，满丢弃）；
  buzz 服务任务（prio 4，低于采集任务 prio 5）是唯一 server 上下文，文件 I/O 全在此；
  notify 发送在服务任务内直接调用。断连即作废传输并复位 server 状态（协议 §7）。
- **广播与发现**：AD = flags + 128-bit Service UUID；Complete Local Name 入 scan response；
  设备名 `BCD-XXXX`（蓝牙 MAC 末 2 字节大写 hex）。单连接（`MAX_CONNECTIONS=1`）、
  无配对绑定、2M PHY preferred、连接后请求 interval 15~30ms/latency 0/timeout 2s。
  按需模式开机不启动射频，同步页开启 60s 窗口；连接取消窗口，异常断连保留 60s 重连窗口。
  关闭走 `nimble_port_stop + deinit`，不是仅停广播；常开模式保留原持续广播行为。
- **MTU 自适应与连接归属**：MTU 事件后 `set_max_payload(att_mtu-15)`；`DL_BEGIN` 在请求入口
  固定连接代次与 MTU，`chunkDataLen = min(224, att_mtu-17)` 不再于冷 CRC 后改读全局链路。
  CRC 后、推流及 END/ABORT 均校验代次；断连或同句柄重连后作废旧请求/传输，不发送空响应，
  也不向新连接发送旧会话块。队列命令亦携带写入时的连接代次。
- **推流流控（实测修正）**：`BLE_GAP_EVENT_NOTIFY_TX` 在本 NimBLE 移植于"入队尝试"时
  即触发（非发送完成），不能作信用信号；改为服务任务 2ms 滴答轮询泵——贪婪发至
  `BLE_HS_ENOMEM` 停发、控制器释放 mbuf 后下一 tick 续发。设备泵速与对端收速双端
  对拍一致，流控无损。
- **吞吐实测**：**42~54 KB/s**（macOS 中央）。瓶颈 = Apple 连接间隔下限 15ms × 每事件
  ~3 包 × 协议块 230B；mbuf 池（`STATIC_ACL_TX_BUF_NB=12`/`MSYS_1_BLOCK_COUNT=50`）、
  DLE、2M PHY、间隔请求均已调优，固件侧手段穷尽；iOS/ESP 中央预期更高。
- **文件 CRC 与 SD 读速**：BSP 固定 SDMMC 1-bit 20MHz。新录音在写入时累计整文件 CRC，
  成功封尾后持久化到 sidecar，查询按 RAM 缓存（32 项，key=id+size）→同尺寸 sidecar CRC→
  全文件扫描回退；旧文件／恢复截断后的文件仍可能需要冷扫描，不能用新路径掩盖其时限。
  `FILE_INFO` 普通命令超时保持 5s，直接下载的 DL_BEGIN 独立为 30s，不把缓存命中写成冷扫描保障。
  顺序文件读取跳过重复 `fseek`；2.16 的 16KB CRC 缓冲保留内部 RAM 以直接 DMA 多块读，
  2.06 继续落 PSRAM 以保住既有内部 RAM 预算。
- **决策落地**（M4_BLE_PLAN D1~D10）：id = 文件名含扩展名（`REC_0014.OGG`）；
  录音中 DL_BEGIN 回 busy；业务空闲 60s 后按需完整关闭、常开仅断连（控制/文件命令和出向进度
  复位计时，15s PING 不复位）；下载中拒绝手动关闭，避免因省电中断传输；
  0 字节文件下载合法（totalChunks=0，CRC=0xFFFF）。M5.4 起 INFO 电量取真实 AXP 快照，
  仅未知时 battery=-1；DL_END 完整结束后写入持久化已同步标记。
- **FILE_DELETE**：v0.4 已实现；成功／幂等重删回 `FILE_DELETE_RESP(status:"ok")`，参数、busy 与存储错误
  使用同 type 的 in-payload 错误。旧固件可用 ERROR 4003 表示不支持，Studio 停批并保留选择。
- **已知客户端兼容注记**：macOS CoreBluetooth 偶发丢失订阅后首帧 write-without-response
  （~1/4 概率）；`tools/buzzlink_cli.py` 以 `canSendWriteWithoutResponse` 轮询 + PING 握手
  重试规避。

### 电源与 RTC

- `power_axp` 复用 BSP I2C，以 1Hz 读取 AXP2101 电量百分比、电池电压和充放电态；
  EMA(α=0.2) 只用于显示。低电判定使用原始样本，严格 <10% 连续 3 次触发、≥13%
  连续 5 次解除，充电中不触发；确认低电后通过录音控制任务显式停止活动会话。
- `rtc_pcf` 复用同一总线，PCF85063 存本地日历。TIME_SET 将 UTC epoch 与 Mac 当前
  UTC 偏移换算后写入，STOP 后任何失败都尽力恢复起振，成功起振再读回对拍（±1s）。
  独立 1Hz 时钟任务维护快照，LVGL 只读快照，避免在渲染任务里阻塞 I2C。RTC 读写遇到
  `ESP_ERR_TIMEOUT` 时本次返回失败，不改变日历可信判定，等下一次真实读取确认恢复：
  在 2.06（IDF 5.4）会额外调用公开 `i2c_master_bus_reset()` 尝试解除无界 bus_busy 循环
  （该公开接口不取 `bus_lock_mux`）；在 2.16（IDF 5.5.6）不调用 bus_reset（避免破坏在途事务），
  仅记录 `"I2C timeout; IDF driver owns recovery"` 交由驱动处理，I²C 超时参数自 build 627 起为
  300ms（原 100ms，减少共享总线短暂拥塞/恢复占用导致的时钟读失败）。自然无效日历问题仍单独跟踪。

### 显示、触控与按键容错

- 各板触控使用各自 `boards/<board>/board/touch_io.c` 有界 I2C 适配层（2.06 为 FT5x06，2.16 为 CST9217），
  I2C API 超时均为 100ms，避免 IDF 通用适配的 `-1` 永久等待。2.06（IDF 5.4）的 NACK 后无界 `bus_busy`
  循环由上述 RTC bus_reset 路径尝试恢复；2.16（IDF 5.5.6）由驱动在持锁事务内做有界等待与 FSM 复位，
  2.16 触控 SCL 保持 BSP 默认 400kHz（build 626/627 曾试 100kHz，因 CST9217 读失败频发且手感变差在 build 628 退回）。
- `ui_init` 先创建消息队列和按键轮询，再初始化显示/触控。触控初始化或 indev 创建失败只记录
  告警并进入无触控模式；熄屏管理接受空 indev，PWR 亮熄屏与 BOOT 录音热键不依赖触控。
- 触控运行期读错误继续由原生 indev 回调计数、限频告警并保留上次状态，不 abort。
- **桌面可点卡片/按钮的子容器点击穿透约定（build 629 起）**：LVGL `lv_obj` 子容器默认可点击且不冒泡，
  `lv_label` 默认不可点击；纯布局/展示子容器必须 `lv_obj_set_clickable(..., false)`（`desk_home` 的图标圆底与文字容器、
  `desk_widgets` 的 `head/state_row`、`desk_med` 的 `style_plain`/`badge_create`/`icon_circle_create` 均已显式关闭，
  可点行随后显式 `set_clickable(true)`），否则点在文字/图标/行内区域会被子容器吞掉、只有缝隙能触发（build 629 已用
  仿真 `--ptr` 网格命中与实机点按验证修复；注意仿真脚本指针需带 `--shot` 才进入无头模式）。模态弹窗卡片保留 `clickable`
  以阻挡背景误触，不在此列。

## 2.16 自动显示方向（已随 0.5.12 / build 643 发布）

- 2.16（桌面摆件／录音终端）支持根据重力方向在 **0°／180° 两档间自动翻转显示与触摸映射**，用于插线充电或桌面摆放时 USB 口朝上／朝下都能正看画面。设置页新增「自动旋转」开关行（位于「熄屏时间」下）：**默认开**，持久化在 NVS `bee_cfg/autorot`（独立新 u8 键，无键默认 1）；开启走 AUTO 重力翻转，关闭固定为默认正立方向（`inverted=false`）不随重力变。不支持 90°／270° 旋转。切换经 `buzz_cmds` 本地设置队列在服务任务写 NVS 并调 `orient_service_set_auto_enabled()`（不在 LVGL 锁内写 Flash），串口 `orient auto|0|180` 仅为临时 RAM 调试覆盖（重启恢复开关保存值）。2.06 与 `sim` 不显示该开关（2.06 走 `scr_shell.c` 设置页），设备侧逻辑由 `#ifdef BOARD_AUTO_ROTATION` 隔离。详见 [`HARDWARE_PORT_AMOLED_2_16.md`](HARDWARE_PORT_AMOLED_2_16.md) A.13 与 [`TESTING.md`](TESTING.md) §2.34、§2.35。
- **判定与映射**：`main/sys/orient_policy.c` 用 QMI8658（I²C `0x6B`／`0x6A`，实机 `0x6B`）加速度计重力方向判定，`up_axis=1 (ay)`、`up_sign=+1`；判据 `2*u² >= norm²`（偏离竖直约 45° 内）且 AUTO 连续 4 个样本一致才翻转，平放桌面或过渡倾角保持当前方向。正立（USB 朝下）写 `MADCTL 0xA0`，倒立（USB 朝上）写 `0x60`（`esp_lcd_panel_mirror(s_panel, inverted, !inverted)`），触摸同步把 `mirror_x`/`mirror_y` 同反、`swap_xy` 不变（数学上等价触摸输出旋转 180°）。
- **PARTIAL 模式整屏重绘纪律（关键）**：LVGL `PARTIAL` 渲染只刷脏区，切 `MADCTL` 后必须对 `screen_active`／`layer_top`／`layer_bottom`／`layer_sys` 全部 `lv_obj_invalidate` 并 `lv_timer_ready(lv_display_get_refr_timer(s_disp))`，由 LVGL worker 在自有任务栈里全屏重绘。**严禁在非 LVGL worker 任务里调用 `lv_refr_now`**（`orient_task` 栈仅 4096B，跨任务全屏渲染已实测导致约 5s 周期 `PANIC` 并最终 USB 掉线）。
- **共享 I²C 与锁纪律**：IMU 初始化／`WHO_AM_I` 超时必须 200ms（50ms 易误超时）；默认无软复位配置，离线按 1.5s→3s→10s 退避重连，每第 3 次失败才允许一次软复位。锁分离为 `s_imu_io_mu`（只护 IMU I²C）、`s_mu`（只护策略与缓存叶子锁）、LVGL 锁（`board_display_lock` 内调 `board_display_rotation_set`，锁内不做 IMU I²C）；IMU 读失败计数退避，不调用 `i2c_master_bus_reset`。
- **熄屏／唤醒同步**：熄屏期间 AUTO 保持熄屏前方向；`screen_pwr_set_on(true)` 在 LVGL 锁内、首帧渲染前调用 `orient_service_on_screen_wake()` 读取 IMU 立即判定并写 `MADCTL`／触摸 flags，保证点亮第一眼即正立。mode 1（Deep Standby）唤醒重跑 init 表会把 `0x36` 冲回 `0xA0`，`board_display_panel_sleep_set(false)` 成功后已重应用 `apply_panel_mirror(board_display_rotation_get())`。注意 mode 1 唤醒面板本身需约 0.8～1s，期间连按 PWR 会因按键事件排队出现“亮 0.12～0.2s 即被下一按熄灭”的现象，并非方向功能异常。
- **串口命令**：`orient`（或 `orient status`）查看当前策略模式、`auto_cfg`（设置页开关持久化值）、`inverted`／`disp_inv`、IMU 在线与 `acc`/`i2c_err`；`orient auto|0|180` 临时切自动／锁定正立／锁定倒立（不改 NVS）；`orient map <axis> <±1>` 调轴映射；`orient reinit [reset]` 重连 IMU。调试覆盖均 RAM 态生效，重启恢复设置页「自动旋转」开关的持久化值。设置页调试点击：`ui set 6` 触发「自动旋转」行，`ui set 0..5` 含义不变。字库随「自动旋转」文案补了「旋」字（`tools/font_gen/charset.txt` + `gen.sh` 重生成，`fontcheck` 457 字校验通过）。


## W5 机械风节拍器（仅 2.16，纳入 0.6.1 固件更新）

- **范围与版本**：2.16 桌面摆件／录音终端本地节拍器（issue #34 的 W5 候选落地，交互与机械元素依据 `ux-desktop-2.16.md` §4.9、`WIDGETS_AMOLED_2_16.md` §6A、`DESIGN_SYSTEM.md` §3A.3）。仅 2.16 编译源码、页面、入口卡与串口命令（`BEECORD_HAS_METRONOME=1`）；2.06 不编入 `metronome/` 源文件或 `desk_metronome.c`、`nm` 节拍器符号为 `0`，只同步固件版本号（`0.6.1 / build 644`）。Beecord Studio 保持 `0.5.10 / build 18`，BuzzLink 协议与帧格式不变，无 Studio 远程控制接口。发版与线上 OTA 状态以 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) 与 Releases 为准。
- **源码分层**：
  - `firmware/main/metronome/metronome_model.[ch]`：纯 C 硬件无关模型。字段 `bpm(40–208)`、`beats_per_bar(2/3/4/6)`、`accent_first`、`vol(0 低/1 中/2 高)`、`state`、`stop_reason`（`NONE/USER/RECORDING/MED_REMINDER/OVERLAY/SCREEN_OFF/LEAVE_PAGE/BEEP_PREEMPT/AUDIO_ERROR`）与 `audio_error`。铃拉杆 `0`（无铃）只置 `accent_first=false` 保留拍数，`2/3/4/6` 设 `beats_per_bar` 并置 `accent_first=true`；音量 `(vol+1)%3` 循环映射 codec `out_vol` `35/60/85`；主按钮音频失败态显示 `重试`。`start_result` 含 `OK=0`、`BLOCKED_REC=1`、`AUDIO_ERROR=2`、`BLOCKED_SCREEN=3`。`stop` 幂等保留首个原因，允许 `RECORDING` 覆盖、`BEEP_PREEMPT→MED_REMINDER` 升级、`AUDIO_ERROR` 置错、`SCREEN_OFF` 覆盖已停止态的 `NONE/USER`。
  - `metronome_seq.[ch]`：启动一次预合成 tick（320 样本／20 ms，`1950/3150/780 Hz` 非谐波金属＋木腔短成分＋前 2 ms 瞬态）与 bell（1280 样本／80 ms，`2450/3699/6443 Hz` 非整数倍泛音，尾段 `<-40 dB` 收干、末样本为 `0`）。运行期零 `sin`、零 `malloc`、只查表／拷贝。拍周期 `960000/bpm` 以 64 位余数累加器分摊分数样本（长期零漂移；最小拍间隔 `4615` 样本远大于 1280 样本铃长，音色不叠段）。64 槽拍点环记录每拍 `start_pos/beat_no/period_len/bar/offset`，供按可听样本游标反算连续相位 `φ` 与拍序号。
  - `metronome_service.[ch]`：纯 C 状态机，经注入 hooks 调后端（`rec_busy`、`start_block_reason`、`stream_start`、`stream_request_stop`、`stream_set_vol`、`store_load_u32`、`store_save_u32`）。`cur_gen` 与 `live_gen` 代数防止旧会话迟到的 `on_closed` 污染新会话；`on_stream_closed` 仅当 `stream_err != 0 || stop_reason == AUDIO_ERROR` 判为音频失败（开前被停止水位取消 `opened=false, err=0` 视为正常取消）。`metro_cfg` 单 `u32` 打包格式：高 16 位 magic `0x4D54`、bit0..7 `bpm`、bit8..11 `beats_per_bar`、bit12 `accent_first`、bit13..14 `vol`；仅停止或离页合并写一次，流会话未关时由流任务 `on_stream_closed` 写一次，失败留 `cfg_dirty` 下次重试、不弹 toast。
  - `metronome_runtime.[ch]` 与 `metronome_store_esp.[ch]`：目标（ESP recursive mutex）与 `sim`（`PTHREAD_MUTEX_RECURSIVE`）共用同一 `metronome_service`。镜像 `s_rt_running`／`s_rt_stop_reason` 为原子变量，供 `s_spk_mux` 内 `stop_check` 无锁读取。锁纪律：锁顺序 `s_mu → s_spk_mux`，`fill`／`on_opened`／`on_closed` 均在 `s_spk_mux` 外取 `s_mu`，`stop_sync_for_recording`（300 ms）与 `on_screen_turning_off`（150 ms）都在释放 `s_mu` 后做有界 `beep_play_stream_stop_sync` 等待。`sim` 侧提供虚拟时钟泵 `metronome_app_sim_pump(now_us)` 与开失败注入、计数与内存 store，使 flows 直接跑真实 service＋seq 而非 mock 文案。
- **连续 PCM 流与扬声器仲裁（`sys/beep_play.c`）**：
  - 常驻任务 `metronome`（prio 4、栈 `4096 B`、8 槽 START 队列），句柄沿用 `spk_create_once_locked` 单例（多次启停 `create_calls` 只增一次，每会话 `open_calls` 恰 +1）。`ticket` 与停止水位 `s_stop_watermark`／`s_stop_reason` 在 spinlock 内维护，`request_stop` 抬水位即可取消已排队未执行 START 并让在跑会话退出；`s_active_cnt` 计入 `beep_is_busy()`，防止 LPM 3 s 空闲关麦或空闲 TX 静默关掉正在播放的 I²S TX。
  - 扬声器归属 `s_spk_owner`（`NONE/TONES/STREAM`）在 `s_spk_mux` 内维护，`open/write/close/set_out_vol` 均在该锁内并核对归属；写用 `i2s_channel_write(tx, ..., 10 ms)` 单切片（10 ms 后释放锁重查停止／录音／熄屏），`ESP_ERR_TIMEOUT` 视为正常 DMA 背压按 `bytes_written` 推进，连续 50 次 0 字节（约 500 ms）判流超时。`close` 只由流任务自己在循环退出后执行（避免跨任务 `i2s_channel_write` 与 `i2s_channel_disable` 相互等待）。流会话 `active_cnt` 在 `on_closed` 回调后递减并给 `s_stream_idle_sem`。
  - **5B 提示音仲裁**：节拍器完全不读取 `beep_is_enabled()`。`preempt_stream_for_beep()` 只在 `play_tones` 内部（即通过 `beep_is_enabled` 检查、实际要发声播放的 `beep_play` 系统提示音路径）被调用：先抬 `BEEP_PREEMPT` 停止水位并在不持 `s_spk_mux` 的前提下有界等待流 idle（350 ms），再拿锁走原 open/write/close；因此静音提示音不抢占节拍器，实际发声提示音不叠音也不让节拍器自动续播。`metro` 会话结束后由流任务写日志 `stream session end ...`；单次 `i2s_channel_write` 耗时 ≥200 ms 打 `stream i2s write slow` 告警。
  - **音画同步锚点**：DMA 环 `6×240=1440` 单声道样本（90 ms）在 TX enable 后首轮循环播放，100 ms 会话前导静音顶过 ES8311 爬坡；`board.c` 既有 `--wrap=i2s_channel_enable` 记录 `s_tx_enable_us`，流会话 `t_postlead0_us = tx_en_us + (90+100) ms` 作为会后样本 `p=0` 的可听锚点。`board.h` 新增 `board_audio_tx_channel_handle()` 与 `board_audio_tx_last_enable_us()`（2.06 返回 `NULL`／`0`）。铃档 pending 在下一未排拍边界 `j` 生效并令 `offset=(bar-(j%bar))%bar`，使敲铃音色与视觉 `beatIndex=0` 在同一个样本 `S_j` 一起切换；重复点当前铃档 no-op。UI `s_step_timer`（33 ms）平时恒 `lv_timer_pause`，只按可听样本游标相位刷新摆杆端点与滑块 `pos`，拍序号不变不写拍点样式。
  - **诊断无锁化（实机死锁／锁车队修复）**：`beep_play_get_diag()` 原先在 `s_spk_mux` 上 `portMAX_DELAY` 等待，调用方包括 `console_repl` 的 `print_metro_status`（`metro status`／`metro start` 后打印）和 `lpm_service` 背景 tick（`power` 任务）。实机 L4 中连续流切片反复持锁时曾出现 `metro start result=0` 与 `Open codec device OK` 后 REPL 再不输出 `metro status`、`PWR_DIAG` 周期日志也随后停止、界面与串口命令长时间不响应的现象（JTAG halt 现场显示 `console_repl` 停在 `beep_play_get_diag` 等 `s_spk_mux`）。现将 4 个扬声器计数器改为 C11 `atomic_uint`，`beep_play_get_diag` 完全不取任何锁（只读原子与句柄非空快照），诊断与 LPM 轮询永不加入音频锁车队；录音／提示音等真正扬声器访问仍由 `s_spk_mux` 串行化。
- **2.16 LVGL worker 最小延时修复（`boards/esp32_s3_touch_amoled_2_16/board/display.c`）**：`CONFIG_FREERTOS_HZ=100` 下 `pdMS_TO_TICKS` 向下取整，adapter 0.6.4 默认 `task_min_delay_ms=1` 折算成 `0` tick，`lv_timer_handler()` 返回 `<10 ms` 时 `ulTaskNotifyTake(pdTRUE, 0)` 不阻塞，`lvgl`（prio 3）可在 CPU0 连续跑标签布局／绘制而饿死 `IDLE0`（此前实机 TWDT `IDLE0` 回溯与熄屏即恢复现象均吻合）。现把 `task_min_delay_ms` 设为 `(1000 + configTICK_RATE_HZ - 1) / configTICK_RATE_HZ`（HZ=100 时为 `10 ms`，保证 `pdMS_TO_TICKS` ≥ 1 tick），每轮 worker 循环都真实阻塞让出 CPU。2.06 用 `esp_lvgl_port` 不受影响。
- **录音硬互斥（三层防线，录音绝对优先）**：`rec_busy` = `buzz_recorder_state() != IDLE`（含 `PAUSED`）或原子 `s_start_guard` 或 `ui_rec_is_cue_wait()`。`buzz_recorder` 增加原子 `s_start_guard` 与 `buzz_recorder_set_start_guard/start_guard_active/rec_busy_or_starting`，`buzz_recorder_start` 在任何调用方（含绕过 `ui_rec` 的串口 `rec start`）里先置 guard、调 `metronome_app_stop_sync_for_recording(300)`，再做麦克风 acquire 和投递 `REC_CMD_START`（`buzz_recorder_start` 内部停节拍器段用 `#ifdef BEECORD_HAS_METRONOME` 包住，guard 原子位在 2.06 无副作用）。`ui_rec` 在投递请求前、`do_user_toggle` 开录分支（早于 `post_beep` 开录提示音）和 `exec_start_rec` 均先置 guard 并同步停净节拍器，取消／失败／结束路径清理 guard；`ui_rec_is_rec_busy_or_starting()` 供 service `rec_busy` 与 `stop_check` 复查。录音中 `metro start` 返回 `BLOCKED_REC`（`1`），主按钮不降 `LV_STATE_DISABLED` 而是 `opa=122` 允许点击解释（反馈条 `录音中不可使用节拍器`），参数允许预调。
- **熄屏与打断**：`screen_pwr` 新增原子保亮位掩码 `s_keep_awake_holds`（`SCREEN_PWR_HOLD_METRONOME = 1u<<0`）与 `off_monitor` 基线 `s_hold_idle_base_ms`（不碰持久 `SETTINGS_SCREEN_OFF_S`、不调 `trigger_activity`；释放后恢复完整原熄屏窗口）。`screen_pwr_set_on(false)` 在拿 LVGL 锁前先调 `metronome_app_on_screen_turning_off()`。`start` 入口 `start_block_reason` 检查 `screen_pwr_is_off()` 并直接返回 `BLOCKED_SCREEN(3)`（`stop_reason=SCREEN_OFF`，不开扬声器、不写 NVS），`esp_cbs_stop_check` 亦复查熄屏状态。离开详情页（`desk_shell_navigate` 离开 `DESK_PAGE_METRONOME` 钩子）、底部导航、返回、PWR 双击回桌面、后台录音 `desk_rec` 覆盖、熄屏、用药浮层、关机／系统／OTA 浮层、可见 toast、换肤（`desk_metronome_apply_theme` 内打断）均停止且不自动恢复。
- **页面与入口卡**：`DESK_PAGE_METRONOME` 追加在页枚举末尾并映射底部导航高亮到 `widgets`（`desk_shell.c`），底导航第五项「小组件」常显。详情页按原型几何一次预建复用：39 条静态刻度线（`9 + i*(94/38)` 牌内坐标）、滑块 `20×12`、摆杆 `lv_line`（`θ=22°·cos(πφ)`，`lv_line` 端点＋`set_pos` 平移，无 `lv_image` 旋转）、56 px 大 BPM 与速度术语、铃图标＋最多 6 个拍点圆、发条圆钮 `110×110`（12 根静态辐条）、音量胶囊、反馈条、`-10/-1/+1/+10` 行与五档铃拉杆行。入口卡走通用 `desk_wcard`，新增 `WCARD_VIS_BEATS`（6 个预建 `8×8` 圆点间距 8，首拍 `D_ACCENT` 其余 `D_CONTROL_BORDER`，无铃全灰），徽章 `badge.mint`＋贴纸 `st_metro_40`。W5 发布时（0.6.1）生产卡数组顺序为 `med → metronome → hanoi`（0.6.2 起改为 `med → metronome → pwr → hanoi` 四卡，见下节 W2）（`sim` mock 工具卡模式 `s_sim_mock_tools>0` 不插节拍器以保持旧 mock 场景兼容）；3 卡触发纵向滚动（卡高 `126`、间距 `8`、页头 `3 项`、页脚内收、第 3 卡露出 `48px`／经典 `56px`，`scrollbar_mode` 恒 `OFF` 与原型一致），`card_sig` 纳入 `rec_busy` 使卡 `desc` 随录音状态切换。资产：11 张 `RGB565A8` 贴纸共 `40,248 B`（`check_widget_icons.py` 通过），`charset.txt` 补 11 字后 `fontcheck` 469 字通过。
- **串口调试命令（纯 ASCII 帮助文案）**：`metro`（或 `metro status`）打印 `state bpm bar accent vol reason audio_err rec_busy beep_en screen_off hold beep_busy stream_act create_calls open_calls open_fail play_err bells clicks written hwm`；`metro start`（打印 `metro start result=<0..3>` 与状态行，返回码随结果）、`metro stop`、`metro page`（跳详情页）、`metro bpm <40-208>`、`metro meter <0|2|3|4|6>`、`metro vol`（循环音量）。`ui page metronome` 跳页（离开节拍器页走导航钩子即停）；`ui theme 1|2`（或 `porcelain|graphite`）投递 `UI_MSG_SRC_DEBUG` `code=7` 走真实 `desk_theme_set` → `desk_shell_refresh_theme` 路径（用于实机自动验证换肤打断且不写 NVS）。
- **构建与测试入口**：宿主测试 `make -C firmware/test_host test`（`test_metronome_model.c`、`test_metronome_service.c`）；`sim` 同名 18 场景与 `flows`（见 `WIDGETS_AMOLED_2_16.md` §6A.2 与 `TESTING.md` §2.37）；演示 GIF 生成脚本 `tools/gen_metronome_gif.py`（输出 `docs/images/metronome-demo-sim.gif`，来源标注为固件宿主仿真渲染）。精确构建体积、SHA-256、L4 与 BLE OTA 证据见 [`TESTING.md`](TESTING.md) §2.37 与 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md)。

## W2 电源与诊断小组件、待机体检与全量诊断导出（仅 2.16，纳入 0.6.2 固件更新）

- **范围与版本**：2.16 桌面摆件／录音终端的「包 1 三态供电解释＋异常复盘＋包 2 健康哨兵＋包 3 一键熄屏待机体检＋全量日志与诊断数据导出到 TF 卡」整合落地（跟踪 GitHub issue #35；完整方案与 §11 八项全 A 拍板见 [`WIDGET_W2_POWER_DIAG_PLAN.md`](WIDGET_W2_POWER_DIAG_PLAN.md)，用户向发布说明见 [`docs/releases/v0.6.2.md`](releases/v0.6.2.md)，门禁与实机 L4 证据见 [`TESTING.md`](TESTING.md) §2.38～§2.41）。仅 2.16 在 `main/CMakeLists.txt` 定义 `BEECORD_HAS_PWR_WIDGET=1` 并编译 `sys/pwrw_*` 与 UI `desk_pwr.c`、`st-power` 贴纸；2.06 不编译 `pwrw_`／`desk_pwr`（目标 ELF `nm` 计数 `0`）、无入口卡或导出页，仅同步 `0.6.2 / build 645` 版本号与共享 `cjk*` 字库字表。Beecord Studio 保持 `0.5.10 / build 18`，Appcast 与 BuzzLink 协议／帧格式不变，无 Studio 远程桌面诊断导出接口。
- **入口卡与页面**：生产小组件页四卡顺序 `吃药打卡 → 机械风节拍器 → 电源状态 → 汉诺塔`（页头 `4 项`、纵向滚动、第 3 张电源卡首屏露完整标题行、往返保持滚动位置；mock `wlist-sim-*` 仍保持 3 卡工具 mock）。电源卡 `wicon_st_power_40` 贴纸（`4,800 B`，贴纸总量 `12 项 / 45,048 B`）按优先级显示：体检运行中 → 未读异常复盘 → 常规低电／未知／充电／USB 供电／电池态；`ci.test_running` 取真实 `pwrw_test_esp_is_active()`、`ci.test_remain_s` 取后端 `remain_s`。四个二级页 `DESK_PAGE_PWR`／`PWR_REVIEW`／`PWR_TEST`／`PWR_EXPORT` 与设置页「诊断与导出」行（对时状态与关于之间，`k_debug_map` 下标 7）共用 `desk_pwr.c`；导出页从设置进 `< 设置` 且高亮设置，从电源／复盘进 `< 电源` 且高亮小组件（`desk_pwr_export_from_settings` 供 `desk_shell` 判定）。
- **桥与快照（`pwrw_bridge_esp.c`，挂在 `power_poll_task` 1 Hz 尾部）**：发布 `pwrw_bridge_snapshot_t`（电源缓存快照、三态 `supply_mode`、供电区间时长与 NVS `pwr_ival` 恢复、健康四档 `pwrw_health_eval`、复盘输入/结果与未读标志、最近 4 次启动摘要、业务忙标志、`export` 状态与 `logRing` 快照）。`pwr_ival` 20 B `PI` blob（CRC16-CCITT-FALSE）仅在 VBUS 沿变化且距上次写 ≥60 s 才由内部 SRAM 栈 `power_poll_task` 写 NVS `bee_diag`，同供电类型重启后由 `pwrw_supply_timer_restore` 恢复 `base_s` 并置 `interval_restored`。NVS `pwr_rev_ack` 存「知道了」确认水位，`pwrw_bridge_request_ack_review` 在临界区立即清 RAM 未读、后台 1 Hz 落盘。复盘分类 `pwrw_review_classify`：仅 `LOSS`／`LOWVOLT`／`PANIC` 置 `trigger_unread_card`；`SW` 标「软件重启」、`USB` 标「USB 复位」（列表行可点进 USB 说明页，`detail_available=true`，不亮琥珀卡）；`POWERON` 依启动时一次性消费 `pwroff_exp`（4.5 s 长按写 NVS、松手清标记、AXP2101 约 6 s 硬件断电）分 `NORMAL` 与 `LOSS`。详情视图 `pwrw_review_build_view` 覆盖 `LOSS`／`LOWVOLT`／`PANIC`／`USB`；`desk_pwr_open_review_current` 与 `render_review` 对无详情类别加守卫与兜底文案，避免空白或残留旧文案。
- **64 KB PSRAM 运行日志环（`pwrw_log_ring*`）**：在 `diag_esp_init` 最前 `esp_log_set_vprintf` 安装包装钩子，先调原 `vprintf` 保证串口输出不变，非 ISR 上下文做 ≤192 B `vsnprintf` 与 `portENTER_CRITICAL` 内环形字节拷贝（ISR 只累加 `isrSkip` 计数）；PSRAM 分配失败仅降级不影响启动。编译宏 `BEECORD_LOG_RING_SIZE`（默认 `65536`，设 `0` 关闭，无运行时开关；首版未新增 Kconfig）。导出前冻结 `[begin_seq, end_seq)` 分块拷出，并发覆盖缺口写 `# [ring-gap ...]` 标记行并计入 `manifest`／完成页提示。
- **待机体检（`pwrw_test`＋`pwrw_test_esp`）**：
  - **测量模型**：5／10／20 分钟纯电池熄屏 VBAT 斜率（mV/min 电压变化率，非电流 mA）；首 60 s settle 不计拟合段但计入有效熄屏秒数；剔除 `scr_off=0` 亮屏、`VBUS` 位、读数错误与间隔 >2 s 断点；拟合段需 ≥30 点且跨度 ≥25 s；总有效熄屏 ≥180 s 且有合格段才 `has_slope=true`。斜率经 `pwrw_test_report_canonicalize` 量化到 `slope_mv_per_min_milli` 保证刚出报告与 sidecar 回看逐位一致；sidecar `schemaVersion=1` 19 键严格扁平 JSON 解析（拒绝嵌套／反斜杠／重复键／越界，失败清零输出）。
  - **状态机与任务纪律**：`pwrw_test_esp_tick_1hz(boot_seq)` 在 `power_poll_task` 上下文单写者推进 `IDLE/RUNNING/STOPPING/FINALIZING/REPORT`；UI／REPL `pwrw_test_esp_request_start` 只做 RAM 快速门禁预检返回 `pwrw_test_block_t` 并置原子请求标志，真正含 FAT 剩余空间（`esp_vfs_fat_info` ≥4 MB）硬门禁与 `pslog_start_ex(..., suppress_med=false)` 在 tick 内执行（绝不碰用药 `suppress` 标志、不读 RTC I²C，监测仅用 1 Hz 电源缓存快照、`screen_pwr_is_off` 与 `med_service_diag_copy_rem_prompts` 纯内存 `prompt_count` 边沿计数）。先发布 active stage 再开 `pslog` 锁死导出互斥窗口。运行中手动熄屏不中断、完成保持熄屏不亮屏、不申请 `screen_pwr` hold、不改 `SCREEN_OFF_S` 持久设置。
  - **门禁与中断优先级**：`pwrw_test_gate_check` 依次 G1 VBUS 未确认断开或 VBUS 在位（含满充 `charging=false` 但 VBUS=1 拒启，`gate=vbus`）→ G2 录音忙 → G3 固件忙／导出忙／曲线 `pslog` 在跑（`gate=slog`）→ 格式化 → G4 节拍器 → G5 无 TF 或 <4 MB → G6 电量未知或 <20%／低电确认。运行中 `pwrw_test_abort_check` 处理提醒沿（`med`）、插回 USB 连续 2 次 VBUS（`usb`）、录音（`rec`）、低电（`low`）、固件（`fw`）、节拍器（`metro`）与 SD I/O 错误（`sd_io`）。手动提前结束 `pwrw_test_esp_finish_early` 得 `early`／`user_early`（保留 CSV 与参考 sidecar）；取消 `pwrw_test_esp_request_cancel` 先 `power_axp_pslog_request_stop_quiet`（无 `printf`）等 `pslog_running==false`（`fclose` 完成）再投 worker 删 CSV，只有删除成功才 `cancel_event_seq++`（失败保留 CSV 并报错，超时回 IDLE 不强删不并发读）。取消后 `can_ev`+1、`rep_ev` 不变回 `idle`。
  - **重活与 sidecar 落盘**：流式 4 KB PSRAM 块读 CSV 算 OLS＋canonical、`.json.tmp` 写盘后 `rename` 再回读 `memcmp`（回读失败删正式 `.json`）、取消删 CSV 与开机／定时「上次报告」扫描全部经 `pwrw_diag_worker_post` 投递到共享常驻 `diag_worker`（队列扩至 4，与导出任务同 worker 串行访问 SD；`kind` 区分通用 job 与导出，worker 只回填单实例 job 缓冲并 release `done`，由下一拍 tick acquire 收 `done` 迁移状态机）。扫描从最大序号降序取首个「CSV 非空＋JSON 合法＋内嵌 `csvFile` 序号一致」为 `last`，并给出 `last_incomplete` 孤儿 CSV 提示；`SD_IO` 不强写 sidecar 只在 RAM 显示报告。导出 gate 的 `pslog_running` 输入并入 `pwrw_test_esp_is_active()`（双向互斥：导出在跑拒启体检、体检在跑拒启导出，导出确认页提示「待机体检记录中，结束体检后可导出」）。`pwrw_test_esp_reset_for_test` 包在 `#ifndef ESP_PLATFORM`（目标 ELF `nm` 为 `0`）。
- **全量诊断导出（`pwrw_export`＋`pwrw_export_esp`）**：常驻 `diag_worker`（内部 SRAM `xTaskCreateWithCaps` 8192 B、prio `tskIDLE_PRIORITY+1`、平时 `xQueueReceive` 零 CPU 阻塞；`stalled` >60 s 只提示绝不 `vTaskDelete`），单任务 PSRAM 缓冲写卡，取消仅置原子标志在分块边界退出。7 个数据文件（`boot_history.jsonl`、`power_windows.jsonl`、`runtime_logs.txt`、`system_snapshot.json`、`module_counters.json`、`medical_events.json`、有效时 `core_dump.elf` 纯 ELF 切片）各自写后 `fflush/fsync/fclose` 再全量回读核字节数与 CRC32，失败记 `error_code` 继续后续项；最后才写 `manifest.json`（`.tmp` 或直接生成校验逻辑保证有效 manifest 才计完成；`ok` 全成功、`partial` 记失败项与告警，`filesExpected/filesSucceeded/countScope` 自洽）。用户取消（`st=6`）与录音抢占（`st=7 aborted_rec`，`buzz_recorder_start` 入口置原子抢占标志、开录不等待导出退出）**不写 `manifest.json`**；`gate=ok` 前置门禁含无 SD／<4 MB／录音忙／OTA 忙／BLE 下载忙／格式化忙／`pslog_running`（含体检）／`export_running`，FAT ≥4 MB 由 request 与 worker 开写前双查。默认 `redact_names=true` 把 `medical_events.json` 药品 `name/dose` 写 `"<redacted>"` 且保留 `planVersion`，导出包含设备标识与文件名提示文案，`diag exportread` 严格白名单（拒路径穿越与非白名单文件，导出运行中拒读）。同时 `buzz_cmds` 在导出排队／运行时拒绝 OTA 启动（`fw_business_idle`）与本地格式化（返回 busy），开录抢占时取消的 OTA／格式化互不影响录音。
- **串口灰度与离线复核工具**：`pwrw`（`status|ack|refresh|restart|test start 5|10|20|test finish|test cancel|test status`）、`diag pwrw [ack]`、`diag exportsd [redact|full|cancel]`、`diag exportread <DIAG_dir> <file>`、`ui page pwr|pwr-review|pwr-test|pwr-export`、`ui set 7`（`BEECORD_HAS_PWR_WIDGET` 或 2.16 限定编译）。`firmware/tools/check_pwrw_test_csv.py`（纯标准库）用独立「分组求均值再中心化」固定效应 OLS 对 CSV 复算斜率并与 sidecar `slopeMvPerMinMilli` 比对 `<0.01 mV/min` 误差，同时逐项核对 `elapsedS`／`effectiveScreenOffS`／`screenOnS`／`removedSegmentsCount`／`hasSlope` 与徽标推导一致性。
- **健康四档修订与用药快照并发锁（2026-12-25 纳入 `0.6.3` 固件更新，已发布 `0.6.2` 包不含）**：① 供电健康 `pwrw_health_eval` 中 `i2c_resync_fail>0` 不再直接判 `需检查` 锁存到重启，改为仅当最新采样仍失败（`consec_sample_errs>0`）时保持 `需检查`（含 `consec_sample_errs>=3` 持续异常与 `rail_fix_fail>0` 轨修复失败），一旦最新采样成功（`consec_sample_errs==0`）即自动归 `已自愈`（无顶部横幅，文案 `总线曾波动已恢复 · 当前采样正常`／`此前发生 N 次总线异常，均已自动恢复`）；`!pct_known` 仍为 `待确认`。② `device_model` 用药快照子通道 `device_model_med_publish/_snapshot` 由原「写方奇偶序号 seqlock＋读方无界 `for(;;)` 自旋」改为**单 PSRAM 缓冲＋写方 FreeRTOS mutex 满等待（带优先级继承）＋读方非阻塞 `xSemaphoreTake(..., 0)` 试取锁**：写方（`med` 任务 prio 2 与 BLE `buzz_cmds` prio 4 经 `s_mutex` 后的内部写锁再次串行化，写者间 PI 正常生效）持锁仅做约 1.98 KB `memcpy`＋`generation+1`，读写全程互斥；读方锁被占用立即返回且不修改 `*out`（UI 100 ms 泵沿用上一拍快照），绝不在 PSRAM 拷贝上关中断自旋锁，也不在用户态自旋等写者。原因：原 seqlock 读自旋绕过 `s_mutex` 不触发 PI，一旦 `med`（prio 2）写窗口被抢占停在奇数序号，CPU 0 上 `lvgl`（prio 3）自旋会把 `med`、`IDLE0`（prio 0）与默认 prio 2 的串口 REPL 一并饿死（实机已命中，看门狗报 `IDLE0 (CPU 0)` 而 TWDT 只打印不重启）。验证记录见 [`TESTING.md`](TESTING.md) §2.42。
- **字库与构建核量**：`check_font_charset.py` 扫描 `desk_pwr.c`／`desk_console.c` 与 `sys/pwrw_{model,review,test,test_esp,bridge_esp}.c`，`charset.txt` 最终补字后 `fontcheck` 通过 **614** 个非 ASCII 字；`brand25/med13/med16/num56/num64/num36` 零 diff。2.16 最终候选含签名应用 `.bin` `0x321000` = `3,280,896 B`（4 MB 槽余量 `0xdf000` = `913,408 B` / 22%，`idf.py size` `Total image size` `3,258,160 B`）；2.06 含签名 `.bin` `0x1f1000` = `2,035,712 B`（含共享字表补字，`pwrw_` 等 W2 符号 `nm` 全 `0`）。三处 `sdkconfig` SHA 与两份 `dependencies.*.lock` 构建前后不变。
- **2.16 电源页滚动命中与触控读取保持层（2026-12-26 纳入 `0.6.4`）**：① `desk_pwr` 四个二级页的 `body_scroll_make` 滚动体设 `lv_obj_set_clickable(b, true)`（子级按钮仍优先命中），使 hero／健康／电压温度卡与文本区域命中滚动体自身而非外层 `clickable=true` 但 `scrollable=false`、`press_lock=1` 的 `page` 根，修复卡片区域起滑时 `lv_indev_find_scroll_obj` 父链跳过滚动体导致 `dScroll=0` 的结构性滑不动。② 2.16 桌面触摸在 `esp_lv_adapter_register_touch` 后通过公开 `esp_lv_adapter_set_touch_callbacks` 注册 `custom_touch_read`（适配层 `0.6.4` 默认读回调忽略 `esp_lcd_touch_read_data` 返回值而 `esp_lcd_touch_get_data` 恒返回 `ESP_OK` 并暴露旧 `tp->data` 缓存）：`read_data` 非 `ESP_OK`（含 CST9220 无新数据的 `0xAB` ACK 未就绪 `ESP_ERR_INVALID_RESPONSE` 与 I²C 失败）时不调 `get_data` 取旧缓存，而交纯 C `touch_hold` 状态机（仅成功读更新坐标与点数；按压中失败保持上次坐标与 `PRESSED` ≤120 ms、同坐标重复使 LVGL `vect=0` 不后退不假松手，超预算单次干净释放；有效 `count=0` 立即释放）。indev `read_timer` 周期设 16 ms，20 ms LVGL 定时器仅在 `touch_hold_is_pressed` 时调 `esp_lv_adapter_touch_notify_interrupt` 做松手兜底补读（未按压且无中断不读 I²C）。③ 触控 I²C 底层 `touch_io.c` 保持官方 100 ms 单次调用时序与 0 内层重试（仅加原子被动计数；A/B 实测 25 ms 超时会使 CST 拉伸时钟超时并退化后续写配置，已撤销）。④ 开机触控初始化 `touch_try_init_once` 开机同步最多 3 次（间隔 100 ms）＋失败后 LVGL 定时器每 2 s 最多 30 次有界重试，成功即停并经 `screen_pwr_set_indev` 同步熄屏触控启用态，避免单次开机 I²C 毛刺造成整段无触摸。⑤ `desk_pwr` 标签字体/颜色/`long_mode`、徽章、按钮、margin/pad/min-height 与进度条宽度均加变更判断（`retheme_common` 走 `force=true` 保证换肤完整），`desk_shell_render` 在 100 ms 泵中只渲染当前可见二级页并在 `desk_shell_navigate` 立即刷新目标二级页一次。⑥ 只读诊断 REPL `ui tstat [reset]`（窗口内样本／原始 `read_data` 结果分类／保持帧与超时释放数／按下与释放沿／惯性方向翻转与最大步长／渲染帧数与耗时／标脏像素与调用数／`render_home` 耗时／底层 I²C 计数）与 `ui tprobe [ms]`（在 LVGL 上下文按信号量补触发真实触摸读取并输出统计）；`idrag`／`bmpchunk` 测试注入与分块抓屏命令仅在 `BEECORD_UI_INJECT` 下编译，正式版 OFF。生产签名 OTA 镜像：2.16 `3,280,896 B`（SHA-256 `74a99cfb390c1f43a20c35ffa3a53be58cd5d2259e685b3d933dd212b55c6a4d`）、2.06 `2,035,712 B`（SHA-256 `9b14c804e8f547a39b04b19b05703cc33dbfa2d44427f7334e0f8b14db62195c`），RSA 验签与 `nm` 隔离检查通过。验证记录见 [`TESTING.md`](TESTING.md) §2.43。
- **2.16 底部 dock 点击可靠性与触摸采样／切页调度（2026-12-26 纳入 `0.6.5`）**：① `board_touch_new` 的 `.int_gpio_num` 设为 `GPIO_NUM_NC`（INT 不承担唤醒），使 `esp_lv_adapter 0.6.4` 不进入 IRQ 二值信号量门控、`lvgl_touch_read` 每 16 ms indev tick 无条件调用 `custom_touch_read`（约 50 Hz 连续采样），删除按压期 20 ms `touch_notify_interrupt` 补触发定时器；`TOUCH_HOLD_FAIL_BUDGET_MS` 由 120 ms 缩短到 32 ms（桥接单次 ACK 未就绪抖动、有效 `count=0` 仍立即释放，避免长保持拖尾与快按合并）。② `desk_shell_create` 在 `nav_create` 后做一次启动全量 `desk_shell_refresh_theme()`（保证 `s_screen` 暖瓷底色与各页初始样式就位）；`desk_shell_navigate` 只对目标页执行 `page_apply_theme_for`（PWR 四页映射到 `desk_pwr_apply_theme`）＋缓存签名 `nav_update`＋`render_secondary_now`，换肤仍全量刷新。③ `desk_page_head_set_meta` 与 `desk_list` 副标题、`desk_home` 存储／待同步数值颜色、`desk_settings` 取值标签、`desk_sync` 标签／颜色／显隐／禁用态／进度条全部加变更守卫，消除 100 ms 模型泵空闲重绘。④ `test_touch_hold` 改为符号预算 `B` 边界测试（32 ms 契约），桌面 sim `theme-cycles` 在量基线前先推进 200 ms 虚拟模型泵沉降场景快照。生产签名 OTA 镜像：2.16 `3,280,896 B`（SHA-256 `c669fa7bcd908a7110832bb04d156fd25ef1a954cb9b1b15991a77298b09b95f`）、2.06 `2,035,712 B`（SHA-256 `9164408307193a7b3086176fc51d7ecfdd5243fc3aceb53210f4c80cb6d5dcd7`），RSA 验签与 `nm` 隔离检查通过。验证记录见 [`TESTING.md`](TESTING.md) §2.44。
- **电源页开关机时间标签跨天刷新（2026-12-28 纳入 `0.6.6`）**：`pwrw_model` 新增纯函数 `pwrw_review_cache_refresh_due`（`pwrw_review_refresh_input_t`），在原 `!review_ready`、boot `next_seq` 变化、开机 `<60s` 每 5 s 重试之上，增加「RTC 有效标志变化」与「本地日历天数 `epoch/86400` 变化（跨午夜或 RTC／对时跨天跳变）」两类触发；`pwrw_bridge_esp.c` 记录上次刷新缓存时的 RTC 有效标志与本地 epoch，在 `pwrw_bridge_tick_1hz` 中用该判定替代原内联条件，平时仍不增加每秒 `diag_lock` 历史拷贝。修复前连续运行跨天不重启时，缓存的 `time_label` 会把前天／昨天的开机一直显示为「今天 HH:MM」；修复后跨天自动按当前 RTC 日期重算，主页最近开关机、复盘详情 `time_label` 与串口快照同步更新。验证记录见 [`TESTING.md`](TESTING.md) §2.45。
