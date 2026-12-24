# Beecord 宿主仿真器（firmware/sim/）

在 macOS 上以 **真实固件 C 页面** + **真实字体**（`main/ui/fonts/`）+ **真实 LVGL 9.6
软件渲染**运行设备 UI，用于无硬件条件下的页面实现、场景验收与截图自检。
**仿真结果不代表实机已支持**；硬件边界见文末。

按板型二选一构建（`BOARD` 变量）：

| BOARD | 板型 | 页面 | 分辨率 | 输出目录 |
|---|---|---|---|---|
| `desk`（默认） | 2.16 桌面 | `main/ui/desktop/`（90 个场景，含 30 个核心场景、外观主题场景、用药与小组件贴纸卡场景、通用多卡列表场景与 16 个汉诺塔／入口场景） | 480×480 | `build/sim-2.16/` |
| `watch` | 2.06 手表 | `main/ui/`（scr_*/ui_task，录音页等） | 410×502 | `build/sim-2.06/` |

## 构建与运行

```bash
cd firmware/sim
make                 # 构建 ../../build/sim-2.16/ui_sim（clang，SDL2 经 pkg-config）
make scenes          # 无头渲染全部 90 个场景（含用药、小组件贴纸卡、多卡与汉诺塔场景）→ ../../build/sim-2.16/shots/*.bmp/.png
make flows           # 2.16 五导航、列表、格式化、外观主题与用药操作流回归（真实事件路径 + 断言）
make themes          # 暖瓷／石墨各渲染全部 90 个场景 → build/sim-2.16/shots/{porcelain,graphite}/
make run             # 交互模式（480×480 SDL 窗口）

make BOARD=watch            # 构建 ../../build/sim-2.06/ui_sim（410×502）
make BOARD=watch scenes     # 无头渲染 2.06 全部场景（home/rec 各状态）→ sim-2.06/shots/
make BOARD=watch flows      # 2.06 按键/触屏操作流回归（真实事件路径 + 断言）
make BOARD=watch run        # 交互模式（410×502 SDL 窗口）
```

依赖：macOS + clang + SDL2（`pkg-config sdl2`，已验证 2.32.70）+ LVGL 9.6 源码
（`firmware/managed_components/lvgl__lvgl`，随固件依赖锁就位，不单独下载）。

## 两种模式

**交互模式**：`./ui_sim [--scene NAME]` 打开 SDL 窗口，鼠标=触摸，
键盘映射（`--help` 同述）：

| 键 | 语义 |
|---|---|
| `1` / `2` / `3` | 录音键（2.16=KEY3 候选 / 2.06=BOOT 功能键）：单击开始/停止 · 双击暂停/继续 · 长按标记 |
| `4` / `5` / `6` | PWR：单击熄/亮屏 · 双击回桌面 · 长按关机警告 |
| `7` | BOOT（2.16 保留不分配业务；2.06 同 `1`） |
| `c` / `s` | Mac 环境模拟：连接/断开 · 发起同步（对齐原型评审面板） |
| `[` / `]` / `r` | 切换场景 / 重载场景 |

**无头模式**：`./ui_sim --scene NAME --shot OUT.bmp [--frames-ms N] [--key KEY]`。
虚拟时钟逐 50ms 推进（定时器/动画相位确定），渲染真实 LVGL 帧缓冲并导出
RGB565 BMP（与固件 `ui_snapshot` 同一 RGB565→RGB888 换算）。
`--key` 在场景装配后投递一次语义键（`key3-click/double/long`、`boot-click/double/long`、
`pwr-click/double/long`），走与实机 keyd 相同的 `UI_MSG_SRC_KEY` 入口，可端到端验证
"单击开录 → 会话页 → 再击直接停止 → 文件入列"的真实控制流。

`make scenes`（`BOARD=watch` 时 `make BOARD=watch scenes`）渲染全部场景
（2.16 场景名与原型 `?scene=` 参数一致，`--list-scenes` 列出），BMP 经 `sips` 转 PNG
供逐张读图自检。

