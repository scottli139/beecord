# Beecord 熄屏待机功耗收敛方案（第二阶段评审稿）

- **状态**：评审路线已获用户批准（全按推荐）并分阶段推进：PR0 稳定性加固已在 build 634 落地验收（`TESTING.md` §2.21），
  P0 观测骨架已在 build 635 落地验收（`TESTING.md` §2.22），P1a（熄屏 LVGL worker 事件化暂停）已在 build 636 落地验收（`TESTING.md` §2.23）；
  P1b（熄屏空闲 3s 麦下电与无损重开）已在 build 637 落地验收（`TESTING.md` §2.24，2.16 默认 `pm mode 1` 即 `effMask=0x03` 同时含 LVGL 暂停与空闲关麦）。
  **P2（`PM_ENABLE`+DFS+Tickless 非默认 `pm mode 2` 轻睡）已触发安全门禁并关闭**（`TESTING.md` §2.25）：build 638 首次真正进入 `esp_light_sleep_start` 即造成 USB Serial/JTAG 断链且不可自恢复；
  build 639 以 `LPM_P2_LIGHT_SLEEP_GATE_OPEN=0` 把 bit2 从可执行 `cap` 彻底关闭（全档位 `cfgLS=0`），同时保留 P1b 默认能力与三项已证安全的改进（TX 空闲幂等静默、切档不误重开空闲麦、`keyd` 事件化空闲唤醒）及纯计数诊断 `pm idlestat`/`pm timers`/`pm locks`。
  build 639 已过宿主 38 套件与双板串行编译，但因 2.16 USB 串口尚待物理 SoC 复位恢复而**尚未刷机**。晨起人工验收与 USB 恢复后补刷验收见 `TESTING.md` §2.25。日期：2026-12-23。
- **适用板型**：**2.16（ESP32-S3-Touch-AMOLED-2.16）先行**；2.06 本阶段不改产品代码，后续参考 2.16 结论单独评审适配。
- **定位边界**：根 `AGENTS.md` 既定原则为“不做产品级低功耗”。本方案严格限定为**桌面摆件熄屏待机时的软件层底噪与唤醒节拍收敛**：
  - 砍麦克风/ES7210 ADC/I²S 空闲常开、砍熄屏 LVGL worker 周期空转、收敛 CPU 空闲降频与 tickless 轻睡；
  - **不做** Deep-Sleep 失忆唤醒重构、不做硬件电源域改造、不改 PMIC 保护阈值（UVP/BOD/OFFLEVEL）与充电参数、不改桌面摆件定位；
  - 默认屏幕视觉、页面、按键映射与提示音体验不变（不触发 UI 原型先行变更）。
- 关联文档：[FIRMWARE.md](FIRMWARE.md)（熄屏模式、轨守护与电源诊断现状）、[TESTING.md](TESTING.md)（§2.17～§2.20 的 I²C/轨守护、A-B-A 实测与 633 启动 panic 复盘）。

---

## 1. 为什么需要第二阶段：本轮实测与事故证据

### 1.1 纯电池熄屏 A-B-A 实测结果（build 632，1000mAh 电池）

三段均在**同一台 2.16、同一固件**上跑 `pwr slog`（TF 卡 1Hz CSV，每秒 `fflush+fsync`），纯电池段全程熄屏且提醒零亮屏干扰：

| 段 | 屏幕模式 | 纯电池跨度 / 有效 1Hz 点 | 稳态段（跳过前 120s） | 稳态 VBAT OLS 斜率 | VSYS 斜率 |
|---|---|---|---|---|---|
| A1 | 0 纯黑层 | 428s / 425 | 305 点 / 308s | -2.648 mV/min | -2.594 mV/min |
| B | 2 Display Off（默认） | 430s / 431 | 311 点 / 310s | -1.460 mV/min | -2.267 mV/min |
| A2 | 0 纯黑层 | 424s / 425 | 305 点 / 304s | -1.410 mV/min | -1.686 mV/min |

结论：

1. **同为模式 0 的 A1 与 A2 自身相差约 61%**，而 **模式 2（B）与第二次模式 0（A2）几乎相等（-1.460 vs -1.410 mV/min）**。机械对比 A1/B 会得出“模式 2 省 28%”的假象（A1 紧接充电拔线，处于高 SOC 段 OCV 曲线更陡且残余弛豫更长的区间）。
2. **面板 Display Off / 模式切换本身不足以改变当前熄屏耗电的主导项**——CPU 固定 240MHz 与音频链路常开等系统底噪把面板侧差别淹没在电压测量重复误差里。
3. 下一阶段杠杆必须落在**砍音频常开负载、消熄屏周期任务空转、引入真正的 CPU 降频/轻睡**，并用**仪器 mA 平均电流**而非单一 VBAT 斜率做裁判。

### 1.2 安全与稳定性前提（必须保留并先加固的既有成果）

- **DCDC 电压轨守护已上线**：`0x80..0x85` 基线 `0F0012284664`（DCDC1=3.3V）稳定，总线错写导致的电压漂移可被二次确认守护恢复（`TESTING.md` §2.17）。
- **共享 I²C 已有保护**：PMIC 读失败有 20ms 退避 + `0x03`（写 `0x4A`）探活对齐 + 单次重试（写接口不自动重试）；ADC 修复已改二次确认 + fail-fast。初始 NACK 仍会低频发生。
- **BSP 音频初始化硬断言 panic 已实锤，且根因可用配置关闭**：633 首次启动出现一次 `reset=4(PANIC)`（`TESTING.md` §2.20）：
  - 栈：`buzz_audio_open_mic` → `board_audio_codec_microphone_init` → `bsp_audio_codec_microphone_init` → `assert(es7210_dev)`（BSP `.c:325`）；
  - 直接触发源：`es7210_open` 连续 9 次无重试 I²C 写中一次瞬时 NACK → `es7210_codec_new` 返回 `NULL`；
  - **宏来源（本次评审新查实）**：`priv_include/bsp_err_check.h:11-16` 在 `CONFIG_BSP_ERROR_CHECK=y` 时把 `BSP_NULL_CHECK(x, ret)` 定义为 `assert(x)`、`BSP_ERROR_CHECK_RETURN_NULL(x)` 定义为 `ESP_ERROR_CHECK(x)`（直接 abort）；设为 **`CONFIG_BSP_ERROR_CHECK=n`** 后这两组宏变为干净的 `return NULL`（`bsp_err_check.h:25-35`）。当前 2.16 `sdkconfig` 为 `CONFIG_BSP_ERROR_CHECK=y`（`sdkconfig:3457`），Kconfig 默认也是 `y`。
  - **同一配置同时保护扬声器路径**：`bsp_audio_codec_speaker_init` 在 `es8311_codec_new` 失败时也走 `BSP_NULL_CHECK`（BSP `.c:292`）——今天每次提示音都会调它（见 §2.3），意味着提示音期间一次 ES8311 I²C 写失败同样会触发整机 assert panic。改为 `n` 后这两条路径都返回 `NULL` 交给上层既有空指针分支处理（`buzz_audio.c:21-24`、`beep_play.c:88` 已检查 `NULL`）。

---

## 2. 已逐项核实的代码与硬件事实（事实底座）

以下均在当前代码、2.16 `sdkconfig`、锁定版本依赖源码（BSP 2.0.1、`esp_lvgl_adapter` 0.6.4、`esp_codec_dev` 1.5.11、IDF 5.5.6）或官方 2.16 原理图中核实：

### 2.1 CPU、PM 与睡眠配置

| 项 | 已核实事实 | 出处 |
|---|---|---|
| PM 总开关与频率 | `CONFIG_PM_ENABLE` **未开启**；CPU 固定 240MHz；`CONFIG_FREERTOS_HZ=100`（1 tick = 10ms） | 2.16 `build/diag-power-2.16/sdkconfig` |
| `PM_ENABLE` 可用性 | `CONFIG_FREERTOS_SMP` 未设置（非 SMP 双核 FreeRTOS）；`PM_ENABLE` Kconfig `depends on (!FREERTOS_SMP && SOC_PM_SUPPORTED)` → 允许开启 | IDF `esp_pm/Kconfig`、`sdkconfig.h` |
| Tickless 参数 | `FREERTOS_USE_TICKLESS_IDLE` 依赖 `PM_ENABLE` 且默认 `n`；`FREERTOS_IDLE_TIME_BEFORE_SLEEP` 默认 3 tick = **30ms**（最小允许 2 tick） | IDF `freertos/Kconfig` |
| `esp_pm_configure` 运行时可重入 | 运行时多次调用合法：检查 `min<=max`、频率表合法后更新 `s_cpu_freq_by_mode`、`s_light_sleep_en` 并按需开/关 timer wakeup、置 `s_config_changed=true` 后 `do_switch(PM_MODE_CPU_MAX)`；无“只能初始化一次”限制。当 `CONFIG_FREERTOS_USE_TICKLESS_IDLE` 未开时传 `light_sleep_enable=true` 返回 `ESP_ERR_NOT_SUPPORTED` | `esp_pm/pm_impl.c:435-539` |
| 轻睡电源配置 | `CONFIG_PM_SLP_SPIRAM_HALFSLEEP_ENABLED=y`、`CONFIG_PM_POWER_DOWN_CPU_IN_LIGHT_SLEEP=y` 已配置 | 2.16 `sdkconfig` |
| 锁观测接口 | `CONFIG_PM_PROFILING`（依赖 `PM_ENABLE`）开启后可用 `esp_pm_dump_locks` 打印各锁类型/持有与轻睡驻留统计（Kconfig 注明带运行开销，只用于诊断构建） | `esp_pm/Kconfig` |

### 2.2 LVGL 适配器（`esp_lv_adapter` 0.6.4）与熄屏消息路径

| 项 | 已核实事实 | 出处 |
|---|---|---|
| worker 循环 | `while (!exit)`：若 `s_ctx.paused` 为真 → 给 `pause_done_sem` 后 `ulTaskNotifyTake(pdTRUE, portMAX_DELAY)` 无限期等通知；否则调 `lv_timer_handler()`，把返回值夹在 `[task_min_delay_ms, task_max_delay_ms]` 后 `ulTaskNotifyTake(pdTRUE, task_delay_ms)` | `esp_lv_adapter.c:1642-1684` |
| worker 参数 | `task_max_delay_ms=500`、栈在 PSRAM；`auto_sleep.enable` 默认 `false`（`DISABLED`） | `boards/.../board/display.c:32-36`、适配器头文件默认宏 |
| `msg_pump` 定时器驱动熄屏周期唤醒（实测周期约 94ms） | `msg_pump` 创建周期为 **50ms** LVGL 定时器（`desk_task.c:313`），`off_monitor` 为 500ms（熄屏后首行 `s_off` 返回）；**P1a A/B 实测熄屏 `pm mode 0` 下 `msg_pump` 实际执行 10.59 次/秒**（约 94ms 间隔，受适配器 `lv_timer_handler` 调度与 tick 相位影响，非理论 20Hz），仍构成熄屏主要周期 LVGL 空转源 | `desk_task.c:133,313`、`screen_pwr.c` `pumpCalls` 计数实测（`TESTING.md` §2.23） |
| `pause` 期间 LVGL tick 停止带来的恢复相位效应 | `esp_lv_adapter_pause` 会停掉 LVGL tick `esp_timer`（`tick_period_ms=1ms`），暂停期间 LVGL 内部 tick 冻结，`msg_pump` 剩余 LVGL 周期在 resume 后继续倒数；实测恢复后 resume→下一次 `msg_pump` 排空入口间隔 `P50≈100.1ms / P95≈101.6ms`，与基线 `msg_pump` 平均间隔（~94ms）同量级 | PR0 实测修正、`TESTING.md` §2.23 |
| `ui_msg_post` 不唤醒 worker | `ui_msg_post` 只做 `xQueueSend(s_msg_q, ..., 0)`，成功后直接返回，不 `xTaskNotifyGive`、不触发 LVGL 刷新 | `desk_task.c:62-72`、`ui_task.c:164-174` |
| `request_wake` 在当前模式不能唤醒 worker | `esp_lv_adapter_request_wake()` 只调 `adapter_auto_sleep_mark_activity_internal()`，再检查 `adapter_auto_sleep_should_latch_wake_request()`——后者在非 `PAUSE` 模式恒返回 `false`，**不会执行 `xTaskNotifyGive`**。而 `mark_activity` 在 `auto_sleep.enable=false` 时直接返回 | `esp_lv_adapter.c:310-318,334-339,299-308,780-791` |
| 手动 `pause`/`resume` 公共 API 可用且不依赖 `auto_sleep` | `esp_lv_adapter_pause(timeout_ms)` 仅要求 `s_ctx.inited`：`called_from_worker`（在 LVGL 任务内调用）分支**非阻塞**——置 `paused=true`、给 `pause_ack`、停 LVGL tick `esp_timer` 后立即返回，下一轮循环进入 `portMAX_DELAY` 阻塞；非 worker 调用若 `timeout_ms=0` 会立即等不到 ack 而把 `paused` 复位回 `false` 返回 `ESP_ERR_TIMEOUT`（**非 worker 禁用 `pause(0)`**）。`esp_lv_adapter_resume()` 在非 worker 调用安全：重启 LVGL tick `esp_timer`、置 `paused=false`、`xTaskNotifyGive(s_ctx.task)`（仅当 `sleep_state.is_sleeping` 为真才额外拿锁刷新；手动 `pause` 不置该位） | `esp_lv_adapter.c:824-908`、头文件 `:260-291` |
| 头文件明确支持手动 pause 配合 tickless | `esp_lv_adapter_pause` 注释明确“Stops the LVGL worker task... The internal LVGL tick timer is also stopped while paused so that tickless light sleep can enter naturally”，且注明 `MUST pair with resume`、`不要与 sleep_prepare 混用` | `include/esp_lv_adapter.h:260-291` |
| 现有 `screen_pwr` 不占用适配器 sleep 接口 | `screen_pwr.c`（`main/ui/screen_pwr.c`）只调 `board_display_lock(0)`（内部映射为 `esp_lv_adapter_lock(-1)` 无限等待互斥锁）、`board_display_*` 与 LVGL API，未调用 `esp_lv_adapter_sleep_prepare`；`display.c` 只用 `esp_lv_adapter_set_dummy_draw` | `main/ui/screen_pwr.c:80-130`、`board.c:52-56`、`display.c:86` |
| `screen_pwr` 状态与转换时机 | `screen_pwr_set_on(false)` 同步完成：置顶黑层 → 禁触控 indev → 置 `s_off=true` → 进入模式 2（先开 dummy draw 再关面板显示）后才解锁返回；`screen_pwr_set_on(true)` 同步完成面板恢复、藏黑层、恢复 indev、`lv_display_trigger_activity` 后置 `s_off=false` | `main/ui/screen_pwr.c:80-130` |
| 熄屏黑层与业务消息 | PWR 单击/2.5s 警告/松手取消、KEY3（熄屏也可起停录音）、用药提醒、toast 等都经 `ui_msg_post` → `msg_pump` 分发；用药提醒部分路径会直接调 `screen_pwr_set_on(true)` | `power_axp.c:887-903`、`desk_task.c:78-90`、`keyd_gpio.c:82` |

