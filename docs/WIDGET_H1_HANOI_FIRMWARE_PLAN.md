# 2.16 首页 H1、贴纸小组件与汉诺塔固件实施计划

> 状态（2026-12-24 更新）：用户已于 2026-12-23 确认计划（“计划可以，按默认假设开始”）并授权在合适节点逐次本地提交、连接双设备测试。
> **Phase 0～4 已完成并分别本地提交**（`3ece40a`/`377808d`、Phase 2 `a9e19db`、Phase 3 `e39f2f4` 及 Phase 4 本次提交）：模型与字库/贴纸资产、通用五槽卡、
> W1 贴纸卡与列表、首页 H1、汉诺塔游戏页/贴纸入口卡/L3 静音限时特效均已在开发主线实现，宿主测试、desk/watch 仿真 flows、截图读图比对与 ASan 均通过
> （证据见 [`TESTING.md`](TESTING.md) §2.29～§2.32）。**Phase 0～5 已完成并分别本地提交**：双板串行签名构建与 size/map/lock 核量、本地全量门禁与 ASan、2.16 L4 与 2.06 冒烟均已执行并写入 [`TESTING.md`](TESTING.md) §2.32（部分需物理放电/拔卡/实体键/真实用药写动作或主观试听项未自动注入，已明确列为未验收；测试后双板已恢复原固件槽位与数据）；未发版、未 push、未改微雪页。
> 历史授权记录：用户于 2026-12-23 下达“开始写固件，3 个部分都做，你先做计划”（解除汉诺塔暂缓），随后确认计划与 §1.2 默认假设。
> 适用范围：仅 2.16 桌面终端固件与其宿主测试／宿主 LVGL 仿真；2.06 手表不增加任何新 UI／游戏／小组件功能，
> 仅因共享中文字体增字做镜像体积核量与基础冒烟。协议 BuzzLink 与 Beecord Studio 本次完全不改。

## 1. 目标、范围与非目标

### 1.1 三部分范围（与已定稿／已评审原型一一对应）

| 部分 | 名称 | 已确认的设计基线来源 | 固件交付内容概要 |
|---|---|---|---|
| **Part 1** | 首页 H1（精致仪表化） | 正式原型 `home` 基线（提交 `7d23024` 之上工作区已提升的 H1 `home` 基线）及 `ux-desktop-2.16.md` §4.8、`DESIGN_SYSTEM.md` §3A.2 | 主按钮／录音卡按压色（`LV_STATE_PRESSED`）、暂停态修正为 `已暂停 · mm:ss`＋`双击录音键继续` 琥珀提示卡、录音中右侧 20 柱实时电平微柱（5Hz）、统计卡右上 `28×28` 线性图标徽章与存储 `4px` 容量细轨、最近行 `32×32` 线性声波徽章与状态 `pill`、顶栏线性蓝牙图标；外框几何与 64px 现代时钟不变 |
| **Part 2** | 小组件通用贴纸卡框架与 W1 贴纸卡升级 | `DESIGN_SYSTEM.md` §3A.1（v1.50／v1.52 有效条款）、`WIDGETS_AMOLED_2_16.md` §2、`prototype/desktop-2.16.html` 五槽 Feature Card | 通用五槽 Feature Card 组件与 `1～2` 张不滚／`≥3` 张纵向滚动列表框架、4 组徽章色令牌（新增 violet 2 个 palette 字段）、按压 `D_CARD2`＋徽章轻沉；生产 W1 卡替换为 `st-med`／`st-med-done` 贴纸图、`今日`／`暂停` `pill`、大号状态行、今日进度豆（`>5` 时段降级 `64×8` 细条）；多卡排序框架落地但 W2／W3 功能不做、生产不显示 W2／W3 卡 |
| **Part 3** | 汉诺塔小游戏与通关特效 | 玩法规则 `WIDGETS_AMOLED_2_16.md` §6.1–§6.5、通关时序与中断 `§6.6`、贴纸资产 §3A.1-D／E、`prototype/icons/` SVG 源 | 纯 C 模型 `hanoi_model`＋宿主单测与 `3^n` 状态穷举、2.16 二级游戏页（3 柱整列热区、圆盘槽位复用、内联反馈条、难度防误切、重开二次确认、128 步撤销、RAM 棋局跨页保留）、汉诺塔贴纸入口卡（`badge.violet`、迷你三柱实时盘数、通关金冠变体）、通关静音限时 L3 视觉庆祝（`1.2s` 落终态、固定对象池、完美通关彩蛋、统一中断矩阵、零游戏声音） |

### 1.2 默认假设（请评审时一并确认，均可改）

1. **汉诺塔交付后的生产可见性（推荐默认：进 2.16 生产小组件页）**：
   - 既然用户要求把汉诺塔固件做出来，推荐用编译宏 `BEECORD_HAS_HANOI` 做板型与构建隔离，**2.16 目标默认开启（=1）**，实现完成后小组件页生产显示 **W1 用药卡 + 汉诺塔卡** 两张通栏贴纸卡（顺序：工具类 W1 在前，娱乐类汉诺塔在后）。这样也能直接在实机上做完整触控／按键／并发验收。
   - 若你希望“先做出来烧录内部测试，但默认不在正式界面露出”，可把 2.16 默认宏改为 0 构建内部开关版（代码保留），验收后再默认开启。计划默认按“2.16 开启、2.06 永不编入”执行。
   - W2 电源状态／诊断、W3 水平仪**功能本身不在本次范围**，生产页始终不出现 W2／W3 卡片或“敬请期待”占位卡。
2. **W1 卡面基线更新**：Part 2 包含已确认的“W1 新贴纸卡替换生产旧线性图标卡”。实施时会同步更新 `sim` 的 `widgets-med` 场景渲染与相关截图基线、宿主题测／流程断言中涉及 W1 卡结构的部分（保留 W1 打卡、空态、提醒、误触防护等全部既有业务逻辑与 27 个 W1 场景的语义，仅入口卡视图换新模板）。`ux-desktop-2.16.md` 与 `DESIGN_SYSTEM.md` 中 W1 新卡状态同步从“评审稿”改为“已实现”。
3. **多卡滚动与排序的验证边界**：通用列表组件支持任意 `N` 张已交付卡与 `N≥3` 滚动规则；由于生产只交付 1～2 张卡，`≥3` 滚动、`工具在前娱乐在后` 排序、`N 项` 副标题、页脚内收都在 **`sim` 专用测试场景／测试卡片表**里用模拟卡验证（例如 W1＋模拟工具卡＋汉诺塔、四卡场景），不为了测滚动把未交付功能塞进生产页。
4. **Git 提交与推送策略（推荐：按阶段小步 commit、绝不主动 push）**：
   - 当前 `beecord/` 的 Git 状态：提交 `7d23024` 已落盘；其上有 **H1 提升为正式原型 `home` 基线的 10 个 `docs/` 文件改动尚未提交**。
   - 建议 Phase 0 经你确认后先把这 10 个文件作为独立 commit（`docs: promote H1 to canonical home prototype baseline`）提交，使后续固件代码 diff 干净独立；随后每个 Phase 在本阶段全部门禁通过后再单独 commit（英文 conventional commit、带 `Signed-off-by`、通过开源隔离扫描），便于二分回退。
   - **全程不执行 `git push`，不改 tag／Appcast／渠道文件，不动微雪项目页**；最终是否发版与发布另行由你决定。若你不希望中途多 commit，也可全部累计到最后一次提交（在开工确认时说明即可）。

### 1.3 明确非目标

- 不实现 W2 电源诊断功能或 W3 水平仪采样／校准功能（只保证通用列表框架能承载后续卡片，sim 测试用模拟卡）。
- 不触碰 BuzzLink 协议、命令字、BuzzLink Swift SDK、Studio 页面、云端、NVS 最佳成绩或 TF 存储（汉诺塔棋局与撤销栈只在 RAM，断电即清，符合已确认规则）。
- 不改 KEY3／PWR／BOOT 实体键映射：KEY3 单击录音启停（停止保存）、双击暂停／继续、长按 1.5s 标记；PWR 单击熄／亮屏；BOOT 日常业务禁用。游戏不劫持实体键。
- 不加游戏提示音／通关音效／扬声器调用（完全静音）；2.16 无振动马达不加震动；不做常驻动画循环、`LV_ANIM_REPEAT_INFINITE`、自动熄屏豁免、`trigger_activity` 调用。
- 不改主页底部五项导航的可见性与顺序（`桌面／录音／小组件／同步／设置`），不改 2.06 手表的导航与页面代码。

## 2. 代码现状核查摘要（计划依据，均已只读核实）

实施前已核对以下真实代码点，计划中直接按这些机制接线，避免实施期返工：

1. **板型源列表与宏隔离**：`firmware/main/CMakeLists.txt` 在 `if(BEECORD_BOARD STREQUAL "esp32_s3_touch_amoled_2_16")` 分支设 `BEECORD_UI_FORM_SRCS` 与 `BEECORD_MED_SRCS`，并在文件后部同一板型分支 `target_compile_definitions(... PRIVATE BEECORD_HAS_MED=1)`（第 148 行附近）与头文件搜索路径 `BEECORD_MED_INCLUDES`。`BEECORD_HAS_HANOI` 完全仿照 `BEECORD_HAS_MED` 模式加在 2.16 分支，2.06 分支不加源文件、不定义该宏。
2. **桌面外壳与页面枚举**：`desk_shell.h` 的 `desk_page_t` 现有 8 页（`HOME/LIST/WIDGETS/MED/SYNC/SETTINGS/ABOUT/APPEARANCE`）＋`DESK_PAGE_COUNT`。`desk_shell.c` 的 `s_pages[]` 按枚举下标存页面容器，`s_nav_defs[5]` 映射 5 项导航，`nav_update` 把 `DESK_PAGE_MED`（和设置下的 ABOUT／APPEARANCE）映射高亮。**`DESK_PAGE_HANOI` 必须追加在 `DESK_PAGE_APPEARANCE` 之后、`DESK_PAGE_COUNT` 之前**，不扰动现有枚举数值；`nav_update` 高亮条件把 `DESK_PAGE_HANOI` 与 `DESK_PAGE_MED` 一并归到 `DESK_PAGE_WIDGETS`。
3. **切页／换肤统一入口**：`desk_shell_navigate(page)` 设置 `s_current`、逐页 `lv_obj_set_hidden(s_pages[i], i != page)` 后**必然调用 `desk_shell_refresh_theme()`**（第 246 行）；`desk_shell_refresh_theme()` 逐页调用 `desk_*_apply_theme()`。因此在 `desk_hanoi_apply_theme()` 里放入“中止庆祝＋离开页清临时选中/确认态”逻辑，可一次性覆盖所有导航离开、实体键回桌面（最终都走 `desk_shell_navigate`）和换肤路径。
4. **录音会话页是叠加态而非普通枚举页**：`desk_rec_show(true)` 打开会话页时由独立布尔 `desk_rec_is_active()` 表示（`sim_main.c` 的 `--expect-med-page` 对 `"rec"` 专门判 `desk_rec_is_active()`，其余才看 `desk_shell_current()`）。所以判断“用户在主页／游戏页前台”必须同时满足 **`desk_shell_current() == PAGE_X && !desk_rec_is_active()`**，否则在主页点录音卡进入录音会话页后，主页电平或游戏庆祝还会在底下继续跑。
5. **模型泵与 UI 锁**：`desk_model.c` 的 `model_timer` 是 100ms `lv_timer`（LVGL 上下文持显示锁执行），依次调 `device_model_snapshot`、`desk_widgets_render`、`desk_med_render`、`desk_shell_render`（其中调 `desk_home_render`）等。页面状态同步直接挂在这条链上，不新建 FreeRTOS 任务或额外线程定时器；所有 `lv_*` 写操作加“值变化守卫”避免每 100ms 重复设样式触发 `STYLE_CHANGED` 重排。
6. **熄屏、浮层与提示查询（免二次加锁）**：在已持 UI 锁的上下文直接调用读取函数 `screen_pwr_is_off()`（`screen_pwr.h:26`）、`desk_rec_is_active()`、`desk_overlay_is_blocking()`、`desk_med_overlay_is_visible()`、`ui_ota_overlay_is_visible()`、`ui_toast_is_visible()`。**不要**在已持锁上下文调用 `screen_pwr_is_overlay_active()`，因为它内部会再调 `board_display_lock(0)`（`screen_pwr.c:351`）；且该函数也不包含 `desk_med_overlay_is_visible()` 和 `desk_rec_is_active()`，直接用上面列表判断更准确。
7. **LVGL flex 与手动坐标**：`lv_flex.c`（第 357、499 行）明确跳过 `LV_OBJ_FLAG_HIDDEN`／floating／ignore_layout 子对象。因此主按钮行保留 `texts` 的 `flex_grow=1`，`meter` 用固定尺寸且空闲 `hidden`，隐藏时自动不占宽度也不占列间距，`›` 始终贴右。圆盘／纸屑／电平柱所在的画布容器不开 flex（默认 `LV_FLEX_FLOW_NONE`），用 `lv_obj_set_pos`／`lv_obj_set_size` 底对齐手动摆放，柱高变化不会重排父布局。悬浮特效层用 `LV_OBJ_FLAG_FLOATING` 免占 flex 位。
8. **仿真时钟与断言机制**：`sim_main.c` 用 `s_virtual_tick` 注入 LVGL tick；无头循环 `for (t = 0; t < frames_ms; t += 50u)` **每帧推进 50ms**，且所有 `--expect-*` 断言目前**只在循环结束后检查一次**（`--act`／`--ptr`／`--key` 可按毫秒时刻触发输入）。因此：① 任何限时动画定时器都必须按 `elapsed = lv_tick_get() - t0` 绝对毫秒插值，不能数回调次数；② 为在 `flows` 一条命令里验证中间帧与多个时间点，需在 `sim_main.c` 增加按时刻检查（§5.3）的断言能力；③ 仿真周期参数优先取 50ms 整数倍（例如时长 1200ms、皇冠落位交接 500ms 正好都在仿真网格上，`1200/50=24` 帧精确触发）。
9. **仿真指针与命中测试**：`parse_ptr_target` 现只支持 `pause/mark/stop`（映射为 `op=0/1/2` 由 `sim_pointer.c` 解析实时布局坐标）或 `x,y` 像素。照此扩展桌面符号目标（`op≥3`），避免写死随主题变化的 y 坐标。LVGL 已确认存在 `lv_indev_search_obj(lv_obj_t *obj, lv_point_t *point)`（`lv_indev.c:612`），可在不派发点击事件、不改变棋局的前提下做真实 LVGL 命中树点阵扫描，精确检验“子对象不吞点击、特效层零遮挡”。
10. **`sim` 后端与模型链接**：`sim` 对用药提醒在 `sim_backend.c` 里自写假 `med_service` 发布快照，并未编译 `med_service.c`；而汉诺塔是纯本地 RAM 模型、无外部服务依赖，`hanoi_model.c` 可直接加入 `sim` `desk` 的 `FW_SRCS`，棋局静态实例放在 `desk_hanoi.c` 的 BSS（RAM 跨页保留，符合规则）。`sim` 的 W1 辅助函数（`desk_med_slot_visible`、`desk_med_handled_slots`、`desk_med_prompt_slot`）都在 `desk_med.c` 内可直接复用。
11. **`desk_icons` 缓冲池隐患**：`desk_icons.c` `ICON_BUF_POOL` 早期为 16；池满分支返回新分配 `draw_buf` 但不入池也不释放，会导致换色失效与 PSRAM 泄漏。实施已扩池至 **64** 并加池满计数断言（`sim` 强制为 0）；变色一律用带缓存脏检查的 `desk_icon_update` 切池内指针（不用 `recolor` 原地改共享像素，避免多 canvas 串色），形状切换用预建 canvas 切 `hidden`。
12. **电平接口的 sim 副作用**：`sim_backend.c` 的 `buzz_recorder_level_peak()` 每次调用会 `level_call++`（与 `desk_rec.c` 的 `rec_poll` 共享序列），而 `buzz_recorder_level()` 只读当前值不递增。H1 主页电平读取必须避免与会话页争抢推进序号（选用只读接口或共享快照缓存，详见 §3.2）。
13. **用药快照容量与标签宽度**：`MED_SNAPSHOT_SLOTS == 6`（`med_snapshot.h:13`），`local_time[6]`、`label[MED_LABEL_MAX+1]`（`MED_LABEL_MAX=24`，支持 Studio 自定义较长时段名）。因此进度豆“超过 5 个可见时段降级 `64×8` 细条”在 **6 个可见时段**时会真实触发，必须作为正式分支测试；状态行 `sub`（`label`）必须限宽省略防挤 `Visual`。
14. **字库与 `fontcheck`**：`check_font_charset.py` 扫描 `main/ui/*.c` 与 `main/ui/desktop/*.c` 的字符串字面量对比 `charset.txt`，并校验 `num56/num64` 数字等宽居中。此前已按真实渲染文本算出汉诺塔＋新卡＋特效固定字面量需补 **21 个汉字**：`则压台圆塔多大少戏撤来柱根汉游盘美规诺选销`（`H1` 单独为 0 新增字，合入汉诺塔后仍就这 21 字；实施时如有任何微调文案须重跑 `fontcheck` 验证）。`gen.sh` 中 `lv_font_conv` 目前写的是 `@latest`，本机 npx 缓存已有 **`1.5.3`**（路径 `~/.npm/_npx/236ee96d0cff1511/node_modules/lv_font_conv`），`vendor/` 下三个字库源文件（Regular、Bold、Montserrat）已齐。`gen.sh` 会重生成全部 `ui_font_cjk*` 共享字体（2.06 也链入这些文件），而 `ui_font_med13/16` 仅 2.16 链入。
15. **仿真脚本计数硬编码**：`sim/Makefile` `themes` 目标末尾 echo 写死了 `（各 64 张 PNG）`（早已不是 64，新增场景后会继续失真），本次一并改成按实际 `ls | wc -l` 动态输出，避免再留过时数字；`sim` 场景数组在 `sim_scene.c`（现有桌面场景带 `#ifdef BEECORD_HAS_MED` 段）。

## 3. 总体实施阶段与依赖顺序

分 5 个阶段串行推进（模型可提前写但按阶段提交门禁清晰），每个阶段跑完本阶段门禁并全绿后才进入下一阶段：