### P2／P3 双主题与外观设置（仅 `BOARD=desk`）

当前全部页面使用当前主题，`classic` 仅在调试时显式选择。启动时从设置持久化值加载主题（缺省 `porcelain`）；
可用 `--theme classic|porcelain|graphite` 调试覆盖运行态（不写持久化），`--expect-theme` 断言最终有效主题。
P3 新增：`--saved-theme porcelain|graphite` 预置持久化值验证启动恢复；`--theme-save-fail` 注入主题写入失败；
`--expect-saved-theme` 断言持久化值（写失败时运行态已切换但持久化保持旧值）。
`--act ms:7:id` 经真实 UI 调试消息路径换肤（0=classic、1=porcelain、2=graphite），`--theme-cycles N`
在截图前连续切换 N 次并恢复初始主题，同时断言切换前后 LVGL 对象树节点数一致。`make themes` 生成暖瓷／石墨各 90 张场景；`make flows` 已包含启动外观、跨页换肤、关于页双主题滚动、外观页卡片切换与保存失败反馈，以及 100 次连续切换（当前为 257/257 个对象）。

```bash
B=../../build/sim-2.16/ui_sim
$B --scene home --theme porcelain --frames-ms 800 --expect-theme porcelain --shot home-p.bmp
$B --scene settings --theme graphite --frames-ms 800 --expect-theme graphite --shot settings-g.bmp
$B --scene list --theme porcelain --frames-ms 800 --expect-theme porcelain --shot list-porcelain.bmp
$B --scene home --theme porcelain --act 200:7:2 --frames-ms 800 --expect-theme graphite --shot switch.bmp
$B --scene home --theme porcelain --theme-cycles 100 --frames-ms 800 --expect-theme porcelain --shot cycles.bmp
$B --scene appearance --frames-ms 1200 --shot appearance-porcelain.bmp
$B --scene appearance --theme graphite --frames-ms 1200 --shot appearance-graphite.bmp
$B --scene appearance-save-failed --frames-ms 1200 --shot appearance-save-failed.bmp
$B --scene appearance --saved-theme graphite --frames-ms 800 --expect-theme graphite --shot load-saved.bmp
$B --scene appearance --theme-save-fail --ptr tap@200:240,252 --frames-ms 800 \
   --expect-theme graphite --expect-saved-theme porcelain --shot save-fail.bmp
```

可选内存诊断：`make SANITIZE=1 clean all` 后，以 `ASAN_OPTIONS=detect_leaks=1` 运行受影响场景；
普通构建与 CI 默认不启用 AddressSanitizer。

## 操作流回归（真实操作驱动，非静态装配）

`--ptr tap@ms:x,y` 通过真实 LVGL pointer indev 驱动命中测试和点击事件；
`down@ms:x,y → move@ms:x,y → up@ms` 注入拖动序列，驱动列表与关于页的真实滚动路径。
`make flows` 对桌面、录音、小组件、同步、设置五个导航中心逐一断言目标页面，
防止新增页面后把按钮下标误当页面枚举；2026-12-17 的反例是“设置→同步、同步→用药”，
修复后同步页与“开启蓝牙”按钮均按真实指针路径验收。P3 外观流覆盖设置首行“外观”进入外观页、
点卡片切换主题与选中态、启动恢复持久化主题、注入写失败（运行态已切换而持久值不变）与返回设置。

经 `--act ms:code:value` 在虚拟时刻投递 `UI_MSG_SRC_DEBUG`（与 REPL/调试同一
消息泵路径：code 2=列表滚动、3=设置行点击、4=格式化确认/取消），驱动真实页面事件链；
`--add-file-at ms` 在指定虚拟时刻新增录音并发布模型，用于列表滚动中的重建回归。
`--expect-storage/--expect-files/--expect-overlay` 在结束时刻断言设备模型公开
快照与 layer_top 可观测确认层（不改产品接口），失配退出码 1。
`--format-fail` 使假后端下次格式化失败；`--format-instant` 使其即时完成
（FORMATTING 与终态落在同一渲染泵周期，覆盖"泵错过 FORMATTING 窗口"路径）。