### 2.3 音频 codec、I²S 共享关系与句柄生命周期

| 项 | 已核实事实 | 出处 |
|---|---|---|
| 麦克风 7×24 常开 | `main.c:79` 开机调一次 `buzz_audio_open_mic` → `esp_codec_dev_open` → `data_if->enable(true)` + `codec->enable(true)`；全工程录音停止路径从不 `close` 麦克风 | `main.c:79-89`、`buzz_audio.c:13-54`、`esp_codec_dev.c:147-196` |
| 麦克风 `close` 真实下电硬件 | `esp_codec_dev_new` 默认 `disable_when_closed=true`；`esp_codec_dev_close` 调 `codec->enable(false)`（`es7210_stop`）和 `data_if->enable(IN,false)`。`es7210_stop` 写：`0x47~0x4A=0xff`（MIC1~4 电源关）、`0x4B/0x4C=0xff`、`REG40(模拟)=0xc0`、`REG01(时钟关断)=0x7f`、`REG06(掉电)=0x07` → **ADC、模拟偏置与时钟真实关闭** | `esp_codec_dev.c:143,503-527`、`es7210.c:313-325,380-403` |
| 重开走缓存句柄不重跑全芯片复位，设备内精确重开耗时约 **30ms** | 缓存句柄重开只跑 `esp_codec_dev_open` + `set_in_gain`（不重跑 `es7210_open` 全芯片 50+ 寄存器复位）；P1b 用 `esp_timer_get_time()` 在 `mic_open_hw_locked` 内精确测得 `lastOpenMs`：**空闲关麦后重开典型 29～32ms（均值约 30.15ms），`maxOpenMs` 约 45ms**。PR0 早期用相邻 `mic ready` 日志行时间戳粗估的 ~100～120ms 含串口日志输出与循环节奏开销，以内部精确计时为准；重开全程保留同一常驻句柄指针，不 delete 实例 | `buzz_audio` `last_open_hw_ms` 实机测量（`TESTING.md` §2.24）、`es7210.c` |
| 关开期间的上游日志与总线争用（PR0 实测） | ① `set_fs` 在 `out_enable==false` 分支会无条件先调 `_i2s_drv_enable(TX,false)`，若 TX 本来就未使能会打 `E i2s_common: i2s_channel_disable: the channel has not been enabled yet`（返回值被上游忽略，紧接着正常 `Open codec device OK`/`mic ready`——属上游良性噪音日志，非开麦失败）；② 零间隔背靠背连续 200 次关开极限压测会短时占用共享 I²C，导致电源任务 1Hz `sample_once` 出现瞬时 `read STATUS1` 报错（本测 24 次，随后全部恢复，`resyncFail=0`、轨 `drift=0`）——P1b 真实策略秒级间隔关开不会形成这种背靠背洪峰 | PR0 `am miccycle 200` 实机日志与 `pwr detail`/`pwr rails` |
| **BSP `microphone_init` 不幂等分配** | `bsp_audio_codec_microphone_init` 每次调用都新建 `i2c_ctrl_if`（`audio_codec_new_i2c_ctrl`）、新建 `es7210_dev`（`es7210_codec_new` 内 `calloc`）、新建 `esp_codec_dev_new`；只有 `i2s_data_if`/`bsp_audio_init` 是幂等的（`i2s_data_if==NULL` 才初始化）。`buzz_audio_open_mic` 每次都调它——若关麦后反复调 `buzz_audio_open_mic` 会每次分配一套新对象 | BSP `.c:302-333`、`es7210.c:584-621`、`buzz_audio.c:20` |
| `buzz_recorder` 持有句柄指针 | `buzz_recorder_init(mic)` 把句柄存进静态 `s_mic`（`buzz_recorder.c:75,693`），采集循环直接 `esp_codec_dev_read(s_mic, ...)` → **空闲下电必须保留同一个 `esp_codec_dev_handle_t` 指针只 close/open 复用，绝不能 delete 后新建**（否则 `s_mic` 悬空） | `buzz_recorder.c:75,435,688-695` |
| `buzz_audio_close_mic` 已存在 | `buzz_audio_close_mic(handle)` 已封装 `esp_codec_dev_close`，注释本就写明“实例保留，可再次 open 复用”（当前无人调用）；`buzz_audio_deinit_mic` 会 `esp_codec_dev_delete` 使实例失效，**禁用于空闲下电** | `buzz_audio.h:32-37`、`buzz_audio.c:69-88` |
| **`esp_codec_dev_open` 部分失败状态不回滚** | `input_opened=true`（`output_opened=true`）在 `set_fs`/`codec->enable` 之前就置位；若 `codec->set_fs` 或 `codec->enable` 失败返回错误码，标志位**保持 true 不复位**，且 `data_if->enable(true)` 已执行过。直接重试 `open` 会被开头 `if (input_opened) return ESP_CODEC_DEV_OK` 短路成“假成功”。**恢复方法已核实**：失败后调一次 `esp_codec_dev_close`（因 `input_opened` 仍为 true，`close` 会正常执行 `enable(false)` 清理并把两个 opened 标志都清 false，`esp_codec_dev.c:525`），再限次重试 `open` | `esp_codec_dev.c:153-195,503-527` |
| `data_if->set_fmt` 错误被 `open` 忽略 | `esp_codec_dev_open` 调 `data_if->set_fmt(...)` 不检查返回值，只检查 `codec->set_fs` 与 `codec->enable` 返回值 | `esp_codec_dev.c:178-196` |
| **扬声器句柄每次提示音都泄漏（现存问题）** | `beep_play.c:87` `play_tones` 用局部变量每次调 `board_audio_codec_speaker_init()` 新建 `spk`，`:114` 只 `esp_codec_dev_close(spk)` 不 delete，函数返回后指针丢失；每次新建了 `gpio_if`、`i2c_ctrl_if`、`es8311_dev`、`codec_dev` 共 4 个堆对象（`esp_codec_dev_delete` 本身也只 `free(dev)` 不释放 `codec_if/ctrl_if`——`esp_codec_dev.c:529-542`，所以即便补 `delete` 也仍会漏后 3 个）。**当前每次提示音都泄漏至少 4 块堆内存**，与长期 `internalMin` 阶梯下降直接相关 | `beep_play.c:81-117`、BSP `.c:252-300`、`esp_codec_dev.c:529-542` |
| `beep_play` 多任务并发调用方 | `beep_play` 同时被 `beep_task`（`ui_rec.c:154,157`）、`ui_rec` 控制任务（`check_can_start` 失败分支 `:175-192`）和 REPL `beep` 命令调用，无模块级互斥锁 | `ui_rec.c:145-195`、`ui_console.c`（`beep` 命令） |
| **BSP 共用同一个 `i2s_data_if` 且初始化即开 TX/RX** | `bsp_audio_init` 在 `i2s_new_channel`/`init_std_mode` 后**立即 `i2s_channel_enable` TX 与 RX**（默认 `22050Hz` 单声道 duplex 配置），随后才 `audio_codec_new_i2s_data` 生成唯一 `i2s_data_if`；扬声器与麦克风 `esp_codec_dev` 传入的是**同一个 `i2s_data_if` 指针**。因此 `i2s_data->in_handle/out_handle` 都在同一个结构体上，`get_paired` 返回它自身（`duplex_fallback`） | BSP `.c:196-235,297,330`、`audio_codec_data_i2s.c:149-170,229-234` |
| S3 共享时钟 RX/TX disable pending 规则 | `SOC_I2S_HW_VERSION_1`（含 S3）下：RX 工作时禁 TX 只置 `out_disable_pending`；TX 工作时禁 RX 只置 `in_disable_pending`；直到另一方向也禁用时在 `close` 分支里把 pending 方向一并 `_i2s_drv_enable(..., false)` 真正关掉 | `audio_codec_data_i2s.c:555-613` |
| **关麦后 TX 硬件是否真停取决于历史 pending 标志** | `bsp_audio_init` 初始把 TX 硬件 enable 了，但 `i2s_data->out_enable` 初始为 `false` 且 `out_disable_pending` 为 `false`：若开机后尚未播过提示音就关麦，`else` 分支只 `i2s_channel_disable(in_handle)`，**TX 硬件仍在跑**；若播过提示音（`close(spk)` 时因 `in_enable=true` 置了 `out_disable_pending=true`），关麦时才顺带把 TX 关掉。同时 `esp_codec_dev_close(mic)` 后 I²S RX/TX 的 `pm_lock` 释放情况需用 `esp_pm_dump_locks` 实测裁决，不能只看软件标志位 | `audio_codec_data_i2s.c:572-604`、`BSP .c:221,226` |
| `set_fs` 对共享 I²S 的重配行为与并发禁则 | `check_fs_compatible` 在 `paired->out_enable==false`（关 RX 时看对端 TX）时直接更新 `i2s_data->fs` 并 `set_fs`；`set_fs`（RX 方向）还会临时 `disable TX → set_drv_fs(TX) → enable TX`（TX 硬件会被留在 enable，而 `out_enable` 仍为 false）。若在提示音播放中（`out_enable=true`）并发 `open` 麦（2ch 对 1ch，`want_bits(32) > run_bits(16)` 分支），会执行 `paired->out_reconfig=true`、临时 disable/reconfig/re-enable TX——有打断提示音/爆音风险。`set_drv_fs` 内 `i2s_channel_reconfig_std_slot/clock` 要求通道处于 `READY`（未 enable），否则返回 `ESP_ERR_INVALID_STATE` | `audio_codec_data_i2s.c:409-512`、`i2s_std.c:423-448`（IDF 5.5.6） |
| 提示音与麦克风格式差异 | 提示音 `16kHz / 1ch / 16bit`（`beep_play.c:24-25,90-94`），麦克风 `16kHz / 2ch / 16bit`（`buzz_audio.h:17-19`）；提示音播放末尾写静音把 DMA 顶空后才 `close`（防截断与吞音包络均已调好，流程必须原样保留） | `beep_play.c:24-25,99-115` |
| `beep_task` 的 `CUE_WAIT` 串行结构 | 起录提示音在 `beep_task` 里同步 `beep_play(BEEP_EVT_REC_START)` 返回后，才向 `s_q` 发 `CUE_DONE`；`beep_is_enabled()==false` 时跳过 `beep_play` 立即发 `CUE_DONE`；最终 `exec_start_rec` → `buzz_recorder_start`（REPL `rec start` 也直接调 `buzz_recorder_start`，全工程仅这 2 个调用点） | `ui_rec.c:145-165,200-220`、`console_cmd.c:98` |
| I²S `pm_lock` | `i2s_channel_enable` acquire、`i2s_channel_disable` release 通道 `pm_lock`（`CONFIG_PM_ENABLE` 下含 `ESP_PM_NO_LIGHT_SLEEP` 锁） | `i2s_common.c:1351,1395`、`i2s_tdm.c` |
| SDMMC `pm_lock` | SDMMC 事务锁为 `ESP_PM_APB_FREQ_MAX` | `sdmmc_transaction.c:81` |