| 阶段 | 目标 | 核心产出 | 出口门禁（全绿才过关） |
|---|---|---|---|
| **Phase 0** | 基线落盘、构建隔离骨架、字表与贴纸资产管线 | 提交原型基线提升（可选按 §1.2-4 确认）；`BEECORD_HAS_HANOI` CMake／sim 宏骨架；`charset.txt` 补 21 字并用固定 `lv_font_conv@1.5.3` 重生成字体；`gen_widget_icons.py` 与 `widget_icon_check.py`、贴纸 `widget_icons.c/.h` 入仓 | `fontcheck` 过、资产校验脚本过、21 字字形抽查无豆腐块、`git diff` 无依赖锁变动 |
| **Phase 1** | 共享 UI 基础：palette 令牌、线性图标与池修复、通用五槽卡组件 | `desk_theme` 新增 violet 2 字段＋按压色 2 字段；`desk_icons` 新增线性图标、`ICON_BUF_POOL` 扩 32 与池满计数；通用五槽卡构造／渲染模块 `desk_wcard` 与通用列表 `desk_wlist`（或内聚在 `desk_widgets.c` 内，见 §3.3 取舍） | `sim scenes/themes` 既有场景无意外回归；卡片几何与状态样式单测场景渲染读图合格 |
| **Phase 2** | **Part 2：W1 贴纸卡与通用小组件列表进固件** | `desk_widgets.c` 改为通用五槽卡＋W1 进度豆／6 时段细条／状态图标变体＋按压态；列表支持 1～2 不滚、≥3 纵滚（生产仅放已交付卡）；`sim` 新增 W1 新卡各状态与 3／4 模拟卡滚动测试场景和 flows | `test_host` 全绿；`sim` `scenes/themes/flows` 全绿＋W1 新卡截图读图与原型比对；`SANITIZE=1` 关键流程过；W1 27 场景业务断言零回退 |
| **Phase 3** | **Part 1：首页 H1 进固件** | `desk_home.c` H1 改造（按压色、暂停修正卡、20 柱 5Hz 电平、统计徽章与细轨、最近行徽章与 pill、线性 BT 图标） | `test_host` 全绿；`sim` `scenes/themes/flows` 全绿（含暂停回主页显示 `已暂停`、电平 5Hz 活动与暂停归零、低电隐藏最近行、100 次换肤对象数不变、命中网格零死区）；ASan 关键 flows 过；H1 截图与 HTML 原型同场景比对并读图 |
| **Phase 4** | **Part 3：汉诺塔模型、游戏页、入口卡与通关特效进固件** | `hanoi_model.c/.h`＋`test_hanoi_model.c`；`desk_hanoi.c/.h` 游戏页、外壳枚举／导航高亮／console／sim 接线；汉诺塔贴纸入口卡接入 W1 下方（受 `BEECORD_HAS_HANOI` 宏）；静音限时 L3 特效＋单例暂停复用定时器＋统一中断矩阵 | `test_hanoi_model` 与 `make -C firmware/test_host test`（含 `fontcheck`）全绿；`sim` `scenes/themes/flows` 全绿（含 1,092 模型状态已在宿主测、FX 时间轴 `--expect-at` 检查、全部中断矩阵、点阵命中零死区、50 次通关／打断与 100 次换肤对象数不变）；ASan 过 |
| **Phase 5** | 双板构建、全量回归、文档状态更新与 2.16／2.06 实机验收 | 2.16／2.06 串行目标构建与 `idf.py size` 核量、`dependencies.lock` 核对；`TESTING.md` 新增验收记录；`WIDGETS`／`ux`／`DS` 状态改为已实现（按实际验证范围写）；实机 L4 清单执行 | 双板构建与全部 CI 等效本地门禁通过；实机验收项通过并如实记录未完成项；开源隔离检查通过后再按用户指令 commit |

## 4. 详细实施方案

### Phase 0：基线、宏骨架、字表与贴纸位图资产管线

#### 0.1 Git 起点清理
- 把当前工作区已提升为正式 `home` 基线的 10 个 `docs/` 文件单独提交（默认建议，经确认后执行），确认 `git status` 干净后再动固件代码。
- 附带两处**原型参数与固件实现完全对齐的微调**（只动 HTML 原型／规范文字，不动已定稿视觉构图）：
  - 皇冠落位交接阈值由 HTML 的 `505ms` 对齐为 **`500ms`**（差 5ms 视觉不可辨，且 `500` 是 50ms 整数倍，在 `sim` 无头 50ms 虚拟时钟下精确在 `t=500ms` 交接）；
  - 重开确认取消边界对齐规则表文字“点任意柱或其他控件即取消确认”：让 HTML 中进行中点击当前已激活难度按钮也清 `confirmReset`（C 代码同样按此规则实现并测试）。
  - 改完用无头 Chrome 快速复跑 HTML 侧 `90` 项主页检查与关键 FX 检查，确认无回归；若像素变化需重拍对应 PNG（`500ms` 阈值只影响落位交接时刻，静态参考图与 `255ms` 中段图不受影响，验证字节或像素一致即可）。

#### 0.2 构建隔离骨架
- `firmware/main/CMakeLists.txt`：新增 `BEECORD_HANOI_SRCS`（初始仅 `"hanoi/hanoi_model.c"`，Phase 4 加 `"ui/desktop/desk_hanoi.c"` 与 `"ui/desktop/widget_icons.c"` 也可在对应 Phase 加入；`widget_icons.c` 与 `desk_hanoi.c` 在各自 Phase 加列表），include 目录增加 `"hanoi"`，2.16 `target_compile_definitions` 加 `BEECORD_HAS_HANOI=1`；2.06 分支保持为空且不定义宏。
- `firmware/sim/Makefile`：`desk` 分支 `FORM_CFLAGS` 增加 `-I$(FW)/hanoi -DBEECORD_HAS_HANOI=1`，对应 `FW_SRCS` 按 Phase 增加 `$(FW)/hanoi/hanoi_model.c` 与桌面源；`watch` 分支不改。
- `firmware/test_host/Makefile`：CFLAGS 是否加 `-DBEECORD_HAS_HANOI=1` 依模型头是否受宏保护决定（推荐 `hanoi_model.h` 本身纯类型与函数、不依赖宏，只在 CMake 源列表与 `desk_shell`／`desk_widgets` 引用处分 `#ifdef BEECORD_HAS_HANOI`，这样 `test_host` 测试模型无需宏即可编译）。

#### 0.3 字表补字与可复现字体生成
- 向 `firmware/tools/font_gen/charset.txt` 追加 21 个汉字（加注释标明为 2.16 贴纸卡与汉诺塔补充子集）：`则压台圆塔多大少戏撤来柱根汉游盘美规诺选销`。
- 将 `firmware/tools/font_gen/gen.sh` 的 `lv_font_conv@latest` 固定为缓存已验证版本 `lv_font_conv@1.5.3`，并加 `--offline`（或优先 `--offline`、失败再报错说明需联网）保证本机与后续重跑版本一致、不拉新版本重排格式。`gen.sh` 其余流程（词表去重＋ASCII、`--bpp 4 --no-compress`、med 字体单独用 `charset_med.txt`、`tabularize.py`、尾部单换行清理）保持不变。
- 运行 `bash firmware/tools/font_gen/gen.sh` 后：
  - `make -C firmware/test_host fontcheck` 通过（含 `num56/num64` 等宽检查）；
  - 检查 `git diff --stat -- main/ui/fonts/`：`ui_font_brand25.c`、`ui_font_num56.c`、`ui_font_num64.c` 应无实质变化（若有重新生成格式差异须核实原因）；`cjk10..18b` 各文件因新增字符进入 Unicode 排序导致后续字形索引顺移产生机械 diff 属预期，用脚本对比生成前后字符集合确认**新增字符恰好为预期 21 字集合（相对原 `cjk` 字库）且无旧字丢失**；
  - `ui_font_med13/16` 因 `charset_med.txt` 未改且 `lv_font_conv` 版本一致应保持无 diff（验证固定版本确实消除了 `@latest` 漂移）。

#### 0.4 贴纸 SVG → `RGB565A8` 资产生成器与零依赖校验器
- **布局格式（已按 LVGL 9.6 源码 `lv_draw_sw_img.c:254-261`、`:356` 核实）**：`RGB565A8` 是平面分离格式：数据区前 `w*h*2` 字节为小端 RGB565 颜色平面（每行 `stride = w*2` 字节），紧随其后 `w*h` 字节为 A8 alpha 平面（每行 `w` 字节），`data_size = w*h*3`，`header.cf = LV_COLOR_FORMAT_RGB565A8`，`header.w = w`、`header.h = h`、`header.stride = w*2`。
- **生成器 `firmware/tools/gen_widget_icons.py`**（开发者手动运行，生成物 `.c/.h` 入仓，**构建与 CI 不依赖 Chrome／网络／第三方 Python 包**）：
  - 输入 SVG 源：直接读取已入库的 `docs/prototype/icons/*.svg`（不复制第二份源），并核对它们与 `desktop-2.16.html` 中同名 `<symbol>` 内部内容一致。
  - 光栅化方式：生成一个临时 HTML（放 `/tmp`，用完即删），内嵌 `<canvas>` 逐个把 SVG 以目标尺寸 `w×h` 画入并调 `ctx.getImageData` 取原生 RGBA（Chrome 自带 4× 超采样抗锯齿渲染；为保证边缘平滑可对 48 视图盒以目标尺寸 4 倍画布绘制再盒式降采样到 `w×h`），用无头 Chrome 执行后导出 RGBA 字节或数组给 Python。
  - RGB565 转换：小端 16 位写入颜色平面（`r5=(r>>3)`、`g6=(g>>2)`、`b5=(b>>3)` 打包为 `uint16_t` 小端字节）；alpha 原值写入 A8 平面；不做预乘（LVGL 非预乘混合路径处理）。
  - 输出 `firmware/main/ui/desktop/widget_icons.h`（`extern const lv_image_dsc_t ...` 与资产枚举／查表函数声明）与 `widget_icons.c`（`static const uint8_t ..._map[]`＋`const lv_image_dsc_t ... = { .header = {...}, .data_size = ..., .data = ..._map }`，并附一段生成头注释记录每个源 SVG 相对路径、目标 `w×h` 与 **SHA-256**）。
  - **资产裁剪（只把交付需要的位图编进固件 Flash）**：

| 资产标识 | 源 SVG | 目标尺寸 | 字节数（`w*h*3`） | 用途 |
|---|---|---|---|---|
| `st_med_40` | `st-med.svg` | `40×40` | `4,800` | W1 卡常态胶囊图标 |
| `st_med_done_40` | `st-med-done.svg` | `40×40` | `4,800` | W1 今日已处理变体 |
| `st_hanoi_40` | `st-hanoi.svg` | `40×40` | `4,800` | 汉诺塔卡常态图标（`BEECORD_HAS_HANOI` 下编用） |
| `st_hanoi_won_40` | `st-hanoi-won.svg` | `40×40` | `4,800` | 汉诺塔卡通关变体（同上） |
| `st_crown_40` / `st_crown_perfect_40` | `st-crown.svg` / `st-crown-perfect.svg` | `40×40` | 各 `4,800` | L3 飞行活动皇冠（普通／完美两款） |
| `st_crown_28` / `st_crown_perfect_28` | 同上 | `28×28` | 各 `2,352` | **新增中间档**：皇冠滑行末段离散换源，避免逐帧 `scale` 走 `transform_and_recolor` 慢路径 |
| `st_crown_18` / `st_crown_perfect_18` | 同上 | `18×18` | 各 `972` | 反馈条内静态常驻皇冠（同一 `lv_image` 槽按通关类型切换源） |

  - Flash 预算核算：W1 两张 `9,600 B`；汉诺塔卡两张 `9,600 B`；皇冠 3 档 × 2 款 = `2 × (4,800+2,352+972) = 16,248 B`。合计 **`35,448 B`（约 `34.62 KiB` Flash `.rodata`）**。像素数据全部 `const` 放 Flash，运行时 `lv_image` 直接引用，**零 PSRAM 像素缓冲、不占 `desk_icons` 池**。sim 多卡滚动测试用的模拟工具卡不编 W2/W3 贴纸位图，直接用现有线性图标或纯色徽章代替。
  - 离散尺寸与原型 HTML 的平滑 `scale` 对应关系：原型活动皇冠在 `239～500ms` 从 `40px`（`scale 1.0`）缩向 `18px`（`scale .45`）；C 版为保证快速路径按分段离散换源：`t < 380ms` 用 `40px` 源，380～460ms 切 `28px` 源，460～500ms 切 `18px` 的 `lv_image`（活动图本身也可在 460ms 切换显示 18px 小图）→ `t >= 500ms` 隐藏活动图并显示反馈条内静态 `18px` 皇冠。三档切换无 transform 重采样，落点位置计算严格对齐静态槽中心，切源时位置居中同步平移不跳动。`sim` 截图关键帧与实机读图确认过渡自然（若视觉跳跃明显，再在预算内插一档 `20×20` 或允许 `40×40` 小图在末段一次性 `lv_image_set_scale`——首选仍是无 transform 的离散档，验收以实际截图观感为准）。
- **校验器 `firmware/tools/check_widget_icons.py`（纯 Python 标准库，挂进 `test_host` `Makefile` 与 `fontcheck` 并列执行）**：
  - 解析 `widget_icons.c` 中每个 `lv_image_dsc_t` 的 `w/h` 声明与对应 `static const uint8_t` 数组初始化项个数，断言数组元素数 == `w*h*3` 且 `data_size` 一致、`header.stride == w*2`；
  - 重算 `docs/prototype/icons/` 源文件 SHA-256 与 `widget_icons.c` 头注释记录值一致（防止改了 SVG 忘重生成）；
  - 校验 `desktop-2.16.html` 对应 `<symbol>` 内层文本与独立 `.svg` 内层一致；
  - 挂入 `test_host/Makefile`：`test: $(TESTS) fontcheck widget_icon_check`（或并入 `fontcheck` 依赖步骤），保证 CI `firmware-host-test` 自动拦截资产漂移。
- 同步更新 `DESIGN_SYSTEM.md` §3A.1-E 的皇冠尺寸表（补 `28×28` 中间档）与 Flash 合计数字（更新为上面的精确值），以及“离散换源免 transform”的实现说明。

### Phase 1：共享 UI 基础（palette、线性图标与池、通用五槽卡组件）

#### 1.1 Palette 新增令牌（`desk_theme.h`／`desk_theme.c`）
`desk_palette_t` 末尾追加字段（所有构造表按指定初始化器 `[...]` 或按顺序补齐，3 套主题 `CLASSIC`／`PORCELAIN`／`GRAPHITE` 全部填齐，编译零警告）：

| 新字段 | CLASSIC | PORCELAIN | GRAPHITE | 用途 |
|---|---|---|---|---|
| `badge_violet_bg` | `#2A2440` | `#EEEAFE` | `#2C2547` | 汉诺塔／娱乐类徽章底与 `pill` 底（W2/W3 的 blue/mint 直接复用现有 `info_bg`/`success_bg`，不新增字段） |
| `badge_violet_text` | `#C4B5FD` | `#5B3EC8` | `#C9BCFF` | violet 徽章 `pill` 文字（对比度实测 7.98／6.01／8.29:1） |
| `action_pressed` | `#E0961A` | `#E0961A` | `#E0961A` | 空闲琥珀主按钮／贴纸卡 pressed 底色（与 `on_action` 墨字对比度 7.73:1） |
| `danger_card_pressed` | `#3B1B1E` | `#F8DAD8` | `#472125` | 录音浅红状态卡 pressed 底色（与各自 `danger_text` 对比度 9.09／5.14／8.18:1） |

并提供宏 `D_BADGE_VIOLET_BG`、`D_BADGE_VIOLET_TEXT`（或 `D_BADGE_VIOLET_BG` 等命名贴合现有 `D_AMBER_SOFT` 命名风格）与 `D_ACTION_PRESSED`、`D_DANGER_CARD_PRESSED`，同步 `DESIGN_SYSTEM.md` §1.1／§3A.1-B 的令牌表登记。

#### 1.2 `desk_icons` 新增线性图标与缓冲池治理
- `desk_icons.h` 枚举**末尾追加**（不改变现有 11 个枚举值）：`DESK_ICON_SD`（TF 卡外框＋3 触点针脚）、`DESK_ICON_BT`（蓝牙符文连续折线 `M7 7l10 10-5 5V2l5 5L7 17` 的 6 段折线点列）、`DESK_ICON_WAVE`（5 条竖线柱：`(4,10)-(4,14)`、`(8,6)-(8,18)`、`(12,3)-(12,21)`、`(16,7)-(16,17)`、`(20,10)-(20,14)`）、`DESK_ICON_CHECK`（勾 `M5.5 12.5l4 4L18.5 7.5` 3 点折线）、`DESK_ICON_PAUSE`（2 条竖线 `(9,5)-(9,19)`、`(15,5)-(15,19)`）。SD 外框圆角用多段短折线近似（沿用文件内现有 `pt_t` 折线风格），`close_capsule=false`、`fill_count=0`，全部由现有 4× 超采样光栅器绘制。同步核对各路径在 16／18／14px 小尺寸下的描边清晰度并在 `sim` 截图读图检查。
- 缓冲池治理（`desk_icons.c`）：
  - `ICON_BUF_POOL` 扩容（实施更新，2026-12-24）：Phase 1 先从 `16` 扩到 `32`，Phase 3 H1 落地前实测三主题全色键组合峰值 `used=50`，故最终定为 **`64` 槽**（只是元数据槽数扩容，像素缓冲仍按需分配在 PSRAM，实测 64 槽下三主题峰值 `used=50`、`pool_overflow==0`）。
  - 新增静态计数 `s_pool_overflow`（池满走兜底分配时 +1）与只读函数 `uint32_t desk_icons_pool_overflow_count(void)`（另有 `desk_icons_pool_used_count` 输出占用数）；在 `sim` 流程断言中要求 `pool_overflow==0`。
  - **变色方式实施更新**：源码核实 `desk_icon_recolor` 会原地改写共享 `draw_buf` 像素，多 canvas 共用同一 `(icon,size,color)` 池项时存在串色风险，故实施改为：固定形状多状态图标**预建多个 `lv_canvas` 切 `hidden`**（mic/pause、SD/ALERT、双 NAV_SYNC/CHECK、WAVE/ALERT），颜色与换肤统一走带 `(icon,color)` 缓存脏检查的 `desk_icon_update`（切池内缓冲指针、不改像素；已缓存色键命中时零新增池槽）；BT 14px 单 canvas 也走缓存的 `desk_icon_update`。图标池实测与 100 次换肤对象数不变门禁均已在 Phase 3 通过（卡内贴纸用 `lv_image` 不占池）。

#### 1.3 通用五槽 Feature Card 组件与列表布局器
为避免 W1 卡和未来卡片复制粘贴一堆 LVGL 样板代码，在 `firmware/main/ui/desktop/` 新增 **`desk_wcard.h`／`desk_wcard.c`**（仅 2.16 CMake 与 `sim desk` 编译）：

- **数据描述结构（纯输入值，组件内部不保存外部指针跨调用）**：