```bash
B=../../build/sim-2.16/ui_sim
# 列表滚动后新增录音：滚动到 300 → 新文件发布 → 列表重建 → 文件数 25，不访问已删除行
$B --scene list --act 200:2:300 --add-file-at 600 --frames-ms 1500 \
   --expect-files 25 --shot flows/list-refresh-during-scroll.bmp
# 手动格式化·正常完成：设置行点击 → 手动确认 → 确认 → 1.5s 完成 → 模型 MOUNTED + 确认层关闭
$B --scene settings --act 200:3:5 --act 400:4:1 --frames-ms 3000 \
   --expect-storage mounted --expect-files 0 --expect-overlay closed --shot flows/manual-format-ok.bmp
# 手动格式化·即时完成（泵错过 FORMATTING 窗口，2026-12-09 复审缺陷路径）
$B --scene settings --format-instant --act 200:3:5 --act 400:4:1 --frames-ms 1500 \
   --expect-storage mounted --expect-files 0 --expect-overlay closed --shot flows/manual-format-ok-instant.bmp
# 手动格式化·失败：即时失败 → FORMAT_FAILED + 失败页（取消/重试）
$B --scene settings --format-fail --format-instant --act 200:3:5 --act 400:4:1 --frames-ms 1500 \
   --expect-storage format_failed --expect-overlay open --shot flows/manual-format-fail.bmp
# 失败后取消：→ 确认层关闭 + 候选态（不再自动弹出）
$B --scene settings --format-fail --format-instant --act 200:3:5 --act 400:4:1 --act 800:4:0 \
   --frames-ms 1500 --expect-storage candidate --expect-overlay closed --shot flows/manual-format-fail-cancel.bmp
```

2026-12-09 复审缺陷（MODE_MANUAL 未收敛终态）反证：以上第 2 条在修复前代码上
退出码 1（确认层卡在开），修复后退出码 0。

2026-12-10 实机发现的列表重建缺陷可由第 1 条复现：修复前退出码 139（段错误），
修复后模型断言通过；同时必须读图确认列表仍显示内容，防止以空滚动容器规避崩溃。
`make flows`（BOARD=desk）会连续执行五导航、上述列表/格式化操作流及用药操作流并生成 PNG。

## 2.06 手表操作流回归（BOARD=watch make flows）

脚本化指针（`--ptr`）经真实 LVGL pointer indev 注入按下/松开，与实机触控同一
事件路径（命中测试 → PRESSED/PRESSING/RELEASED/CLICKED），并可注入 move 拖动；目标可写符号
（`pause|mark|stop`，生效时经 `scr_rec_debug_op_center` 从实时布局解析坐标）
或像素 `x,y`。按键经 `--key boot-*` 走 keyd 同一 `UI_MSG_SRC_KEY` 入口。
断言：`--expect-rec idle|recording|paused`、`--expect-marks N`（假后端录音态）。

`make BOARD=watch flows` 覆盖 issue #24 验收路径（截图落 `sim-2.06/shots/flows/`）：

| 流 | 命令要点 | 断言 |
|---|---|---|
| 功能键单击开录 | `--scene home --key boot-click` | rec=recording |
| 功能键单击停止 | `--scene rec --key boot-click` | rec=idle，文件 24→25 |
| 功能键双击暂停/继续 | `--scene rec[-paused] --key boot-double` | rec=paused/recording |
| 功能键长按标记 | `--scene rec --key boot-long` | marks 1→2 |
| 触屏暂停/继续 | `--scene rec[-paused] --ptr tap@400:pause` | rec=paused/recording |
| 触屏标记 | `--scene rec --ptr tap@400:mark` | marks 1→2 |
| 按住停止 800ms | `--scene rec --ptr down@200:stop --ptr up@1200` | rec=idle，文件 24→25 |
| 按住提前松开 | `--scene rec --ptr down@200:stop --ptr up@600` | rec=recording（不停止） |