### 2.4 后台任务、RTC 快照与硬件接线约束

| 项 | 已核实事实 | 出处 |
|---|---|---|
| `clock_task` 相对延时是刻意防雪崩设计 | `rtc` 时钟任务用相对 `vTaskDelay(1000)` **而非 `vTaskDelayUntil`**，代码注释明确原因：共享 I²C 故障曾让单次读取阻塞数十秒（实测 301s），若用 `vTaskDelayUntil` 解除阻塞后会产生周期债驱动无间隔补读，把带病总线打垮并把 `s_clock_fail_cnt` 瞬时推过失效阈值（表盘误报“未对时”） | `rtc_pcf.c:227-260` |
| `rtc_pcf_clock_snapshot` 返回缓存原值 | `rtc_pcf_clock_snapshot` 只是在临界区拷贝 `s_clock_last`/`s_clock_valid`，**不做本地时间推算**。消费者包括：`med_service` 的 `target_read_clock`（`med_service.c:1548`）、`buzz_recorder` 录音文件名与起录时间元数据（`buzz_recorder.c:144`）、`diag_esp` 电源样本时间戳（`diag_esp.c:311`）、`desk_home`/`scr_home` 秒显示 | `rtc_pcf.c:272-282` 及上述各调用点 |
| 1Hz I²C 本身负载极小 | 一次 RTC 寄存器读取在 400kHz 下约 1ms，占空比约 0.1%；把 `rtc`/`power`/`med` 合并成单任务每秒只省 1~2 次任务上下文切换（微秒级），收益极小。而把 `rtc` 合并进 `power_poll_task` 会让一次 301s 的 RTC I²C 卡死**连带卡死 DCDC 轨守护、ADC 守护与 30s 电源落盘** | `power_axp.c` 轮询与守护结构、`rtc_pcf.c:231-234` |
| `pwr_key` 100ms 与轨守护周期 | `pwr_key_task` **100ms** 周期 I²C 读 `0x49` 按键状态；`power_poll_task` 1s 采样、10s DCDC 电压轨守护；NVS 电源窗口 30s 常规落盘 | `power_axp.c:47,50` 周期宏、`FIRMWARE.md` |
| **PWR 无 GPIO 中断线** | AXP2101 `IRQ`（38 脚，`AXP_IRQ` 网络）在官方 3 页原理图中只出现一次、仅接 `RP5 10K` 上拉到 `VCC-RTC`，**未连 ESP32 任何 GPIO** → PWR 状态只能靠 CPU 醒来读 I²C `0x49`；PMIC `OFFLEVEL` 约 6s 硬断电不依赖 MCU | 官方 2.16 原理图 PDF p1 坐标核对、`FIRMWARE.md` |
| 有 GPIO 接线的信号 | 触控 `TP_INT=GPIO11`、KEY3=`GPIO18`（低有效）有真实接线，可作后续手动唤醒研究候选（需实机测电平极性） | `board_config.h`、原理图 GPIO 表 |
| BLE 与 REPL 现状 | 默认 `ble_mode=0`（`on-demand`），空闲未开窗时 BLE 关闭射频；REPL 现有命令无 `pm`，新增 `pm` 命令不冲突（现有 `pwr`、`screen`、`ble`、`rec` 等保持不变） | `ble` 快照、`console_cmd.c:1137-1268`、`desk_console.c:202-214` |

---

## 3. 负载分解与根本判断

![2.16 熄屏负载分解](images/power_stage2_load_map.png)

三条核心判断（直接决定路线顺序）：

1. **底噪负载主导熄屏功耗**：CPU 固定 240MHz（未开 PM）+ 麦克风 ES7210 模拟/ADC 常开 + I²S 通道大部分时段保持使能，解释了为什么模式 0 与模式 2 的纯电池电压斜率无显著差别。
2. **P1（不开 `PM_ENABLE`）单独能省的是“运行期工作”，不是“空闲底噪”**：CPU 在任务休眠时只是进 WFI，240MHz 下仍有可观的静态/时钟功耗。熄屏暂停 LVGL worker 可消掉约 20 次/秒的 `lv_timer_handler` 唤醒与 LVGL tick 定时器回调，关麦可关掉 ES7210 模拟/ADC 常开电流——这两项各自的 mA 贡献必须用 P0 仪器实测拆出来，不预设夸大值。**真正让 CPU 停下来省钱的是 P2（DFS + Tickless 轻睡）**；而 P1 把唤醒间隔从 50ms 拉长到 ~100ms 级周期事件，正是 P2 能睡长、睡稳的前提。
3. **不碰按键手感与总线安全红线**：`pwr_key` 默认保持 100ms（保护用户刚验收通过的 PWR 手感），后台 `rtc`/`power`/`med` 保持独立任务与 1s 相对延时（防 I²C 故障雪崩、防轨守护被 301s 级卡死拖累），不为了省 0.1% 的 I²C 占空比去冒提醒迟到或守护失效的险。

---

## 4. 目标、非目标与推荐技术路线

### 4.1 目标与口径

1. **P0 先拿仪器电流真基线**：在改任何省电产品代码前，用电池回路串联的电流表/功耗仪（积分平均 mA）测出当前固件（`PM_ENABLE` 关闭）各场景平均电流 mA 与对应 VBAT/VSYS。VBAT/VBUS 电压与 `pwr slog` CSV 只作长期辅助证据，不作省电率唯一判据。
2. **目标功耗**：以 P0 仪器基线 mA 为参照，第二阶段默认策略在**纯电池熄屏模式 2 稳态**下的平均电流目标降至 **基线的 ≤50%**，同时给出绝对 mA 与 1000mAh 电池估算待机小时数。
   - 诚实约束：该 50% 为挑战目标；P0 仪器基线与 `PM_PROFILING` 锁/电流分项测量若显示“240MHz WFI 底噪在 tickless 下已能压掉、但剩余外设/面板/PMIC 静态电流占比仍高”或相反，将按 P0 实测分解修正可达目标并与用户确认后再锁定验收线，不硬凑指标。
3. **交互与业务零降级**：亮屏触控流畅、PWR 单击/2.5s 警告/松手取消/6s 硬断电可靠、录音文件完整与起录无感、提示音音调音量不变、BLE 下载吞吐达标、用药提醒准点、无新增 panic/轨漂移/TWDT 告警/内存阶梯泄漏。

### 4.2 非目标

- 不做 Deep-Sleep（失忆）级产品低功耗重构，不改 PMIC 电池保护/充电参数，不改 BOD 阈值；
- 不默认改变面板低功耗模式（仍为模式 2 默认）与 BLE `on-demand` 策略；
- 不把长期手写 `esp_light_sleep_start` 主循环作为正式路径（手动 API 只用于 P2 前的受控探针校准）。

### 4.3 推荐路线：前置稳定性加固（PR0）→ P1 负载与事件化 → P2 自动 PM 灰度

- **PR0（与省电收益解耦，先做、可独立发布诊断版）**：`CONFIG_BSP_ERROR_CHECK=n` 关闭 BSP 硬断言/中止宏 + 麦克风与扬声器句柄单例化复用（修现存每次提示音泄漏、`open` 部分失败状态污染、反复 init 重分配）。这一步本身就在提升日常稳定性（消除麦克风/扬声器初始化 NACK 引起的 panic 与提示音内存泄漏），且是后续“反复开关麦克风”不泄漏、不 panic 的安全底座。
- **P1（不开 `PM_ENABLE`）**：只做两件有明确负载依据的事——熄屏 LVGL worker 事件化暂停 + 空闲麦克风（ES7210/I²S RX）3s 下电。后台 `rtc`/`power`/`med`/`pwr_key` 任务周期与调度结构**保持原样**。
- **P2（灰度开 `PM_ENABLE` + 显式 `esp_pm_configure` + Tickless）**：亮屏与 `S_BUSY` 持锁保 240MHz 与禁轻睡，只在纯熄屏空闲稳态允许 DFS 降频与 tickless 自动轻睡。
- 全部省电策略走**纯内存 REPL 开关与位掩码**（不持久化 NVS，重启回默认档），现场出现任何异常一条命令无重启退回 `pm mode 0`（等价当前 240MHz/无事件暂停/麦常开行为）。

---

## 5. 目标电源状态与门控设计

![第二阶段目标电源状态](images/power_stage2_fsm.png)

> 说明：图为逻辑控制 FSM（纯逻辑、放 `main/sys/` 新模块 `lpm_policy.c` 便于宿主单测），不直接在内核强杀或停别的任务。`S_OFF` 是 PMIC 硬件断电，软件只负责在 2.5s 警告时写 `pwroff_exp` 与落盘。

### 5.1 各状态动作矩阵

| 逻辑状态 | 进入条件 | CPU / PM 策略 | LVGL worker | 音频 MIC/ES7210 | 后台任务与 `pwr_key` | 退出条件 |
|---|---|---|---|---|---|---|
| `S_ACTIVE` 亮屏交互 | 亮屏、刚唤醒、触摸/按键活动 | 亮屏恒 240MHz（P2 持 `CPU_FREQ_MAX` 锁） | 正常 `msg_pump` 50ms，禁止暂停 | 开（若麦空闲关闭策略同时作用于亮屏，由 `pm` 独立子开关控制；**默认只在熄屏 `S_LP` 阶段做麦下电**，亮屏交互零重开开销——见 §6.3 说明） | 现有周期不变 | 超时/手动熄屏 → `S_LP_PREP`；录音/同步/OTA/提醒 → `S_BUSY`；长按 6s → `S_OFF` |
| `S_BUSY` 高负载业务 | 录音中（含暂停会话）、起录意图窗口、BLE 窗口运行/连接同步、OTA、提醒/关机警告浮层交互 | 持 `CPU_FREQ_MAX` + `NO_LIGHT_SLEEP` 双锁（P2） | 正常节拍，不暂停 | 录音中必须开；BLE/OTA/提醒期默认保持开或按亮屏规则（实现时以 `rec_state` 与业务忙判定单测锁定，绝不在录音/暂停期关麦） | 轨守护 10s、电源采样 1s、RTC 1s、`pwr_key` 100ms 全部照常 | 业务结束回 `S_ACTIVE`（若屏幕仍亮）或 `S_LP_PREP`（若屏幕已熄）；长按 6s → `S_OFF` |
| `S_LP_PREP` 熄屏过渡/事件化 | 屏幕已熄且不在 `S_BUSY` | P1：CPU 仍固定 240MHz（不强制降频）；P2 灰度进入条件未满足前同 | 熄屏序列完成后由 worker 自暂停：`esp_lv_adapter_pause(0)`，零 LVGL 定时器/零 LVGL tick 唤醒；`ui_msg_post`/亮屏/直接调 `screen_pwr_set_on(true)` 时 `resume` | 连续空闲 ≥3s 且非提示音占用时 `esp_codec_dev_close`（ES7210 下电）；起录/预热时重开 | `rtc`/`power`/`med` 仍各 1s 独立运行；`pwr_key` 仍 100ms | 按键/触摸/提醒/后台 `ui_msg` → `S_ACTIVE` 或 `S_BUSY`；P2 开启且锁允许且无在途敏感 IO → `S_LP_TICKLESS` |
| `S_LP_TICKLESS` 熄屏轻睡 | P2 使能、`S_LP_PREP` 稳态、无 `NO_LIGHT_SLEEP`/`CPU_FREQ_MAX` 锁 | IDF DFS 降到 `min_freq_mhz`（先试 160，再测 80）+ tickless 自动轻睡；`pwr_key` 100ms 给 ~60–90ms 连续睡段 | 保持 `pause` 状态（worker 阻塞在 `portMAX_DELAY`），事件经 `resume` 唤醒 | 已关闭（若按默认仅熄屏关麦策略） | 同 `S_LP_PREP`（周期未改，只是空闲期由调度器自动进 tickless） | FreeRTOS tickless 自动唤醒处理任务；`ui_msg`/按键 → 回 `S_ACTIVE`/`S_BUSY` |
| `S_OFF`（PMIC 断电） | 长按 PWR 达 PMIC `OFFLEVEL`（约 6s） | 硬件断电 | 硬件断电 | 硬件断电 | 硬件断电 | 按 PWR 开机（`POWERON`），`pwroff_exp` 保证不覆盖 `pwr_inc` |

> **锁与调用上下文规则**：逻辑 FSM 只输出“允许暂停 LVGL / 允许关麦 / 允许降频与轻睡 / 持哪些 PM 锁”的策略状态；实际操作 LVGL worker 通过既有 `screen_pwr`/`msg_pump` 在正确任务上下文执行。`pm mode 0` 回退时必须同时释放自有全部 `esp_pm_lock` 并调用 `esp_pm_configure({max=240,min=240,light_sleep_enable=false})`（仅当编译开了 `PM_ENABLE`），再恢复 LVGL worker `resume` 与麦 open 状态。