| 配置／输入项 | 类型与约束 |
|---|---|
| `badge_token` | 枚举 `WCARD_BADGE_AMBER / BLUE / MINT / VIOLET`（组件内部映射到 palette `amber_soft+notice_text`、`info_bg+info_text`、`success_bg+success`、`badge_violet_bg+badge_violet_text`） |
| `icon_img` / `has_icon_img` | 卡贴纸位图源（`const lv_image_dsc_t *`，40×40）；若某些模拟测试卡无贴纸图，可回退显示一个 2px 线性图标 `lv_canvas`（仅测试／工具线性场景用，当前 W1 与汉诺塔固定用贴纸 `lv_image`） |
| `title` / `pill` / `big` / `sub` / `desc` | 字符串指针（组件立即 `lv_label_set_text` 拷贝到 LVGL label 内部缓冲，不存裸指针）；`pill` 为空串时 `hidden` 该 pill 对象；`sub` 为空串时 `hidden` |
| `visual_kind` | `WCARD_VIS_NONE / WCARD_VIS_BEANS / WCARD_VIS_MINIBAR / WCARD_VIS_MINIPEGS`（枚举加数据参数：豆数组状态色枚举 `WCARD_BEAN_DONE/DUE/MISSED/IDLE/PAUSED`、bean 数 `0..5`；或 minibar 百分比 `0..100`；或迷你三柱 3 柱高度 `0..6`＋每柱每格颜色索引或直接按圆盘尺寸给色） |
| `on_click` / `user_data` | 卡整按钮点击回调（默认跳 `DESK_PAGE_*` 或直接传页面枚举 `target_page` 更省事：传 `desk_page_t target_page` 由统一回调 `desk_shell_navigate(target_page)`，对汉诺塔就是 `DESK_PAGE_HANOI`） |

- **固定对象结构（每张卡只创建一次，所有子对象一次性预建复用）**：
  - 卡根 `card`：`lv_obj_create`，`clickable=true`、`scrollable=false`、`LV_FLEX_FLOW_ROW`、固定高 `126px`、宽 `LV_PCT(100)`、padding `12`、列 `pad_column = 12`、圆角 `14`、底 `D_CARD`；按压态 `lv_obj_set_style_bg_color(card, D_CARD2, LV_STATE_PRESSED)`（禁 `box-shadow`）。
  - 左徽章 `badge`：`48×48`、`radius 14`、`bg` 取徽章 token、`clickable=false`、不开 flex；内嵌 `40×40` `lv_image`（`sticker_img`）：设源、居中（`lv_obj_center` 或用 `lv_obj_align(..., LV_ALIGN_CENTER, 0, 0)`），`clickable=false`、`scrollable=false`。徽章按压下沉 `1px` 用 `LV_STATE_PRESSED` 不一定父子联动（不强求），主要按压反馈由卡面 `D_CARD2` 承担；若要徽章轻沉可加 `LV_OBJ_FLAG_EVENT_BUBBLE` 事件联动或省略（HTML 的 1px 下沉是锦上添花，按压底色变化已是主信号，文档说明以卡面按压色为准避免无谓事件复杂度）。
  - 右正文 `body`：`flex_grow=1`、宽 0、`height = LV_SIZE_CONTENT`（或固定 `102px` 内居中）column flex、`bg_opa=0`、`clickable=false`、行间距 `4px`（`pad_row=4`）。
    - 行 1 `top`（高 `24px`、row flex、`pad_column=8`）：`title`（`FONT_DESK_BODY_STRONG`、`D_TEXT`、`LV_LABEL_LONG_CLIP` 或省略）、`pill`（高 `24px`、padding 左右 `8px`、全圆角、`FONT_BODY_STRONG` 13px、`pill_fg` on `pill_bg`）、弹性空白 spacer（`flex_grow=1`、宽 0）＋`›`（`FONT_PAGE_TITLE`、`D_TEXT2`）。`›` 单独 label 或 spacer 保证 `pill` 紧贴标题、`›` 贴右。所有 label 与容器 `clickable=false`。
    - 行 2 `main`（高 `28px`、row flex、`pad_column=8`、`justify=SPACE_BETWEEN`）：左 `state_row`（row flex、`pad_column=4`、宽 0 `flex_grow=1`、`LV_LABEL_LONG_DOT` 防挤压）放 `big`（`FONT_PAGE_TITLE` 18px）＋`sub`（`FONT_MED_PLAN` 13px 动态安全字体，因 `sub` 含用户时段名 `label`！**注意：固定文案 `步` 用 `FONT_BODY` 或统一 `FONT_MED_PLAN`——`ui_font_med13` 覆盖 `charset_med.txt`（已验证 21 个新增字全部在其中），`sub` 统一用 `FONT_MED_PLAN` 13px 同时兼容动态时段名与固定中文后缀；`big` 若含中文状态词用 `FONT_PAGE_TITLE`（`cjk18b` 已补全 21 字）——字体分配安全无误。右侧 `visual` 槽（固定高 `28px`、最大宽 `96px`、非 flex 手动坐标或内部 flex 按需，平时不用时 `hidden`）预建全部 Visual 子对象：`5` 个圆豆 `lv_obj`（`8×8` 圆形）、`1` 个 `64×8` 细条轨道＋填充条（2 个 `lv_obj`）、迷你三柱的 `3` 组底座与最多 `3×6=18` 个小色条（若 18 个小色条偏多，可用**每柱 1 个单色或分段色条柱**？不行，迷你三柱设计要按盘色分层，固定预建 `3` 底座 + 最多 `18` 小条共 21 个小 `lv_obj` 常驻 hidden 复用，对象数固定不增不减，PSRAM 中 21 个小对象很轻；或者简化为固定 `18` 槽位 `lv_obj` 按格子摆位置——就是 `18` 槽 + `3` 底座 = `21` 对象，创建一次隐藏复用即可）。
    - 行 3 `desc`（高 `18px` 单行）：`FONT_BODY` 13px（若含用户动态标签内容用 `FONT_MED_PLAN`——W1 `desc` 含 `next occurrence` 动态时段名 `下一次：今天 08:00 早餐后` 含时段 label！现有 `desk_widgets.c` 的 `s_desc` 用的正是 `FONT_MED_PLAN`／`FONT_MED_PLAN_LARGE`（`med13`/`med16`），**继续沿用 `FONT_MED_PLAN`（modern 用 13px 还是 16px？原型 `.w-desc` 是 13px，所以统一 `FONT_MED_PLAN` 13px 匹配原型排版与字宽**；`meta/sub` 原型 13px 同样 `FONT_MED_PLAN` 13px，保持三行高度不膨胀到 modern 16px）。这点对几何一致性很关键，写进实施注意。
- **几何自检（组件创建或调试断言）**：所有 label 设置 `lv_label_set_long_mode(..., LV_LABEL_LONG_DOT)` 且 `state_row` 限宽不挤出右侧 Visual（`state_row` `flex_grow=1` 宽 0，`visual` 固定宽 `flex_grow=0`，LVGL flex 中 `state_row` 宽度被限制在剩余空间内，内部 label `LV_LABEL_LONG_DOT` 自动省略）；在 `sim` 里写布局检查辅助（`sim` 断言遍历可见控件坐标矩形检查重叠／超框，见 §5.3）。
- **组件放置位置与文件归属**：独立 `desk_wcard.c/.h` 好处是通用卡逻辑和 W1 业务文案拼装解耦，`desk_widgets.c` 只负责根据 `med_snapshot_t` 和 `hanoi` 摘要算字符串／进度豆参数再喂给 `desk_wcard`；`widget_icons.c` 只存位图数据。文件只加进 2.16 CMake 桌面源列表与 `sim` `desk` `FW_SRCS`。

#### 1.4 通用列表布局规则（在 `desk_widgets.c` 内实现）
- 预建页面骨架：页头（含左侧标题 `小组件` 与标题旁副标题 `N 项` label——用现有 `desk_page_head_create(page, "小组件", &sub_label)` 能力，平时 `sub_label` 在卡数 ≤2 时 `hidden`，`≥3` 时显示 `${N} 项`）、列表容器 `s_list`、页脚 `s_foot`。
- 卡片槽位与排序：
  - 生产列表按固定权重构建候选描述数组并过滤“已交付且编译开启”：`W1`（权重 10，已实现，始终有）→ 后续 W2/W3 工具类（本次未交付不加入生产数组）→ 汉诺塔（权重 90，`#ifdef BEECORD_HAS_HANOI` 开启且实现完成时加入）。
  - 列表容器参数：卡间距在卡数 `≤2` 时 `pad_row=12`，`≥3` 时 `pad_row=8`；`lv_obj_set_scroll_dir(s_list, cards_n >= 3 ? LV_DIR_VER : LV_DIR_NONE)`；`s_list` `scrollable` 状态按 `cards_n >= 3` 设置（`lv_obj_set_scrollable(s_list, cards_n >= 3)`）；卡对象 `scrollable=false`、固定高 `126px`（flex `width=0, flex_grow=1` 或宽 `LV_PCT(100)`，高度固定防压缩）。
  - 页脚位置两种状态：
    - `≤2` 张：页脚 `s_foot` 挂在 `s_list` **外**（页面根下底部钉底，`margin_top:auto` 或 flex 底部对齐，保持页脚底距底部导航顶 `12px`），`s_list` 固定内容高度不滚。
    - `≥3` 张：把页脚 `s_foot` **移动到 `s_list` 内最后一个子对象**（`lv_obj_set_parent(s_foot, s_list)`＋`lv_obj_move_to_index(s_foot, last)`，LVGL 支持 reparent；预建对象移动父容器不创建不销毁对象，换卡数／换肤对象数不变！如果担心 reparent 样式刷新开销，也可以预建两个页脚 label（列表外一个、列表内一个）按卡数切换 `hidden`——预建两个页脚 label 更稳、零 reparent 副作用，对象同样固定，推荐**预建两个页脚 label** 切换 `hidden`）。列表 `s_list` 用满 `page-content` 剩余高度（`flex_grow=1`），保证 `≥3` 时第 3 卡露出 `48px` 完整标题行；页脚文案切为 `录音优先 · 向下滚动查看更多 · 提醒规则不变`（含汉诺塔或纯工具统一此句，与原型一致）。
  - 卡片页脚与导航顶间距由 LVGL flex 自动分配，在 `sim` 用坐标矩形断言验证 `nav.top - lastVisibleBottom >= 8`（`≤2` 时页脚在列外；`≥3` 时列表底在导航上方且滚到底后列表内页脚完整可见）。

### Phase 2：Part 2 —— W1 贴纸卡与通用小组件列表落地

#### 2.1 W1 卡状态映射（严格复用 `desk_widgets.c` 现有判定）
- 保留 `desk_widgets.c` 现有的状态分支与文案生成（`state` / `meta` / `desc` 逻辑、`desk_med_handled_slots`、`desk_med_prompt_slot`、`medVisibleSlots` 对应 `active_today` 判定、`desk_med_time_ok`），映射到新五槽：
  - `title="吃药打卡"`；`pill` = `medTimeOk ? "今日" : "暂停"`；`badge=WCARD_BADGE_AMBER`。
  - `big = state`、`sub = meta`（`meta` 可能含用户 `label` → `sub` 用 `FONT_MED_PLAN` 13px，`big` 若是纯时间或固定短语用 `FONT_PAGE_TITLE`；注意当 `state` 含 `下一项 08:00` 时字长与右侧进度豆共存宽度：实测文字区宽约 `340px`，`big`（约 110px）+`sub`（约 100px）＋进度豆（3 豆 `8+8` 间距总宽 `40px`）合计约 `260px` 充裕；若用户把时段名改得很长，`state_row` 自动 `LV_LABEL_LONG_DOT` 省略而右侧 Visual 不被挤出）。
  - `Visual` 进度豆：取所有可见时段（与 `desk_med_handled_slots` 使用的 `visible` 过滤同一谓词）按时段顺序最多取 5 颗映射颜色类：
    - `!timeOk` → `PAUSED`（空心灰圈，用 `border_width=2`、`bg_opa=0`、`border_color=D_CONTROL_BORDER`）；
    - `agg` 为已处理完集合（含 `taken/skipped/mixed`——以 `med_snapshot.h` 中实际 `MED_AGG_*` 枚举值为准，实施时先 grep 枚举名再写 switch，并在代码注释对应原型 `taken/skipped/mixed`）→ `DONE`（实心绿 `D_SUCCESS`）；
    - 含错过（`missed` / `mixed-missed` 对应枚举）→ `MISSED`（实心红 `D_RECORDING`／主题红）；
    - 待处理／部分记录／稍后中（`MED_AGG_PENDING`／`PARTIAL`／`SNOOZED`）→ `DUE`（`amber_soft` 底＋`accent` 琥珀 2px 描边圈）；
    - 其余（未到时 `UPCOMING` 对应 `notdue`）→ `IDLE`（`D_CONTROL_BORDER` 灰实心）。
    - `visible_n > 5`（最大为 `MED_SNAPSHOT_SLOTS=6`）→ 切 `WCARD_VIS_MINIBAR`（`64×8` 轨道＋按 `handled*100/visible_n` 填充百分比，`timeOk` 为假时填充 0）。`visible_n == 0` → `WCARD_VIS_NONE` 隐藏 Visual 槽。
  - 贴纸图标选择（**与原型 `allDone` 完全一致的触发条件**）：仅当“有计划且 `visible_n > 0`、当前无待处理/未来下一项 `cur == NULL`（沿用现有 `!cur` 分支）、`missed == 0` 且时间有效”时显示 `st_med_done_40`，其余显示 `st_med_40`（通过两个静态 `lv_image_dsc_t` 指针调 `lv_image_set_src` 切换，`lv_image_set_src` 切换同一尺寸源不重建对象；颜色无 recolor 需求）。
  - 图标变体切换加脏守卫：缓存 `last_icon_id`（0/1）与 `last_bean_sig`（把 5 颗豆的颜色枚举打包进一个 `uint16_t` + 模式位），仅在签名变化时才调 `lv_image_set_src`／豆样式更新，避免 100ms 模型泵反复设样式。文案标签同理沿用现有 FNV 哈希或逐串 `strcmp` 守卫（现有 `desk_widgets.c` 用 `fnv1a_bytes` 跳过不变快照，可在保留哈希守卫基础上把新 Visual 依赖字段一并纳入哈希计算范围，注意 FNV 跳过范围要覆盖全部参与渲染的快照字段——原来跳过前 4 字节 `+4` 起算的做法若包含新增依赖字段都在快照尾部则自动覆盖，实施时核对偏移）。

#### 2.2 `sim` W1 卡基线与多卡滚动测试
- `sim_scene.c`：
  - 既有 27 个 `med-*` 场景逻辑保留；其中 `widgets-med` 现在自然渲染新贴纸卡（**这是有意更新的生产基线**）。更新 `WIDGETS`／`TESTING` 中涉及 `widgets-med` 旧线性卡基线的截图引用（重拍 `images/2.16/` 中受影响的仿真图？注意仓库里 `images/2.16/` 的仿真图之前主要是 `med-today` 详情页、P1/P2 页面图——实施时先 grep `docs/` 引用 `widgets` 卡旧截图的地方，只更新确实引用旧 W1 卡图且有必要的文件，并在文档记录更新原因）。
  - 新增 W1 卡专用验证场景（带 `BEECORD_HAS_MED` 宏段内）：`wcard-med-due`（默认 0/3 待处理）、`wcard-med-partial`（部分记录／部分豆变色）、`wcard-med-missed`（含错过红小豆＋正常胶囊不笑眼）、`wcard-med-done`（全部已处理无错过→笑眼绿勾＋全绿豆）、`wcard-med-6slots`（构造 6 个可见时段→验证 `64×8` 细条替代豆）、`wcard-med-paused-time`（时间未确认→`暂停` pill＋空心灰圈豆）。场景里通过 `sim_backend_med_edit()` 改 `med_snapshot_t` 后 `sim_backend_med_commit()`（仿照 `sim_backend.c:124` 现成接口用法）。
  - 新增多卡列表测试场景（用**测试专用的模拟卡列表覆盖开关**，只在 `#ifndef ESP_PLATFORM` 编译进固件 `desk_widgets` 的测试注入口下生效，目标固件编译不包含测试卡代码）：`wlist-sim-3cards`（W1＋模拟蓝徽章工具卡＋汉诺塔，验证排序工具在前、汉诺塔第 3、≥3 滚动、48px 第 3 卡露出、`3 项` 副标题）与 `wlist-sim-4cards`（四卡顺序、滚到底后第 4 卡与列表内页脚可见且不压导航）。测试注入钩子用 `#ifndef ESP_PLATFORM` 包住，保证目标固件零测试代码体积与零后门。
- `flows` 新增（全部 `--ptr` 符号目标点击）：
  - 点 W1 贴纸卡徽章区／文字区／进度豆区中心各一次均进入 `med` 页（验证 `clickable=false` 子对象不吞点击），底部五项导航跳回各页正确；
  - 对 `widgets` 页第一张卡做 `lv_indev_search_obj` 网格命中扫描（见 §5.3 新增通用 `--hitgrid` 断言），覆盖卡内 9×9 圆角内点阵 100% 落在卡按钮对象；
  - 按压态颜色验证：利用 `--ptr down@...` 与 `--expect-at` 检查 `LV_STATE_PRESSED` 背景色是否等于 `D_CARD2`（见 §5.3 新增样式查询断言，或新增 `--expect-card-pressed`）；
  - W1 真实点击打卡流程回归（既有 med 流程）全绿；100 次换肤（`--theme-cycles 100` 内置对象数断言）通过。

### Phase 3：Part 1 —— 首页 H1 落地（`desk_home.c`）

按已定稿 H1 设计（`ux-desktop-2.16.md` §4.8、`DESIGN_SYSTEM.md` §3A.2）与 C 现有 `desk_home.c` 结构逐块改造，**保持所有外层高度／间距／弹性 spacer 不变**（`desk_theme_clock_height()`、`record_button_height()`、`stat_height()`、`recent_height()`、`DESK_HOME_GAP`、低电隐藏 `s_recent` 条件均不动）：

