# Beecord 2.16 桌面宿主仿真器（firmware/sim/）

在 macOS 上以 **真实固件 C 页面**（`main/ui/desktop/`）+ **真实字体**（`main/ui/fonts/`）+
**真实 LVGL 9.6 软件渲染**运行 2.16 桌面 UI，用于无硬件条件下的页面实现、场景验收与
截图自检。**仿真结果不代表 2.16 实机已支持**；硬件边界见文末。

## 构建与运行

```bash
cd firmware/sim
make                 # 构建 ../../build/sim-2.16/ui_sim（clang，SDL2 经 pkg-config）
make scenes          # 无头渲染全部 29 个已确认场景 → ../../build/sim-2.16/shots/*.bmp/.png
make run             # 交互模式（480×480 SDL 窗口）
```

依赖：macOS + clang + SDL2（`pkg-config sdl2`，已验证 2.32.70）+ LVGL 9.6 源码
（`firmware/managed_components/lvgl__lvgl`，随固件依赖锁就位，不单独下载）。

## 两种模式

**交互模式**：`./ui_sim [--scene NAME]` 打开 480×480 SDL 窗口，鼠标=触摸，
键盘映射（`--help` 同述）：

| 键 | 语义 |
|---|---|
| `1` / `2` / `3` | 候选录音键 KEY3：单击开始/停止 · 双击暂停/继续 · 长按标记 |
| `4` / `5` / `6` | PWR：单击熄/亮屏 · 双击回桌面 · 长按关机警告 |
| `7` | BOOT（保留，桌面不分配业务） |
| `c` / `s` | Mac 环境模拟：连接/断开 · 发起同步（对齐原型评审面板） |
| `[` / `]` / `r` | 切换场景 / 重载场景 |

**无头模式**：`./ui_sim --scene NAME --shot OUT.bmp [--frames-ms N] [--key KEY]`。
虚拟时钟逐 50ms 推进（定时器/动画相位确定），渲染真实 LVGL 帧缓冲并导出
480×480 RGB565 BMP（与固件 `ui_snapshot` 同一 RGB565→RGB888 换算）。
`--key` 在场景装配后投递一次语义键（`key3-click/double/long`、`pwr-click/double/long`、
`boot-click`），走与实机 keyd 相同的 `UI_MSG_SRC_KEY` 入口，可端到端验证
"KEY3 单击开录 → 会话页 → 再击直接停止 → 文件入列"的真实控制流。

`make scenes` 渲染全部 29 场景（场景名与原型 `?scene=` 参数一致，
`--list-scenes` 列出），BMP 经 `sips` 转 PNG 供逐张读图自检。

## 操作流回归（真实操作驱动，非静态装配）

经 `--act ms:code:value` 在虚拟时刻投递 `UI_MSG_SRC_DEBUG`（与 REPL/调试同一
消息泵路径：code 3=设置行点击、4=格式化确认/取消），驱动真实页面事件链；
`--expect-storage/--expect-files/--expect-overlay` 在结束时刻断言设备模型公开
快照与 layer_top 可观测确认层（不改产品接口），失配退出码 1。
`--format-fail` 使假后端下次格式化失败；`--format-instant` 使其即时完成
（FORMATTING 与终态落在同一渲染泵周期，覆盖"泵错过 FORMATTING 窗口"路径）。

```bash
B=../../build/sim-2.16/ui_sim
# 手动格式化·正常完成：设置行点击 → 手动确认 → 确认 → 1.5s 完成 → 模型 MOUNTED + 确认层关闭
$B --scene settings --act 200:3:4 --act 400:4:1 --frames-ms 3000 \
   --expect-storage mounted --expect-files 0 --expect-overlay closed --shot flows/manual-format-ok.bmp
# 手动格式化·即时完成（泵错过 FORMATTING 窗口，2026-12-09 复审缺陷路径）
$B --scene settings --format-instant --act 200:3:4 --act 400:4:1 --frames-ms 1500 \
   --expect-storage mounted --expect-files 0 --expect-overlay closed --shot flows/manual-format-ok-instant.bmp
# 手动格式化·失败：即时失败 → FORMAT_FAILED + 失败页（取消/重试）
$B --scene settings --format-fail --format-instant --act 200:3:4 --act 400:4:1 --frames-ms 1500 \
   --expect-storage format_failed --expect-overlay open --shot flows/manual-format-fail.bmp
# 失败后取消：→ 确认层关闭 + 候选态（不再自动弹出）
$B --scene settings --format-fail --format-instant --act 200:3:4 --act 400:4:1 --act 800:4:0 \
   --frames-ms 1500 --expect-storage candidate --expect-overlay closed --shot flows/manual-format-fail-cancel.bmp
```