---

## 6. 具体工作分解（PR0 → P0 → P1 → P2 → P3）

### PR0：音频初始化去硬断言与句柄生命周期修复（独立前置提交）

> 目标：先把“瞬时 I²C NACK 被放大成整机 panic”与“每次提示音泄漏堆内存”这两个现存问题修掉。PR0 本身不改变稳态功耗策略（麦克风仍保持常开），可独立刷机验收、独立提交。

1. **关闭 BSP 硬断言配置（仅 2.16 构建配置）**：
   - 在 2.16 板级 `sdkconfig.defaults` 加 `CONFIG_BSP_ERROR_CHECK=n` 并同步目标构建目录 `sdkconfig`（`sdkconfig.defaults` 不会自动覆盖已存在的 `sdkconfig` 缓存，实施时显式核对 `build/.../sdkconfig` 内 `CONFIG_BSP_ERROR_CHECK` 为未定义/`n`）。
   - 核实影响面：`bsp_audio_codec_microphone_init`（BSP `.c:307,309,311,319,325`）与 `bsp_audio_codec_speaker_init`（`:257,259,261,271,292`）中所有 `BSP_ERROR_CHECK_RETURN_NULL` 与 `BSP_NULL_CHECK` 都变为干净 `return NULL`；`es7210_codec_new` 内部失败已自行 `free(codec)`（`es7210.c:617-619`）。
   - 残留裸 `assert` 安全性逐行核实结论：BSP `.c:261,311` 的 `assert(i2s_data_if)` 受 `bsp_audio_init` 内 `BSP_NULL_CHECK_GOTO(i2s_data_if, err)`（`:235`）保护，`bsp_audio_init` 返回 `ESP_OK` 时 `i2s_data_if` 必非空且此后不再释放，故不可达；`:427,472,501,546,577` 为 `assert(config/cfg != NULL)`（调用方常量参数契约）；`:548` 的 `assert(tp)` 前一行（`:547`）是 `BSP_ERROR_CHECK_RETURN_NULL(bsp_touch_new(cfg, &tp))`，配置为 `n` 后 `bsp_touch_new` 失败已在 `:547` 提前 `return NULL`，`tp` 为空不可达。**配置关闭后运行期 I²C NACK 不再触发任何 BSP 内 `assert`/`ESP_ERROR_CHECK`。**
   - 已知小残余：`bsp_audio_codec_microphone_init` 若在 `:324` 失败返回 `NULL`，`:318` 分配的 `i2c_ctrl_if` 未释放（单次小泄漏）；配合下面第 2 点“实例只创建一次并缓存复用”，正常路径只调一次创建函数，重开不再调用它，该残余不发生。
2. **麦克风句柄单例化与 `open` 失败回滚（`buzz_audio.c`）**：
   - 新增模块级互斥锁 `s_mic_mux`、实例缓存 `s_mic_handle`（保留给 `buzz_recorder_init` 的指针永不变）、状态 `s_mic_hw_open`、起录占用计数 `s_mic_hold_cnt`。
   - 拆分内部函数：
     - `create_mic_once()`：仅当 `s_mic_handle == NULL` 时调 `board_audio_codec_microphone_init()`（最多 3 次、间隔 20ms）；成功后立即 `s_mic_handle = 新句柄`，**永不调用 `esp_codec_dev_delete` 删除它**（进程生命周期常驻）。失败返回 `ESP_FAIL`（不触碰任何旧句柄）。
     - `open_mic_hw_locked()`（持 `s_mic_mux` 内调用）：若 `s_mic_handle == NULL` 先 `create_mic_once()`；随后 `esp_codec_dev_open(s_mic_handle, &fs_16k_2ch)`，成功后恢复缓存增益 **`s_mic_gain_db`**（不是硬编码 33dB：初值为 `BUZA_MIC_GAIN_DEFAULT_DB`，`main.c:89` 启动时用 `settings_get_float(SETTINGS_MIC_GAIN_DB)` 调 `buzz_audio_set_in_gain` 覆盖缓存值，后续 REPL `gain` 同样经 `set_in_gain` 更新缓存，重开恢复 `s_mic_gain_db`）；
     - **任何一步失败（含 `set_in_gain` 失败）必须调 `esp_codec_dev_close(s_mic_handle)` 清理**（把可能被 `esp_codec_dev_open` 提前置位的 `input_opened` 复位并关掉已 enable 的 I²S RX），间隔 20ms 后重试，总计最多 3 次；全败返回 `ESP_FAIL` 并记 `ESP_LOGE`（含 `s_mic_open_fail_cnt++` 与错误码）。
   - 公开接口保持兼容：
     - `buzz_audio_open_mic(out_handle)`：加锁 → `open_mic_hw_locked` → 成功把 `s_mic_handle` 写入 `*out_handle`、置 `s_mic_hw_open=true`；供 `main.c:79` 首次启动与调试使用（幂等：重复调用不新建实例、已开则直接成功返回）。
     - `buzz_audio_close_mic(handle)`：加锁 → 校验 `handle == s_mic_handle`（若传 NULL 且 `s_mic_handle` 非空按 `s_mic_handle` 处理或返回参数错，保持原语义不变）→ `esp_codec_dev_close` → 置 `s_mic_hw_open=false`。
     - 新增内部/策略接口（§6.3 详述）：`buzz_audio_mic_acquire_for_start()` / `buzz_audio_mic_release_after_start()` / `buzz_audio_idle_close_step(...)`。
3. **扬声器句柄单例化与串行化（`beep_play.c`）——修现存每次提示音 ≥4 对象泄漏**：
   - 新增静态 `s_spk_handle`（常驻不 delete）+ `s_spk_mux` 互斥锁 + 原子播放计数 `s_players_active` + `beep_is_busy()` 查询接口（`s_players_active > 0` 即真，无锁读原子计数，避免与 `s_mic_mux` 形成嵌套锁序）。
   - `beep_play` 入口先 `s_players_active++`（进入即计入忙，覆盖等锁排队期）→ 取 `s_spk_mux` → 若 `s_spk_handle == NULL` 才调一次 `board_audio_codec_speaker_init()`（带限次重试；`CONFIG_BSP_ERROR_CHECK=n` 保证失败返回 `NULL` 不 panic）→ 后续每次播放仍走原 `play_tones` 顺序：`esp_codec_dev_open(spk, {16k,1ch,16bit})` → `esp_codec_dev_set_out_vol(vol)` → 前导静音 → 正音+间隔 → 收尾静音 → `esp_codec_dev_close(spk)`（`close` 内 `es8311` 会把 PA 拉低关闭——`es8311.c:676`，不会留功放常开底噪）。
   - `open` 或写 DMA 中途任一步失败：先 `esp_codec_dev_close(spk)` 清理 `output_opened` 与半开状态（修复现文件 `:100,104,108,113` 用 `ESP_RETURN_ON_ERROR` 提前返回时**未 `close(spk)`** 的第二个现存小缺陷），再返回错误码由调用方处理；`beep` 提示音失败本身不 panic、不影响主流程。
   - 释放顺序：`s_players_active--` 在所有出口配对执行（用单一 `out:` 出口替代散落的 `ESP_RETURN_*` 宏以便计数与状态清理集中配对——代码改动时逐路径核对）。
   - **实机主观与电气回归必测**：因跳过了每次 `es8311_open` 全量芯片重配（首次创建仍完整执行），只依赖 `esp_codec_dev_open`（`es8311_set_fs` + `es8311_start`）+ `set_out_vol` 恢复播放状态，必须实测所有提示音事件（起录、停录、暂停、继续、标记、错误三短音、低电、提醒提示音及设置不同音量档）与首次播放对比**音调、音量、起音包络一致无变小/变哑/咔哒**，并确认 `esp_pm_dump_locks`（诊断构建）中播完后 I²S TX/RX 状态符合预期。若实测发现 `es8311_start` 不能完整恢复某寄存器，回退方案为在 `open_mic` 复用同样思路下保留扬声器句柄缓存但每次 `open` 前按需显式补一次芯片级 `set_fs`/解静音配置（实测后定），不盲目上线。

### P0：仪器 mA 基线与 PM 锁观测设施（前置必做）

1. **仪器电流基线（用当前未开 PM 的固件测真基线，避免观测工具本身改变行为）**：
   - 板型 2.16、1000mAh 电池、固定室温与亮度、BLE 按默认 `on-demand`；电池供电路径串仪器（USB 断开仅电池供电），积分平均 ≥5 分钟/项：
     - 纯电池熄屏模式 0、模式 2（提醒做纯内存抑制防中途亮屏，同 §1.1 方法）；
     - 亮屏主页空闲、亮屏滑动列表、熄屏但模拟一次提醒后回到熄屏；
     - BLE 连接空闲窗口内、BLE 连续下载 OGG 中、录音中（亮屏与熄屏）、起录提示音播放瞬间峰值。
   - 同步记录 `VBAT`/`VSYS` 与 `pwr slog` 电压斜率做交叉对照。
2. **PM 锁诊断构建与 `pm` REPL 命令（不打开默认 PM 行为）**：
   - 新增 REPL `pm` 命令（不与现有命令重名），分两类输出：
     - `pm` / `pm status`：打印当前档位与位掩码、逻辑 FSM 状态、`s_lvgl_off_paused`、`s_mic_hw_open`、麦关断/重开/失败计数与熔断标志、当前持锁计数；当编译开启 `CONFIG_PM_ENABLE` 且 `CONFIG_PM_PROFILING` 时附 `esp_pm_dump_locks(stdout)` 输出。
     - `pm mode <0|1|2>`（纯内存不持久化，重启默认档按评审结论定，灰度期默认 0 或 1 由用户拍板）：`0` = 全关省电特性（硬回退，等价旧行为）；`1` = P1 策略（LVGL 熄屏暂停 + 熄屏麦空闲 3s 下电，不开 PM）；`2` = P1 + P2（PM/DFS/Tickless 使能）。
     - `pm mask <0x..>`：按位单独开关各子特性（bit0=LVGL 熄屏 worker 暂停，bit1=熄屏麦空闲下电，bit2=P2 允许 `S_LP_TICKLESS` 释放 `CPU_FREQ_MAX` 并允许轻睡），用于 A/B 精确归因“到底是哪一项省了多少 mA、是否哪一项引起副作用”。`pm mode 0/1/2` 只是预设掩码别名，单独设过 `pm mask` 后 `pm status` 如实显示自定义掩码。
   - 单独的 `PM_ENABLE=y + PM_PROFILING=y` 诊断固件（不改正式默认配置）：在熄屏、播提示音前、播提示音后、麦 idle close 后分别 `pm status` 抓 `esp_pm_dump_locks`，**实锤第 2.3 节“I²S TX 硬件是否真停、TX/RX `pm_lock` 是否释放”**，据此决定 §6.3 是否需要补一个 ~10 行的 BSP 接口覆盖（见该节分支 B）。

### P1：不依赖 `PM_ENABLE` 的负载收敛（2.16）

> P1 不打开 `CONFIG_PM_ENABLE`，CPU 仍固定 240MHz，只砍常开外设与熄屏 LVGL 周期唤醒。用 `pm mode 0` vs `pm mode 1`（以及 `pm mask 1` / `pm mask 2` 分项）+ 仪器 mA 实测各自贡献。

#### 6.1 后台 `rtc`/`power`/`med`/`pwr_key` 节拍：明确不改

- **结论**：P1/P2 均**不合并 `rtc`/`power`/`med` 任务、不降 `rtc` 快照 1s 周期、不把 `vTaskDelay` 改为 `vTaskDelayUntil`**；`pwr_key` 默认**保持 100ms**（不默认改 200ms）。
- 依据（全部为已核实代码事实，见 §2.4）：
  1. 1Hz 任务合并每秒只省 1~2 次上下文切换，I²C 本身占空比约 0.1%，在 240MHz 常跑背景下对平均 mA 的贡献可忽略；
  2. `clock_task` 相对 `vTaskDelay` 是刻意防 301s 级 I²C 卡死后的周期债补拍（`rtc_pcf.c:231-234`），改 `vTaskDelayUntil` 直接违背该保护设计；
  3. 把 RTC 读合并进 `power_poll_task` 会让一次 RTC 总线卡死连带停掉 DCDC 轨守护、ADC 守护和电源落盘，安全风险远大于收益；
  4. `rtc_pcf_clock_snapshot` 返回缓存原值，直接喂给 `med_service` 提醒时钟、`buzz_recorder` 文件名/起录时间与 `diag` 时间戳——降频到 60s 会直接让提醒判钟与录音文件名看到旧秒，得不偿失；
  5. `pwr_key` 100ms 下 tickless 依然能获得 ~60–90ms 连续睡眠段（跳过约 9/10 个 10ms tick，远超 30ms 入睡门槛），完全满足轻睡条件，无需牺牲 PWR 响应速度换睡眠长度。200ms 仅留作 P2 稳定后的可选 A/B 实验项（不作为默认推荐）。