1. **主按钮按压色**：
   - 在 `record_button_render` 与 `desk_home_apply_theme` 中设置三个分支的默认态 `0` 与 `LV_STATE_PRESSED` 背景色：
     - 空闲可用：`bg_color(0)=D_ACTION`、`bg_color(LV_STATE_PRESSED)=D_ACTION_PRESSED`、边框宽 0；
     - 无卡不可用：`D_CARD2` 两种状态同底（或 pressed 稍深 `D_LINE` 不做改变）；
     - 录音中：`bg_color(0)=D_DANGER_BG`、`bg_color(LV_STATE_PRESSED)=D_DANGER_CARD_PRESSED`、边框 `1px` `D_RECORDING`；
     - 暂停：`bg_color(0)=D_NOTICE_BG`、`bg_color(LV_STATE_PRESSED)=D_DANGER_CARD_PRESSED`? 不用深红！暂停按压用 `D_AMBER_SOFT` 或 `notice_bg` 稍深一档（palette 无专门 notice pressed 字段时可用 `lv_color` 固定 token 或复用 `D_AMBER_SOFT`——`notice_bg` 与 `amber_soft` 在暖瓷/石墨本就同色 `#FFF0D4`/`#382D17`，按压态直接设为 `D_AMBER_SOFT` 或保持 `notice_bg`＋边框 2px 加深。为避免新增第 3 个按压 token，暂停按压直接复用 `D_DANGER_CARD_PRESSED` 不合适颜色不对，改为复用现有 `D_AMBER_SOFT` 如果与常态相同则按压无边色变化？更好：给 palette 一并加 `notice_card_pressed` 字段（暖瓷 `#FBE6B8`? 先算与 `notice_text` 对比度 ≥4.5 后选色：例如暖瓷 `#FCE2AE`、石墨 `#4A3A1B`、经典 `#3D3217`，实测对比度在计划执行时脚本验证并记录 ≥4.5:1）——**推荐直接多登记 1 个 `notice_card_pressed` palette 字段**让四态按压反馈都明确且对比度可证）。边框圆角 r16 保持。
   - 点击回调 `record_btn_clicked` 逻辑不动（非 IDLE 进会话页 `desk_rec_show(true)`；IDLE 校验存储后 `ui_rec_request_toggle()`），保持触屏点击与既有录音控制线程交互路径不变。
2. **暂停态与状态卡文字**：
   - 显式取 `buzz_recorder_state()` 分三态：
     - `PAUSED`：标题 `已暂停 · %s`（`ui_format_duration(buzz_recorder_elapsed_ms(), ...)`），副文案 `双击录音键继续`；圆底 `D_ACTION`、内显示新加的线性 `DESK_ICON_PAUSE`（`22px`，墨黑 `D_ON_ACTION` 色）；标题与副文案色 `D_NOTICE_TEXT`（副文案 `text_opa` 设为 `LV_OPA_COVER` 不再用 194 半透明以保证 6.65:1 对比度）；箭头色 `D_NOTICE_TEXT`。
     - `RECORDING`（及其他非 IDLE 非 PAUSED 活动态）：沿用 `录音中 · %s`＋`返回录音页查看、暂停或标记`，红圆底白麦风，标题／副文案 `D_DANGER_TEXT`（副文案 `text_opa` 改 `LV_OPA_COVER` 与原型一致保证可读对比度）。
     - `IDLE`：原逻辑（含存储不可用灰卡）。
   - `s_record_sub` 字宽：13 字 11px ≈ 143px，`texts` flex_grow 分配空间充足（见 §2-7 预算 >200px）；给 `s_record_title`／`s_record_sub` 设 `lv_label_set_long_mode(LV_LABEL_LONG_DOT)` 和最大宽 `LV_PCT(100)` 防止极端字符超宽。
3. **20 柱实时电平微柱（5Hz、复用 100ms 模型泵、严格脏检查）**：
   - 在 `record_button_create` 中创建 `s_meter`（固定 `98×20`，`pad_all=0`、`bg_opa=0`、`radius=0`、`scrollable=false`、`clickable=false`），建完后 `lv_obj_move_to_index(s_meter, 2)` 插到圆底（0）与 `texts`（1）之后、`s_record_arrow` 之前的 index 2 位置（初始创建顺序：圆底 0、texts 1、arrow 2 → 建 meter 追加为 index 3 → `move_to_index(meter, 2)` 后顺序变为 `圆底 0、texts 1、meter 2、arrow 3`，验证 arrow 仍在最后）。
   - `s_meter_bars[20]` 预建为普通 `lv_obj`（无 flex 布局容器内手动 `lv_obj_set_pos`）：每根宽 `3px`、横向步距 `5px`（`x = i*5`，19×5 + 3 = `98px` 精确填满容器宽，与 HTML `20×3 + 19×2` 完全等价），`radius=2`、边框 0、`clickable=false`、`scrollable=false`。
   - 刷新函数 `h1_meter_update(const device_snapshot_t *snapshot)`（由 `desk_home_render` 末尾调用）：
     - 活动条件 `active`：`desk_shell_current() == DESK_PAGE_HOME && !desk_rec_is_active() && !screen_pwr_is_off() && st == BUZZ_REC_STATE_RECORDING && !ui_toast_is_visible() && !ui_ota_overlay_is_visible() && !desk_overlay_is_blocking() && desk_med_overlay_is_visible() == false`。
     - 整体显示／隐藏：`meter_want_hidden = (st == IDLE)`（暂停时也显示扁平灰柱与原型一致！所以 `hidden` 仅在 `st==IDLE` 或非活动会话页隐藏？原型 `home-v2-h1-paused` 暂停卡显示了灰色平线；空闲卡隐藏 meter。因此：`st==IDLE` → `meter` `hidden=true`；录音中／暂停 → `meter` `hidden=false`；离开主页虽按钮容器隐藏但 meter 子对象也确保在暂停／离开时压平，不耗能）。每次只在与缓存状态不同才调 `lv_obj_set_hidden`。
     - 非 `active` 分支：若 `s_meter_flat != true`，把 20 柱设为 `height=3`、`pos y=17`、`bg_color=D_CONTROL_BORDER`，记录 `s_meter_flat=true` 并 return；若已 `flat` 直接 return（**零 LVGL 调用**）。
     - `active` 分支：若距上次更新 `< 200ms`（`lv_tick_get() - s_last_meter_ms < 200u`）直接 return；更新 `s_last_meter_ms = now`；若 `s_meter_flat` 为真先清标记。
     - 电平取值（避开 `level_peak()` 的 sim 序号消耗）：优先读只读 `buzz_recorder_level()`（或查看 `device_model`／`buzz_recorder` 是否已有模型快照电平字段——实施前 grep `level` 于 `device_model.h`／`buzz_recorder.h` 确认是否有现成已发布峰值缓存，有则首选共享缓存，没有再退到只读 `buzz_recorder_level()`；并在注释说明不调用递增序号的 `level_peak` 以免干扰会话页电平序列）。
     - 柱高映射：复用 `desk_rec.c` `bars_render` 使用的 `lvl` 映射口径（先看其实现：若它把 0..100 映射为高度百分比，H1 把同一相对强度映射到 `3..20px` 整数高度：维护一个 20 槽环形历史数组 `uint8_t s_lvl_hist[20]`，每次 200ms 采样压入新峰值并左移历史，柱 `i` 对应 `s_lvl_hist[i]` → 和录音会话页一样的滚动历史波形效果！滚动历史比纯当前相位更好看也更真实——推进只在采样拍发生，每拍计算 20 根高度并只在高度或颜色变化时 `lv_obj_set_size`／`lv_obj_set_pos`；由于 `y = 20 - h` 底对齐只需改 `y` 和 `height` 或用 `lv_obj_set_pos`+`set_height`）。暂停时清历史为 0 并一次性画灰平线。离开主页再回来时若仍在录音中可立即按缓存历史绘制活动柱。
4. **统计卡微仪表（外框 `h70/62` 不动）**：
   - `stat_card_create` 现有卡片改为按 H1 布局：保留 `label`（顶）与 `value`（`FONT_DESK_BODY_STRONG` 16px 或现用 `FONT_TITLE` 15px——原型映射为 `FONT_DESK_BODY_STRONG` 16px，用 `FONT_DESK_BODY_STRONG`）左列文字；设置 `lv_label_set_width(..., 尺寸上限)` 保证右端在右上徽章左侧至少 8px。
   - 右上徽章 `s_stat_badge[2]`：`28×28`、`radius 10`、`top:8/right:12`（用 `lv_obj_align(..., LV_ALIGN_TOP_RIGHT, -12, 8)`，关闭卡内 column flex 对该徽章的影响：把徽章加 `LV_OBJ_FLAG_FLOATING` 或在 flex 卡中最后 `move` 并加 `IGNORE_LAYOUT`，确保绝对坐标不被 flex 挤动——**统一加 `LV_OBJ_FLAG_FLOATING`** 最干净）。卡内原有 `label`/`value` 的 column flex 布局 padding 改为 `top:8, left:12, right:12, bottom:8`、`pad_row=4`；`label` 高 `16px`（`FONT_CALLOUT` 12px）、`value` 高 `18px` 行高 `font` 16（label `18px` line-height 用 `lv_obj_set_height` 固定控制），数值行底实测到细轨顶 ≥8px。
   - 徽章内各预建两个或三个线性图标 canvas（或直接预建全部候选小图标 canvas 各 16px 放徽章内、按状态 `hidden` 切换，每个 canvas 创建一次后 `recolor`）：存储卡放 `DESK_ICON_SD`（常态蓝 `info_bg`/`info_text`，存储异常／无卡时可切 `amber` 徽章底＋`alert` 图标或直接保持 SD 蓝＋值变红字，原型是 SD 徽章换 `amber` 底＋`alert` 图标——预建 `SD` 和 `ALERT` 两个 16px canvas 切换 `hidden` 即可）；待同步卡预建 `DESK_ICON_NAV_SYNC`（16px，`amber` 徽章底）与 `DESK_ICON_CHECK`（16px，`success` 绿徽章底），`pending==0` 切绿勾、否则切琥珀双箭头。
   - 存储底部细轨 `s_storage_bar_track`（`lv_obj` 高 `4px`、`radius=2`、轨道色 `D_CARD2`、`LV_OBJ_FLAG_FLOATING`、宽 = 卡内宽减 24、`left=12`）＋内嵌填充子条 `s_storage_bar_fill`（高 4、宽按 `free_pct` 比例、色 `D_SYNC`／蓝 token），`bottom` 位置：modern 卡片高 70 → `y=58`（距底 8、距数值行底 46 有 12px）；classic 卡片高 62 → `y=50`（距底 8? 原型 classic bottom 4 → 顶 `54`，距数值行底 46 为 8px —— 按计划公式统一：`bar_y = stat_h - (modern ? 12 : 8)` 得到 modern `58`（顶 58、底 62、距卡底 8）与 classic `50`（顶 50、距值底 46 为 **4px 不够 8**！）。重新核对 HTML 实测值：HTML 原型验证过 classic `bar.top - val.bottom >= 8` 通过！原因是 HTML 中 `padding:8px 12px`、label 行高 16 → `8+16=24`、value `margin-top:4` 顶 28 高 18 → value 底 `46`；classic 卡高 62、`bar bottom:4` → `bar` 顶 = `62 - 4 - 4 = 54`，`54 - 46 = 8px` 达标（下面距卡底也是 4px）！而 modern `bottom:8` → 顶 `70 - 8 - 4 = 58`，`58 - 46 = 12px`、底距卡底 8px。所以 C 公式精确为：**bar 顶 `y = stat_h - (modern ? 12 : 8)`** —— 算一下：modern `70-12=58` ✔；classic `62-8=54` ✔！底 `bottom` 字段用 `lv_obj_align(bar, LV_ALIGN_BOTTOM_LEFT, 12, -(modern ? 8 : 4))`（偏移负值为底边距），直接对应 HTML 的 `bottom:8`/`bottom:4`，简单不易算错！）。
   - 数值标签宽度：`width` 固定上限 = 卡宽 - 左右 padding - 徽章宽 - 间距（如 `LV_SIZE_CONTENT` 加 `max-width`：LVGL label 用 `lv_obj_set_width(val, 136)` + `LV_LABEL_LONG_DOT`，卡宽 `210px`（`(432-12)/2`）→ 内左 12 到徽章左（右偏 `12+28=40` 即 x=170）之间宽 `170-12-4 = 154px`，给 `value` 固定宽 `148px`（4 的倍数）＋`LV_LABEL_LONG_DOT` 绝对不会碰徽章，`label` 也同宽 `148px`）。
   - **统计卡点击与触摸**：两个统计卡根 `lv_obj` 显式 `lv_obj_set_clickable(card, false)`、`scrollable=false`，所有子容器与图标 canvas `clickable=false`，不再白吞触摸（也不加跳转动作）。
5. **最近行精修（外框高 `64/54` 不动）**：
   - 预建左侧 `32×32` 圆角 `10` 徽章容器（`D_CARD2` 底、`radius 10`、不能 flex 挤压设固定宽 32）内嵌 `18×18` `DESK_ICON_WAVE` 线性 canvas（不可点、存一次 `desk_icon_create`、换肤 `recolor` `D_TEXT`），取代原 `LV_SYMBOL_LIST` 标签（原 `s_recent_icon` label 可删除并改为持有 canvas 指针，或复用 `s_recent_icon` 指针指向新容器/图标统一管理）；存储异常分支徽章图标可切 `DESK_ICON_ALERT`（预建第二个 18px canvas 切换 `hidden`）。
   - 中间文件名／日期 meta 列沿用 `flex_grow=1` 宽 0 与 `LV_LABEL_LONG_DOT`，`clickable=false`。
   - 右侧 `s_recent_state` 改为套在 `24px` 高 `pill` 容器（全圆角、左右 pad `8px`、`FONT_CALLOUT` 12px）中的 label：外层 pill `lv_obj`（`clickable=false`、`bg` 按同步状态 `success_bg`／`card2`）包 `s_recent_state` label（文字颜色 `success`／`text2`、文案仍用原 `✓ 已同步`／`待同步`／空串——文案为空时把外层 pill 也 `hidden` 避免空圆角框）；保证原 `font` 切回 `FONT_CALLOUT` 固定 12px。
   - 最近行根 `s_recent` 与所有子对象显式 `clickable=false`、`scrollable=false`（本版不开放点击跳转）。
6. **顶栏线性 BT 图标与电量对齐**：`status_bar_create` 左侧原 `s_ble_dot`（7px 圆点）替换为 `14×14` `desk_icon_create(..., DESK_ICON_BT, 14, D_TEXT2)`（变量改为 `lv_obj_t *s_ble_icon`），`s_ble_label` 保持原文案逻辑（`desk_ble_status_text(snapshot)`，文字本身已明确区分“BLE／BLE 可连接／BLE 已连接”）。`desk_home_render` 里只在 BLE 颜色或文案变化时更新 `recolor` 与 label（用缓存上一状态色值比较，避免每 100ms 重刷 canvas 像素缓冲——`recolor` 会循环全部像素并 invalidate，必须做变化守卫！右侧电量电池壳原逻辑保留，给 `%` label 设固定最小宽或右对齐减少跳动）。
7. **H1 字库**：本部分固定文案零新增 `fontcheck` 字符（已实测 0 缺字），使用现成 `FONT_*` 字库。
8. **H1 页面刷新钩子与性能**：`desk_home_render` 在快照未变时可早退，但 H1 电平依赖实时录音电平变化（快照电池/文件未变时也要刷新电平），所以 `desk_home_render` 结构调整：保留原有按快照变化刷新文字／卡样式的主体守卫，把 `h1_meter_update()` 放在早退**之前**或单独不受哈希早退跳过（电平自身有 200ms 节流与高度脏检查，空闲态已 flat 后零 LVGL 调用），确保后台录音音量变化时主页电平照常跳动、又不在静止空闲页产生重绘负担。

### Phase 4：Part 3 —— 汉诺塔模型、游戏页、入口卡与通关特效

#### 4.1 纯模型 `firmware/main/hanoi/hanoi_model.h` / `.c`
- 数据类型（纯 `stdint.h`/`stdbool.h`/`string.h`，不含任何 ESP／LVGL／med 头）：

```c
#define HANOI_PEGS 3u
#define HANOI_MAX_DISKS 6u
#define HANOI_MIN_DISKS 3u
#define HANOI_HISTORY_CAP 128u

typedef struct {
    uint8_t n;                       // 3..6 层（通用支持 1..6 供穷举测试）
    uint8_t peg_h[HANOI_PEGS];        // 各柱当前盘数 0..n
    uint8_t pegs[HANOI_PEGS][HANOI_MAX_DISKS]; // 底→顶存盘编号 1..n
    uint8_t history[HANOI_HISTORY_CAP];       // 合法移动编码 from*3+to（环形）
    uint8_t hist_head;               // 下一次写入环形下标 0..127
    uint8_t hist_count;              // 当前有效记录 0..128
    uint32_t moves;                  // 净移动步数（合法 +1、撤销 -1 下限 0）
} hanoi_model_t;                     // sizeof 约 148 B（<300 B 静态断言）
```

  （`n` 允许 `1..6` 供 `n=1..6` 穷举测试，UI 只提供 `3..6` 四档；`hanoi_init` 对 `n==0 || n>6` 防御归一为 4 或返回 `bool` 参数错误——推荐 `bool hanoi_init(h, n)` 校验 `1<=n<=6` 返回 false 不修改状态，UI 只传 3..6。）
- API（纯同步、无动态内存）：
  - `bool hanoi_init(hanoi_model_t *h, uint8_t n)`：清空各柱按底大顶小放 `n..1` 到 A 柱，`moves=0`、`hist_head=hist_count=0`。
  - `void hanoi_reset(hanoi_model_t *h)`：按当前 `n` 重置（等价 `hanoi_init(h, h->n)`）。
  - `uint32_t hanoi_min_moves(uint8_t n)`（`n<=30` 安全 `(1u<<n)-1`）。
  - `bool hanoi_is_won(const hanoi_model_t *h)`（`peg_h[2] == n && n > 0`）。
  - `bool hanoi_can_change_level(const hanoi_model_t *h)`（`moves == 0 || hanoi_is_won(h)`；也可校验 `hist_count==0`? 原型规则用 `moves>0 && !won` 禁用——若用户移 1 步再撤销 1 步回初始，`moves` 回到 0 但 `hist_count` 也回到 0（环形缓冲按 pop 减少 `hist_count`），所以 `moves==0` 与 `hist_count==0` 在只减 pop 语义下一致；注意若超过 128 步历史被丢弃到 0 而 `moves>0` 则以 `moves==0 || won` 为准与规则表一致）。
  - 移动结果枚举 `hanoi_move_result_t { HANOI_MOVE_OK, HANOI_MOVE_SAME, HANOI_MOVE_OOB, HANOI_MOVE_EMPTY, HANOI_MOVE_ORDER }`：`hanoi_try_move(h, from, to)` 校验柱号 `0..2`（越界返回 `OOB` 零改写）、`from==to`（`SAME` 零改写）、源空（`EMPTY` 零改写）、目标顶盘存在且移动盘编号大于目标顶盘（`ORDER` 零改写，注意盘编号 **1 最小 n 最大**，移动盘 `d > top` 即大盘压小盘非法）；合法则 `src[--peg_h[src]]` 取出 `d` 放入 `dst[peg_h[dst]++]`，写环形 `history[hist_head]=from*3+to; hist_head=(hist_head+1)%128; if(hist_count<128) hist_count++;`，`moves++`，返回 `OK`。**超 128 丢弃最旧记录时 `moves` 不重置**（继续累加真实净移动次数）。
  - `bool hanoi_undo(hanoi_model_t *h)`：`hist_count==0` 返回 false 零改写；否则由 `hist_head` 回退一个槽读出最后移动 `code`（`f=code/3, t=code%3`），`hist_count--`（不 `head` 前进），把 `t` 顶盘弹回压入 `f` 柱，`moves = moves>0 ? moves-1 : 0`，返回 true。逆向移动在汉诺塔中天然合法（刚从 `f` 移到 `t` 的盘是该次落盘后 `t` 的顶盘，原路放回 `f` 必合法——可在测试里穷举验证每步 undo 后所有柱严格底大顶小）。
  - 查询辅助（可选 inline 于头）：`hanoi_top_disk(const h, peg)`、`hanoi_disk_at(const h, peg, idx_from_bottom)`、`hanoi_hist_count(h)`（供测试断言 128 上限与环形写指针）。