手动示例（停止按住中 ≈75% 填充截图，预滚 6.2s 让电平历史带填满）：

```bash
B=../../build/sim-2.06/ui_sim
$B --scene rec --frames-ms 6800 --ptr down@6200:stop --shot shots/rec-hold.bmp
```

## 架构

```
sim_main.c       入口/CLI/无头虚拟时钟主循环（渲染泵持 board 显示锁，与实机
                 LVGL 任务同一互斥语义，控制线程 toast/事件转发安全并发）
sim_display.c    无头帧缓冲显示 + SDL 窗口显示（同一 LVGL 渲染路径）+ BMP 导出
sim_backend.c    假后端：RTC/电量/存储/录音/BLE/文件列表状态 + 固件服务 API 替身
                 （buzz_cmds/buzz_recorder/rtc_pcf/buzz_sdcard/beep/buzz_ble），
                 语义镜像真实服务层（BLE 窗口倒计时、设置循环、格式化状态机
                 复用真实 device_format_transition、录音会话事件、传输进度）
sim_scene.c      2.16：30 个已确认场景装配（对齐 prototype/desktop-2.16.html applyScene）
sim_scene_watch.c 2.06：手表场景装配（home + 录音页各评审状态，对齐 watch.html）
sim_pointer.c    脚本化指针（无头；真实 LVGL pointer indev 事件路径，符号操作
                 坐标经 scr_rec_debug_op_center 从实时布局解析）
sim_keys.c       SDL 键盘 → 语义键消息（交互模式）
sim_board.c      board.h 宿主实现（递归显示锁）+ touch_indev/ui_snapshot/keyd_gpio/
                 desk_console/ui_console 桩
sim_freertos.c   FreeRTOS 队列/任务宿主实现（pthread），ui_rec 控制任务真实运行
stubs/           esp_*/freertos/board 头文件桩（两板型共用）
stubs-desk/      2.16 board_config.h（480×480 桌面 + 桌面 toast 令牌）
stubs-watch/     2.06 board_config.h（410×502 手表，toast 取 theme.h 缺省值）
lv_conf.h        LVGL 配置（RGB565、CLIB malloc、Montserrat 16/20 图标字形、SDL 软渲染）
```

页面代码（`main/ui/`、`main/ui/desktop/`）不感知仿真：状态全部经 `device_model`
快照 + `rtc_pcf_clock_snapshot` + `buzz_recorder_*` 读取，由假后端注入；不触碰
真实录音库、TF 卡，也不把业务协议复制进模拟器。

## 场景覆盖

**2.16（30 个已确认核心场景）**：桌面 7（home/home-charging/home-unset/home-recording/home-low/
home-no-card/home-recovered）、录音 4（rec/rec-paused/rec-stop/rec-error）、
列表 4（list/list-empty/list-long/list-no-card）、同步 6（sync-off/sync-window/
sync-connected/sync-download/sync-wait/sync-error）、设置与系统 9（settings/about/
settings-no-card/storage-format-confirm/storage-format-busy/format-confirm/
formatting/format-failed/power-warning）。

**2.06（6 个场景 + 停止按住中手动截图）**：home（表盘主页基线）、rec（录音中，
12:47 + 标记 03:12）、rec-paused（暂停：停闪弱化 PAUSED、电平归零、按钮转"继续"）、
rec-marks（3 个标记点）、rec-no-card（无卡红条）、rec-error（写错误 → 真实事件
路径退出页面 + 重要 toast）；`rec-hold` 由 `--ptr down:stop` 手动渲染（见上节）。

每个场景渲染时长按确定性设定（电平历史带填满轮询数、REC 脉冲相位 1200ms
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
- LVGL 实机刷新路径（esp_lvgl_port/esp_lv_adapter/QSPI 时序、圆角裁切、
  安全区实测）——2.06 圆角安全区最终确认仍以实机截图为准。