#### 6.2 熄屏 LVGL worker 事件化暂停（消 20Hz `lv_timer_handler` 与 LVGL tick）

**为什么不采用“把 `msg_pump` 周期拉长到 500ms”**（推翻早期直觉方案，给出代码依据）：

- `ui_msg_post` 只 `xQueueSend` 不唤醒 worker（§2.2），而 `esp_lv_adapter_request_wake()` 在当前 `auto_sleep.enable=false`（非 PAUSE 模式）下**不会给 worker `xTaskNotifyGive`**（已核实源码分支）。
- 因此如果只把 `msg_pump` 从 50ms 改成 500ms，LVGL worker 会在 `ulTaskNotifyTake(pdTRUE, task_delay_ms)` 里睡最长 500ms 才醒一次，`PWR` 单击亮屏消息、2.5s 长按警告、松手取消 `WARN_CANCEL`、KEY3 起停、用药提醒全部会额外承受**最坏 ~500ms 投递延迟**——直接破坏用户刚验收的“亮屏很快”和按键可靠性。
- 同样，不采用适配器自带 `AUTO_SLEEP_MODE_PAUSE` 作为默认路线：它的 `auto_sleep_enter`（`esp_lv_adapter.c:446-511`）耦合了 `idle_timeout_ms` 无活动计时（不是我们的屏幕熄屏状态）、`on_enter_sleep` 回调、`display_bridge_prepare_hw_resource_for_sleep()` 显示桥硬件休眠保护以及 PM 锁释放——与 `screen_pwr` 已经调好的模式 2 `dummy_draw`+`disp_on_off`+`s_lp_fused` 原子流程重叠，容易抢面板状态。我们只用适配器公开、独立、干净的 `esp_lv_adapter_pause` / `esp_lv_adapter_resume`。

**推荐实现（只用公共 `esp_lv_adapter_pause(0)` 与 `esp_lv_adapter_resume()`，`auto_sleep` 继续关闭）**：

1. **职责与状态归属**：放在 `main/ui/screen_pwr.c`（它最清楚熄屏、面板转换、覆盖层状态），新增：
   - `static bool s_lvgl_off_paused;`（逻辑标志：worker 已因熄屏被暂停；仅用于幂等与回退判断）；
   - `static SemaphoreHandle_t s_lvgl_gate;`（短临界互斥锁，**只保护“检查能否暂停 + pause + 置标志”与“检查标志 + resume + 清标志”两段原子配对**，锁内绝不阻塞等待长 IO，也绝不反向去拿 `board_display_lock`）。
2. **暂停触发点（在 LVGL worker 上下文、且不拿 `pause(0)` 超时分支）**：
   - `msg_pump` 每次排空 `s_msg_q` 循环结束后调用 `screen_pwr_request_lvgl_pause_if_idle()`（2.16 桌面走 `desk_task.c` 的 `msg_pump`；2.06 `ui_task.c` 本阶段不接此调用，`screen_pwr` 接口对不支持板型直接 no-op 或编译隔离）。
   - 内部流程（全程持 `s_lvgl_gate` 短锁）：
     - 非阻塞试取 `s_lvgl_gate`（`xSemaphoreTake(..., 0)`，拿不到说明有 kick 正在处理，本轮直接放弃暂停，绝不拖慢 `msg_pump`）；
     - 检查纯逻辑谓词 `screen_pwr_allows_lvgl_pause()` 为真，且 **`uxQueueMessagesWaiting(s_msg_q) == 0`**（由 `desk_task.c` 暴露一个只读 `ui_msg_queue_empty()` 小助手传入或回调判断，防漏掉刚入队的消息）；
     - 调 `esp_lv_adapter_pause(0)`——因为当前就在 LVGL worker 任务内（`xTaskGetCurrentTaskHandle() == s_ctx.task`），走 `:836-844` 非阻塞分支：`s_ctx.paused=true`、停 LVGL tick `esp_timer` 并立即返回；随后置 `s_lvgl_off_paused = true`；释放 `s_lvgl_gate`。
     - 返回 `msg_pump` 后，worker 完成本轮 `lv_timer_handler`（`:1665` 解锁 LVGL mutex），下一轮循环在 `:1645` 看到 `s_ctx.paused == true` → 进入 `ulTaskNotifyTake(pdTRUE, portMAX_DELAY)` 深度等待。此后**没有任何 LVGL 定时器回调、`lv_timer_handler` 或 LVGL tick `esp_timer` 回调运行**（`off_monitor` 500ms 与 `msg_pump` 50ms 自然全部停摆，无需单独 `lv_timer_pause` 它们，也无需保存句柄）。
3. **暂停许可谓词 `screen_pwr_allows_lvgl_pause()`（纯状态，可宿主单测）**：
   - 默认返回 `s_off == true` 且**当前没有需要持续 LVGL 定时器/刷新推进的浮层或警告**（例如长按 2.5s 关机警告倒计时浮层可见期间、用药提醒交互界面、正在执行 `screen_pwr_set_on` 熄/亮转换、或显式 toast 动画要求实时刷新时返回 `false`；具体哪些 `screen_pwr`/overlay 状态算“活动浮层”，实现时从 `screen_pwr` 已有状态与现有浮层显示入口同步一个布尔位，不新建平行状态机，单测覆盖真值表）。
   - 额外保险：`pm mask` bit0 未开启时恒返回 `false`；长按警告 2.5s 入口本身经 `ui_msg` 投递，先经 kick 把 worker 唤醒再处理，不会在 `pause` 中错过。
4. **唤醒路径（三条全部覆盖，保证任何事件都唤得醒）**：
   - **路径 A — 所有 `ui_msg_post` 消息**：在 `desk_task.c`（及共用符号的 `ui_task.c` 若编译包含）的 `ui_msg_post` 在 `xQueueSend` 成功后调用 `screen_pwr_kick_lvgl()`：
     - 取 `s_lvgl_gate`（带有限超时，如 20ms；**若超时仍兜底直接调一次 `esp_lv_adapter_resume()`**，宁可多唤醒一次绝不丢唤醒）；
     - 若 `s_lvgl_off_paused` 为真：先清 `s_lvgl_off_paused = false`、再调 `esp_lv_adapter_resume()`（重启 tick timer、置 `s_ctx.paused=false`、`xTaskNotifyGive(s_ctx.task)`）；
     - 释放 `s_lvgl_gate`。
   - **路径 B — `screen_pwr_set_on(true)` 被非 `ui_msg` 路径直接调用**（如提醒直接调亮屏）：在 `screen_pwr_set_on` 开头（`board_display_lock` 前后顺序为：先调 `screen_pwr_kick_lvgl()` 确保 worker 不再 paused，再进入原有 `board_display_lock(0)` 做面板/黑层恢复——因为 `resume` 不拿 LVGL mutex，也不会死锁；恢复期间 worker 若在等 LVGL mutex 会等调用方解锁后才 `lv_timer_handler`，看到的是完整恢复后的画面）调用同一 kick，保证 `s_lvgl_off_paused` 清掉、worker 恢复跑。
   - **路径 C — 其他持有 `board_display_lock` 直接改 UI 的后台代码**：全量审计 `main/` 中 `board_display_lock(` 调用点，确认熄屏期间除 `screen_pwr` 自身外是否还有绕开 `ui_msg_post` 直接改控件并依赖定时器刷新的地方；若有，统一改走 `ui_msg_post` 或在改动前调 `screen_pwr_kick_lvgl()`。验收里用熄屏 toast/低电停录/OTA 状态/提醒各触发一轮实测无残留不刷新。
5. **关键竞态时序证明（为何不会丢消息或死锁）**：
   - **时序 1：消息先至** — `ui_msg_post` 先完成 `xQueueSend` 并拿到 gate。若 worker 尚未暂停（`s_lvgl_off_paused=false`），kick 直接返回；若 worker 随后进 pause 流程，在 gate 内复查 `uxQueueMessagesWaiting > 0` → **放弃暂停**，worker 自然在下轮处理该消息。
   - **时序 2：暂停先完成** — worker 在 gate 内复查队列已空 → 执行 `pause(0)`（此时仍在 worker 栈内，尚未退出本轮 `lv_timer_handler`）→ 置 `s_lvgl_off_paused=true` → 放 gate。随后 `ui_msg_post` 入队并拿到 gate → 看到标志 true → 清标志并 `resume()`（`s_ctx.paused=false` 且 give 一次通知）→ 放 gate。worker 回到循环后：若 `task_delay_ms` 的 `ulTaskNotifyTake` 立即消费了刚给的计数返回 → 下轮 `:1645` 见 `paused==false` 直接 `lv_timer_handler`；若已进过 `:1645` 的 `paused` 块在 `portMAX_DELAY` 阻塞 → 被通知唤醒后 `continue` 回 `:1645` 见 `paused==false` 正常跑 LVGL。**两条分支都不会漏处理队列。**
   - **时序 3：锁顺序无环** — pauser 在 worker 内本来就持有 LVGL mutex（`:1664` 外层锁），再加 `s_lvgl_gate`，锁序为 **LVGL mutex → `s_lvgl_gate`**；kicker（`ui_msg_post` 或 `screen_pwr_set_on`）**只拿 `s_lvgl_gate`、绝不拿 LVGL mutex**（`resume` 手动 pause 路径 `was_sleeping=false` 不碰 LVGL mutex，`pause(0)` worker 分支只 `esp_timer_stop` 不碰 LVGL mutex）。不存在反向锁序，无死锁。
   - `s_lvgl_off_paused` 与 `s_ctx.paused` 一致性兜底：worker 是唯一能设置 `s_ctx.paused=true` 的执行者（只在 `msg_pump` 尾调用），所有清 `s_ctx.paused` 的地方（`resume`）都伴随清 `s_lvgl_off_paused`（放在同一封装里调用，外部不直接调裸 `esp_lv_adapter_pause/resume`，防止别处破坏配对——头文件 `:268` 要求成对调用也在此满足）。

6. **P1 收益预期（诚实说明）**：本项消掉熄屏约 20Hz 的 worker 唤醒与 LVGL 定时器执行，以及 LVGL tick 周期 `esp_timer` 回调；在 CPU 仍 240MHz WFI 下单独带来的 mA 下降幅度由 P0 仪器实测，预期远小于关麦与 P2 轻睡，其主要战略价值是**消除熄屏 50ms 唤醒碎片，为 P2 tickless 扫清最大碎片化源头**，同时保持 `ui_msg` 响应速度与现在一致（消息来即唤醒，队列处理节拍仍是 50ms 内/当次 `lv_timer_handler` 立即处理——注意 worker 每次循环都会调一次 `lv_timer_handler`，`msg_pump` 到期即跑，未到期最长等剩余周期 ≤50ms，与今天完全相同，零新增延迟）。

#### 6.3 空闲麦克风下电（仅熄屏默认策略）与无损重开

**开关范围选择**：默认**只在熄屏低功耗状态（`S_LP_PREP` / `S_LP_TICKLESS`）且非 `S_BUSY` 时启用空闲关麦**（`pm mask` bit1 控制）。这样亮屏手动点“开始录音”永远面对已开麦克风，省去每次重开约 30ms 的开销（已在 2.16 实测生效），保护触控/起录手感；熄屏下用 KEY3 或后续唤醒起录时由统一 `acquire` 路径保证开麦。（P1b 已按此默认策略在 2.16 实施并通过验收；2.06 本阶段保持常开不动。）

1. **关麦条件（全部同时满足，由纯逻辑 FSM 判定，宿主可测）**：
   - `pm mask` bit1 开启且 FSM 处于熄屏非忙状态（`S_LP_PREP`/`S_LP_TICKLESS`）；
   - `buzz_recorder_state() == BUZZ_REC_STATE_IDLE`（暂停态为 `PAUSED` 不满足——`buzz_recorder.c:433-435` 暂停循环仍在读麦维持电平，绝不能关）；
   - `!beep_is_busy()`（无提示音正在播或在等锁播放，避免在共享 `i2s_data` 上触发 TX/RX pending 切换）；
   - 距上次起录活动/上次麦 open/上次录音结束进入 IDLE 已持续 **≥3s**（冷却窗口防连续起停频繁开关，也由 FSM 时间戳状态机判定）；
   - `buzz_audio_idle_close_step()` 在内部持 `s_mic_mux` 后**再次复查** `s_mic_hold_cnt == 0` 与 `mic_hw_open` 标志，再调 `esp_codec_dev_close(s_mic_handle)`（关 ES7210 模拟/ADC/时钟 + `data_if->enable(IN,false)`）并置 `s_mic_hw_open=false`；若 `close` 返回非 OK 记错误计数并保守重开恢复可用（宁可保持麦常开也不留半关状态）。