- 模型不存 `selected`／`confirm_reset`／`notice`（这些是 UI 视图临时态，放 `desk_hanoi.c`），也不存任何动画字段，模型体积约 `3+3+18+128+2+4 = 158 B`（加对齐 <160 B），加 `_Static_assert(sizeof(hanoi_model_t) < 300u, "hanoi model too large");`。

#### 4.2 宿主模型测试 `firmware/test_host/test_hanoi_model.c`
- 加入 `test_host/Makefile`：`TESTS` 末尾加 `test_hanoi_model`，显式规则仿照 `test_rec_meter` 风格，并**把 `test_hanoi_model` 加进下方 `$(filter-out ...)` 排除列表**（Makefile 注释明确要求，避免 macOS make 3.81 与模式规则重复配方冲突）。
- 测试用例（`test.h` 的 `CHECK` / `CHECK_EQ_INT` 宏）：
  1. 初始化与基本移动：初始 A 柱底→顶 `[n..1]`、最少步数 3/4/5/6 对应 7/15/31/63；`from==to`／越界／空柱起点返回对应码且整个 `hanoi_model_t` 结构体 `memcmp` 零变化（含 `moves`／history 零改写）；移到空柱合法、大盘压小盘拦截且 `memcmp` 不变、小盘压大盘合法。
  2. 完整两拍合法序列与通关判定：按标准递归序列完成 `n=3`（7 步）、`n=4`（15 步）每一步合法、最终 `hanoi_is_won` 为真且 `moves==min`；构造非最短 17 步解（`B→A→B` 往返 detour 与原型一致）`won` 为真且 `moves==17 > min`。
  3. 撤销语义：无记录撤销返回 false 状态零变；穿插非法尝试后撤销仍撤销最近一次合法移动；通关后撤销回到 `won=false` 且 `moves-1`；连续撤销到初始后 `moves==0`、`hist_count==0`；把 C 柱一盘移走后 `won` 立即变 false。
  4. 128 步环形上限与快照一致性：固定种子 LCG 随机选合法移动连走 **250 步**（每步前把棋盘存入静态快照数组 `uint8_t snaps[251][3][6]` 及柱高数组），断言 `hist_count==128`；随后连续撤销 128 次，第 `k` 次（`0..127`）撤销后棋盘与快照第 `249 - k` 步**之前**的状态（即第 `249-1-k`? 仔细对齐索引：第 `i` 次移动前快照为 `before[i]`（`i=0..249`，`before[0]` 为初始 0 步状态）；执行完第 `i` 次移动后处于 `after[i]`；撤销最后一步应回到 `before[249]`（做完前 249 步的状态，也就是第 249 次移动前的快照）。因此第 `k` 次撤销（`k=0..127`）后应等于 `before[249 - k]`，且 `moves == 250 - (k+1)`（第 1 次撤销后 `moves=249`，`250-1=249` 对！所以 `moves == 249 - k` 等价 `before[249-k]` 对应的净步数 249-k）——测试直接比较 `moves == 249u - k` 与棋盘等于 `before[249-k]`，最后第 128 次（`k=127`）回到 `before[122]`、`moves==122`！同时检查环形缓冲在覆盖旧记录后无错位；随后第 129 次撤销返回 false 且整个模型结构体 `memcmp` 不变。换多组随机种子重复跑 20 组确保环形指针边界（`hist_head` 回绕多圈）正确。
  5. **`n=1..6` 全空间状态图穷举（BFS）**：用 `visited[729]`（`uint8_t` 数组，`3^6=729` 上限静态分配）＋定长 `uint16_t queue[729]`，把每个柱盘分配状态编码为 `base-3` 整数（`sum(disk_peg[d] * pow3[d])`，`pow3={1,3,9,27,81,243}`）：任意给 `n` 个有标号盘各分配一根柱号（`3^n` 种编码），把同柱盘按编号从小到大排好即为唯一合法棋盘（底大顶小）——BFS 从初始状态出发按所有 `from≠to`（`3×2=6` 个方向）调 `hanoi_try_move`，若 `OK` 则解码回 base-3 编码检查未访问并入队，同时每次落子校验：①所有盘号 `1..n` 恰好各出现一次无丢失无重复；②每柱从下往上盘号严格递减（底大顶小）；③`hanoi_undo` 单步可逆回原状态（在每个新发现状态测试一次“克隆→undo→memcmp 等于克隆前父状态”？注意克隆体 undo 只撤最后一步会回到某父状态而非所有父状态——改为验证“新状态直接执行 `try_move(to,from)` 能合法回到父状态”对于刚从 `f→t` 的移动成立：刚移到 `t` 顶的盘一定是当前顶盘，从 `t→f` 若 `f` 顶盘大于它必合法——测试验证这条单步可逆性质即可！）。BFS 结束后统计 `visited` 中 1 的个数，断言恰好等于 **`3, 9, 27, 81, 243, 729`**（合计 1,092），即所有理论合法配置均可达、无越界写入。
  6. 结构与边界：`_Static_assert` 或运行时 `CHECK(sizeof(hanoi_model_t) < 300u)`；`hanoi_can_change_level` 在 0 步、进行中、撤销回 0 步、通关、通关后撤销各状态符合规则；非法 `n` 初始化拒绝。

#### 4.3 游戏页 `desk_hanoi.c/.h` 与外壳／调试接线
- **集成点精确清单**：
  - `desk_shell.h`：`DESK_PAGE_HANOI` 追加在 `DESK_PAGE_APPEARANCE` 后、`DESK_PAGE_COUNT` 前（用 `#ifdef BEECORD_HAS_HANOI` 还是无条件在 2.16 enum？`desk_shell.h` 只在 2.16 桌面源中使用——确认是否有 2.06 文件 include `desk_shell.h`：`scr_*` 用 `scr_shell.h` 不 include `desk_shell.h`；为保险枚举追加不受宏影响也行，但页面创建加 `#ifdef BEECORD_HAS_HANOI` 时若枚举被宏跳过则数组大小会变——**最简单可靠：枚举 `DESK_PAGE_HANOI` 无条件声明在 2.16 私有头 `desk_shell.h` 末尾**（2.06 根本不 include 此头），创建与跳转功能用 `#ifdef BEECORD_HAS_HANOI` 控制。这样所有 `DESK_PAGE_*` 常量值固定，sim 断言简单。实施时先 grep 确认没有 2.06 源 include `desk_shell.h` 作为兜底）。
  - `desk_shell.c`：`s_pages[DESK_PAGE_HANOI]` 用 `page_obj_create` 创建并 `desk_hanoi_create`；`nav_update` 中二级页归并条件加入 `s_current == DESK_PAGE_HANOI` → `DESK_PAGE_WIDGETS`；`desk_shell_refresh_theme()` 调 `desk_hanoi_apply_theme()`（取消庆祝＋刷新主题样式＋按模型静态渲染）；`desk_shell_render()` 调 `desk_hanoi_render()`（内部轻量哈希／版本守卫＋FX 中断兜底检查）。`s_nav_defs[5]` 顺序不动。
  - `desk_console.c`：`ui page hanoi` 分支调 `desk_shell_navigate(DESK_PAGE_HANOI)`，帮助与用法字符串补 `hanoi`（还有现有 `widgets`／`med` 在用法提示里缺漏顺手补齐不影响功能，帮助字符串含中文若加新字需过 `fontcheck`——注意 `fontcheck` 也扫 `main/ui/desktop/*.c` 所有字面量包括 `printf`！之前 `check_font_charset.py` 注释写明“日志/printf 也一并收入词表”！所以**任何新增的 `printf`/帮助字符串里的非 ASCII 字也会被 `fontcheck` 强制要求进 `charset.txt`**！实施时调试帮助字符串优先用英文/已有字，或跑 `fontcheck` 自动核对补全，别只算上屏文案）。这个坑非常关键，写进计划显眼位置！
  - `ui_nav_to_home()`（实体键回主页统一函数）已经走 `desk_shell_navigate(DESK_PAGE_HOME)` 时自动触发 FX 中止；若个别路径直接改 `s_current` 绕开 `navigate`（grep 确认只有 `desk_shell_navigate` 改 `s_current`），由 FX 33ms 步进自检与 100ms `render` 检查双保险兜底。
- **页面静态布局与对象池（全部在 `desk_hanoi_create` 一次预建）**：
  - 沿用页面根 `page`（宽 `LV_PCT(100)`、底部让位由外壳 `s_pages` padding 处理——参考 `desk_med.c` 的 `subHead`／`med` 页面骨架如何与 `DESK_PAGE_MED` 共用底部导航：读 `desk_med.c` 页面骨架（`subpage-content` 对应 C 结构）实现与 `DESK_PAGE_MED` 完全一致的页面容器尺寸与底部间距，保证底部五项导航留在原位置且汉诺塔高亮“小组件”）。
  - 页头（`height = desk_theme_page_head_height()`）：左侧返回按钮 `‹ 小组件`（复用 `desk_med` 返回按钮样式与 `data` 回调 `desk_shell_navigate(DESK_PAGE_WIDGETS)`，热区 ≥48px），右侧步数 label `步数 X · 最少 M`（`FONT_CALLOUT`／`FONT_MED_PLAN` 视字号定，避免覆盖录音胶囊）。后台录音（含暂停，`buzz_recorder_state() != IDLE`）时显示页头右侧录音胶囊按钮 `s_rec_btn`（高 48px 透明热区、内嵌高 34px 红色胶囊视觉框＋麦克风小图标／文字＋计时 label `mm:ss` 或 `hh:mm:ss`），点击调 `desk_rec_show(true)`（查看会话，不直接停录）；无录音时隐藏 `s_rec_btn` 且步数 label 回到最右。录音计时刷新挂在 `desk_hanoi_render` 的 1s 秒变守卫（记录上次显示秒数，秒变才更新文字，或复用 100ms 泵内 `elapsed_ms/1000` 变化判断）。
  - 内容区 column flex（间距 8px、`pad_all=0`、`bg_opa=0`）：
    - 棋盘卡片 `s_board`：`flex_grow=1`、宽 `LV_PCT(100)`、最小高 0、`D_CARD` 底、圆角 14、暖瓷 1px `D_LINE` 边（`D_CARD_BORDER`）、`pad_all=4`（对齐原型 `.hanoi-board` `padding:4px`）、row flex、`pad_column=6`、本身不滚。3 个整列按钮 `s_pegs[3]`：`width=0; flex_grow=1`（DS §6-13 等分规则）、高 `LV_PCT(100)`（或 `height` 100% 填满行交叉轴）、`radius=10`、边框 `2px`（未选中 `LV_OPA_TRANSP` 或透明边框宽度仍占 2px 防选中跳动——原型 CSS 始终 `border:2px solid transparent` 选中只改色，**C 也固定 `border_width=2` 只切 `border_color` 透明度，这样选中/取消按钮内尺寸零跳动！**）、`bg` 透明／选中 `D_AMBER_SOFT`、选中边框 `D_AMBER`（accent `#F5A623`? 原型 `--amber` 暖瓷 `#8a5200` 石墨 `#f5a623` → 对应 palette `accent` 字段（暖瓷 `0x8A5200` 石墨 `0xF5A623` classic `0xF5A623`）——用 `D_ACCENT` 与原型精确一致！）。每柱按钮 `LV_EVENT_CLICKED` 回调 user_data 传柱号 `(void*)(intptr_t)p`。
      - 柱内装饰（每柱固定预建）：柱杆 `lv_obj`（宽 5、上下定位 bottom 23/top 4 手动坐标——柱按钮高随 flex 变但可用 `lv_obj_align` 顶部底部拉伸或按实测柱内高计算固定 y；为精确对应原型：柱内可用高 Hp，`rod` 设 `height = Hp - 4 - 23` 用 `LV_PCT` 或更新时设高，`bottom` 对齐标签上方——用 `lv_obj_align(rod, LV_ALIGN_TOP_MID, 0, 4)` 固定 top 4，高度 `Lv_obj` 高度更新时刷新一次）、底座 `lv_obj`（宽占柱宽 72%、高 `4px`、bottom 20、`control_border` 色）、标签 `lv_label`（`A`／`B`／`C · 目标`，高 18、bottom 0、水平居中、`FONT_BODY`／`FONT_CALLOUT` 12px，C 标签色 `D_ACCENT` 琥珀强调）。每个柱预建 `6` 个圆盘 `lv_obj`（总共 `3×6=18` 个槽位归属柱容器或棋盘容器——放**棋盘容器下**用 `LV_OBJ_FLAG_FLOATING` 或放在各自柱按钮下但坐标相对柱按钮计算：放柱按钮下最方便 `bottom` 定位与热区归属，圆盘 `clickable=false`、`scrollable=false`）。
      - 圆盘槽位映射：按模型 `pegs[p][idx]`（`idx` 底起 0..柱高-1）把对应圆盘 `lv_obj` 摆到柱内：宽 `40 + 11*size`、高 `barH`（n≤4:22、n=5:19、n=6:15）、`bottom = 27 + idx*(barH+gap) + (lifted?9:0)`、`left` 水平居中（`lv_obj_align(disk, LV_ALIGN_BOTTOM_MID, 0, bottom_offset)`——注意 LVGL `LV_ALIGN_BOTTOM_MID` 的 `y_ofs` 正数向下、负数向上，写 `-bottom_px`！实施时用 `lv_obj_set_pos` 计算 `x=(peg_w - disk_w)/2`、`y=peg_inner_h - bottom_px - disk_h` 直接像素定位最直观无方向歧义，用 `lv_obj_get_content_width/height` 得内尺寸），`bg_color = 圆盘 6 色表[size-1]`（`#64D2FF/#30D158/#F5A623/#BF5AF2/#FF6B72/#0A84FF` 固定常量数组），顶盘抬起时 `border_width=2`、`border_color=D_ACCENT`，未抬起 `border_width=1` 深色或 0（原型有 1px `rgba(0,0,0,.16)` 边框，C 设 1px 深灰或 0 按截图核对清晰度；选中抬起 9px 加 2px 琥珀框与原型一致）。未用槽位（`idx >= peg_h[p]`）设 `hidden=true`（注意选中抬起只作用该柱最顶盘 `idx==peg_h-1`）。圆盘宽度差异最大 `40+11*6=106px`、柱热区内宽约 `137px`，106px 圆盘两侧各留约 15px 柱内空间不溢出。
    - 反馈条 `s_fb`：固定高 `32px`、宽 `LV_PCT(100)`、圆角 `10`、`pad_column=4`、row flex 水平居中、边框 0、`clickable=false`；内部左侧 `s_win_crown`（`lv_image` `18×18` `clickable=false`，平时 hidden）＋文字 label `s_fb_label`（`FONT_MED_PLAN` 或 `FONT_BODY` 13px，单行 `LV_LABEL_LONG_CLIP`）。反馈样式态（常态透明底 `text2` 色／`info` 选中琥珀字／`warn` `notice_bg` 底 `notice_text` 字／`ok` `success_bg` 底 `success` 字）与原型 6 种文案一一对应（包括重开确认 `“确认重开”` 弯引号、非法保留选中柱名、空柱提示、录音中常态提示 `后台录音中 · 游戏静音，点柱移动`、完美 `完美通关！X 步`、普通 `已通关！X 步（最少 M 步）`）。字符串缓冲 `char[96]` 在栈上拼好立即 `lv_label_set_text`（LVGL 内部拷贝），不存栈指针。
    - 难度行 `s_diff_row`（高 48px、row flex、间距 8、宽 100%）：4 个按钮 `3 层`／`4 层`／`5 层`／`6 层`（宽 0 `flex_grow=1`、高 48、文字 `FONT_BODY_STRONG`／`FONT_BODY` 13/14px——原型 `.hanoi-btn` modern 14px → C 用现成 `FONT_DESK_BODY` 14? 14px Regular 是 `FONT_SUBTITLE` (`cjk14`)、14px Bold 没有（13b 是 13、16b 是 16）！用 **`FONT_SUBTITLE`（14px Regular，`cjk14`）或 `FONT_BODY_STRONG`（13px Bold，`cjk13b`）**——原型按钮 `font-weight:600`，C 选 `FONT_BODY_STRONG`（13px Bold）视觉最贴近且现成字库！计划明确按钮字 `FONT_BODY_STRONG`（`ui_font_cjk13b`），选中态 `D_ACTION` 底 `D_ON_ACTION` 墨字、普通 `D_CARD2` 底 `D_TEXT`，禁用态加 `LV_STATE_DISABLED` 并设该状态文字 `text_opa` 或对象 `opa` 为 107（≈42%，对齐原型 0.42，固定高度仍 48px）。禁用逻辑统一 `!hanoi_can_change_level(h) && n != current_n` 或直接按原型 `${h.moves>0&&!won}` 全部难度按钮非当前禁用——原型 CSS 是 `${h.moves>0&&!won ? "disabled":""}` 连当前激活难度按钮也 disabled（CSS 中当前激活按钮也带 disabled 属性但样式 `.active` 保持琥珀高亮、`:disabled` opacity .42 在 HTML 截图里确实把选中 4 层按钮在中盘时也变淡了吗？回看之前读的 `hanoi-selected`／`invalid` 截图：截图里 4 层按钮仍是琥珀亮色不变淡！说明原型 HTML 里 `${h.moves>0&&!won?"disabled":""}` 实际生成属性位置或 `.active` 顺序导致 active 保持亮——看代码行 391：`class="hanoi-btn hanoi-diff${n===h.n?" active":""}" ... ${h.moves>0&&!won?"disabled":""}` 有 `disabled`，而 CSS `.hanoi-btn:disabled{opacity:.42}` 与 `.hanoi-btn.active{background...}` 都生效时 opacity 应 0.42——截图里 4 层按钮确实比其他禁用按钮亮很多，因为 amber 底即便 0.42 叠白底呈浅杏色（截图里 4 层正是浅杏色！回看 selected 图 `4 层` 按钮确实是浅杏色而 `3/5/6` 更浅灰！）。所以 C 用 `LV_STATE_DISABLED` + `opa` 0.42 即可，当前激活按钮虽然 disabled 仍保留琥珀 `bg_color` 样式叠加后呈同样浅杏色，handler 首行防御性检查 `can_change_level` 不执行重开即可，与原型像素一致）。
    - 操作行 `s_act_row`（高 48px、row flex、间距 8）：`撤销` 按钮（无 `hist_count` 时 `LV_STATE_DISABLED`、宽 0 `flex_grow=1`、高 48）与 `重开`／`确认重开`／`再来一局` 按钮（`confirm_reset` 或 `won` 时琥珀主按钮样式）。
  - 两拍交互与临时态（严格对齐 §6.2 规则表，含与原型微调同步后的取消确认规则）：
    - 静态 `int8_t s_sel = -1`、`uint8_t s_notice`（0 无／1 invalid／2 empty）、`bool s_confirm_reset`；模型静态实例 `static hanoi_model_t s_h`（BSS 常驻，RAM 跨页保留）。
    - 点柱 `p`：`s_confirm_reset=false`（任意柱点击取消重开确认）；按 §6.2 分支更新 `s_sel`／`s_notice`／调 `hanoi_try_move`；若发生 `!wasWon && wonNow` 且当前满足庆祝允许条件（见 §4.4）→ 调 `start_celebration()`（内部先 `stop_celebration` 清旧场再启动），否则 `render_hanoi()` 静态刷新。注意：庆祝期间用户点柱若改变了模型棋盘，`render_board` 立即按新模型摆盘（动画叠加层不锁输入、不缓存旧棋盘遮挡模型），若 `wonNow` 仍为真且非新通关跃迁不重启庆祝，让在播庆祝自然收尾或被新跃迁重启；若 `!wonNow` 立即 `stop_celebration`。
    - 点难度 `n`：若 `s_confirm_reset` 为真先取消确认态（“其他控件取消确认”——同步在 HTML `hanoi-diff` handler 里补上该清理，即使该难度因 disabled 在浏览器不派发 click，C 层规则明确）；若 `!hanoi_can_change_level(&s_h)` 直接刷新提示条返回不清棋局；否则 `stop_celebration()`、`hanoi_init(&s_h, n)`、清 `s_sel/notice/confirm_reset`、静态渲染。
    - 点撤销：`stop_celebration()` 先停庆祝；`s_confirm_reset=false`；`hanoi_undo(&s_h)` 成功则 `s_sel=-1, s_notice=0`；静态渲染。
    - 点重开：若 `s_h.moves > 0 && !hanoi_is_won(&s_h) && !s_confirm_reset` → 进入确认态 `s_confirm_reset=true`、`s_sel=-1`、`s_notice=0`、反馈条切 `warn` 文案（此时尚未清棋，无需 stop_celebration，但此刻本未通关无 FX）；否则（0 步无副作用直开、确认二次点击、或已通关“再来一局”）→ `stop_celebration()`、`hanoi_reset(&s_h)`、清临时态、静态渲染。
    - 返回／离开页：返回按钮直接 `desk_shell_navigate(DESK_PAGE_WIDGETS)`；`desk_hanoi_apply_theme()` 检测 `desk_shell_current() != DESK_PAGE_HANOI` 时清 `s_sel=-1`、`s_notice=0`、`s_confirm_reset=false`（**统一所有离开路径都清临时选中与确认态**，并保留 `s_h` 棋局／步数／撤销栈；UX 文档写“清除临时选中与重开确认态”，这里按文档做严格一致）。