2026-12-09 复审缺陷（MODE_MANUAL 未收敛终态）反证：以上第 2 条在修复前代码上
退出码 1（确认层卡在开），修复后退出码 0。

## 架构

```
sim_main.c       入口/CLI/无头虚拟时钟主循环
sim_display.c    无头帧缓冲显示 + SDL 窗口显示（同一 LVGL 渲染路径）+ BMP 导出
sim_backend.c    假后端：RTC/电量/存储/录音/BLE/文件列表状态 + 固件服务 API 替身
                 （buzz_cmds/buzz_recorder/rtc_pcf/buzz_sdcard/beep/buzz_ble），
                 语义镜像真实服务层（BLE 窗口倒计时、设置循环、格式化状态机
                 复用真实 device_format_transition、录音会话事件、传输进度）
sim_scene.c      29 个已确认场景装配（对齐 prototype/desktop-2.16.html applyScene）
sim_keys.c       SDL 键盘 → 语义键消息（交互模式）
sim_board.c      board.h 宿主实现（递归显示锁）+ touch_indev/ui_snapshot/keyd_gpio/
                 desk_console 桩
sim_freertos.c   FreeRTOS 队列/任务宿主实现（pthread），ui_rec 控制任务真实运行
stubs/           esp_*/freertos/board 头文件桩
lv_conf.h        LVGL 配置（RGB565、CLIB malloc、Montserrat 16/20 图标字形、SDL 软渲染）
```

页面代码（`main/ui/desktop/`）不感知仿真：状态全部经 `device_model` 快照 +
`rtc_pcf_clock_snapshot` + `buzz_recorder_*` 读取，由假后端注入；不触碰真实录音库、
TF 卡，也不把业务协议复制进模拟器。

## 场景覆盖（29 个已确认核心场景）

桌面 6（home/home-unset/home-recording/home-low/home-no-card/home-recovered）、
录音 4（rec/rec-paused/rec-stop/rec-error）、列表 4（list/list-empty/list-long/
list-no-card）、同步 6（sync-off/sync-window/sync-connected/sync-download/sync-wait/
sync-error）、设置与系统 9（settings/about/settings-no-card/storage-format-confirm/
storage-format-busy/format-confirm/formatting/format-failed/power-warning）。

每个场景渲染时长按确定性设定（电平历史带 28 轮询=6000ms、REC 脉冲相位 1200ms
整倍数、格式化不确定进度 600ms、关机警告 800ms），逐张读图检查清晰度、乱码、
截断、溢出与原型一致性。

## 不能验证的硬件项（仿真边界）

- 显示/触控/按键的电气行为：CO5300 面板、CST9220 触控、KEY3/PWR/BOOT 的 GPIO
  电平、消抖与长按阈值（KEY3 仅为语义候选，GPIO 绑定待到货验证）。
- 真实音频链路：ES7210 采集、Opus 编码、电平 RMS 真实来源（仿真电平为确定性序列）。
- TF 卡挂载/读写/格式化实速与失败模式（仿真格式化为 1.5s 定时成功；真实
  `buzz_sdcard_format` 调用链——已挂载卡经 `esp_vfs_fat_sdcard_format` 卸载+mkfs+重挂
  并复核挂载态——由 `test_host/test_buzz_sdcard_format` 宿主覆盖，实卡格式化待到货验收）。
- BLE 射频、NimBLE 协议栈、真实 Mac 连接与 BuzzLink 传输（仿真为状态机镜像）。
- AXP2101 电量/充电、PCF85063 RTC 精度与异常、功耗与熄屏电流。
- LVGL 实机刷新路径（esp_lv_adapter/QSPI 时序、圆角裁切、安全区实测）。
- 2.06 手表页面不在本仿真器范围（其基线由 test_host 与实机回归保障）。