2. **重开唯一收口（消灭所有 TOCTOU 窗口）**：
   - 在 **`buzz_recorder_start`（`buzz_recorder.c:712`）参数与状态检查之后、投递 `REC_CMD_START` 之前**调用 `buzz_audio_mic_acquire_for_start()`：
     - 内部持 `s_mic_mux` → `s_mic_hold_cnt++` → 若 `!s_mic_hw_open` 执行 §PR0 的 `open_mic_hw_locked()`（含 `esp_codec_dev_close` 失败回滚、最多 3 次重试、恢复用户 `s_mic_gain_db`）→ 释放 `s_mic_mux`；
     - 若最终开麦失败：回滚 `s_mic_hold_cnt--` 并返回错误码（如 `ESP_ERR_INVALID_STATE`）给 `buzz_recorder_start` → `buzz_recorder_start` 直接返回该错误码、**不投递 `REC_CMD_START`**；上层 `ui_rec.c:212-218` 已有完整失败收尾（`rec_intent_note_started(false)`、toast“录音启动失败”、错误提示音），REPL `rec start`（`console_cmd.c:98-101`）也已处理非 OK 返回打印失败——两条调用路径都零改动获得优雅失败。
     - 成功投递 `REC_CMD_START` 并等到开工 ack 后（无论成败，只要离开 `buzz_recorder_start` 且已 `acquire` 过）调 `buzz_audio_mic_release_after_start()` 释放 `s_mic_hold_cnt`：若成功，`buzz_recorder` 采集任务在发 ack 前已置 `s_state = RECORDING`（`buzz_recorder.c:411` 先于 `:424`），此后靠 `s_state == IDLE` 条件继续阻止关麦，**不存在 `hold` 释放后到 `s_state` 变化之间的空窗**；若失败/超时且 `s_state` 仍为 IDLE，释放 hold 后由正常 3s 空闲计时决定后续，也安全。
   - **竞争互斥证明**：
     - 关麦与 `acquire` 都串行在 `s_mic_mux` 下：关麦先拿到锁 → 关完后 start 的 `acquire` 紧接着在同一锁内同步重开麦成功才返回 → start 随后才发 `REC_CMD_START` → 采集任务永远不会读到已关的麦；
     - `acquire` 先拿到锁 → `s_mic_hold_cnt` 变 1 → 之后关麦进锁看到 `s_mic_hold_cnt > 0` 直接跳过 → 直到 `s_state` 已变 `RECORDING` 后才释放 hold，关麦条件中的 `s_state==IDLE` 接棒生效。**全程无窗口。**
   - **零额外句柄变动**：全程只操作同一个 `s_mic_handle` 指针，`buzz_recorder` 静态 `s_mic`（`buzz_recorder.c:75,693`）与 REPL `gain`（`buzz_audio.c:11` `s_mic_handle`）自动继续有效，无需改 `buzz_recorder` 结构或传句柄。
3. **提示音与起录时序（利用 `beep_task` 串行点，绝不在播音中并发开麦）**：
   - 关麦状态下用户按 KEY3 起录 → `ui_rec` 发 `post_beep(1, BEEP_EVT_REC_START, token)` 进 `CUE_WAIT`：
    - `beep_task`（`ui_rec.c` 起录提示音 `req.kind == 1` 分支，`#ifdef ESP_PLATFORM` 保护）**先执行幂等预热** `buzz_audio_open_mic(&pre_mic)`（内部 `s_mic_mux` 串行确保开麦与记忆增益恢复，已开则微秒级返回），**再播放 `beep_play(BEEP_EVT_REC_START)`（若 `beep_is_enabled()`），最后发送 `CUE_DONE`**：
       - **为什么放在提示音前而不是提示音后**：① 此时扬声器尚未开（`!beep_is_busy()`），开麦不与播音 DMA 争用共享 `i2s_data`，也不触发 `check_fs_compatible` 的 `out_reconfig` TX 中途重配；② 开麦后 `set_fs` 会把共享 I²S TX 留在 enable 状态——这与开机后“麦先 open（2ch）→ 提示音后 open（1ch）”的**已验证开机序列完全一致**，保证起录提示音走今天实机已验证的通道扩展槽位分支，避免“麦关着时先播 1ch → 播完再开 2ch 麦 → 下次播音再切 1ch”的反复格式翻转；③ 紧接着 `CUE_DONE` → `buzz_recorder_start` 内 `acquire` 命中已开快路径（纯内存判断），真正起录不重复重开。
     - 若预热本身已失败返回错误，把失败状态留给随后 `buzz_recorder_start` 内的正式 `acquire` 再做一次有限重试（仍然失败才走“录音启动失败”收尾，不会无声丢录）。
   - **严禁**在另一个任务里趁 `beep_play` 还在 `esp_codec_dev_write` 时提前 `esp_codec_dev_open(mic)`——共享 `i2s_data` 的 `check_fs_compatible` 在 `out_enable=true` 且声道数不同时会临时 disable/reconfig/re-enable TX（`audio_codec_data_i2s.c:483-511`），有干扰提示音波形与 DMA 时钟的风险。预热固定在 `beep_task` 播音前串行执行则完全没有这个并发面。
   - **实测延迟结果（P1b build 637 实机确认）**：设备内精确测得的麦硬件重开（`esp_codec_dev_open`+增益恢复）典型为 **29～32ms（均值约 30.15ms）**，远小于早期日志行粗估的 110ms，预热在 `beep_play` 前完成。50 次矩阵（26 次关麦重开起录 + 24 次未关麦短间隔起录）100% 成功；用户 `rec toggle` 关麦预热路径 7/7（含提示音开关两档）成功，日志时间戳 4/4 满足 `mic ready ≤ 起录提示音 beep done ≤ recording started`，`beep done → recording started` 均值 367.5ms 不劣于 `pm mode 0` 基线均值 495.0ms（差异在 SD 空间查询/建文件正常波动内）。预热约 30ms 远小于 `rec_intent` 4s `CUE_TIMEOUT`，满足原 P95 ≤160ms 起录延迟预算门槛（留晨起主观手感确认）。
   - **静音（`beep_is_enabled()==false`）路径**：`beep_task` 在跳过的 `beep_play` 之前执行预热开麦（此时扬声器未开，无共享 I²S 冲突），加上 `buzz_recorder_start` 内 `acquire` 双保险，保证关提示音时起录同样 100% 可靠。
4. **熔断与可观测回退**：
   - 记录 `s_mic_idle_close_cnt`、`s_mic_reopen_cnt`、`s_mic_open_fail_cnt`、`s_mic_idle_close_err_cnt` 与连续 `open` 失败次数 `s_mic_consec_fail`；
   - 连续 3 次 `acquire` 开麦彻底失败（每次含内部 3 次重试）→ 置本次启动内 **`s_mic_idle_fused = true`**：后续不再自动空闲关麦（已开则保持开），`pm status` 显示熔断原因与计数，`pm mode 0` 清除策略禁用并立即尝试恢复麦 open（用户也可用 `pm` 子命令手动清除熔断重试）；绝不带病因无限重试冲击共享 I²C。
5. **I²S TX 硬件与 `pm_lock` 残留的分支处置（由 P0 实测裁决，二选一写死，不留模糊）**：
   - **分支 A（若 `esp_pm_dump_locks` 实测关麦后 I²S 相关 `NO_LIGHT_SLEEP` 锁已释放、或 RX 已停且 TX 残留对 P2 轻睡无影响）**：直接用现成 `esp_codec_dev_close/open`，不改 BSP、不加覆盖。
   - **分支 B 实机裁决与实际落地（替代早期“本地覆盖 BSP 组件”设想）**：`pm locks` 实测关麦后 TX 的 `i2s_driver` `APB_FREQ_MAX` 锁 `Active(count)=1`、`Time(%)=100%`（RX 锁已能释放到 `count=0`），确需分支 B。
     实际采用 **2.16 `board` 组件链接器 `--wrap=i2s_channel_enable`** 捕获 BSP 内部静态 TX 句柄（`board_audio_quiesce_idle_tx` 幂等 `i2s_channel_disable` 到 `READY` 释放锁，2.06 空实现），零 BSP 分叉、零 `managed_components` 手改、两板 lock 文件零改动。
     放弃本地 BSP 组件覆盖的原因：IDF 组件管理器会把本地覆盖目录以 `type: local` 加本机绝对路径写进 `dependencies.esp32_s3_touch_amoled_2_16.lock` 并把传递依赖改写进 `direct_dependencies`，导致锁文件含机器相关绝对路径、换机漂移，不可入库（已完整还原 lock）。

### P2：开启自动 PM（DFS + Tickless 自动轻睡）灰度

> **当前状态（2026-12-23）：已触发安全门禁并关闭，不在任何档位开启轻睡。**
> - 排障先后实锤两个“不睡”前置原因：① TX `APB_FREQ_MAX` 锁 100% 常持（已由 `--wrap` TX 空闲静默解决，`i2s_driver` 双锁空闲 `count` 均归 0）；② `keyd_poll` 固定 10ms `vTaskDelayUntil` 使 `xExpectedIdleTime` 恒为 1 tick（已改为空闲 GPIO 边沿中断通知 + 200ms 兜底、非收敛期才 10ms 轮询）。
> - 上述两项修复后（build 638，`keyd` 事件化首次消除了 10ms 延迟链表头），`pm autotest 35` 后约 1s CPU 首次真正进入 `esp_light_sleep_start`，**立即造成 USB Serial/JTAG 掉线且设备侧 USB 控制器无法被总线复位救回**（Mac 侧 `SET_ADDRESS` 连错 7 次后 `persistent enumeration failures`）。
> - 按既定安全门禁（轻睡唤不醒 / 串口无法恢复即关闭并回退），build 639 设 `LPM_P2_LIGHT_SLEEP_GATE_OPEN=0`：`exec_cap_mask()` 不含 bit2，`pm mode 2`、`pm mask` 均无法开启 `cfgLS`，`esp_pm_configure` 恒 `{240,240,false}`，`pm autotest` 安全拒绝。
> - **未来若重启 P2 轻睡评审的前置条件（缺一不可）**：① 为 USB Serial/JTAG 建立轻睡电源保护（评估 `CONFIG_USJ_NO_AUTO_LS_ON_CONNECTION` 或显式在 USB 主机 SOF 存在期间持 `NO_LIGHT_SLEEP` 锁，使插 USB 时只做 DFS/关屏关麦、不进入真轻睡）；② 真轻睡驻留测试必须在**拔掉 USB 的纯电池态**由用户在场配合进行（`pm autotest` 到时自动回 `mode 1` 兜底），测完插回 USB 读取 `pm idlestat` 的 `lsCalls`/`lsSumUs` 真实睡眠计数；③ 禁止在调度器未挂起/中断未屏蔽的临界区外直接调用 `esp_light_sleep_start`（build 638 临时 `pm ls_once` 实测卡死触发 `reset=4(PANIC)`，该命令已永久删除）。
>
> 以下为评审通过时的原始 P2 设计（保留存档，其中 bit2 运行路径当前已被 `cap` 门禁屏蔽）：

在 P1 数据与稳定性达标后进入 P2（独立提交）：

1. **编译配置（2.16 专用）**：
   - `CONFIG_PM_ENABLE=y` + `CONFIG_FREERTOS_USE_TICKLESS_IDLE=y`（保持 `FREERTOS_IDLE_TIME_BEFORE_SLEEP=3` 默认 30ms 起步）；
   - 保持 `auto_sleep.enable=false`（适配器 auto sleep 继续不用，LVGL 熄屏暂停走 §6.2 手动 `pause`——适配器头文件明确手动 pause 停 tick timer 正是为了让 tickless 自然进入）；
   - `CONFIG_PM_PROFILING` **只在诊断构建开启**（用于验收读 `esp_pm_dump_locks` 轻睡驻留占比与锁持有清单），正式默认配置关闭以免引入统计开销。
2. **显式运行参数与档位控制（不依赖 `CONFIG_PM_DFS_INIT_AUTO` 编译期单档）**：
   - 使用已核实运行时可重入的 `esp_pm_configure`（`esp_pm/pm_impl.c:435-539`）：
     - `pm mode 0`（或 `pm mask` 清 bit2）：调用 `esp_pm_configure({.max_freq_mhz=240, .min_freq_mhz=240, .light_sleep_enable=false})` 并 `acquire`/`release` 配对释放策略自有全部 PM 锁 → CPU 回 240MHz、关自动轻睡，**不重启**即可与 P1 前行为对比；
     - `pm mode 2`：切到 `{.max_freq_mhz=240, .min_freq_mhz=160, .light_sleep_enable=true}` 起步（160MHz 对 Octal 80MHz PSRAM 分频更保守；稳定后测 `min_freq_mhz=80` 看是否进一步省 mA 且不引起显示/PSRAM 带宽问题）。
   - 初始化时机：在 `app_main` 各外设初始化完成后（`lv_timer`、I²S、SD、BLE 已就绪）再按当前档位调用 `esp_pm_configure`，避免启动早期并发外设初始化撞上降频/轻睡。