#### 4.4 通关视觉特效（L3）C 详细设计

- **层级与父容器**：`s_fx_layer` 建在 `s_pages[DESK_PAGE_HANOI]` 页面根下（不是 `lv_layer_top`！），加 `LV_OBJ_FLAG_FLOATING` 不参与页面 flex 布局，尺寸与位置覆盖棋盘卡片（或棋盘卡片加反馈条的内部区域），位于页面普通容器内 → z 序低于底部导航 `s_nav`（因为 `s_pages` 整体在 `s_container`，`s_nav` 在其上层）、低于 `lv_layer_top` 的提醒／关机／格式化／OTA／toast 与熄屏黑层。`s_fx_layer` `bg_opa=0`、`clickable=false`、`scrollable=false`、平时 `hidden=true`。
- **对象池（固定复用、零 `malloc`、禁 `lv_obj_clean`）**：
  - `s_fx_layer` 内 `20` 个纸屑圆角块 `lv_obj`（预建 `size` 按 index 固定为 `10×10`（`i%3==0`）或 `8×12`，`radius=2`、`clickable=false`、平时 `hidden`；注意 HTML 里 `.sq` 是 10×10、普通 8×12 一致）；因为纸屑只放在 `s_fx_layer` 内且坐标相对 `s_fx_layer` 计算，直接 `lv_obj_set_pos` 摆位置。
  - 活动皇冠 `lv_image` `s_fly_crown`（在 `s_fx_layer` 内，不用 scale，只 `lv_obj_set_size` 随离散源切换尺寸并用 `lv_obj_set_pos` 居中到目标点；`clickable=false`）。
  - 反馈条内静态皇冠 `lv_image` `s_win_crown`（`18×18`，属于反馈条 flex 子项）1 个，复用不建删。
  - 合计特效新增常驻 LVGL 对象数固定：`1 (fx_layer) + 20 (纸屑) + 1 (活动皇冠) + 1 (静态皇冠) = 23`（含 `s_fx_timer` 定时器 1 个非 LVGL 对象句柄）。连续通关 50 次、打断 50 次、换肤 100 次对象数与定时器数量绝对不变（`sim` 用 `--theme-cycles 100` 内置对象树计数和自定义 `--fx-cycles` 或 `expect-at` 辅助断言验证）。
- **纸屑安全包络（C 专用内接安全区，保证不越界不盖按钮，不依赖圆角裁剪性能）**：
  - 纸屑放在 `s_fx_layer` 内，`s_fx_layer` 精确等于棋盘卡片外框矩形（`lv_obj` 子对象默认可被父边界裁剪吗？LVGL 默认裁剪子对象绘制到父的 `coords` 矩形内，圆角外只多一点点直角——为避免直角探出圆角，`s_fx_layer` 尺寸设为棋盘内缩 4px 的内矩形，且粒子运动包络限制在内接安全矩形内：所有可见纸屑矩形四边严格满足 `left >= board_left + 16`、`right <= board_right - 16`、`top >= board_top + 16`、`bottom <= board_bottom - 16`，四边都离棋盘外沿 ≥16px > 圆角半径 14px → 纸屑矩形 100% 落在圆角矩形内部安全区，**永不接触圆角边界，无需开 `LV_OBJ_FLAG_CLIP_CORNER`**！）。
  - 参数公式（以棋盘卡片 `board_w`、`board_h` 实测值计算）：
    - 三柱发射中心 `ox[i]` = 三根柱热区在 `s_fx_layer` 内的中心 x（启动时从 `lv_obj_get_x(s_pegs[i])` 计算相对偏移，响应式准确）；起点 y0 = `board_h - 28`（内底上方 28px）。
    - `dx` 范围 `[-56, +56]`（三柱中心间距约 `140px`，相邻喷泉横向包络 ±56 有重叠交融但不贴边：最外 A 柱中心约 76px 减 56 再减纸屑半宽 5 = `15px`，加上起点微调保证距左边 ≥16px；实施时把 `dx` 上限取 `±48` 或按 `board_w` 夹紧 `[board_min_x - ox, board_max_x - ox]` 到安全区，公式里写死夹紧 `clamp(x0 + dx, 18, board_w - 18 - piece_w)`，夹紧值用整数安全边界 `18px`！）——**每个纸屑每帧的 `x` 与 `y` 在插值算完后统一 `clamp` 到安全矩形 `[18, board_w-18-piece_w]` × `[18, board_h-22-piece_h]`（顶部 18、底部留 22px 给底座标签区不糊死柱标，纸屑最多落到 y=`board_h-22-piece_h` 就淡出）**！用末端 `clamp` 一刀切保证**数学上不可能越出安全内接矩形**，比依赖轨迹公式估算更硬核可靠！
    - 垂直抛射抛物线：用分段线性插值（无浮点：`int32_t` 定点运算）`u`（0..1000 千分比进度）→ 上抛段（`u<420`）`y` 从 `y0` 线性／二次插值升到顶点 `y_peak = y0 - rise`（`rise` 在 `40..90px` 内按哈希分布，峰值顶点 `y` 再经 `clamp` 保底 ≥18），下落段 `y` 插值到 `y_end`（安全底）——每帧经安全 clamp 后位置平滑且永不越界。
    - 哈希函数与参数映射沿用原型确定性整数哈希 `hash = (i+11)*2654435761u`（C `uint32_t` 自然回绕与 JS `Math.imul` 完全等价！`>>>0` 无符号一致），颜色索引 `(hash>>16)%6` 用同一 6 色圆盘色板，深浅色翻页用 `(t_ms / 100u) & 1u` 奇偶切换浅一档常量 RGB565（预计算 6 个浅一档色值常数表，无运行期混色浮点）——纯整数相位函数，任何中断／跳帧后颜色与位置只由 `t_ms` 决定，无累积误差。
    - 透明度：LVGL `lv_obj` 不支持半透明子对象无开销？`lv_obj_set_style_bg_opa(obj, opa, 0)` 支持普通 `lv_obj` 填充透明度，软件 blend 直接算（小 8×12 矩形 20 个总面积不到 2,500 像素，blend 开销极小）；`opa` 按相位 `0→5%` 淡入、`5%→80%` 保持 255、`80%→100%` 淡到 0 整数线性计算。
- **单例暂停复用定时器与相位时间轴**：
  - 页面创建时 `s_fx_timer = lv_timer_create(fx_step_cb, 33, NULL)` 后**立即 `lv_timer_pause(s_fx_timer)`**（全局只此一个 FX 定时器，生命周期与页面相同永不删除，平时 paused）。
  - `start_celebration()`：先调 `stop_celebration()` 清理旧状态；检查允许条件（`page==HANOI && !desk_rec_is_active() && !screen_pwr_is_off() && 无任何提醒/系统/toast浮层可见 && 电量>=15` 且 `hanoi_is_won(&s_h)`）；预计算 20 粒固定参数到静态数组（根据当前 `board_w/h` 与 peg 中心计算并夹紧安全包络），记录 `s_fx_t0_ms = lv_tick_get()`、`s_fx_perfect = (moves==min)`、`s_fx_handoff_done=false`、`s_fx_active=true`；设置纸屑个数（完美 20、普通 16，未用槽位保持 hidden）；`s_fx_layer` 取消 hidden、活动皇冠取消 hidden 并按 perfect 选 40px 源、反馈条静态皇冠 `s_win_crown` 先 `hidden`（文字 `完美通关` 或 `已通关` 已经由静态渲染立刻写好）；`lv_timer_reset(s_fx_timer)` 后 `lv_timer_resume(s_fx_timer)`。
  - `fx_step_cb`（33ms，运行在 LVGL 定时器上下文即持 UI 锁）：
    1. 计算 `uint32_t t = lv_tick_get() - s_fx_t0_ms;`；检查统一中断条件（离开页／`desk_rec_is_active()`／熄屏／任一提醒、关机、格式化、OTA、toast 浮层可见／模型变 `!won`／电量低 <15）→ 命中调 `stop_celebration()` 并 return。
    2. 更新 C 柱落定回弹（`t` 在各盘 `delay=idx*18` 到 `delay+160ms` 窗口内把 C 柱对应圆盘 y 临时上移不超过 3px 再归位，结束后按模型标准位置摆盘）。
    3. 更新纸屑 20 粒相位与位置／`bg_opa`／翻面颜色（纯由 `t` 计算），非本粒窗口或透明度为 0 时隐藏该粒（或 `bg_opa=0` 但设 hidden 避免无效 blend）。
    4. 皇冠运动与离散换源（`t<239ms` 亮相段从上方 14px 淡入微移；`239≤t<500` 平移到反馈条静态皇冠槽中心——目标坐标从 `s_win_crown` 对象实时 `lv_obj_get_coords` 计算（静态皇冠虽先 hidden，LVGL 布局仍计算其坐标吗？**LVGL flex 会跳过 `HIDDEN` 子对象（`lv_flex.c` 已核实）→ 隐藏的 `s_win_crown` 不参与 flex 排布，其坐标会变成无效位置！关键坑！** 解决：静态皇冠不要靠 `hidden` 占位再显示，改用 **`lv_obj_set_style_opa` 或在飞行期用 `lv_obj_set_style_bg_opa`／图片 `opa=0`（`lv_obj_set_style_opa` / `lv_image_set_opa`）** 让它**始终参与 flex 布局占位**，飞行期设图片 `opa=0`（透明但布局框在原地），落位时设 `opa=255` 并隐藏活动皇冠！这样 flex 不会重排反馈条文字位置，静态皇冠坐标始终有效，也避免文字在落位瞬间左右移动重居中！这个坑太重要了——如果不提前想到，飞行时隐藏静态皇冠会让反馈条文字先左移居中、落位时又右移跳一下。计划采用“静态皇冠始终参与布局、用 `lv_image_set_opa`（或 `lv_obj_set_style_image_opa` / 对象 `style_opa`）切换 0/255”方案，HTML 原型里用的是 `visibility:hidden`（visibility:hidden 保留布局占位所以文字不动，原型没这个问题；C 对应 `LV_OPA` 或 LVGL 9 `lv_obj_set_style_opa(...,0)` 正好等价 CSS `visibility:hidden` 的布局保留语义！用 `lv_obj_set_style_opa(s_win_crown, 0, 0)` 对 `lv_image` 整对象含源图透明生效，`255` 恢复）**。
    5. 交接 `t >= 500`（且未交接过）：隐藏活动皇冠 `s_fly_crown`，设 `s_win_crown` 对象 `opa` 为 `255`，标记 `s_fx_handoff_done=true`（静态皇冠 DOM 文字不动、无位移跳变）。
    6. 收尾 `t >= 1200`：`finish_celebration()` = `lv_timer_pause(s_fx_timer)`、`s_fx_layer` 设 `hidden=true`（内部全部纸屑与活动皇冠一并隐藏）、确保 `s_win_crown` `opa=255`、`s_fx_active=false`（模型仍 `won` 静态绿条与文字保持；若已被中断走 `stop_celebration` 同样路径）。
- **统一中止 `stop_celebration()`（幂等）**：`lv_timer_pause(s_fx_timer)`、`s_fx_active=false`、`s_fx_layer` `hidden=true`、隐藏活动皇冠；按模型当前 `hanoi_is_won(&s_h)` 设置反馈条 `ok` 样式／文案与 `s_win_crown` 源及 `opa`（`won` 真则 `opa=255` 立即可见，`won` 假则 `opa=0` 或普通非通关反馈条样式），把 C 柱圆盘按模型标准坐标重摆（清除回弹偏移残留）。在 `desk_hanoi_apply_theme`（切页／换肤必经）与 `render` 非通关检测中统一调用它。
- **电源与低功耗零干扰**：
  - 不调用 `trigger_activity`、不弹 toast、不挂 `layer_top`、`s_fx_timer` 播完／中止即 `pause`（paused `lv_timer` 不会被 `lv_timer_handler` 执行，不给消息队列制造工作），满足熄屏 LVGL worker 暂停的 `msg_queue` 空判条件与 3s 空闲关麦条件。
  - 模型先提交原则：`hanoi_try_move` 在点击回调里同步改完模型，`s_h` 立即通关；庆祝定时器只是后续表现层读取 `s_h` 的派生展示，不读写逻辑结果。熄屏时即使定时器因某帧延迟才跑，`screen_pwr_is_off()` 为真立即中止；LVGL worker 暂停恢复后 `lv_tick_get()` 可能包含暂停时长 → 唤醒时 `desk_hanoi_render` 已在唤醒路径跑过（若 `s_fx_active` 因熄屏被中止为 false 则不会恢复在播状态；若唤醒回来 `t` 已超过 1200ms 也会立即收尾到静态终态，不会卡半空纸屑）。

## 5. 测试、仿真工具增强与门禁设计

### 5.1 既有套件零回退
- `make -C firmware/test_host test`（clang）全绿（含全部 36 现有套件＋新增 `test_hanoi_model`、`fontcheck`、`widget_icon_check`）。
- `make -C firmware/sim BOARD=desk scenes themes flows` 全绿；`make -C firmware/sim BOARD=watch flows` 全绿（确认 2.06 手表页面与操作流未受共享字体／共享头改动影响）。
- `make -C firmware/sim SANITIZE=1 clean` 后单独 build 目录或重编跑关键 `flows`（ASan 检查内存越界、use-after-free、泄漏报告按环境配置）；跑完恢复普通非 sanitize 构建避免后续普通命令误用混库（`Makefile` 注释也提醒 `SANITIZE=1 clean all` 需 clean，执行时严格 clean 切换）。

### 5.2 `test_host` 新增 `test_hanoi_model`（见 §4.2 全部用例）
另增资产一致性 `check_widget_icons.py` 纳入 `make test` 前置（与 `fontcheck` 同级）。

### 5.3 `sim` 工具链小幅增强（只改 `firmware/sim/` 与 `#ifndef ESP_PLATFORM` 页面辅助函数）
为保证自动化断言覆盖原型验收点，给 `firmware/sim/` 增加以下通用能力（都是仿真专用代码，不进目标固件）：

1. **`--expect-med-page hanoi`**：`sim_main.c` 页名映射加 `strcmp(expect_med_page,"hanoi")==0` 分支判 `cur == DESK_PAGE_HANOI`（在 `!rec_page` 分支内），帮助文本同步补 `hanoi`。
2. **汉诺塔模型与特效终态断言参数**（读取 `desk_hanoi.c` 暴露的只读函数 `desk_hanoi_model_snapshot()` 返回 `const hanoi_model_t *` 或只读查询 `moves/level/won/hist_count/selected`、`desk_hanoi_fx_active()`、`desk_hanoi_static_crown_opa()`、`desk_hanoi_flyer_visible()`）：
   - `--expect-hanoi-moves N`
   - `--expect-hanoi-level N`
   - `--expect-hanoi-won 0|1`
   - `--expect-hanoi-fx active|idle`（`idle` 时同时校验内部纸屑全部不可见或父层 hidden、定时器处于 paused、静态皇冠按模型状态正确）
   - `--expect-hanoi-selected P`（P 为 `none|0|1|2`，验证非法保留选中、离开页清选中）
3. **按时刻检查点 `--expect-at ms:token`**（解析存入一个小固定数组，在无头 `for (t...)` 循环每次 `lv_timer_handler()` 后若 `t >= next_check_ms` 触发对应时刻检查；支持 `ms` 为 50 的倍数）：
   - token 例子：`h-fx-on`（庆祝正在播）、`h-fx-off`（已停且全部归池）、`h-crown-fly`（活动皇冠可见且静态皇冠对象 `opa==0`——验证飞行与静态不同框）、`h-crown-static`（活动皇冠不可见且静态皇冠 `opa==255`）、`h-confetti-min`（可见纸屑 ≥4 粒，验证截屏帧确实有粒子）、`h-confetti-none`（所有 20 粒槽隐藏或在层隐藏）、`h-safe-box`（所有可见纸屑坐标矩形都在棋盘内缩安全矩形内）、`h-rec-flat`（H1 电平全部柱为 3px 灰线且未活动）、`h-rec-live`（H1 电平处于活动刷新态且非全平）、`h-pressed`（主按钮处于 `LV_STATE_PRESSED` 或背景色等于 pressed token）。token 用短英文 ASCII 字符串，不增加 `fontcheck` 词表负担（且 `sim/` 目录本来就不被 `fontcheck` 扫描，只有 `main/ui` 被扫——再确认 `check_font_charset.py` 只扫 `main/ui` 不含 `firmware/sim/`，是的只扫 `main/ui/*.c` 与 `main/ui/desktop/*.c`；所以 `sim/` 内英文 token 完全无字表影响）。
4. **通用符号 `--ptr` 目标**（`parse_ptr_target` 新增名称 → `op` 码 `3..31`，在 `sim_pointer.c` 解析事件时按 `op` 取对应真实 LVGL 对象 `lv_obj_get_coords` 中心点或对象矩形内点）：
   - 汉诺塔：`h-a`、`h-b`、`h-c`（三柱热区）、`h-undo`、`h-reset`、`h-d3`、`h-d4`、`h-d5`、`h-d6`（难度按钮）、`h-back`（返回小组件）、`h-reccap`（录音胶囊）；
   - 小组件与导航：`card-med`（W1 卡）、`card-hanoi`（汉诺塔卡）、`nav-home`、`nav-list`、`nav-widgets`、`nav-sync`、`nav-settings`（底部 5 导航符号名，避免 `flows` 写死 `64,436` 等像素点——旧有写死坐标用例保留不动继续回归，新用例全用符号目标）；
   - 主页 H1：`home-recbtn`（主按钮／录音状态卡）、`home-recdot`（卡内徽章区点，验证子容器穿透）。
   - 若某符号目标对应当前 `hidden` 对象，解析时直接报错 `EXPECT FAIL: ptr target hidden <name>` 使测试响亮失败（防止点空坐标误判）。
5. **无状态副作用的真实命中网格断言 `--expect-hitgrid 对象名:9x9`**：用已核实的 `lv_indev_search_obj(lv_display_get_screen_active(...), &pt)`（或从 `lv_display_get_default()` 取得 active screen 作为搜索根，逐点以屏幕坐标构造 `lv_point_t`）对目标按钮的圆角内缩网格采样点（`9×9` 采样，跳过落在 `r` 圆角外接圆弧之外的点，与 HTML 审计同一 `inRound` 公式）检查返回的最顶层命中对象 `obj` 等于目标按钮或其在 LVGL 事件冒泡链上的祖先属于该按钮（`lv_obj_get_parent` 向上回溯是否属于该按钮子树），且不命中其他按钮／特效对象。由于只搜索命中树不派发 `LV_EVENT`，**可以在庆祝播放中反复扫描三柱而完全不改棋局**！统计命中率与死点数打印到日志，非 100% 即失败。此模式直接检验固件 LVGL 的 `clickable` 标志（正是 build 629 `TESTING.md` §2.18 的复现与预防机制）。
6. **布局几何与对象计数辅助断言**：`--expect-no-overlap`（对当前可见页面指定卡片内部关键子对象做矩形两两相交检查，以及进度轨到数值行底间距 ≥8px、页脚与导航间距 ≥8px 等通用几何检查），以及 FX 压力场景循环驱动 `N` 次通关与打断后检查 LVGL 对象总数与 `desk_icons` 池使用/溢出计数不变（`--theme-cycles 100` 已有对象树计数内置检查直接复用；新增 `--fx-stress 50` 仿真专用动作在 `sim` 内通过调用页面公开测试辅助函数或直接模拟点击循环触发通关→打断→重开，验证结束后对象总数与初始一致、`s_fx_timer` 处于 paused、池全 hidden）。

### 5.4 `sim` 场景清单（全部同名对齐 HTML 原型命名习惯，纳入 `scenes/themes` 自动渲染）
在 `sim_scene.c` 桌面场景表（`#ifdef BEECORD_HAS_MED` 与 `#ifdef BEECORD_HAS_HANOI` 段）新增，配初值延时 `run_ms`（静态场景 800～1200ms，与现有场景风格一致）：
- W1／贴纸卡与列表（`BEECORD_HAS_MED`）：`wcard-med-due`、`wcard-med-partial`、`wcard-med-missed`、`wcard-med-done`、`wcard-med-6slots`、`wcard-med-paused-time`、`wlist-sim-3cards`、`wlist-sim-4cards`（`wlist-sim-*` 的模拟卡只在 `#ifndef ESP_PLATFORM` 编译）；`widgets-med` 自动渲染新 W1 生产贴纸卡。
- 主页 H1（无额外宏，2.16 桌面已有）：`home-h1-paused`（后台录音暂停且停在主页——用 `sim_backend_set_rec(BUZZ_REC_STATE_PAUSED, ...)` 设暂停状态并 `desk_shell_navigate(DESK_PAGE_HOME)`，检查 `desk_rec_is_active()` 为假）、`home-h1-all-synced`（把 sim 后端文件全标已同步）；既有 `home`、`home-recording`、`home-low`、`home-no-card` 自动渲染 H1 外观。
- 汉诺塔（`BEECORD_HAS_HANOI` 下）：`hanoi`（4 层初始）、`hanoi-selected`（预设 4 层 1 步并 `selected`? 若 `selected` 是 UI 态，用 sim-only 辅助 `desk_hanoi_sim_set_ui(near_preset, sel, notice, confirm)` 只在 `#ifndef ESP_PLATFORM` 提供精确 UI 初态，不进固件）、`hanoi-invalid`（原型相同 3 步后 `selected=0` 且 `notice=INVALID`）、`hanoi-mid`（5 层 12 步）、`hanoi-six`（6 层满叠选中抬起）、`hanoi-won`（4 层 15 步静态完美通关，验证进场景只显示静态金冠不重播 FX）、`hanoi-won-normal`（17 步普通静态）、`hanoi-near-win`（14 步差一步预设，棋局 `pegs=[[],[1],[4,3,2]]`，供 `flows` 点击最后一步）、`hanoi-recording`（后台录音中 5 步棋局，验证胶囊与反馈文字）、`hanoi-med-reminder`（后台录音中＋模拟用药提醒覆盖，验证提醒在 `lv_layer_top` 盖住游戏且静默标识）、`hanoi-power-overlay`（关机警告系统层覆盖游戏）、`hanoi-restart-confirm`（中盘点击一次重开进入二次确认提示态，供截图与 flows 核对）、`hanoi-empty-notice`（空柱起点提示态）。
  - 预设棋局通过 `#ifndef ESP_PLATFORM` 辅助函数内部调用纯模型 `hanoi_init` 与连续 `hanoi_try_move` 标准序列构造（所有预设都是合法可达状态，`moves`／`history` 真实自洽，不直接伪造数组）。

### 5.5 `sim flows` 新增用例矩阵（`Makefile` `BOARD=desk` `flows` 目标与 `sim_main` 断言配合）
每条用 `$(BIN) --scene ... --ptr ... --expect-at ... --frames-ms ... --expect-... --shot $(SHOTS)/flows/<name>.bmp` 组织，末尾把新增 BMP 一并转 PNG 供读图（在 Makefile 循环转 PNG 已有 `for f in ...` 还是只转部分？读 Makefile 末尾 flows 转 PNG 段确认覆盖所有 `flows/*.bmp`，若有清单列表同步补新文件名）：

1. **导航与高亮映射回归**：从 `hanoi` 场景点底部 5 个导航符号目标分别跳 `home/list/widgets/sync/settings` 成功（覆盖“枚举下标≠导航下标”历史回归点）；从 `home`／`widgets` 点底部“小组件”到 `widgets`、点汉诺塔卡进 `hanoi` 且底部“小组件”保持高亮（`sim` 增加 `--expect-nav-active widgets` 检查当前高亮导航项）。
2. **W1 贴纸卡与列表**：W1 卡点击徽章／标题／进度豆区域进入 `med`；卡 9×9 `--expect-hitgrid` 零死区；6 时段进度条 `64×8` 可见且豆隐藏；全部完成笑眼图标源与全绿豆；模拟 3 卡列表用 `--ptr down@200:x,y`＋`move`＋`up` 拖拽滚动后用符号／坐标点第 3 卡进 `hanoi` 成功，`4 项` 计数正确、滚到底页脚不压导航。
3. **主页 H1**：
   - `home` 主按钮按住 `down@100:home-recbtn` 在 `t=200ms` 用 `--expect-at 200:h-pressed` 验证 pressed 背景色，再 `--ptr up@300` 松手触发开录进入录音态／会话流程（按 `--expect-rec` 与页面状态核对；若触屏开录进会话页与 `startRec` 行为按 `ui_rec_request_toggle` 在 sim 的既有流程对齐，参考现有桌面 `home` 录音 flows 写法）；
   - `home-recording` 在 `t=300` 检查 `h-rec-live`，按面板／`--key key3-double`（真实 `ui_msg_post` 路径！）暂停 → 返回桌面（若双击不离开主页则仍在主页）→ 检查 `已暂停` 文案与 `h-rec-flat` 扁平灰柱，再 `key3-double` 继续恢复 `h-rec-live`；
   - 会话页暂停后回主页：用 `--key key3-click` 开录、会话页内 `--ptr` 点 `pause`（现有符号目标复用）再点会话页返回桌面按钮坐标（注册符号 `rec-home-back`）→ 在 `home` 断言 H1 卡为暂停文案与扁平柱（用 sim 文本检查 `--expect-label` 或直接 `h-rec-flat`＋状态 `paused` 断言 `--expect-rec paused` 组合证明 UI 分支匹配）。
4. **汉诺塔基础玩法 flows**：两拍点 A→B 合法步数变 1、再点 A 取消选择步数不变；空柱提示（把 A 移空后点 A 显示空柱提示、无 toast）；非法大盘压小盘（`hanoi-invalid` 再点 C 柱尝试 → 步数仍 3、`h-a` 仍选中 `--expect-hanoi-selected 0`、无 toast 可见 `--expect-overlay closed` 加 toast 不可见检查）；撤销回步数与 128 步 UI 压测（模拟多次移动＋撤销，不崩溃）；重开二次确认（第一次点只变确认提示棋局不动 `--expect-hanoi-moves` 不变，点另一柱取消确认，再点确认才清零，通关后单击“再来一局”立即清零）；难度锁定（中盘点 `h-d5` 棋局层数仍 4 不变；0 步时切 3/5/6 层立即生效）。
5. **通关特效时序与对象池（`--expect-at` 精确采样，时间点均取 50ms 倍数）**：用 `hanoi-near-win` 场景（预设 4 层 14 步，最后一手 `B→C`）发送 `--ptr tap@20:h-b --ptr tap@140:h-c`（按 `tap` 按下 100ms 松开计算：第二次松开约在 `t=240ms` 触发 FX，用宽松时间窗 token 条件断言或把 `expect-at` 条件写成区间状态检查，例如 `t=320ms` 必在 FX 播放窗口 `[240, 240+1200)` 内 → 断言 `h-fx-on`、`h-crown-fly`（活动可见且静态 `opa=0`）、`h-confetti-min`、`h-safe-box`；`t=780ms`（触发后约 540ms，已超过 500ms 交接点且在 1200ms 播完前）断言 `h-crown-static`（活动皇冠已隐、静态皇冠 `opa=255`）且 `h-fx-on`（纸屑尾段或刚收尾取决于精确帧，时间窗取稳妥区间 `t=800` 只断言 `h-crown-static` 与 `h-safe-box`）；`t=1500ms` 断言 `h-fx-off`（全部归池、定时器 paused）与 `--expect-hanoi-won 1`、`--expect-hanoi-moves 15`、`--expect-at 1500:h-crown-static`。另设 `--frames-ms 1400` 抓自然落终态截图，验证与 `hanoi-won` 静态场景**逐像素 BMP 一致**（因为同一 C 渲染器渲染同一模型状态，静态帧 BMP 应完全相等！）。
6. **通关 FX 全中断矩阵 flows**（每条都在 FX 起播后约 100～200ms 执行中断动作，末尾断言 `h-fx-off`、池全隐、不重播，并按场景断言模型态）：
   - 撤销中断：FX 中 `tap@300:h-undo` → `--expect-hanoi-won 0 --expect-hanoi-moves 14` 且 FX off；
   - 移出 C 盘回未通关：FX 中 `tap@300:h-c`（选中 C）、`tap@450:h-a`（把 C 顶盘移到 A 柱使 C 少一盘）→ `won=0`、FX off；
   - 熄屏中止与唤醒不重播：FX 中 `--key pwr-click`（`sim_main` `parse_key` 支持 `pwr-click` 真实消息路径，参考现有 `med-reminder-screen-off` 场景如何处理熄屏唤醒）→ 断言 FX off；再 `pwr-click` 唤醒或跑帧到唤醒 → 模型仍 won、静态皇冠可见、FX 不重启（加 `--expect-at` 在唤醒后检查 `h-crown-static`）；
   - 切导航离开与返回不重播：FX 中 `tap@300:nav-home` → 断言 `expect-med-page home`、FX off；再 `tap@600:nav-widgets`、`tap@800:card-hanoi` 回游戏 → `won=1`、FX 仍 off、静态皇冠显示；
   - 换肤中止：`--theme-cycles` 是末尾批处理不适合在 FX 中途换肤，改用 `--act ms:code:value` 现有“换肤调试消息”（Makefile 现有 `theme-switch` 用 `--act 200:7:2` 和 `7:1` 触发真实换肤消息！直接复用 `--act 300:7:2` 在 FX 中途切石墨）→ 断言 FX off、最终 `--expect-theme graphite`、模型仍 won、静态皇冠显示；
   - 用药提醒覆盖中断与关闭：在 FX 中用 sim 场景／`--act` 触发真实用药提醒（参考现有 med 提醒 flows 的触发方式 `sim_backend_set_med_prompt` 场景或在 `hanoi-near-win` 配 `--act` 自定义码触发 `sim_backend_set_med_prompt`），断言提醒显示期间 FX off 且棋盘不被 `--ptr tap` 穿透改写（`--expect-hanoi-moves` 保持 15），提醒关闭后静态皇冠显示；
   - KEY3 开录离开／进入会话页中止：FX 中 `--key key3-click`（后台录音时 KEY3 单击是**停止录音**不离开游戏页！注意区分：空闲按 KEY3 单击开录并进入会话页，录音中单击直接停录仍留原页！两种情况分别测：①`hanoi-near-win` 默认无录音，FX 中 `--key key3-click` → 开录进入会话（`desk_rec_is_active()` 为真或页面切录音）→ FX 必须 off；②后台录音中触发 FX（`hanoi-near-win` 变体带录音预设）按 KEY3 单击停录 → 模型仍 won 停录成功、FX 按规则停止或正常收尾（按 §6.4 KEY3 语义不变、停录不离开游戏页时允许自然收尾或停止均可，计划中规定**录音状态变化不影响仍在游戏的视觉庆祝，除非离开游戏页**——修正上面 §4.4 中断条件：**KEY3 录音中单击停录不离开游戏页，不应杀死游戏庆祝**！只有“离开游戏页或进入会话页覆盖（`desk_rec_is_active()`）”才中止。所以中断条件写 `desk_rec_is_active()` 而不是任何 `buzz_recorder_state` 变化；在后台录音中开始／停止录音仍在游戏页时庆祝继续静音播放，完全合理且与 UX 一致！在计划里把这条边界写准确，避免实现者误杀）。
   - 低电／存储异常中止：可选覆盖低电时已有庆祝停止且不新发 L3。
7. **FX 零死区与穿透测试**：
   - 在 FX 播放中执行 `--expect-hitgrid h-a:9x9`、`h-b`、`h-c`（在 `t` 某时刻触发——`--expect-at ms:hitgrid-h-a` 用时刻 token 触发一次 `lv_indev_search_obj` 网格扫描最方便！把 `hitgrid` 也做成 `--expect-at` token 之一在指定帧执行）→ 证明 20 粒纸屑与活动皇冠在棋盘上空飞时**完全没有吞掉任何柱热区点击**；
   - FX 播放中对非 C 柱区域外按钮（难度禁用按钮、返回按钮热区外围）网格扫描确认纸屑没改变按钮命中归属。
8. **压力与对象守恒**：`--fx-stress 50`（或 50 次预设近胜→点最后一步→中途撤销／重开／切页交替）＋ `--theme-cycles 100` → 对象树总数前后完全一致、`desk_icons` 池满溢出计数 `0`、结束时 `fx` 为 `idle`、模型可继续正常移动通关。
9. **双主题与 `classic` 对照截图读图**：`make scenes themes` 生成全部场景（更新 Makefile `themes` 动态计数输出），把汉诺塔 14 对应场景＋W1 新卡＋多卡测试＋H1 主页各状态的 PNG 用 ReadMediaFile 逐张／重点抽样读图检查（无乱码、无豆腐块、无裁切、圆盘不重叠不压底座、反馈条单行、双卡通栏与页脚不压五项导航、贴纸边缘无锯齿杂色／半透明底偏色），与 HTML 原型同场景 PNG 并排对比确认视觉一致。

### 5.6 双板目标构建与 CI 等效本地门禁（严格串行）