3. **PM 锁集中管理（`lpm_policy` 模块统一持有，业务不散建无名锁）**：
   - `esp_pm_lock_create` 只在模块初始化各创建一次（`ESP_PM_CPU_FREQ_MAX`、`ESP_PM_NO_LIGHT_SLEEP`），所有业务通过引用计数 acquire/release，每条加锁路径都有超时/异常兜底释放审计（提供 `lpm` 状态查看当前持有者计数，调测时一眼看出谁没放锁导致不轻睡）。
   - 默认加锁矩阵（与 §5.1 状态表一致，全部由状态机集中决策）：
     - **亮屏（`screen_pwr_is_off() == false`）**：持 `CPU_FREQ_MAX`（保证触控/动画/页面切换恒 240MHz 与今天完全一致）；`NO_LIGHT_SLEEP` 亮屏默认**也持有**（本阶段只做熄屏省电，亮屏不引入自动轻睡对提示音/触控节拍的任何潜在影响，验收更干净）。
     - **`S_BUSY`（录音中或暂停未关会话、`buzz_ble_is_running()`/`buzz_ble_is_connected()` 窗口期、OTA `buzz_fw_busy()`、提醒/关机警告浮层活动、SD/NVS 大批写入期）**：同时持 `CPU_FREQ_MAX` + `NO_LIGHT_SLEEP`，保证 Opus 帧调度、BLE 射频时序、SD 写与 OTA 校验零变化。
     - **纯熄屏且非 `S_BUSY`（`S_LP_PREP` 稳态 / `S_LP_TICKLESS`）**：释放 `CPU_FREQ_MAX` 与 `NO_LIGHT_SLEEP`，允许 DFS 降到 `min_freq_mhz` 并由 tickless 自动轻睡。BLE 在默认 `on-demand` 下空闲窗口结束后会关闭射频（`buzz_ble_is_running()==false`），不会一直挂锁挡住轻睡；若用户配置了常开 BLE，连接空闲期是否允许轻睡作为 `pm` 独立子开关验证后再定（默认保守：BLE running/connected 时仍持锁，靠熄屏麦下电+DFS 之外的场景或断开窗口省电，如实写入 `pm status` 说明锁原因）。
4. **DFS 与 PSRAM/外设兼容实测（进入默认档前必过）**：
   - 重点测熄屏中按 PWR 唤醒首帧、提醒亮屏首帧、`msg_pump` 唤醒后立即 `dummy_draw` 切换与面板 `0x28/0x29` 命令、`fsync`/SD 读、`diag export` 串口高速输出并发下：无花屏/白屏、无 `i2c` 异常飙升、无 PSRAM 访问异常。
   - 若 80MHz `min_freq_mhz` 有任何抖动或花屏迹象，退回 `min_freq_mhz=160`（轻睡段 CPU 仍停转，主要靠 light sleep 收益）。
5. **唤醒后共享 I²C 稳健性**：
   - 轻睡唤醒由 FreeRTOS tickless 在 ISR 后恢复调度，业务任务自己跑下一轮循环；**不引入“每次醒来全系统立刻扫一遍 I²C”的新洪峰**（各 1s/100ms 周期任务保持原节奏，只是相位随睡眠自然错开）。
   - 沿用并信任已验证的 `read_regs` 20ms 退避 + `0x03` 探活重试与 DCDC 轨守护二次确认修复（轨守护在轻睡下仍每 10s 跑一次，压测确认 `0x80..0x85` 始终 `0F0012284664`）。
6. **TWDT / IDLE 看门狗核查**：
   - 开启自动轻睡后连续跑 24h 长稳，核对 `task_wdt` 告警日志（当前固件此前在个别场景见过 IDLE1 告警）相对 `pm mode 0` 基线**不增加**，且无任何喂狗超时复位（`diag history` 非预期 reset 为 0）。

### P3：后续可选专项（本方案只记录方向，P2 稳定后再单独立项评审）

- **PWR 轮询周期放宽到 150/200ms 的 A/B**：仅在 100ms 档仪器 mA 显示按键唤醒占熄屏功耗大头、且 200ms 档 PWR 单击 P95 反馈仍满足 ≤250ms 不劣化时才考虑；默认不做。
- **触控 `TP_INT(GPIO11)` / KEY3 `GPIO18` 硬件电平唤醒源研究**：先实机示波器/逻辑分析仪测熄屏 indev 停用后 `TP_INT` 是否仍输出有效脉冲（不假定），再评估能否缩短 tickless 下按键唤醒路径；`AXP_IRQ` 未接 GPIO 属硬件约束，纯软件无法绕开（未来硬件改版才考虑飞线/改板到空闲 RTC GPIO）。
- **亮屏麦空闲下电 / 亮屏 `NO_LIGHT_SLEEP` 放开**：在熄屏策略完全稳定后作为独立子开关逐项 A/B，不混入第二阶段默认范围。
- **2.06 参考移植**：2.06 是 `esp_lvgl_port` 架构（不是 `esp_lv_adapter`），LVGL 任务与 tick 机制不同，且按键/PMIC/功放接线可能有差异，届时单独核实代码后适配，不照搬 2.16 的 LVGL pause 接口。

---

## 7. 关键风险与缓解措施

| 风险 | 代码/硬件依据 | 后果 | 缓解设计 | 快速回退 |
|---|---|---|---|---|
| 关麦重开后 `es7210` 偶发 NACK 再触发 assert panic | BSP `BSP_NULL_CHECK` 受 `CONFIG_BSP_ERROR_CHECK` 控制 | 重启、`reset=4` | PR0 先落 `CONFIG_BSP_ERROR_CHECK=n`（麦克风与扬声器两路都覆盖）+ `buzz_audio` 失败 `close` 回滚限次重试 + 连续失败熔断保持麦常开 | 熔断自动禁关麦；或 `pm mask` 清 bit1 |
| 扬声器句柄复用后提示音变哑/变调/音量变小 | 跳过每次 `es8311_open` 只走 `open`/`close` | 提示音听感退化 | 单测状态配对 + 实机全事件/全音量档对比试听与测量，确认 `es8311_start` 完整恢复；若有缺项显式补齐配置 | 独立 commit 可单独 revert 扬声器句柄复用（不影响麦侧修复） |
| `ui_msg_post` 与 worker pause 竞态丢唤醒致熄屏消息不处理 | `s_ctx.paused` 切换与 `xQueueSend` 跨任务 | 按键/提醒/警告延迟甚至卡到下次事件 | gate 短互斥锁内配对“复查队列空→`pause(0)`→置标志”与“清标志→`resume`”；kicker 取锁超时仍兜底 `resume`；三条唤醒路径全覆盖（`ui_msg_post`、`screen_pwr_set_on(true)`、审计直改 UI 调用点）；200 次随机压力循环验证 | `pm mode 0` 或 `pm mask` 清 bit0（下一次 `ui_msg`/`kick` 即恢复常驻 worker） |
| 浮层/倒计时期间误暂停 LVGL 导致画面不更新 | 警告/toast 依赖 LVGL timer 刷新 | 2.5s 警告倒计时卡住等视觉异常 | `screen_pwr_allows_lvgl_pause()` 明确排除活动警告/浮层/转换中状态（纯逻辑单测覆盖真值表）；`pm mask` bit0 可独立关 | 清 bit0 |
| 关麦与起录竞争导致采集读失败中止 | `esp_codec_dev_read` 在 `input_opened=false` 时失败 | 起录失败或首段丢音频 | `s_mic_mux` + `s_mic_hold_cnt` + `buzz_recorder_start` 投递 `REC_CMD_START` 前 `acquire`；`hold` 释放晚于 `s_state=RECORDING` 生效（`buzz_recorder.c:411` 先于 `:424`） | 清 bit1 立即恢复麦常开 |
| 提示音播放中开麦触发共享 I²S 槽位重配爆音 | `check_fs_compatible` `out_reconfig` 分支 | 提示音破音/时钟扰动 | 预热固定在 `beep_task` 播音前（扬声器未开、`!beep_is_busy()`）串行执行；正式开麦在 `buzz_recorder_start` 内（提示音已完成） | 清 bit1 |
| 用户自定义麦克风增益被重开覆盖 | `buzz_audio.c` 原默认 33dB 硬编码路径 | 重开后录音电平变小/失真 | 缓存 `s_mic_gain_db`（`buzz_audio_set_in_gain` 同步更新），重开恢复 `s_mic_gain_db` 而非写死常量；测试设置非默认增益后触发关麦重开验证 `gain`/`reclvl` 一致 | — |
| 关麦后 I²S TX 因 pending 逻辑未真停，轻睡被 `pm_lock` 挡住 | `bsp_audio_init` 初始 enable TX、`out_disable_pending` 初值 false | P1 省了模拟电但 P2 睡不下去 | `pm locks` 实测裁决分支 B；已用 `board` 级 `--wrap=i2s_channel_enable` 捕获 TX 句柄并在关麦空闲时幂等 `i2s_channel_disable` 释放 TX `APB_FREQ_MAX` 锁（实测锁 `count` 归 0） | `pm mode 1` 只用 P1；bit2 轻睡现由 `LPM_P2_LIGHT_SLEEP_GATE_OPEN=0` 全局关闭 |
| 轻睡后 USB Serial/JTAG 掉线且设备侧 EP0 不可自恢复 | USB Serial/JTAG 外设未持有 `NO_LIGHT_SLEEP` 锁（`USJ_NO_AUTO_LS_ON_CONNECTION=n`）且驱动无轻睡恢复 | `mode 2` 真轻睡首拍主机断链，Mac `SET_ADDRESS` 连续失败后放弃端口，串口与 esptool 均失联 | **已触发安全门禁**：`exec_cap_mask()` 关闭 bit2，全档位 `cfgLS=0` | 需一次物理 SoC 复位恢复 USB；后续重启 P2 前须先做 USJ 轻睡保护并只在拔线纯电池态灰度 |
| DFS 降频与 Octal PSRAM / 面板时序冲突 | PSRAM 80MHz、显示/SD 并发 | 花屏、卡顿、异常重启 | 亮屏恒持 `CPU_FREQ_MAX`；`min_freq_mhz` 先 160 后 80 分档测；`pm mode 2` 只做灰度可选档 | `pm mode 0` 运行时 `esp_pm_configure` 回 `{240,240,false}` 无需重启 |
| 轻睡与 BLE/录音/OTA 时序冲突 | tickless/DFS 影响 tick 与射频调度 | 断连、丢帧、CRC 错、OTA 失败 | `S_BUSY`（录音/暂停/BLE 窗口/OTA/提醒）持双锁禁轻睡锁 240MHz；验收覆盖 BLE 吞吐与 CRC、50 次起停、OTA 回归 | `pm mode 0` |
| 长稳内存泄漏或 TWDT 告警 | 句柄复用缺陷或 PM 与 IDLE 交互 | 长期可用性下降 | PR0 先修每次提示音 ≥4 对象泄漏；验收要求连续 200 次提示音 + 50 次起停后 `heap`/`internalMin` 无阶梯下降；24h TWDT 告警不高于基线 | 定位回退对应子项 |

---

## 8. 测量口径、验收矩阵与通过门槛

### 8.1 双轨测量口径

1. **主口径（判定省电率）**：电池供电回路串联功耗仪/电流表积分平均电流（mA），每项 ≥5 分钟稳态积分，固定室温、电池与屏幕亮度；报告绝对 mA 与相对基线百分比。
2. **辅助口径（长期可复现与现场证据）**：`pwr slog` 1Hz TF 卡 CSV（每秒 `fsync`），要求 `scr_off` 全程熄屏、`medmute` 抑制生效（测试态）、记录纯电池放电态 `st2` 与斜率；串口在拔线前关闭、测完插回再开，保证纯电池段零串口干扰；`diag history` 核对整段无 `reset=4(PANIC)`、无意外 `POWERON`。

### 8.2 验收矩阵（2.16）