构建前确认本机无另一块板构建在跑；绝不同时并行两块板的 `idf.py`（防组件管理器清理共享组件）。创建两个**独立专用构建目录**（不覆盖 `release-0.5.10-*` 等发布构建目录）：
- **2.16**（IDF 5.5.6 定制工具链）：
  - 在 `/Volumes/hagibis1t/huicom/study/ai-recorder` 下执行 `. beecord/build/hardware-probe-2.16/toolchains/idf-tools/activate_idf_880a203.sh`（遵守仓库约定：用此 activate 脚本，不直接 source 同目录 `esp-idf/export.sh`）；
  - `cd beecord/firmware`；
  - `BOARD=esp32_s3_touch_amoled_2_16; B=build/h1w-2.16`；
  - `idf.py -B "$B" -DBEECORD_BOARD="$BOARD" set-target esp32s3`（首次生成独立 sdkconfig 到该构建目录，注意仓库根 `firmware/sdkconfig` 是默认构建遗留文件，用独立 `-B` 时 `-DSDKCONFIG="$PWD/$B/sdkconfig"` 显式指定构建目录内 sdkconfig，避免 IDF 默认把 `sdkconfig` 写回源码目录覆盖已跟踪／现有配置——**重要细节：`-B` 独立目录时 IDF 默认 `sdkconfig` 仍放项目目录（`CMAKE_HOME` 下），必须加 `-DSDKCONFIG="$PWD/$B/sdkconfig"` 把配置隔离在构建目录内，防止把 2.16 的 sdkconfig 覆盖成 2.06 或污染工作区！** 检查现有 `CMakeCache` 里 `SDKCONFIG` 变量位置——刚才 build.ninja 显示 `-DSDKCONFIG=/.../firmware/build/p3-final-2.16/sdkconfig` 已在各构建目录内，说明项目根 `CMakeLists.txt` 已强制设置独立 `sdkconfig` 路径或构建参数指定了它；实施前 grep 根 `CMakeLists.txt` 确认 `SDKCONFIG` 设置方式并按现成机制用独立 `-B` 即可）。
  - `idf.py -B "$B" -DBEECORD_BOARD="$BOARD" build`，记录 `idf.py -B "$B" size` 与 `size-components`（对比基线构建 `release-0.5.10-2.16` 或构建前记录的 `main` 基线 size，算出固件总镜像与 `main` 增量；确认产物大小小于 `0x400000`（4 MiB）factory／OTA 槽并留出安全余量）。
- **2.06**（IDF 5.4.x）：
  - 另起干净 shell `. ~/esp/esp-idf/export.sh`（不要在同一 shell 先 source 5.5 再 source 5.4 造成环境变量混杂——**两个板各开独立 Bash 子进程环境执行 source + build**，彻底隔离 `IDF_PATH`／`PATH`／`IDF_PYTHON_ENV_PATH`）；
  - `cd beecord/firmware`；`BOARD=esp32_s3_touch_amoled_2_06; B=build/h1w-2.06`；
  - 同样用独立 `-B` 与项目既定 `SDKCONFIG` 机制执行 `set-target esp32s3` 和 `build`；核对 `idf.py size` 镜像增量（预期 2.06 只因共享 `cjk*` 字体多 21 字而有少量字体字节增长、无桌面代码链接进 2.06——用 `nm`／map 或 `idf.py size-components` 核对 `desk_hanoi`／`hanoi_model`／`desk_wcard`／`widget_icons` 符号在 2.06 ELF 中**零符号**！这是非常硬的 2.06 隔离证明：`grep` 2.06 `.map` 文件确认无 `hanoi_model`／`desk_hanoi`／`widget_icons` 任何符号，同时确认无 `ui_font_med` 链接进 2.06）。
- 两个构建前后核对 `git status`：确认 `firmware/dependencies.lock`、根 `sdkconfig` 未发生意外修改（若锁文件因本地环境重解析变动，查明原因，非预期变动不提交）。
- CI 工作流 `.github/workflows/` 现有 job（`firmware-host-test`、`firmware-build`、OTA 矩阵、Studio Swift 测试如不受改动但全绿）本地按 `TESTING.md` §2 对应范围跑齐；不 push 则云端 CI 不触发，计划如实写明“本地门禁已过、云端 CI 待 push 后验证”。

## 6. 实机验收计划（L4，需用户配合）

> 原则：实机验收前先把构建与 `sim` 证据跑齐并给用户汇报；烧录按用户确认的板子与固件类型执行（开发内测烧录会改变设备当前固件版本，烧录前向用户说明并可先读当前版本／备份必要信息）。USB 串口打开可能复位设备，日志采集保持同一后台会话，不把主动开串口的复位计为崩溃（按既有串口采集约定）。实机 BLE 验证优先用仓内开源工具与串口 REPL（按 `docs/FIRMWARE.md`／`docs/TESTING.md` 记录执行），不引用任何仓外私有路径。开发内测烧录时确认设备签名／槽位要求（0.5.10 生产签名启用情况见 `FIRMWARE_OTA_PLAN.md`，内测本地构建按既有本地签名烧录流程写入 `factory` 或按 TESTING 现有方法，实施前查 `TESTING.md` 最近一次本地内测烧录命令照做，不破坏 OTA 数据）。

### 6.1 2.16 实机验收清单（全部通过或明确记录未过项）
1. **H1 主页手感与状态真实性**：
   - 手指按住“开始录音”主按钮可见琥珀变深，松手起录；按录音键 KEY3 启动／停止提示音与原有逻辑不变；
   - KEY3 双击暂停后返回桌面（或保持在桌面）主页显示 `已暂停`（不是“录音中”）、琥珀提示样式与扁平灰电平线；再双击 KEY3 继续后恢复 `录音中` 与红色电平柱跳动；
   - 后台录音时停留在主页对麦说话／敲击桌面，主页右侧 20 柱电平随声音明显起伏，离开主页进录音会话页／列表后观察无异常卡顿，回主页继续正常；
   - 低电（或 sim／mock 不好实机模拟低电时可查现有诊断 mock 命令，没有则代码路径审查＋仿真验证并注明）提醒条出现时最近行隐藏、H1 徽章与细轨不重叠。
2. **H1 统计卡与最近行／顶栏**：
   - 存储容量细轨比例与实际 TF 卡可用百分比文字一致（可用 `ui page`／`diag` 或对比文件属性核对）；无卡状态下提示与文字正确；
   - 待同步 `>0` 与全部同步完（用 Studio 或 CLI 同步完）时同步徽章从琥珀双箭头变绿勾，最近行右侧胶囊颜色／文字同步变化；
   - 手指点按统计卡标题、徽章、进度轨以及最近行文字／胶囊：无卡死、无误跳页、无吞触摸引起的触控异常日志（因为显式不可点）。
3. **小组件 W1 贴纸卡与双卡页**：
   - 小组件页 W1 新贴纸卡在暖瓷／石墨下清晰无锯齿脏边、徽章色与 pill 对比度舒适；真实打卡一个时段后返回小组件页看到对应进度豆变色，全部时段处理完（或合理 mock）看到笑眼绿勾变体；含错过时不出笑眼变体且红小豆与说明文字对应；时间未确认时 `暂停` pill 与空心豆正确；
   - 小组件页存在 W1＋汉诺塔两张卡（默认假设开启下）时卡片高均为 126px 左右、间距均匀、页脚完整显示在导航上方；W2／W3 不出现在生产页。
4. **汉诺塔玩法与触控（2.16 实机）**：
   - 三柱热区多点实测“一点即中”：逐一点圆盘正中、圆盘最外边缘、柱杆、底座上方空白、柱按钮四角内区域，均无子对象吞点击死区；
   - 两拍移动、再点取消、大盘压小盘拦截且保留选中、空柱提示、内联条提示不弹 toast；撤销连续多步到 128 上限边界不崩；重开二次确认与其他操作取消确认；中盘难度锁定；切 3／5／6 层；3 层 7 步通关、4 层 15 步最优通关与超步普通通关；通关后撤销与移出 C 盘回未通关。
   - 从游戏切到主页／列表／录音会话再回来：棋局、步数、撤销栈保留（临时选中与重开确认已清除），不自动重播纸屑。
5. **通关特效与并发／录音／电源（重点实测）**：
   - 通关瞬间看 C 柱落定回弹、纸屑在棋盘安全区内喷散混色、皇冠两拍入位与反馈条金冠交接流畅无卡顿，文字不跳动，静态皇冠与飞行皇冠不同框，1.2s 后画面干净无残留纸屑；静置超过 30s（或当前熄屏阈值，检查设置确认为默认 30s）正常自动熄屏；
   - 用串口 `lvlp`／电源诊断命令查看：庆祝结束后熄屏正常进入 LVGL worker 暂停、`pauseSkipCnt` 无因游戏持续暴涨、满足条件时空闲 3s 关麦生效；PWR 单击熄屏再亮屏、自动熄屏再唤醒，都原样回棋盘显示静态皇冠，无残留纸屑、不重播烟花；庆祝飞行中手动熄屏再唤醒也无残留；
   - 后台录音中玩游戏并触发多次通关庆祝（本身完全静音）：用 Studio 同步下载该段录音在 Mac 回放，确认**没有任何游戏提示音／电子音污染**（仅环境说话声），录音标记、暂停／继续、停止保存 KEY3 语义全程不变；
   - 庆祝播放中触发或等待到点用药提醒（可用 Studio 设置临近测试时段提醒）：提醒层盖在游戏上方 z 序正确、录音中提醒保持静默徽标、处理提醒后棋盘与静态结果完好且庆祝不补播；PWR 长按触发关机警告后松手取消，回到游戏棋盘保留、无残留动画；POP／浮层期间点屏幕不会穿透下棋；
   - 暖瓷／石墨来回切换：游戏中和通关静态态切换主题后徽章底色、圆盘、选中描边、反馈条与贴纸皇冠清晰正确，切换时不残留半空纸屑，连续切换 100 次（可用仿真验证＋实机手测／诊断循环）对象数不增长。
6. **长稳与内存审计（实机）**：
   - 连续玩游戏＋通关／撤销／切页 20 分钟：串口周期性读取内部 RAM／PSRAM free 与 `diag`／`tasks`（栈高水位），无持续堆下降、无看门狗复位、无新增 I²C／PMIC 异常风暴（区分既有共享总线偶发瞬态自恢复与本次新引入异常，对照基线）；
   - `desk_icons` 池统计无溢出，连续换肤后徽章小线性图标颜色随主题正常更新不褪色。
7. **2.06 手表实机回归（因共享字体增字）**：
   - 串行烧录 2.06 新构建：开机、主页大时间／日期字体无豆腐块、短录开始／停止与提示音正常、列表／设置中文显示正常；确认 2.06 **没有出现任何小组件或汉诺塔新入口**；如使用 OTA 或手动烧录按 TESTING 既有方法，验完可恢复原正式版固件（询问用户是否需要恢复原版本，不擅自刷机后不管）。

### 6.2 文档与证据回填
- 在 `beecord/docs/TESTING.md` 新增独立小节记录本轮：宿主题测套件数与检查数、`sim` 场景总数（动态计数，不写死）、`flows` 通过项与截图目录、ASan 结果、双板构建 size 与 4 MiB 余量、2.06 map 无 hanoi/widget 符号证据、实机各项结果与串口日志关键摘录（日志放 `beecord/build/` 或仓库既有证据目录并记录相对路径；重要验收证据不留在易失 `/tmp`）。
- 更新 `docs/FIRMWARE.md`（桌面能力与 2.16 小组件行：W1 贴纸卡与汉诺塔状态按实际验收结果写，未实机验收前只写“代码与仿真完成、实机待验”）、`WIDGETS_AMOLED_2_16.md`（汉诺塔状态按用户授权与实施进度更新，未过实机不写成实机已验收）、`ux-desktop-2.16.md`（§4.6／§4.8／§8 场景与基线状态同步）、`DESIGN_SYSTEM.md`（§3A.1／§3A.2 从原型评审稿改为实现状态并记录字体／资产工具版本）。
- **不修改发布渠道状态与微雪社区页**：Appcast、`stable.json`、tag、微雪项目页及 README 对外宣传图（如需换图）均不在本次范围，须另行由你决定后再动。

## 7. 风险登记与对策

| 风险 | 触发点 | 影响 | 对策（计划内置） |
|---|---|---|---|
| 误以为在主页／游戏页其实打开了录音会话叠加页 | `desk_rec_show` 不改 `desk_shell_current()` | 主页电平在会话页后台空跑、游戏纸屑在会话页底下继续播 | 所有前台守卫统一加 `!desk_rec_is_active()`；写专项 flows 覆盖 |
| FX 中断后静态皇冠被 `hidden` 导致 flex 重排文字左右跳 | `lv_flex.c` 跳过 `HIDDEN` 子对象 | 落位瞬间反馈条文字抖动、飞行皇冠落点坐标偏移 | 静态皇冠常驻布局用对象 `opa` 0/255 切换可见性（等价原型 `visibility:hidden`）；`--expect-at` 断言切换前后 `s_fb_label` 坐标不变 |
| 仿真 50ms 时钟下按 33ms 次数插值导致动画时长翻倍 | `sim_main` 每 50ms 推一次 tick | sim 测试过不了 1.2s 落终态 | 全部相位用 `lv_tick_get()-t0` 毫秒数计算；定时器周期设 33ms 但只依赖 `t` 绝对时间；`expect-at` 取 50ms 整数倍 |
| 纸屑飞出圆角矩形边缘或盖住难度／导航按钮 | LVGL 默认矩形裁剪不含圆角 | 视觉脏边或按钮被短暂遮挡（虽不吃点击） | 每帧对纸屑位置做内接安全矩形 `clamp`（四边离棋盘外沿 ≥18px），加 `h-safe-box` 每步断言 |
| 庆祝与换肤／切页路径漏停导致隐藏页继续跑定时器 | `apply_theme`、导航、`desk_rec` 多入口 | 后台耗电、唤醒重播、内存泄漏 | 切页与换肤必经 `desk_hanoi_apply_theme` 统一调 `stop_celebration`；单例定时器平时 `pause`；再加 100ms `render` 与 33ms 步进双自检；50 次压力对象数断言 |
| `desk_icons` 池满产生无管理缓冲／共享缓冲原地改色串色 | 新小线性图标与导航多色缓存 | 换肤图标不变色、串色或 PSRAM 泄漏 | 池扩 64＋池满计数 `sim` 断言为 0；变色用缓存脏检查的 `desk_icon_update` 切池内指针；形状切换用预建 canvas 切 `hidden` |
| 电平 `level_peak` 与会话页争抢 sim 序列 | `sim_backend` `level_peak` 递增 `level_call` | 电平波形跳变不稳定、flows 偶发失败 | 主页电平用只读快照／`buzz_recorder_level()`，高度变化加脏检查与 200ms 节流 |
| 长时段名 `label`（最长 24 字符）挤掉右侧进度豆或迷你三柱 | W1 `meta/sub` 变长 | 状态行溢出卡外或重叠 | `state_row` flex 限宽＋label `LV_LABEL_LONG_DOT`，`Visual` 固定宽不缩；sim 用最长 24 字节中文 label 场景断言无重叠 |
| `fontcheck` 扫描范围包含 `main/ui/desktop/*.c` 内 `printf`／调试帮助串中文 | 加调试帮助或日志中文字符串 | `make test` 卡 `fontcheck` | 新增串口帮助／日志尽量用英文 ASCII；每次改 C 即跑 `fontcheck`；确需上屏的新汉字先加 `charset.txt` 重跑固定版本 `gen.sh` |
| `gen.sh` 用 `@latest` 拉新版本导致全部字体非预期重排 | 网络拉取新版 `lv_font_conv` | 字体 diff 爆炸、2.06 镜像体积异常增长 | Phase 0 固定 `lv_font_conv@1.5.3` 并 `--offline` 优先；对比 med 字体零 diff 证明版本一致；双板 `idf.py size` 核量 |
| 2.06 意外编入桌面或游戏代码 | 宏或 CMake 列表放错分支 | 违反双板隔离、2.06 镜像膨胀 | CMake 只在 2.16 分支加源文件和 `BEECORD_HAS_HANOI`；`sim watch` flows 回归；构建后 grep 2.06 `.map` 零相关符号 |
| 双板并行构建互相清理共享组件或污染 sdkconfig | 同时跑两块 `idf.py` | 构建失败、配置串板 | 各开独立 shell source 各自工具链环境、严格串行执行、独立 `-B` 构建目录、构建后核对 lock 与 sdkconfig diff |
| 串口打开复位被误判为崩溃 | 实机验收脚本频繁重连串口 | 假 panic 记录 | 保持单后台串口采集会话，按 AGENTS 约定区分主动开串口复位与异常 reset banner |
| 本地无签名镜像烧不进开启验签的正式分区 | 直接写正式 OTA 分区被拒 | 烧录失败或首启健康异常 | 沿用 `TESTING.md` 近期已验证的本地签名内测烧录路径，烧录前先向用户说明并获得同意，验完按用户意愿恢复正式版 |

## 8. 完成定义（Definition of Done）

全部满足后才向用户汇报“固件实现完成、实机已验”：

1. **代码与隔离**：Part 1／2／3 功能均按本文与已定稿原型实现；2.06 无桌面／汉诺塔符号、无新入口；BuzzLink 协议与 Studio 零改动；`dependencies.lock` 无非预期变动；开源隔离扫描 0 命中（含代码、注释、提交信息）。
2. **字体与资产**：21 字补齐且 `fontcheck` 全绿；贴纸 `RGB565A8` 数组尺寸与 planar 布局经 `sim` 渲染图核对无偏色／无透明错误；`check_widget_icons.py` 入 `test_host` 门禁通过。
3. **宿主与仿真**：`test_host`（含新 `test_hanoi_model` 1,092 状态穷举与 128 步撤销）全绿；`sim` `desk` 的 `scenes`、`themes`、`flows` 全绿，W1 既有 27 场景与所有旧 flows 无回退，`watch` `flows` 全绿；`SANITIZE=1` 关键 flows 通过；新增与重拍截图全部读图检查并与 HTML 原型核对。
4. **双板目标构建**：2.16 与 2.06 在各自正确工具链环境**串行**构建成功；2.06 `.map` 无新增桌面／汉诺塔符号；双板 `idf.py size` 增量合理且 2.16 满足 4 MiB 分区槽余量；CI 对应该范围的本地门禁全部通过（未 push 时如实注明云端 CI 未跑）。
5. **实机验收**：第 §6.1 节 2.16 清单（含录音无污染回放、暂停回主页“已暂停”、庆祝后 30s 熄屏 LVGL 暂停与 3s 空闲关麦、7+ 中断场景、20 分钟内存审计）与 §6.1-7 的 2.06 冒烟通过，结果与日志证据写入 `TESTING.md` 及对应专题文档。若个别实机项因硬件配合条件未做，明确标为“未验收”而不写成完成。
6. **Git 状态清晰**：按 §1.2-4 约定的提交粒度完成本地 commit（带 `Signed-off-by`），**不 push**；向用户汇总提交哈希、测试结果、实机结果与尚未完成项，等待下一步指令（是否 push、是否发版、是否恢复设备原正式固件）。