| 场景 | 对比配置 | 指标 | 通过门槛 |
|---|---|---|---|
| PR0 冷启动/重启稳定性 | PR0 固件连续刷机后复位、断电重启累计 ≥50 次 | `diag history`、`es7210`/`es8311` 错误日志 | 无 `es7210`/`es8311` init assert panic（`reset=4` 为 0）；若注入瞬时 I²C 写失败测试桩（宿主单测模拟）验证返回 `NULL`/重试成功不 abort |
| PR0 提示音内存与听感 | 连续触发 200 次提示音（覆盖全部事件与音量档），`pm mode 0` | `heap` 最小内部内存（`internalMin`）与 `MALLOC_CAP_INTERNAL` 剩余、听感/录音参考电平 | 第 20 次到第 200 次之间 `internalMin` **无阶梯下降**（相比基线每次提示音稳定掉内存明显改善为 0 泄漏）；音量/音调/包络与旧版一致，PA 播完关闭 |
| `esp_pm_configure` 与 `pm mode` 运行时回退 | P2 构建下循环 `pm mode 0` ↔ `pm mode 2` 切换 50 次 | 返回码、CPU 频率日志、`pm` 锁计数、触控响应 | 全部 `ESP_OK`；切回 0 后无残留自有 PM 锁、CPU 稳定 240MHz、不轻睡，触控与提示音正常 |
| 纯电池熄屏模式 2（核心场景） | `pm mode 0`（基线）vs `pm mask 1`（仅 LVGL 暂停）vs `pm mask 2`（仅麦下电）vs `pm mode 1`（P1）vs `pm mode 2`（P1+P2） | 仪器平均电流 mA、`pwr slog` VBAT/VSYS 曲线、P2 轻睡驻留占比（诊断构建） | 各分项贡献有清晰实测表；`pm mode 2` 平均电流达到 §4.1 经 P0 校准后的目标（挑战目标 ≤ 基线 50%） |
| 纯电池熄屏模式 0 | 同上 | 仪器平均电流 mA | 与模式 2 并列报告，确认负载收敛后模式 0/2 差异 |
| 亮屏体验 | `pm mode 0` vs `pm mode 1` vs `pm mode 2` | 平均电流、触控跟手、页面切换、帧间隔 | 亮屏恒 240MHz（`CPU_FREQ_MAX` 生效）；触控主观与基线一致、无掉帧卡顿 |
| 熄屏 `ui_msg` 与 LVGL 唤醒延迟 | `pm mode 0` vs `pm mode 1`（bit0 开） | `ui_msg_post` 投递到 `msg_pump` 处理耗时打点（测试版日志采样 N≥200） | 唤醒后处理延迟分布与基线一致（P95 增量 ≤ **20ms**，无 >100ms 长尾积压） |
| PWR 按键全行为 | `pm mode 0` vs `pm mode 1` vs `pm mode 2` | 单击熄/亮延迟、2.5s 警告弹出时刻、松手 `WARN_CANCEL` 取消、6s 硬断电、`pwroff_exp` | 单击反馈不劣于基线且 P95 ≤ **250ms**；2.5s 警告偏差 ≤±100ms（相对 100ms 轮询量化误差内）；松手取消 100% 成功；6s 硬断电正常且再次开机 `pwr_inc` 不被覆盖（`pwroff_exp` 语义保持） |
| 唤醒与 I²C/轨健康 | `pm mode 2` 下脚本/人工 200 次熄屏→唤醒→点击/按键循环 | `I2C_DIAG`、`pwr rails`、DCDC `0x80..0x85`、错误日志 | `0x80..0x85` 保持 `0F0012284664`（漂移若发生被轨守护恢复且记录来源）；无持续 I²C 失败风暴；0 panic、0 非预期复位 |
| 音频间歇关开与起停 | `pm mode 1`（及 P2 后 `pm mode 2`）下各覆盖 50 次起停，含 >3s 空闲关麦后重开与 <3s 短间隔不关麦快起停，覆盖提示音开启与 `beep` 关闭两档，以及用户 `rec toggle` 提示音路径 | 起停成功率、麦状态日志、文件完整性、用户设定增益保持、预热与提示音/起录顺序、设备内重开耗时 | **50/50 起停成功**（P1b 实测 GA/GB 两组 25/25 全过），0 panic；非默认增益重开保持用户值；预热在起录提示音前完成（实测 `mic ready` 早于 `beep done`）；麦重开典型 ~30ms；文件完整可解码；结束后麦按策略在熄屏冷却后关闭、亮屏恢复打开（P2 阶段需按此表对 `pm mode 2` 补测） |
| 熔断验证 | 测试桩注入 `es7210` 持续写失败 | `pm status` 熔断标志、`s_mic_hold_cnt` 平衡 | 连续 3 次 acquire 全败后自动熔断停关麦、无死循环重试刷爆 I²C 总线、`s_mic_hold_cnt` 归零无泄漏 |
| BLE 同步与 OTA 回归 | `pm mode 0` vs `pm mode 2`（其中 `pm mode 2` 验证 BLE 窗口持 `NO_LIGHT_SLEEP` 生效） | 下载吞吐（对照当前 ~55～60KB/s）、CRC、OTA 验签流程 | BLE 活跃期不轻睡，吞吐下降 ≤10%、CRC 全对；OTA 流程正常 |
| 用药提醒准点 | `pm mode 1` / `pm mode 2` 下覆盖 ≥2 个提醒时段（测试态**关闭** `medmute` 让提醒真实触发亮屏） | 提醒弹出与提示音时刻偏差、点击打卡响应、提醒后再次熄屏能重新进入低功耗 | 准点偏差 ≤5s；提醒弹窗按钮响应正常；提醒处理完熄屏后 worker 能再次安全 `pause`、麦能再次 idle close |
| 24h 长稳 | `pm mode 2` 连续 24h 混合待机/定时提醒/周期按键唤醒 | `diag history`、`task_wdt` 告警数、`heap` `internalMin`、轨守护漂移计数 | 非预期 `PANIC`/`WDT` 复位为 0；TWDT 告警次数相对 `pm mode 0` 基线不增加；`internalMin` 无持续阶梯下降；`pwr_inc` 无误覆盖 |

---

## 9. 需要你拍板的评审决策项（附推荐项）

1. **总体路线与推进顺序（推荐 A）**：
   - **A（推荐）**：先落 **PR0 稳定性加固**（`CONFIG_BSP_ERROR_CHECK=n` + 麦/扬声器句柄单例与失败回滚，独立验收提交，本身就修 panic 隐患与内存泄漏）→ 再 **P0 仪器 mA 基线 + `pm` 命令** → **P1**（LVGL 熄屏暂停 + 熄屏麦空闲下电）→ 达标后再 **P2**（`PM_ENABLE`+DFS+Tickless，`pm mode 0` 随时无重启回退）；
   - B：只做 PR0 + P1（不开 `PM_ENABLE`），先看这两项能省多少 mA，再决定要不要做 P2（更保守，但若 P1 单独达不到 50% 目标需接受停在中途）；
   - C：跳过 P1 直接开 `PM_ENABLE` 自动 DFS/Tickless（不推荐：50ms `msg_pump` 与麦 I²S 锁仍在，睡眠碎片化且难归因）。
2. **BSP 去硬断言方式（推荐 `CONFIG_BSP_ERROR_CHECK=n` 配置方案，不分叉组件）**：
   - 推荐：仅 2.16 设 `CONFIG_BSP_ERROR_CHECK=n`（官方宏自带非断言分支，同时保护 ES7210 与 ES8311 初始化），外层 `buzz_audio`/`beep_play` 做好 `NULL`/错误码处理、失败 `close` 回滚与限次重试；
   - 备选：若后续发现非音频的 BSP 调用路径在 `n` 下返回 `NULL` 处理不当，再缩小为仅本地覆盖 BSP 音频两个 `init` 函数（当前已核实裸 `assert` 均不在 I²C NACK 路径上，预期不需要）。
3. **空闲麦克风下电默认范围（推荐“仅熄屏空闲关麦”）**：
   - **推荐**：默认只在熄屏非忙且连续空闲 ≥3s 时关麦，亮屏保持麦常开（起录零重开开销，手感完全不变）；KEY3 熄屏起录与 REPL `rec start` 统一走 `buzz_recorder_start` 内 `acquire` 保证重开；
   - 备选：亮屏空闲 ≥3s 也关麦（多省一点亮屏空闲电流，但亮屏点“开始录音”也要经历重开路径，首版不建议）。
4. **`pwr_key` 轮询周期（推荐维持 100ms 不变）**：
   - **推荐**：维持 100ms，保住 PWR 手感；100ms 周期已足够 tickless 获得 ~60–90ms 连续睡眠段；
   - 备选：P2 稳定后单独做 150/200ms A/B 实验，不默认改。
5. **亮屏与 `S_BUSY` 的 PM 锁策略（推荐严格锁 240MHz + `NO_LIGHT_SLEEP`）**：
   - **推荐**：亮屏与所有业务忙态（录音/暂停、BLE 窗口运行或连接、OTA、提醒与警告浮层）持双锁禁轻睡；本阶段省电只聚焦“纯熄屏空闲稳态”，行为最可控、风险最小；
   - 备选：后续允许“BLE 仅连接空闲但无传输”时放轻睡，需单独立项实测吞吐与唤醒延迟。
6. **灰度默认档位（推荐刷给用户的验证固件默认 `pm mode 1`，`pm mode 2` 手动切）**：
   - **推荐**：P1 验证版固件默认 `pm mode 1`（方便你直接体验熄屏唤醒与按键手感，发现异常可用 REPL `pm mode 0` 一键退回旧行为）；P2 验证版在实机矩阵全过后才把默认档切到 `2`（或按你指示默认仍 `1`，手动/后续版本再放开 `2`）；
   - 备选：所有验证固件默认 `pm mode 0`，完全靠手动 REPL 切换测试（最保守，但纯电池拔线后无法通过串口改档，需要用按钮/定时切换测试桩，实操不便——这也是建议默认开被测档、保留命令行回退的现实原因）。

---

## 10. 建议实施顺序与提交切分（确认方案后执行）

每一步独立实现、跑对应测试与实机验收，**单独提交、互不混杂**，且只有在你明确指示后才 commit：

1. **提交 1（PR0 稳定性加固，与省电策略无关）**：
   - 2.16 `CONFIG_BSP_ERROR_CHECK=n`（含 `sdkconfig.defaults` 与构建缓存同步核对）；
   - `buzz_audio` 麦克风实例单例化、`s_mic_mux`、`s_mic_gain_db` 记忆、`open` 失败 `close` 回滚与 3 次限次重试；`buzz_audio_open_mic` 幂等化；
   - `beep_play` 扬声器实例单例化、`s_spk_mux` 串行化、`s_players_active`/`beep_is_busy()` 原子计数、`open`/写失败 `close` 清理与统一出口配对；
   - 宿主可测的状态/重试逻辑抽纯函数进 `test_host`（或故障注入桩测试）；实机跑 §8.2 PR0 冷启动与 200 次提示音泄漏/听感矩阵。版本号 `FW_BUILD` 递增并记入 `TESTING.md`。
2. **提交 2（P0 观测与策略骨架，不改默认功耗行为）**：
   - `lpm_policy` 纯逻辑状态机与位掩码配置（含 §6.2 `screen_pwr_allows_lvgl_pause` 纯状态真值表与 §6.3 关麦条件/冷却/熔断迁移，全部进 `test_host`）；
   - REPL `pm` / `pm mode` / `pm mask` 命令（`pm mode 0` 硬回退路径含 `esp_pm_configure` 与锁释放；`CONFIG_PM_ENABLE`/`PM_PROFILING` 用 `#if` 隔离，默认 `sdkconfig` 仍不开 PM）；
   - 你配合做 P0 仪器电流基线测量（或先用 `pwr slog` 做粗筛、仪器到位后补精确 mA）。
3. **提交 3（P1a：熄屏 LVGL worker 事件化暂停）**：
   - `screen_pwr` 实现 `s_lvgl_off_paused` + `s_lvgl_gate` + `kick`/`maybe_pause`/`set_on` 入口集成，`desk_task` `ui_msg_post` 与 `msg_pump` 接入，`ui_msg_queue_empty()` 查询与直改 UI 调用点审计；
   - 先单独用 `pm mask 1` vs `pm mode 0` 验收唤醒延迟、PWR 全行为、警告/toast/提醒/低电场景与熄屏电流贡献，通过后再动麦。
4. **提交 4（P1b：熄屏空闲麦下电与重开）**：
   - `buzz_audio` 实现 `mic_acquire_for_start`/`release_after_start`/`idle_close_step` 与熔断计数；`buzz_recorder_start` 接入 `acquire/release`；`beep_task` 在起录提示音播放前串行预热（静音档同点预热）；`pm status` 补麦统计；
   - 用 `pm mask 2` / `pm mode 1` vs `pm mode 0` 跑 50 次起停矩阵、增益保持、提示音两档、熔断注入与仪器 mA 分项测量。P1 全过后更新 `FIRMWARE.md`、`TESTING.md`。
5. **提交 5（P2：`PM_ENABLE` + 显式 `esp_pm_configure` + Tickless 灰度）**：
   - 2.16 开 `PM_ENABLE`/`TICKLESS_IDLE`（`PM_PROFILING` 仅诊断构建）；接入集中 PM 锁管理、`S_LP_TICKLESS` 与 `pm mode 0/1/2` 运行时 `esp_pm_configure` 切换；
   - 先用 P0 的 `esp_pm_dump_locks` 确认关麦后 I²S TX/RX 锁释放情况（若需分支 B 的 BSP 最小接口覆盖，独立先落一个小提交并附差异说明与上游 PR 说明），再跑 §8.2 P2 全矩阵与 24h 长稳；
   - 按验收结果决定是否把默认档切到 `2`；更新 `FIRMWARE.md`、`TESTING.md`，并在根 `AGENTS.md` 的当前状态/电源说明里如实登记“2.16 熄屏待机收敛能力与边界（2.06 未跟随）”（注意不违反根 `AGENTS.md` “不做产品级低功耗”原则，明确限定为桌面摆件熄屏待机软件收敛）。
