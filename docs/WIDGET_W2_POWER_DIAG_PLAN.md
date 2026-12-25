# W2 电源与诊断小组件专项：整合产品与技术实施方案（包 1+2+3＋全量诊断导出）

- **跟踪 issue**：<https://github.com/scottli139/beecord/issues/35>（公开仓 `enhancement` 跟踪单）
- **文档状态**：**Gate 0 原型与 §11 八项决策已于 2026-12-25 全部按 A 拍板锁定；用户下达「先提交、记录 GitHub issue、然后启动」并逐 Phase 授权后，Phase 0～Phase 3 固件与仿真实现已全部完成并已随 0.6.2 / build 645 固件专用更新于 2026-12-25 正式公开发布（GitHub Latest 与 ModelScope stable 渠道上线、双板线上 BLE OTA 与冒烟实测通过；仅 2.16；Studio 0.5.10／协议不变）**。各阶段门禁与实机 L4 记录见 [`TESTING.md`](TESTING.md) §2.38～§2.41，构建、OTA 与发布记录见 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md)。
- **适用范围**：仅 **2.16 桌面摆件／桌面录音终端**（480×480，AXP2101 电源管理，固件默认暖瓷、可选石墨主题）。**2.06 手表不含此功能、不显示入口**。
- **方案范围**：把之前讨论的包 1（三态供电解释＋电池使用计时＋异常关机复盘）、包 2（包 1＋电源健康哨兵）与包 3（待机耗电自测体检）作为一个完整的 **W2 电源与诊断小组件**统一设计；并按用户补充要求，把「导出到 TF 卡」扩展为面向全机问题反馈的**全量日志与诊断数据导出**（在「设置」与「电源详情」双入口提供）。
- **关联文档**：
  - 产品与排序边界：[`WIDGETS_AMOLED_2_16.md`](WIDGETS_AMOLED_2_16.md) §4、§6B
  - UX 流程与场景清单：[`ux-desktop-2.16.md`](ux-desktop-2.16.md) §4.10、§6.6、§8.7
  - 视觉与组件规范：[`DESIGN_SYSTEM.md`](DESIGN_SYSTEM.md) §3A.1、§3A.4、§3B
  - 低功耗与 PMIC 事实底座：[`LOW_POWER_PLAN.md`](LOW_POWER_PLAN.md)、[`FIRMWARE.md`](FIRMWARE.md)、[`HARDWARE_PORT_AMOLED_2_16.md`](HARDWARE_PORT_AMOLED_2_16.md)
  - 合规与开源边界：[`../CONTRIBUTING.md`](../CONTRIBUTING.md)（第三方商标、专有常量与第三方许可约束、DCO）
- **原型与验证产物**：
  - HTML 原型源：[`prototype/desktop-2.16.html`](prototype/desktop-2.16.html)（32 个 `pwr-` 前缀场景，组名「电源与诊断 W2（包 1+2+3 与全量导出整合评审稿）」；复现 URL `prototype/desktop-2.16.html?scene=<场景>&theme=porcelain|graphite&capture=screen`）
  - 贴纸矢量源：[`prototype/icons/st-power.svg`](prototype/icons/st-power.svg)（原型 `<symbol id="st-power">` 已在 HTML 内；固件位图待实现阶段用 `firmware/tools/gen_widget_icons.py` 生成）
  - 截图图版：32 场景 × 暖瓷／石墨 = **64 张** `docs/images/prototype-desktop-pwr-*-{porcelain,graphite}.png`（960×960），已逐批读图检查
  - 架构与状态图（Graphviz 渲染，附可重渲 `.dot` 源）：[`pwrw-arch.png`（源 `.dot`）](images/pwrw-arch.dot)、[`pwrw-test-fsm.png`（源 `.dot`）](images/pwrw-test-fsm.dot)
  - 本机验证证据（gitignored，不入 Git）：`build/w2-pwr-gate0/`（路径无关可复跑脚本 `render_verify.mjs`、报告 `verify_report.json`、旧基线比对 `baseline17_compare.json`、运行日志 `run.log`）

![W2 电源与诊断数据与存储流向图](images/pwrw-arch.png)

> 上图为数据与存储流向（左→右单向）。反向控制请求（补采请求、体检启停／取消、导出投递与取消水位）全部由 LVGL 写入共享请求状态或发送任务通知后立即返回，绝不在 LVGL 任务里等待后台完成；接口与触发条件见 §4.2。

---

## 1. 目标、定位与非目标

### 1.1 产品定位与要解决的问题

2.16 是桌面摆件，不是手表。用户对电源的真实疑问按优先级是：

1. **「现在到底在用电池还是插着电？」**——现有 H1 状态栏与小组件页头只给 `电量%` 与 `charging`（`STATUS2[6:5]==01`），插着 USB 但满充停充时无闪电标，看起来像纯电池供电。包 1 用三态供电解释解决这一真实歧义。
2. **「上次怎么自己关了／重启了？是不是没电或坏了？」**——NVS 已有 16 条启动历史（复位原因、`expected_manual_poweroff` 预期人为关机标记、开关机电压电量）和意外掉电事故电源窗口（`incident` 槽最后落盘样本），但没有 UI 把它们翻译成人话。包 1 的「异常复盘」把这些证据转成用户能理解的结论。
3. **「后台那些保护机制有没有出问题？」**——DCDC 电压轨守护、共享 I²C 自愈、ADC 自修复和 NVS 落盘守护都在后台默默运行，用户完全无感；出问题时也没有明确入口引导反馈。包 2 的健康哨兵用一句话分级呈现（严格区分「已自愈的正常事件」与「需要处理的失败」）。
4. **「我这台熄屏待机掉电快不快？」**——串口 `pwr slog` 已是成熟的 TF 卡 1Hz CSV 记录仪，但普通用户不会接串口敲命令。包 3 把它包装成 5／10／20 分钟的一键熄屏待机自测，同时服务后续 AMOLED 功耗与长稳验收。
5. **「出了问题怎么把完整现场交给开发者，而不用接串口？」**——用户反馈可能涉及录音、同步、提醒、升级或电源，不能只导电源数据。全量诊断导出把持久化历史、崩溃转储、本次运行日志环和各子系统状态计数打包成 TF 卡上的独立文件夹。

### 1.2 非目标（首版明确不做）

- **不做**充放电电流（mA）、功率（mW）、精确剩余续航时间、电池健康度（SOH）或循环次数估算——AXP2101 无电池电流 ADC 通道、无库仑计（本机 ADC 通道见 `firmware/main/sys/power_axp.c:398-416`）。
- **不做**电池温度显示或电池过热告警——2.16 实测 TS 通道原始值满量程无效（`tsVoltageValid=false`），只能显示 PMIC **芯片温度**（按既有公式 `22.0 + (7274.0 - die_raw)/20.0`，见 `firmware/main/sys/diag_esp.c:467`）并明确标注非电池／环境温度。
- **不做**“轻睡占比 / Tickless 驻留率”卡片——正式版 `PM_ENABLE` 未编译（`pmCompiled=0`），`pm idlestat` 实测恒为 `tickless not compiled`。
- **不做** 24 小时逐点历史曲线或自动后台周期写 TF 卡电源日志（属此前讨论的第三梯队方向，不进本方案首版）；NVS 电源窗口 12 条滑动窗口语义保持不变。
- **不修改**用药提醒状态机、计划、重提次数或声音规则；UI 体检与导出**绝不静默提醒**（串口 `pwr slog` 原有抑制提醒行为保留给工程测试，不用于产品 UI）。
- **不做**设备独立联网上传诊断包、不扩 BuzzLink 协议、不改 Beecord Studio（Studio 与协议保持现状；跨端电源报告若未来需要另立专项）。
- **不自动清理**任何录音文件、旧诊断导出目录或既有测试 CSV；格式化、删除类动作沿用二次确认规则。
- **不做**产品级低功耗或默认开启“插入 USB 立即亮屏”——避免打断熄屏底噪与污染待机测试（PMIC IRQ 未接 GPIO，插拔检测粒度为 1Hz 轮询约 1 秒延迟）。

### 1.3 相对 2026-12-08 旧 W2 草案的修订清单

| 旧草案内容 | 本方案修订 | 原因与证据 |
|---|---|---|
| 卡与详情只分「充电中／未充电」 | 三态供电（电池供电／USB 充电中／USB 已接电源未充电，后者再分满充停充与暂缓） | 实测插着 USB（`VBUS≈5.11V`、`STATUS1 bit5=1`）满充时 `charging=false`，二态无法区分“满充停充”与“拔线用电池” |
| 详情直接写 `VBUS / VSYS` | 中文标签「USB 输入」「系统电压」，并显示电池电压 | 普通用户不熟悉寄存器缩写；保留英文参数仅放在诊断包内 |
| 未插 USB 时 `VBUS` 显示 `--`（口头约定） | 明确联合 `STATUS1 bit5`（`VBUS_GOOD`）与 `adcValidMask` 的 `DIAG_ADC_VALID_VBUS` 位判定，禁止直接拿原始 `vbusMv` 非零显示 | 未插 USB 时原始换算可读出约 16.37V（超 `8191mV` 上限被 `diag_power_adc_valid_mask` 剔除 `vbusValid`），单看数值会误显示 |
| 未说明 VBUS/VSYS/温度刷新时效 | 明示正常为 30s 周期缓存（低压跟踪 5s），页面显示更新龄期；打开页或点刷新异步请求补采一次（≥10s 防抖） | 1Hz `sample_once` 只读 `st1/st2/vbat/pct`，完整 5 路 ADC 在 `power_axp_diag_sample` 中按 `POWER_GUARD_NORMAL_PERIOD_S=30s` 采集 |
| 卡面用电池壳 `<span class="w-batt">` | 复用固件已有 `WCARD_VIS_MINIBAR`（64×8，固件填充色固定 `D_SUCCESS`），不新造 `wcard` visual 种类 | `desk_wcard.c:407` 已固定 `MINIBAR` 填充为 `D_SUCCESS`；低电强调交给 `WCARD_BADGE_AMBER`（同步驱动徽章与 pill 色）与文字，不改动共享组件影响 W1 |
| 详情首屏以大号百分比＋电压表为主 | 主页首屏＝供电状态英雄卡＋双操作入口（待机体检／导出诊断）＋供电健康卡＋下滑提示条；参数与开关机列表在下方滚动区 | 电压温度工程参数日常价值低于状态解释、异常复盘和体检／导出动作 |
| 详情页直接查询 AXP2101 寄存器（隐含风险） | **LVGL 任务严禁调用 `power_axp_diag_sample`／`power_axp_debug_read_regs`／直接 I²C 读写**；只读后台发布的 RAM 快照与异步任务通知 | `power_axp_diag_sample` 含约 7 组 I²C 读与组间 10ms 延时（≥80ms，NACK 退避更久），在 LVGL 调用会卡 UI；串口读取 `s_dev` 也会与电源轮询争用共享 I²C |
| 导出未纳入 | 新增「全量日志与诊断数据导出」到 TF 卡独立文件夹，含 PSRAM 运行日志环与原始 `core_dump.elf` | 面向全机用户反馈问题离线取证，无需串口与电脑连接 |

---

## 2. 入口、信息架构、排序与导航

### 2.1 编译与板型隔离

- 新增宏 **`BEECORD_HAS_PWR_WIDGET`**，完全仿照 `BEECORD_HAS_METRONOME`／`BEECORD_HAS_HANOI` 模式加在 `firmware/main/CMakeLists.txt` 的 2.16 板型分支（与 `BEECORD_UI_FORM_SRCS` 同分支），2.06 分支不加源文件、不定义该宏。
- 建议源码布局与专属符号前缀 **`pwrw_`**（Power Widget，避免与两板共用 `power_axp`／`pwr_key` 的 `power_`／`pwr_` 符号混淆）：

| 层 | 建议文件 | 硬件依赖 | 职责 |
|---|---|---|---|
| 纯逻辑（宿主可测） | `main/sys/pwrw_model.h/.c` | 无 `esp_*` | 供电三态判定、卡面文案/优先级纯模型、健康分级输入归一、电池区间时长格式化 |
| 纯逻辑 | `main/sys/pwrw_review.h/.c` | 无 `esp_*` | 由复位原因、`expected_manual_poweroff`、最近启动记录与事故槽样本生成复盘分类、文案参数与异常优先级 |
| 纯逻辑 | `main/sys/pwrw_test.h/.c` | 无 `esp_*` | 体检门禁判定、报告斜率固定效应 OLS 计算（输入结构化样本数组，不直接读文件）、报告文案枚举 |
| 纯逻辑 | `main/sys/pwrw_export.h/.c` | 无 `esp_*`（CRC32 纯函数） | JSON 字符串转义、`manifest.json` 拼装、文件 CRC32 计算/核对、路径白名单校验、药名脱敏替换规则 |
| ESP 适配 | `main/sys/pwrw_bridge_esp.c` | ESP-IDF + `power_axp`／`diag_*`／各子系统只读 getter | 维护原子发布的 `pwrw_snapshot_t`、任务通知补采请求、后台复盘数据采集、PSRAM 日志环钩子、`diag_worker` 单实例任务 |
| ESP 写卡适配 | `main/sys/pwrw_export_esp.c` | FATFS／`esp_partition`／`esp_core_dump` | TF 卡目录创建、流式写文件与 fsync、回读 CRC32、core dump 二进制分块导出、异常清理 |
| LVGL UI | `ui/desktop/desk_pwr.h/.c` 与 `desk_widgets.c`／`desk_shell.c` 接线 | LVGL 9.6（仅 LVGL worker 调用） | 五槽电源卡模型填充、电源主页、复盘详情、体检页、导出页、设置入口行；只读快照并投递异步请求 |

> 纯逻辑模块全部进 `firmware/test_host/` 跑合成向量测试（对齐仓库「协议层／逻辑层硬件无关、合成向量入开源仓」约束）；测试向量全部人工合成，不使用任何私有设备标识或外部抓包数据。

### 2.2 小组件页排序与列表规则

- 权重采用 **`W1 吃药打卡(10) → W5 节拍器(30) → W2 电源与诊断(40) → 汉诺塔(90)`**：
  - 仍满足既定规则「提醒／工具类在前、娱乐类在后」（W2 权重 40 < 汉诺塔 90）；
  - **保住节拍器第 2 位不被挤下首屏**；4 张卡触发既有 `≥3` 纵向滚动分支（`LV_DIR_VER`、卡高固定 126px、间距 8px、页头 `4 项` 副标题、页脚内收列表末尾、滚动条恒 OFF）；
  - 首屏完整露出 W1 与节拍器，**第 3 张电源卡露出标题行（约 48px 可视高度）** 提示下滑（已由原型实测电源卡可见高度落在 42～62px 断言区间内验证）；
  - 页头右侧 meta 保持既有 `电量% · BLE 开启/关闭` 不变（不重复改 `desk_page_head_set_meta`，避免挤压 `4 项` 副标题；W2 卡面本身承担供电解释职责）。
- `desk_widgets.c` 现状已具备承载条件：`WLIST_POOL=4`（现有预建卡槽池恰好 4 槽，无需扩池或增 LVGL 常驻对象）；排序构建处新增 `#ifdef BEECORD_HAS_PWR_WIDGET build_power_card(&n); #endif`，放在节拍器之后、汉诺塔之前。
- **滚动位置保持**：`apply_list_layout(n)` 在 `n == s_cards_n` 时直接返回、不重置滚动，因此从电源卡进详情再返回小组件列表时原列表对象与滚动位置自然保留（若卡数从 3 变 4 属于首次上线常量变化，正常上线运行期卡数固定为 4）。
- **卡面刷新门控**：
  - `desk_widgets_render` 的 `s_hash` 输入需纳入电源快照中会影响卡面显示的最小字段摘要（如 `pwrw_card_sig()`：版本号或关键字段哈希，注意**不要**把每秒递增但不改变显示文本的原始计数放进 hash 导致每秒无效 `wcard_render`），保证电量 `%`、供电状态、复盘状态、体检剩余分钟、导出状态变化时才重绘对应文本/进度；
  - 熄屏时遵循 P1a 规则只更新后台 RAM 模型，不在非 LVGL worker 触发 `lv_refr_now`（严禁非 LVGL worker 调 `lv_refr_now` 的长期约束不变）。

### 2.3 全量导出的双入口与页面层级

「导出全部日志与诊断数据」是**整机诊断能力**，不能藏在电源深处让录音／同步／升级问题用户找不到，因此采用双入口共用同一个导出页：

1. **设置主入口**：设置页在「对时状态」下方、「关于」上方新增一行可点行「诊断与导出」（右侧说明 `日志与故障数据 ›`），点击进入导出确认页，页头返回 `< 设置`，底部导航高亮「设置」（原型 `pwr-settings-entry`）。设置列表本来就在 `.settings-list` 内纵向滚动、导航钉底，新增一行不挤压导航。
2. **电源详情入口**：电源主页「导出诊断」按钮与异常复盘详情「导出诊断」按钮均进入同一导出页，页头返回 `< 电源`，导航高亮「小组件」。

页面集合（2.16 新增 `desk_page_t` 枚举值与来源返回记录，全部导航高亮规则如下）：

| 原型 `S.page` | 建议固件页面 ID | 页面标题（页头右侧 meta） | 返回去向与导航高亮 |
|---|---|---|---|
| `widgets` | `DESK_PAGE_WIDGETS`（已有） | `小组件` | 一级页；电源卡权重 40 |
| `pwr` | `DESK_PAGE_PWR`（新增） | `电源与诊断` | `< 小组件` 返回 `DESK_PAGE_WIDGETS`，高亮「小组件」 |
| `pwr-review` | `DESK_PAGE_PWR_REVIEW`（新增） | `异常复盘` | `< 电源` 返回 `DESK_PAGE_PWR`，高亮「小组件」 |
| `pwr-test` | `DESK_PAGE_PWR_TEST`（新增） | `待机体检` / `待机体检中` / `体检报告`（随状态） | `< 电源` 返回 `DESK_PAGE_PWR`（**体检后台不中断**，见 §5），高亮「小组件」 |
| `pwr-export` | `DESK_PAGE_PWR_EXPORT`（新增） | `诊断导出` | `< 设置` 或 `< 电源` 返回来源页，高亮跟随来源（`settings`／`widgets`） |

- 原型旧存档 `?scene=power`（§8.1 旧草案）与 `power-warning`（长按关机警告全屏覆盖）保持不变：长按 PWR 关机警告（z 层级最高的系统覆盖层）、用药提醒浮层、OTA 覆盖层优先级全部高于上述新页面；新页面不遮挡、不延迟这些系统浮层。
- 从小组件列表进电源页再返回时列表滚动位置保留；浏览器交互预览中从 W2 卡点入详情也可直接体验返回与状态保留。

---

## 3. 硬件与现有诊断资产核实清单（事实底座）

以下均已在 2.16 固件源码与本机实机只读探查中核实（实机数据取自 2026-12-25 上午只读串口读取；未修改设置或写 NVS）：

| 数据／能力 | 现状实现位置与机制 | 对 W2 的可用性与限制 |
|---|---|---|
| 1Hz 基础采样 | `power_axp.c` `sample_once()`（`POLL_PERIOD_MS=1000`，`power_poll_task` prio 1，栈 6144 内部 SRAM）：顺序读 `0x00 st1`、`0x01 st2`、`0x34 VBAT`、`0xA4 pct`；`s_charging = ((st2>>5)&0x03)==0x01` | `st1` 局部变量里已有 VBUS 位（`st1 & 0x20`），**新增一个静态缓存 `s_vbus_present` 即可零额外 I²C 获得“USB 已接入”**；重启或读失败保持上一有效状态并配有效位与时间戳 |
| VBUS 在位标志 | `power_axp_diag_sample` 在 `STATUS_VALID` 下置 `DIAG_POWER_FLAG_VBUS_GOOD = (status[0] & 0x20)`；`pwr detail` 打印 `VBUS_GOOD` | 判断“有没有插外部供电”必须用 `VBUS_GOOD`／`vbus_present`，不能用 `charging`（满充停充时 `VBUS_GOOD=1, charging=false`） |
| VBUS／VSYS／裸片温度 ADC | `power_axp_diag_sample` 读 `0x34..0x3D` 10 字节并换算 `vbus_mv/vsys_mv/die_raw`；正常 30s 周期（`POWER_GUARD_NORMAL_PERIOD_S=30`），低压跟踪 5s | 直接在后台缓存 `power_axp_diag_sample` 已算出的字段（`power_poll_task` 内 `gout.actions & POWER_GUARD_ACT_SAMPLE` 分支已有调用点，顺手把结果存进快照即可**零新增 I²C** 获得 30s 数据）；`die_raw` 换算芯片温度 |
| VBUS 原始空载伪值 | 未插 USB 时实测 `vbusMv≈16374`，`vbusValid=false`（`diag_power_adc_valid_mask` 要求 `vbus_mv <= 8191` 且 `adc_ctrl` 位有效） | 卡与详情显示 USB 输入必须先看 `VBUS_GOOD`（未接则显示 `未连接`）；接了 USB 再看 `DIAG_ADC_VALID_VBUS` 是否有效，无效显示 `--` |
| 电池温度 TS | `TS_RAW≈16370`（≥8191）被掩码判无效（`tsVoltageValid=false`） | 不提供电池温度；不根据 TS 原始值写任何健康判断 |
| 低电两档语义 | `power.h`：`<10%` 未充电连续 3 样本触发 `POWER_EVT_LOW_ON`（解除 `>13%` 连续 5 样本）；展示层 `<15%` 橙色；`power_guard.h`：`POWER_GUARD_VLOW_MV=3450` 电压兜底连续 8 次确认（解除 3650mV×5）；`desk_task.c:123` `<10%` 自动保存停止录音；`desk_home.c:252` `<15%` 电池条橙色与提示条 | 文案严格写「低于 15% 提示充电；未充电且低于 10% 经连续确认后自动保存并停止录音」，不把 `<15%` 描述成会停录；W2 低电判色优先使用带迟滞的确认态与原始 `pct` 一致规则（见 §4.3） |
| 启动历史 | `diag_history`：16 条环形，`reset_reason`（`POWERON=1, SW=3, PANIC=4, ..., BROWNOUT=9, USB=11` 等）、`pmic_on(0x20)/pmic_off(0x21)`（POR 域粘滞位）、`vbat_mv/battery_pct/charging`、`rtc_local_epoch_s`、`last_trusted_epoch_ms`、`slot`、固件版本/build | `pmic_off` 是 POR 域历史位，`diag_power_should_capture_incident` 注释已明确 BOD／瞬态欠压可能不刷新它，**不能单靠 `pmicOff` 判人为/意外**；分类规则见 §4.4 |
| 预期人为关机标记 | `diag_power_should_capture_incident(is_poweron_reset, expected_manual_poweroff)`＋`diag_esp_set_expected_poweroff`（长按关机流程写入 NVS 一次性标记，启动消费） | 非预期掉电判定严格复用该语义，不另造一套猜测逻辑；为支持 UI 重启后仍能复盘，启动消费标记时把结果（本次启动是否为“预期内人为关机后上电”）存进 RAM 快照与 NVS 小记录 |
| 事故电源窗口 | `diag_power` 4 个轮换历史槽（每槽绑定 `boot_seq`，12 条样本滑动窗口）＋1 个 `incident` 槽（`DIAG_POWER_INCIDENT_SLOT=4`）；正常每 30s 落盘 NVS | 事故槽给出的是**断电前最后一次成功落盘样本**，常规最多滞后约 30 秒（低压跟踪时最多约 5 秒）——UI 必须明示“最后落盘值，非断电瞬间精确值” |
| 电源轨守护 | `power_axp.c`：`s_rail_drift_events`、`s_rail_fix_ok`、`s_rail_fix_fail`（原子读），DCDC 期望基线 `0F0012284664`；正常 10s 检查、漂移后 30s | 全为本次启动 RAM 计数（重启清零），直接原子读取 |
| I²C 与 ADC 自愈 | `power_axp_get_i2c_diag` 给 `firstErr / recoverOk / resyncFail`；ADC 修复有 `power_guard` 与样本 `DIAG_POWER_FLAG_ADC_REPAIRED` 标记 | 单次首错 NACK 后探活重试成功（`recoverOk`）在 2.16 属已知低频背景事件（实测启动 17s 内即可出现 `firstErr=1 recoverOk=1`），**不得据此把健康卡变黄**；只看 `resyncFail`、轨 `fixFail`、持续采样错误 |
| `pwr slog` 记录器 | `power_axp_pslog_start(name, duration_s)`：`name` 允许 `[A-Za-z0-9_-]` 长度 `1..23`，时长 `10..1200s`，`fopen("w")` 打开 `/sdcard/PL_<name>.CSV`，每秒写一行并 `fflush+fsync`；CSV 列：`t_ms,up_ms,st1,st2,vbat_mv,vbus_mv,vsys_mv,reg34,scr_off,err`；启动时自动 `med_suppress=true`，结束恢复原值；结束设 `s_pslog_task_handle=NULL` | ① `name` 合规生成空间充足（`W2T_0001` 仅 8 字符）；② `fopen("w")` 同名会覆盖，必须先用 `stat` 挑未占用名字；③ **CSV 自带 `st1` 与 `scr_off`**，分析纯电池熄屏点无需额外假设；④ `pslog` 结束恢复 suppress 时，UI 体检从未开启过 suppress（传参 0）因此无状态可干扰 |
| 用药提醒触发观测 | `med_service_get_status` 输出 `rem[i].prompt_count`（0..4）与 `rem_count`；`med_model.c:686` 每次实际发出提示都会 `prompt_count++` | **对 `med_service` 零侵入**：体检期间每秒读取 `med_service_get_status` 比较各槽 `prompt_count`（按槽位 `slot_id` 匹配）或 `rem_count` 变化，检测到新一次实际提示即触发“提醒中断”终止测试；无需给 `med_service` 加回调或改状态机 |
| 崩溃转储 | coredump 分区 64KB（`0xC12000`）；`esp_core_dump_image_check`／`esp_core_dump_image_get`／`esp_core_dump_get_summary`／`esp_core_dump_get_panic_reason`；`console_cmd.c:1137` 用 `esp_partition_read(partition, offset, buf, len)` 分块读取 | 导出到 TF 卡**直接写原始二进制 ELF（`core_dump.elf`）**，不做 base64 文本；用 `esp_app_get_elf_sha256_str()`（`esp_app_desc.h` 已提供）另记当前运行固件 ELF 哈希，与崩溃时 `summary.app_elf_sha256` 分开存 |
| 子系统只读诊断计数 | `buzz_audio_get_diag`、`beep_play_get_diag`（已改为原子计数无锁读）、`buzz_recorder_state`／`buzz_recorder_rec_busy_or_starting`／`buzz_recorder_meter_diag`、音麦事件时间线、`screen_pwr_get_lvgl_lp_diag`、`screen_pwr_dump_lvgl_lp_trace` 对应数据、`ui_touch_indev_stats`、`buzz_sdcard_last_error`、`buzz_fw_info_json`、`fw_update_state/last_error`（`buzz_fw_context()`）、`med_store_esp_get_stats`／`nvs_get_stats` | 均可只读获取；个别仅通过 `printf` 导出的环形 trace（如麦事件、LVGL LP trace）需在适配层加一个“拷贝最近 N 条到调用方数组”的只读接口，**不得**通过 `esp_log_set_vprintf` 劫持或管道 `stdout` 来导出 |
| 任务与内存 | `uxTaskGetSystemState`、`uxTaskGetStackHighWaterMark`、`heap_caps_get_info`／`MALLOC_CAP_INTERNAL`／`MALLOC_CAP_SPIRAM` | 任务名、优先级、状态、栈高水位（单位字，导出统一换算为字节并注明）对诊断栈溢出／内存泄漏极其关键 |
| NVS 分区 | 大小 `0x6000`（24KB），`diag_power` 已占约 6KB，另有 `diag_history`、`bee_cfg`、用药 `med` 存储 | 不为 W2 扩大数据数组；新增持久化仅限极小 KV（≤ 几十字节），长数据只写 TF 卡 |
| BuzzLink INFO | `buzz_cmds.c:545` 只给 `battery`（平滑 `pct`）与 `charging` | 本方案不改 BuzzLink 协议、不改 Studio |

---

## 4. 包 1＋包 2：供电状态解释、电池计时、异常复盘与健康哨兵

### 4.1 后台快照结构与发布方式（`pwrw_snapshot_t`）

由 `power_poll_task`（或 `pwrw_bridge` 挂在其 1Hz 周期尾）在每次更新后发布一份只读快照，供 LVGL 无锁／短锁读取：

- 发布机制建议：双缓冲静态 `pwrw_snapshot_t s_pub[2]`（结构体控制在约 512～768B，放 PSRAM 静态 `EXT_RAM_BSS_ATTR` 或内部静态均可——UI 每帧只读几百字节，放内部 `.bss` 约 1KB 也能接受，优先 PSRAM 静态减少内部 SRAM 占用）＋ 原子索引 `s_pub_idx` 与单调递增 `version`（写方在写非活动缓冲完毕后以 `__atomic_store_n(..., __ATOMIC_RELEASE)` 发布新索引；读方一次性 `__atomic_load_n` 读索引后 `memcpy` 该缓冲再读 version 核对，不一致则重读一次——seqlock 思路或简单双缓冲＋索引即可，拷贝 700B 在 LVGL 每帧仅在有更新时执行，耗时微秒级）。
- 快照包含内容：
  - 基础与供电：`sample_ok`、`sample_age_ms`（距上次成功 1Hz 基础采样）、`pct`（0～100 或 `0xFF` 未知）、`raw_pct`、`pct_known`（连续无效 ≥3 置未知，与 `POWER_GUARD_INVALID_UI_STREAK` 一致）、`vbat_mv`、`vbat_valid`、`charging`、`vbus_present`（`VBUS_GOOD` 同源）、`vbus_good`、`usb_adc_valid`、`vbus_mv`、`vsys_mv`、`vsys_valid`、`die_temp_c`、`die_valid`、`diag_adc_age_ms`（VBUS/VSYS/温度距今毫秒数）；
  - 保护与健康：`low_pct_confirmed`（`power_is_low`）、`vlow_confirmed`（3.45V 兜底确认）、`low_track`、`rail_drift_events`、`rail_fix_ok`、`rail_fix_fail`、`i2c_first_err`、`i2c_recover_ok`、`i2c_resync_fail`、`adc_repair_count`／`adc_repair_fails`（从电源 guard／repair 统计取现成计数）、`power_save_ok`、`power_save_failures`、`power_samples_rejected`、`pm_req_mode`、`pm_eff_mask`、`lvgl_lp_paused`、`mic_idle_closed`、`screen_off`；
  - 供电区间计时：`supply_mode`（当前区间类型：电池／USB）、`interval_started_uptime_s`（本区间起点单调秒）、`interval_start_rtc_epoch_s`（RTC 有效时记录，否则 `-1`）、`interval_duration_s`（已算好的当前区间持续秒数）、`interval_restored`（区间是否跨重启恢复而来）；
  - 复盘与最近开关机：最近 3～5 条启动摘要（时间文本已格式化好、分类标签、VBAT、电量）、`has_unread_review`、`unread_review_kind`、以及每种复盘详情所需的字段（断电前最后落盘 VBAT/PCT、落盘时 `uptimeS`、持续运行时长文本、事件时间文本、`sample_stale` 标记、`summary` 任务名/PC/cause 摘要、`core_dump_present`）；
  - 业务状态镜像（供卡与门禁）：`rec_busy`、`ota_busy`、`ble_transfer_busy`、`format_busy`、`metronome_running`、`export_state`、`export_progress`、`export_files_done/total`、`export_result_text` 摘要、体检运行状态（`test_running`、`test_remain_s`、`test_view` 等——注意测试模型自身由后台维护，快照只向 UI 暴露只读视图）。
- **后台数据来源纪律**：快照在后台填充时，凡涉及 `diag_power`／`diag_history` 内存数组的读取一律走 `diag` 短锁（`diag_lock`／`diag_unlock`，`s_mux` 互斥）只做结构体 `memcpy` 后立即解锁；**任何字符串格式化、JSON 拼装或 SD 写都在锁外做**。复盘分类纯逻辑 `pwrw_review` 吃拷贝出来的 C 结构体，可在宿主测试直接喂合成数据。

### 4.2 异步控制请求接口表（反向流：LVGL → 后台）

LVGL 点击按钮只调用轻量请求函数（只写原子标志／发 FreeRTOS 任务通知／`xQueueSend` 非阻塞发送），立即返回：

| 用户动作 | 请求接口（建议签名） | 后台执行者 | LVGL 得到反馈的方式 | 防抖与保护 |
|---|---|---|---|---|
| 打开电源主页／点刷新电压温度 | `pwrw_bridge_request_refresh(void)` | 通知 `power_poll_task` 用 `ulTaskNotifyTake` 唤醒后调一次 `power_axp_diag_sample` 并合并进快照 | 快照 `diag_adc_seq` 递增后按 hash 重绘「更新于 N 秒前」；未返回前若龄期 <60s 显示原值并标「更新中…」 | 冷却 ≥10s（距上次补采 <10s 直接忽略请求，不重复读 I²C）；页面打开时若缓存年龄 <15s 不自动补采（30s 周期内足够新鲜，减少 I²C） |
| 开始／提前结束／取消体检 | `pwrw_test_request_start(dur_min)`／`finish_early`／`cancel` | 后台 `pwrw` 体检控制状态机（挂在 `power_poll_task` 1Hz tick 驱动超时与状态检查，重活收尾交给 `diag_worker`） | 快照 `test_seq` 与状态变化驱动页面切换 | 所有启动条件在后台再次硬校验（不轻信 UI 按钮 disabled）；重复点开始幂等忽略 |
| 开始／取消全量导出 | `pwrw_export_request_start(redact_names)`／`cancel` | `diag_worker` 单实例后台任务（内部 SRAM 栈 8KB，prio 1） | 快照 `export` 状态与进度字段变化驱动导出页；完成不主动亮屏 | 导出运行中再点启动幂等忽略；取消置原子水位 `s_cancel_req` |
| 复盘「知道了」清除未读 | `pwrw_review_ack(void)` | 纯内存立即清 `has_unread_review` 并请求后台写 NVS 小 KV（已读到的最新 `boot_seq`） | 立即刷新 RAM 快照返回电源主页 | NVS 写失败只影响下次重启是否再次提醒，不影响本次清除；下次启动重读 `review_ack_seq` |

### 4.3 五槽电源卡（`wcard_model_t`）规格

完全复用现有 `wcard`（`firmware/main/ui/desktop/desk_wcard.h/.c`）字段，不修改共享 `wcard` 代码：

- `title = "电源状态"`，`icon = &wicon_st_power_40`（`st-power.svg` 生成 40×40 贴纸位图，`widget_icons.c/.h` 注册并补 `widget_icon_check.py` 校验；固件缺失前 sim 可用线性图标对照，但验收版必须贴纸入仓）。
- `pill` 缓冲区受 `desk_widgets.c` 的 `char s_pill[WLIST_POOL][8]` 限制：**最多 2 个汉字（6 字节＋NUL）或 ≤7 个 ASCII 字符**，下表所有 `pill` 均满足该约束（实现时把 `s_pill` 保持 8B 或扩到 16B 均可，首版不改缓冲、直接用下表短文案）。
- `visual` 统一 `m->visual.kind = WCARD_VIS_MINIBAR; m->visual.bar_pct = pct_known ? pct : 0;`（填充色固件固定 `D_SUCCESS`；`pct=0` 时固件隐藏 fill，轨道仍显示，与低电/未知样式协调；低电不单独染红进度条，靠琥珀徽章＋琥珀 pill＋文字表达）。
- 徽章与 pill 色联动规则（`desk_wcard.c` 中 pill 底色取 `badge` 色、文字取 `badge` 前景色）：常态/充电/USB/未知用 `WCARD_BADGE_BLUE`（复用 `info_bg`/`info_text` 令牌）；低电与未读复盘用 `WCARD_BADGE_AMBER`（复用琥珀令牌），**不新增任何 hex**。

**卡面状态优先级（从高到低，命中即返回；与原型 `pwrWidgetCard` 代码分支顺序完全一致）**：

| 优先级 | 触发条件 | badge | pill | big | sub | desc | 点击目标 |
|---|---|---|---|---|---|---|---|
| 1 | 待机体检运行中 | blue | `体检` | `93%`（未知 `--%`） | `待机体检中` | `剩余 X · 点按查看` | 体检页（running） |
| 2 | 有未读异常复盘（`has_unread_review`） | amber | `复盘` | `93%`（未知 `--%`） | 见复盘类型表 `cardSub` | 见复盘类型表 `cardDesc` | 对应异常复盘详情页 |
| 3 | 基础采样连续无效（`pct_known == false`） | blue | `电量` | `--%` | `读数暂不可用` | `采样异常 · 恢复后自动更新` | 电源主页 |
| 4 | 低电预警（`mode=battery` 且确认低电或 `pct<15` 展示口径，详见下方注） | amber | `低电` | `12%` | `电量偏低` | `请接电源 · 低于 10% 将停录` | 电源主页 |
| 5 | USB 充电中（`vbus_present && charging`） | blue | `充电` | `93%` | `充电中` | `USB 充电 12 分钟 · 4.14 V` | 电源主页 |
| 6 | USB 已接但未充电（`vbus_present && !charging`） | blue | `USB` | `100%` | `USB 供电` | 满充停充：`满充停充 · 正在用 USB 供电`；其他未充电：`已接 USB · 暂未充电` | 电源主页 |
| 7 | 常态纯电池供电（`!vbus_present`） | blue | `电量` | `93%` | `电池供电` | `已用电池 2 小时 15 分` | 电源主页 |

**优先级与判色细则说明**：

- 低电判色 `low` 与现有 H1 首页保持同一展示口径：采用 `desk_home_render` 已有的 `pct != 0xFF && pct < 15`（H1 在 `pct<15` 即把电池条染橙并显示「电量偏低，请连接电源」，见 `desk_home.c:908`），避免同设备出现首页已橙、卡片还没橙的口径不一致；同时 `sub`/`desc` 明确提示 `<10%` 确认停录，`<10%` 自动停录判定本身仍走 `power.h` 连续确认与 `charging` 条件，不受卡片展示影响。
- 满充停充 vs 其他未充电子状态判定：优先看 PMIC 充电完成/满充相关条件（初版可靠规则：`pct >= 99` 或 `vbat_mv >= 4150` 且非充电态作为“满充/近满充停充”提示；其余 `vbus_present && !charging` 显示通用 `已接 USB · 暂未充电`）。**不把猜测的“温度保护/限流”原因写进 UI**——除非后续核对 AXP2101 充电状态/保护寄存器位并实机验证后才细分。原型 `pwr-usb-full` 场景演示满充停充，非满充暂缓文案已在上表定义并由 `pwrw_model` 单测覆盖。
- 体检完成或结束后卡片回到下表常态优先级（运行中由优先级 1 显示 `pill="体检"` 与剩余时间），不额外保留「报告」pill（第 7 项已拍板 A）；最近一次报告通过待机体检说明页（intro）底部的「上次体检报告」可点行回看。
- 体检运行时若同时有未读异常复盘：按上表优先级 1 体检优先（正在进行的测量状态更紧急可见），复盘提醒在体检结束后自然浮现。

### 4.4 异常复盘判定与「最近开关机」列表

#### 4.4.1 数据来源与分类真值表

输入：最新一次启动记录 `cur`（`diag_history` 中 `seq` 最大者）与上一次启动记录 `prev`（同 boot 链条按 `seq` 递减紧邻一条）、系统启动消费出的 `expected_manual_poweroff_consumed`（即本次上电前是否由固件正常长按关机流程写入了预期标记）、以及 `diag_power` 的 `incident` 槽信息与最后落盘 `powerSample`。

| 优先级 | 判定条件（对本次新启动 `cur` 成立） | 复盘 `kind` | 是否触发未读琥珀提醒卡 | 展示分类与要点 |
|---|---|---|---|---|
| 1 | `cur.resetReason == PANIC(4)` 或看门狗类复位（`INT_WDT/TASK_WDT/WDT`，具体枚举以 IDF `esp_reset_reason_t` 为准） | `panic`（系统异常重启） | 是 | 显示人性化异常原因（`panic_reason` 含 `stack overflow` 映射为「程序栈空间溢出」，其他写「固件异常中止」）；附异常任务名；提示崩溃转储是否仍在 Flash 可导出 |
| 2 | `cur.resetReason == BROWNOUT(9)`，或非预期 `POWERON(1)` 且事故槽最后有效 VBAT `< 3600 mV`（或断电前已处低压确认） | `lowvolt`（低电压关机） | 是 | 结论「上次因电池电量过低关机」；给出断电前最后落盘 VBAT 与电量、建议连接 USB 充电后开机 |
| 3 | `cur.resetReason == POWERON(1)` 且 `!expected_manual_poweroff_consumed` | `loss`（非预期断电） | 是 | 进一步细分显示（仍归 `loss` 详情页）：事故槽 VBAT 有效且 `<3700mV` 提示「断电前电压偏低」；VBAT 正常（如 `4.14V / 93%`）则明确写「断电前电池仍有充足电量，多见于电池接触瞬断或外部供电瞬断」；无有效事故样本时显示 `--` 并说明「未找到断电前落盘电源样本」 |
| 4 | `cur.resetReason == USB(11)` | `usb`（USB 接口复位） | **否**（只进「最近开关机」列表，可点看详情） | 明确写「由电脑串口工具连接、调试器或刷写触发，与电池掉电无关」；给出当时 VBAT/VBUS 记录（如有） |
| 5 | `cur.resetReason == SW(3)`（软件重启，常见于 Studio 辅助 OTA 切槽重启、恢复出厂或系统重启流程） | 不建异常复盘（列表标签 `软件重启`） | 否 | 在「最近开关机」列表显示「软件重启 / 升级重启」；绝不把 OTA 正常切槽（如实机 `SW` 后切 `ota_0/ota_1`）误报成崩溃或掉电 |
| 6 | `cur.resetReason == POWERON(1)` 且 `expected_manual_poweroff_consumed == true` | 正常人为关机（列表标签 `手动关机`） | 否 | 正常状态，不进异常复盘页（列表可只展示不可点文本） |
| 7 | `resetReason` 未知或 RTC/历史无效 | 列表标签 `重启（原因未确认）` | 否（保守不报警） | 仅在详情／导出 `boot_history.jsonl` 保留原始枚举数值供分析 |

- **已读标记持久化**：NVS `bee_diag` 增加一个 `uint32_t` 小键 `pwr_rev_ack`（记录用户已确认或已自动消除到的最新 `boot_seq`）。当 `cur.seq > pwr_rev_ack` 且命中上表「触发未读提醒卡 = 是」时置 `has_unread_review=true`；用户点「知道了」写 `pwr_rev_ack = cur.seq` 并清 RAM 标志。这样**设备重启后不会把同一次旧复盘反复弹出来**；同一次开机内用户未点「知道了」，提醒卡保留。
- **`power` 槽位 `pwr_inc` 生命周期注意**：`diag_power_capture_poweron` 在新 `boot_seq` 的 `POWERON` 且非预期手动关机时把“上一个最新历史槽”复制进 `incident` 槽——因此 `incident` 槽对应的是**本次启动前那一次意外断电现场**，其 `boot_seq` 字段保留被复制槽的 `bootSeq`（见 `diag_esp.c:519` 打印的窗口 `bootSeq`）。后台复盘读取时应核对 `incident` 槽存在且其最后样本时间早于 `cur` 启动时间（防止误拿更久以前的陈旧事故槽当成本次断电现场）：若 `incident` 槽最后样本的 `rtcLocalEpochS` 与 `cur.rtcLocalEpochS` 相差 > 合理间隔（例如 > 24 小时或晚于 `cur` 启动时间）或时间无效无法核对时，**降级为不展示具体断电前电压（显示 `--`），只保留按复位原因的定性结论并在详情注明「事故电源样本缺失或时间不可对齐」**。这条时间对齐校验能防止把旧快照错配到新断电上，是实机复盘可信度的关键！
- **「最近开关机」列表数据源**：取 `diag_history` 最新 3～5 条（最新一条是“本次开机”事件，展示本次开机类型与来源；其下为前几次启动记录），每行显示 `时间标签（如 今天 08:42 / 昨天 23:18，RTC 无效则显示 启动 #seq）` ＋ `类型标签`（电源键开机／手动关机后上电／意外断电恢复／低电压恢复／软件重启／USB 复位／异常重启恢复）。列表里**凡是异常或 USB 复位项都可点击进入对应复盘详情页**（`pwr-review-usb` 即从该行进入），正常项为只读文本。原型 `pwr-home`／`pwr-home-scrolled` 已演示该列表与可点 USB 行。

#### 4.4.2 复盘文案（与原型逐字对应）

| kind | 标题（左）＋徽标（右） | 正文描述 | 四行 KV 字段 | 底部注释 | 卡片 `cardSub` / `cardDesc` |
|---|---|---|---|---|---|
| `loss` | `上次发生了意外断电` ＋ `非预期断电`(warn) | `设备经历了一次非人为操作的断电后再上电。断电前电池仍有充足电量，多见于电池接触瞬断或外部供电瞬断。`（若 VBAT 偏低或缺失由模型换对应子文案） | 恢复开机时间／断电前电池电压／断电前表显电量／断电前持续运行 | `注：电压为断电前最后落盘值（常规最多滞后约 30 秒）` | `上次意外断电` ／ `断电前 4.14V · 点按查看` |
| `lowvolt` | `上次因电池电量过低关机` ＋ `低电压关机`(danger) | `断电前电池已跌至低电保护区。请连接 USB 充电后再开机；若轻度使用也常低电关机，建议导出诊断排查。` | 发生时间／断电前电池电压／断电前表显电量／保护机制（`低电压确认保护已触发`） | `注：电压取自断电前最后落盘样本，设备另有低压确认保护` | `低电压关机` ／ `断电前 3.44V · 请充电后使用` |
| `panic` | `上次固件异常中止后自动重启` ＋ `系统异常`(danger) | `设备检测到严重软件异常并自动重启恢复。崩溃现场已保存在设备转储区，导出诊断时会原样写入 TF 卡供符号解析。` | 发生时间／异常原因／异常任务／崩溃转储文件 | `注：指令地址、原始异常码与 ELF 哈希均写入诊断包 manifest` | `上次异常重启` ／ `系统异常已恢复 · 点按查看` |
| `usb` | `上次由 USB 主机侧触发重启` ＋ `USB 复位`(blue) | `该复位类型由电脑串口工具连接、调试器或固件刷写触发，与电池掉电无关。复位时电池与 USB 电压均正常。` | 发生时间／复位类型／当时电池电压／当时 USB 输入 | `注：此类复位常见于串口工具或刷写，与电池电量无关` | `USB 触发重启` ／ `非电池掉电 · 点按查看详情` |

- 复盘详情页底部并排双按钮：`知道了`（确认并清未读，返回电源主页）与 `导出诊断`（进入导出确认页，`pwrExportFrom="pwr"`）。全部 4 个复盘场景在原型中均一屏完整显示、按钮完整可见。

### 4.5 电池使用区间计时规则

- 供电模式由 `vbus_present`（`VBUS_GOOD`）决定：`vbus_present=false` 为电池区间，`true` 为 USB 区间（内部再分 `charging` 仅影响文案中的“充电”标签）。
- 正常路径：1Hz 轮询检测 `vbus_present` 沿变化时更新区间起点 `interval_started_uptime_s = now_uptime_s`，并记当前 `rtc_epoch_s`（有效才记）；`interval_duration_s = now_uptime_s - interval_started_uptime_s`。
- **跨重启恢复（轻量 NVS）**：在 NVS `bee_diag` 存一个小 blob（≤ 24B：magic/version、`mode`、`started_uptime_s` 对应的已运行秒数累计、`start_rtc_epoch_s`、`crc`）——只在 **VBUS 状态沿变化且距上次写盘 ≥60s** 时写入（沿抖动时不刷 Flash；常态一天几次插拔，NVS 擦写磨损可忽略）。
- 重启恢复判定：若开机后当前 `vbus_present` 与保存的 `mode` 一致且保存记录 CRC 有效，则区间时长恢复为 `已保存的区间累计秒数 + 本次开机后秒数`（标记 `interval_restored=true`）；若 RTC 当前有效且保存的 `start_rtc_epoch_s` 有效，也可以直接显示自该起点以来的日历时间差（取两者较小者防时钟跳变干扰，方案默认用单调秒累计更抗对时跳变）。VBUS 状态与保存不同则重新从 0 计当前区间。
- 显示文案：`本次使用电池 X`／`本次充电已持续 X`／`已接 USB X`；`X` 小于 1 小时显示 `X 分`，1～10 小时显示 `X 小时 Y 分`，超 10 小时显示 `X 小时`（减少抖动宽度；卡面 `desc` 与详情 `sub` 复用同一纯格式化函数，宿主单测覆盖 59s/60s/3599s/3600s 边界）。

### 4.6 电源健康哨兵分级（`供电健康` 面板）

`供电健康` 状态严格分四档（全读本次启动 RAM 计数与采样有效位，零额外 I²C）：

> 版本口径说明：已发布的 **`0.6.2`（build 645）** 规则为 `i2c_resync_fail > 0` 即判 `需检查` 并在本次开机内锁存到重启（曾导致一次总线重同步探活失败后采样早已恢复仍整晚挂琥珀横幅）。下表为 2026-12-25 实机反馈后维护者拍板**方案 1** 的修订规则（`i2c_resync_fail > 0` 只在最新采样仍失败时保持强告警，采样恢复成功即自动转 `已自愈`），纳入后续固件版本，不追溯改写 `0.6.2` 发布包；离线验证记录见 [`TESTING.md`](TESTING.md) §2.42。

| 档位 | badge（`med-badge` 类） | 进入条件（全部基于本启动计数） | 卡/主页展示文案 | 后续动作引导 |
|---|---|---|---|---|
| `fail` 需检查 | danger `需检查` ＋ 主页顶部 `pwr-banner-sm` 琥珀警示条 | `pct_known == true` 且满足任一：① `rail_fix_fail > 0`（电压轨修复失败）；② 基础采样连续失败 `consec_sample_errs >= 3`（仍在持续异常）；③ `i2c_resync_fail > 0` 且最近一次基础采样仍失败（`consec_sample_errs > 0`，重同步失败后采样尚未恢复） | 主页顶部横幅：`供电保护异常 · 当前读数可能不准，建议导出诊断`；健康卡：`电压轨修复或总线重同步失败，读数可能不准` | 建议「导出诊断」排查持续异常；若随后采样恢复成功会自动降为 `已自愈` |
| `unknown` 待确认 | 默认灰 `待确认` | `pct_known == false`（采样无效但尚未判 `fail`） | `电源采样暂不可用，健康状态待确认` / `建议稍后重试或导出诊断查看原始计数` | 不报错也不报正常；可去导出诊断查看原始错误计数 |
| `recovered` 已自愈 | warn `已自愈`（琥珀徽标，无顶部异常横幅） | 无 `fail`/`unknown`，满足任一：① `rail_drift_events > 0`（电压轨漂移已恢复）；② ADC 配置自修复次数 > 0；③ `i2c_resync_fail > 0` 且最新采样已恢复成功（`consec_sample_errs == 0`，随采样恢复自动转入、不锁存到重启）。普通 `i2c_recover_ok` 偶发自愈不单独触发本档 | 轨漂移：`电压轨曾漂移 N 次，已自动恢复`＋`总线瞬断自愈 M 次 · 当前采样正常`；重同步失败后恢复：`总线曾波动已恢复 · 当前采样正常`＋`此前发生 N 次总线异常，均已自动恢复`（`N = i2c_resync_fail`）；ADC 修复：`电源配置已自动恢复`＋总线自愈计数行 | 已自动恢复且当前采样正常，正常观察即可，无需导出排查或重启 |
| `ok` 正常 | ok `正常` | 以上均不满足（包括仅有零星 `i2c_first_err/recover_ok` 总线瞬断自愈） | `电压轨稳定 · 低电保护待命 · 落盘正常` ＋ `后台自愈统计无异常 · 更新于 X`（注意：若 `i2c_recover_ok > 0`，第二行写 `总线瞬时波动 N 次均已自愈 · 更新于 X` 如实告知，但 badge 仍保持绿色 `正常`） | 无需操作 |

> **为什么 `i2c_recover_ok > 0` 不把健康卡变黄**：2.16 共享 I²C 瞬时 NACK 后探活重试成功在既有设计中属已认知的低频背景现象（实机新启动十余秒即可出现 `firstErr=1 recoverOk=1 resyncFail=0`）。若把 `recover_ok>0` 当异常黄标，健康哨兵会常年误报，用户反而忽视真正的 `resyncFail`／`fixFail`。因此只有电压轨漂移（`rail_drift_events>0`）或 ADC 自修复才把状态提升为 `recovered`，普通总线自愈次数仅在文字里如实显示。原型 `pwr-health-recovered` 场景用 `rail_drift=1` 演示琥珀 `已自愈`，与规则完全吻合。

- 若后续核实 `diag_power` NVS 落盘 `save_failures > 0` 或 `power_axp_save_ok == false` 持续多周期，也归入 `fail`（或独立提示「电源记录保存异常」，首版合并入 `fail` 文案副行说明落盘失败即可）。`power_axp_diag_sample` 的 `adcErrorMask` 在 `TS` 通道本身位有效但 TS 电压超范围不属于 I²C 错误（`adcErrorMask` 为 I²C 传输错误掩码，实测为 `0`），不要把 `tsVoltageValid=false` 当成 ADC 故障计入健康告警。

---

## 5. 电源主页其余区块与详情数据展示规则

原型 `pwr` 主页结构自上而下（`subpage-content` 纵向滚动、底部导航钉底）：

1. **顶部条件横幅**（仅满足条件时渲染，1 行紧凑 `pwr-banner-sm` 高）：
   - 未读复盘横幅：`新记录：<cardSub> ›`（可点直接进复盘详情）；
   - `health=fail` 供电保护告警：`供电保护异常 · 当前读数可能不准，建议导出诊断`。
   - 未命中时不渲染（不占高度、不留空位）。
2. **状态英雄卡**（复用 `.power-hero` 视觉容器）：
   - 左上 `当前电量`，右上 `更新于 X 秒前`（基础采样龄期；未知时写 `采样异常`）；
   - 大号电量：`93%`（未知 `--%`）；低电时数字与副行用 `notice` 琥珀色；
   - 状态行 `电池供电中`／`USB 充电中`／`USB 供电 · 电池已满`／`USB 供电 · 暂未充电`／`电量读数暂不可用`；
   - 副行 `本次使用电池 2 小时 15 分` 等区间时长文案（低电时显示 `请接电源充电 · 低于 10% 停录 · 低电不测体检`）。
3. **双操作按钮行**（高 48px，等宽两列，间距 8～10px）：
   - 左主按钮「待机体检」：进入体检页 intro；**未充电且 `pct<20%`（或 `pct_known=false`）或正在录音时按钮 `disabled`**（禁用态用实色 `card2` 底＋`text2` 字，不叠 `opacity:.42` 导致文字不可读——原型已按此修正）。
   - 右次按钮「导出诊断」：进入导出确认页（`pwrExportFrom="pwr"`）；导出正在运行时点击仍可进入导出页查看进度（按钮文案可动态变 `查看导出进度`，或保持「导出诊断」由导出页按当前状态显示 running 视图——首版选后者简单统一：导出页渲染以 `S.pwrExport.stage`／后台实际导出状态为准）。
4. **供电健康卡**（四档内容见 §4.6）。
5. **下滑提示按钮条**（高 ≥48px，样式为整行灰底圆角按钮）：`最近开关机与电压温度` 右侧 `下滑查看 ›`——点击平滑滚动到下方详情区。首屏未滚动时该按钮完整可见，其下方内容整体在折叠线以下（原型已对全部 7 个 `pwr` 主页变体双主题做几何断言：`按钮 bottom=384 < 折叠线 388`、`后续内容 top=396 > 388`，无半截字露出）。
6. **`#pwr-after-hint` 下方滚动区**（仅内容区纵向滚动）：
   - 「最近开关机与复位」3 行列表（异常/USB 行可点进复盘详情）；
   - 「电压与温度」4 行参数：`电池电压`、`USB 输入`（电池模式固定写 `未连接`；USB 模式且 ADC 有效写 `4.97 V`、ADC 无效写 `--`）、`系统电压`（有效写值、无效 `--`）、`PMIC 芯片温度`（`35.5 °C` 或 `--`）；
   - 参数卡内时效说明：`电压与芯片温度正常每 30 秒更新一次（打开本页会请求后台补采一次），不是每秒瞬时值。`（若实际低压跟踪 5s 中，括注写「低压跟踪中每 5 秒更新」）；
   - 底部边界说明（居中两行）：`芯片温度不代表电池或环境温度`／`本机无电池电流与有效电池温度读数 · 不预测剩余续航`。

---

## 6. 包 3：一键熄屏待机体检详细设计

![待机体检状态与中断迁移图](images/pwrw-test-fsm.png)

### 6.1 与现有 `pwr slog` 底层接口的关系（兼容优先）

不改动串口 `pwr slog` 的既有行为，采用参数化扩展：

- 新增 `int power_axp_pslog_start_ex(const char *name, uint32_t duration_s, bool suppress_med);`
  - 原 `power_axp_pslog_start(name, duration_s)` 改为直接 `return power_axp_pslog_start_ex(name, duration_s, true);` ——串口 `pwr slog` 的抑制提醒、日志输出文本、参数校验范围（`10..1200s`）、文件路径格式 `/sdcard/PL_<name>.CSV` **逐字节保持原行为**。
  - 当 `suppress_med == false`（UI 体检）：**不读不写 `med_service_diag_set_suppress`**，记录布尔 `s_pslog_did_suppress=false`，结束时仅当 `s_pslog_did_suppress==true` 才恢复原 suppress 状态（杜绝“测试结束时把用户本已手动/其他原因改过的 suppress 状态错误回滚”的竞态——串口路径仍保持原有保存/恢复配对逻辑，非 suppress 路径完全不碰它）。
- 新增无 `printf` 的只读状态查询接口（供后台/UI 轮询，避免为查状态去解析串口文本）：
  - `bool power_axp_pslog_running(void);`（用显式维护的原子布尔 `s_pslog_active` 管理运行态，消除直接读任务句柄的竞态）；
  - `uint32_t power_axp_pslog_lines_written(void);` 与 `uint32_t power_axp_pslog_generation(void)`（每次启动递增代数号）以及 `power_axp_pslog_stop_reason_t`（自然到时／主动 stop 请求／内部写错停止）。
- `name` 选择：UI 体检统一前缀 **`W2T_`＋4 位序号**（如 `W2T_0012` → 文件 `/sdcard/PL_W2T_0012.CSV`，`name="W2T_0012"` 共 8 字符，符合 `[A-Za-z0-9_-]` 与长度 ≤23 约束）。启动前用 `stat()` 从 RAM 递增计数器与扫描现有文件得到的下一个空闲序号开始找，**确保文件名不存在**，绝不因 `fopen("w")` 覆盖任何既有 CSV。
- **不在根目录写 `.tmp` 再 rename**：直接写正式命名的 CSV（它本身就是标准格式逐秒数据，断电时 FAT 上最多丢最后一行缓冲，已有每秒 `fflush+fsync` 保护，不会损坏文件系统）。体检结论另存**同名 `.json` sidecar**（如 `/sdcard/PL_W2T_0012.json`，用写临时小文件＋`rename` 或直写 ≤1KB 小文件均可，因 `.json` 只是摘要，缺失时也有明确降级文案，不阻塞录音主业）。用户主动「取消并删除」才 `remove(CSV)` 且不写 `.json`（若同名 `.json` 恰好已存在旧文件因选名时已避开 `.csv` 不存在所以也不会存在）。

### 6.2 启动门禁（后台硬校验，全部满足才允许进入 RUNNING）

| 序号 | 门禁条件 | 不满足时的页面表现（原型场景对应） |
|---|---|---|
| G1 | **确实未接外部供电**：`vbus_present == false`（`VBUS_GOOD == 0` 且 `st1` 采样有效），**不是**仅判断 `charging == false` | `pwr-test-need-unplug`：顶部琥珀横幅「当前仍插着 USB：请拔掉 USB 线后再开始纯电池测试」，「开始测试」`disabled` |
| G2 | **录音完全空闲**：`buzz_recorder_state() == BUZZ_REC_STATE_IDLE && !buzz_recorder_rec_busy_or_starting()` | `pwr-test-rec-block`：琥珀横幅「录音进行中：录音优先，停止录音后再做待机测试」，按钮 `disabled` |
| G3 | **无冲突后台任务**：非 `buzz_fw_busy()`（OTA）、无诊断导出任务运行、无其他串口 `pwr slog` 正在运行（`!power_axp_pslog_running()`）、非格式化中 | 按钮 `disabled` 并显示对应占用原因（串口 `pwr slog` 在跑时不越权替用户停止，提示稍后再试或到串口停止） |
| G4 | **节拍器未运行**：当前无节拍器发声会话（避免高负载外放干扰底噪） | 按钮 `disabled` 并提示先停止节拍器（原型未单列场景，复用统一阻断横幅样式，文档规定文案 `节拍器运行中：请停止节拍器后再做待机测试`） |
| G5 | **TF 卡可用且有空间**：SD 已挂载 FAT32，`storage_free >= 4MB` | 琥珀横幅「存储卡不可用…」，按钮 `disabled` |
| G6 | **电量已知且非低电**：`pct_known == true` 且未充电 `pct >= 20%`（同时 `!power_is_low()` 确认低电） | `pwr-low`（主页）：体检按钮直接 `disabled`；若直接进体检页则显示 `当前电量 X%（低于 20%）：不建议放电测试，请先充电` |

### 6.3 运行中行为、计时与熄屏规则

- **熄屏不中断**（与节拍器「熄屏即停」**相反**，UI 文案已写明）：手动按 PWR 熄屏、30s 自动熄屏、返回桌面、切到其他一级页、进入其他小组件页，后台 `pwr_slog` 任务都继续按 1Hz 采样写 CSV；测试页只是显示窗口，关闭窗口不销毁测量。
- **运行期间不做额外 I²C**：测量只用 `power_axp` 既有 `pwr_slog` 1Hz 读（原本就有），`power_poll_task` 原有 1Hz/30s 采样照常，UI 显示的当前电压电量全部从 `pwrw_snapshot_t` 读取（哪怕用户亮屏停在体检页 10 分钟，也不因页面刷新多触发一次 ADC 全量采样）。
- **屏幕策略**：**不申请保亮 hold、不调用 `trigger_activity` 刷新无操作计时、不修改持久化 `SETTINGS_SCREEN_OFF_S`**——测试页亮屏 30s 后按用户原设置自然熄屏（这正是测试想要的纯电池熄屏工况）。用户在测试途中手动亮屏查看进度的时间会计入 CSV 的 `scr_off=0`（亮屏点），在斜率统计时被剔除（见 §6.5）。
- **完成与中断均不主动亮屏、不响提示音**：测量结束时设备若处于熄屏状态，**保持熄屏**；W2 卡在下次用户亮屏浏览小组件时显示完成状态（或体检报告已就绪提示）。若用户正亮屏停留在体检页或本机 UI 前台，则页内模型切到报告视图（切页视图更新属于普通 LVGL 脏检查，绝不非 LVGL 线程调 `lv_refr_now`）。录音/提醒来了按全局浮层规则覆盖。
- **提前结束按钮与取消按钮**（原型 `pwr-test-running` 并排两按钮）：
  - `提前结束出报告`：停止 `pslog`，保留 CSV，异步进入收尾分析（`view=done` 但标记 `early=true`，badge 显示 `参考结果` 或 `完整测量`——若有效熄屏 ≥ 设定目标时长则按完整测量，不足则标 `参考结果`，原型 `pwr-test-done` 演示正常全程完成）；提前结束时有效熄屏 `<180s` 报告显示 `样本不足`（不硬凑斜率）。
  - `取消并删除`：置停止请求并**等待确认 `pslog` 已停止关闭文件**（后台任务通过状态机异步等 `s_pslog_active=false` 超时上限约 2.5s，不在 LVGL 同步死等），确认关闭后 `remove()` 该 CSV 并返回 intro 提示「已取消测试，本次临时记录已删除」；若 2.5s 内任务仍未退出（极端 I²C/SD 阻塞），不强删正在写的文件，保留 CSV 并在状态里说明已请求停止。

### 6.4 中断触发矩阵（保护主业与测量有效性）

后台体检控制 tick（1Hz，挂在 `power_poll_task` 或轻量 `pwrw` tick 中，只做快速状态检查，不读卡）按以下优先级判定：

| 触发源 | 检测机制（全为 RAM 读取或原子标志，零新增 I²C） | 动作 | 中断码（写 `.json` sidecar） | 用户可见说明（原型场景） |
|---|---|---|---|---|
| 用药提醒实际触发（最高优先级之一，与录音并列最高） | `med_service_get_status` 中按 `slot_id` 匹配的 `rem[i].prompt_count` 较启动基线增加，或 `rem_count` 变化（保守视为计划/提醒变化） | **立即请求停止测量，恢复路径不做任何 suppress**；用药提醒自身流程完全独立、正常亮屏、正常响铃 | `aborted_med` | `因用药提醒自动结束 · 提醒已正常响铃`（`pwr-test-stop-med`；若提醒浮层激活，`overlay` 直接盖在报告页上方，关闭提醒后看到该说明） |
| 开始录音或进入录音忙 | `buzz_recorder_rec_busy_or_starting()` 变为 true（同时实体键开录路径不检查体检状态，**开录永不因体检而延迟或拒绝**） | 立即置 `pslog_stop_req` 停止 CSV 采样；不做同步阻塞收尾拖慢开录（收尾分析异步由 `diag_worker` 后做） | `aborted_rec` | `因开始录音自动结束 · 录音优先`（原型在文案映射中已含 `rec` 分支） |
| 接入外部供电 | 连续 2 次 1Hz 采样 `VBUS_GOOD==1`（约 2s 内确认，避免单次 ADC 毛刺误判；首次检测到 VBUS 位时立即暂停统计后续样本有效性——CSV 本身有 `st1` 列可精确按行剔除） | 停止测量并收尾，后续 USB 点自然被分析器剔除 | `aborted_usb` | `中途接入 USB · 已自动结束测试`（`pwr-test-stop-usb`） |
| 电池进入低电保护 | `pct_known && !charging && pct < 15`（低于 15% 提示线即保守停止耗电测试）或 `power_is_low()`／`vlow_confirmed` 任一确认触发 | 停止测量收尾 | `aborted_low` | 顶部说明「因电量偏低自动结束测试，请先充电」（复用 stopped 版式） |
| OTA 开始／节拍器启动 | `buzz_fw_busy()` 变 true，或节拍器运行状态变 true | 立即终止体检（OTA 优先级高于测试，避免固件更新期间 SD/功耗负载） | `aborted_fw`／`aborted_metro` | 对应原因短文案（≤22 字一行） |
| SD 记录失败 | `pslog` 内部 `fprintf/fflush/fsync` 出错累计（需给 `pwr_slog_task` 加一个写错计数/错误退出标志，现有 `pwr_slog_task` 未检查 `fprintf` 返回值，实现时顺手补上写错检测并以 `stop_reason=io_error` 退出） | 停止测量；CSV 可能已不可写，**不强求再写 sidecar**（写不进卡时不反复重试写 SD） | `aborted_sd`（仅记录到 RAM/UI） | 显示「存储写入失败，测试已停止，请检查 TF 卡」，复用红色/琥珀警示，不弹阻塞格式化框 |

> 所有非取消类终止（自然到时除外）都保留已采集的 CSV 文件供开发者事后核对原始数据，并在 `.json` sidecar 写明 `status` 与 `reason`；只有用户在运行页显式点「取消并删除」才删除 CSV。

### 6.5 斜率统计算法（分段固定效应 OLS，剔除弛豫与亮屏，纯逻辑可穷举单测）

CSV 列已足够：`t_ms, up_ms, st1, st2, vbat_mv, vbus_mv, vsys_mv, reg34, scr_off, err`。

纯逻辑模块 `pwrw_test` 的输入为解析后的轻量结构体数组（每点仅 `t_ms / vbat_mv / st1 / scr_off / err` 等 5 个字段；1200 点 × 16B = **19.2KB**，在 `diag_worker` 的 PSRAM 临时缓冲中分配，不占内部 SRAM 大栈；或由 CSV 逐行流式两遍扫描，连 19KB 数组都省掉——**推荐两遍流式扫描 CSV**：第一遍统计各连续熄屏段的有效点数与校验范围，第二遍累加固定效应矩量，栈上只需 4KB 读缓冲，内存占用极小！）：

1. **有效样本点判定**（必须同时满足）：
   - `err == 0`；
   - `st1` 的 VBUS 位 `(st1 & 0x20) == 0`（**纯电池供电**，凡插 USB 行一律剔除）；
   - `scr_off == 1`（**熄屏行**，亮屏行不计入斜率分子分母，但计入总测试时长与亮屏时长统计）；
   - VBAT 数值在合理物理区间（如 `3000..4500 mV`）且相邻两点 `t_ms` 差落在 `[600ms, 1800ms]`（间隔异常断裂视作分段边界，防止跨长暂停连线）。
2. **分段与弛豫剔除**：
   - 按 `scr_off==1` 连续段切分为若干「熄屏子段」（相邻有效点间隔 >3s 或出现非熄屏点也切分新子段）；
   - 全测试层面剔除**从起点开始的前 60 秒弛豫期**（`t_ms < 60000` 的点全部不计斜率，与原型 running 页「斜率剔除首分钟」一致）；
   - 每个熄屏子段只有在段内剩余有效点数 **≥ 30** 且覆盖时长 **≥ 25s** 时才纳入拟合（太短的碎段噪声大，直接丢弃但计入报告提示）。若中途被提醒/亮屏打断后重新熄屏，各子段分别去均值（固定效应），可自然把亮屏前后两段合并估计出纯熄屏斜率而不受中间亮屏充电/耗电阶跃影响。
3. **固定效应斜率公式**（消除各子段 SOC 电平差）：
   - 对每个保留子段 `k`，先算段内时间均值 `mean_t_k`（单位秒，用段内首点时间归一化：`dt = (t_ms - seg_first_t_ms)/1000.0`，避免大整数平方溢出/精度损失）与电压均值 `mean_v_k`（mV）；
   - 全样本累加去中心化交叉项与平方项（用 `double`，累加规模 ≤1200 点，双精度误差远小于 0.001 mV/min）：
     `S_tt = Σ Σ (dt - mean_dt_k)^2`，`S_tv = Σ Σ (dt - mean_dt_k) * (v - mean_v_k)`；
   - 斜率 `slope_mv_per_min = 60.0 * S_tv / S_tt`（`S_tt <= 0` 时无斜率）。
   - 负值表示电压下降（放电），正值表示回升。报告同时给出 `稳态电压变化`（末段末点电压中位数/均值 − 首段弛豫后起点参考均值，避免用单点毛刺：首末参考电压均取各自连续 ≥15 个有效点的均值）和 `表显电量变化`（原始 `pct` 采样来自电源快照或 CSV 对应时刻缓存——注意 CSV 本身不记 `pct`，体检报告所需的 `pct_start/pct_end` 由体检后台状态机在起止时刻从 1Hz 电源快照记录，连同子段切换时的电量记录进内存结构，收尾写 sidecar，无需改 CSV 表头格式！**保持 CSV 表头与 `pwr slog` 完全一致** 这一点很重要，保证现有 Python 分析脚本可原样读取体检 CSV）。
4. **时长积分与报告分级口径**：有效熄屏与亮屏时长采用**相邻行区间积分归属**（而非简单链长＋1）：第 `k` 行覆盖到第 `k+1` 行的间隔 `dt_ms`，当 `0 < dt_ms <= 2000` 时计入该行所属桶（纯电池熄屏有效行入熄屏桶、`scr_off==0` 行入亮屏桶、其余无效/错误行入断档桶），长断档（`dt_ms > 2000` 或乱序）整段计入断档桶；最后一行覆盖最近一次有效间隔（无则默认 1000ms）。因此 `elapsed_s`（三桶毫秒之和四舍五入到秒）与 `effective_screen_off_s`、`screen_on_s` 严格守恒、不受 1s 或 2s 采样间隔影响；`ratio_pct` 按毫秒精确比例四舍五入到 0～100 整数。
   **报告分级规则**：
   - `has_slope` 条件：`effective_screen_off_s >= 180`（区间积分有效熄屏满 3 分钟）且存在达标子段（`fit_seg_count > 0`）且 `S_tt > 0`；不满足时 `slope_mv_per_min` 无效、sidecar 写 `null`、页面显示 `--` 与「有效熄屏不足 3 分钟，不计算斜率」。
   - badge 文案（纯函数 `pwrw_test_badge_for(status, has_slope, lit_s)` 唯一真源，原型已按此实现）：
     - `!has_slope` → 琥珀 `样本不足`；
     - `status == DONE` 且 `lit_s == 0`（跑满设定全程且无亮屏时间）→ 绿色 `完整测量`；
     - `status == DONE` 且 `lit_s > 0`（跑满设定全程但含亮屏段已剔除）→ 蓝色 `参考有效`；
     - `status == EARLY`（用户提前结束）或 `status == ABORTED`（自动中断）且 `has_slope` → 琥珀 `参考结果`；
   - 页脚固定注明：`注：电压斜率不是电流 mA · 相近电量区间对比 · CSV 已存 TF 卡`。
   - **“下降平缓/偏快”阈值不在首版写死**：`LOW_POWER_PLAN.md` 已实测不同 SOC 区间 OCV 斜率差异大（同模式 A1 vs A2 相差 61%），所以首版只给客观数值与参考标签，如后续要给出健康分级提示线，先收集本机型在不同 SOC 区间多次实测分布后再单独评审阈值。

### 6.6 体检结果持久化与重启恢复

- `.json` sidecar（文件名 `/sdcard/PL_W2T_NNNN.json`）字段建议：
  - `schemaVersion: 1`、`csvFile: "PL_W2T_0012.CSV"`、`fwVersion`、`fwBuild`、`bootSeq`；
  - `status`: `"done" | "early" | "aborted"`；`reason`: `"duration" | "user_early" | "med" | "usb" | "rec" | "low" | "fw" | "metro" | "sd_io"`；
  - `requestedDurationS`、`elapsedS`、`effectiveScreenOffS`、`screenOnS`、`removedSegmentsCount`；
  - `pctStart`、`pctEnd`（0～100，无效 -1）、`vbatRefStartMv`、`vbatRefEndMv`（均带有效位，无效 -1）、`slopeMvPerMinMilli`（斜率放大 1000 倍整数存储如 `-1100` 表示 `-1.100 mV/min`，无斜率用 `null`）、`startRtcEpochS`、`startRtcValid`。
- 进入体检页 intro 时后台扫描最近的 `PL_W2T_*.json`（按序号最大，限制最多查看最近 32 个候选避免遍历慢）：有则在 intro 页「开始测试」按钮下方显示一行「上次体检报告」可点行（左文案 `上次体检报告`，右侧显示上次斜率如 `-1.10 mV/min ›`，整行高 ≥48px、复用 `.pwr-toggle` 样式；无有效 `.json` 报告时不渲染该行）；只有 `CSV` 而无 `.json`（如测试中途意外掉电）则显示「上次测试未完成（可能中途断电），原始 CSV 已保留在存储卡」——诚实提示，绝不把半截数据冒充完整报告。

---

## 7. 全量日志与诊断数据导出到 TF 卡（详细规格）

### 7.1 目录结构与命名

- 导出根目录：TF 卡根目录下独立文件夹（不在子目录里套子目录，方便读卡器或 Mac 直接打开）：
  - RTC 有效（`rtc_pcf` 读数有效且非振荡器停止）时：`DIAG_YYYYMMDD_HHMMSS`（本地时间）；
  - RTC 无效时：`DIAG_BOOT<bootSeq>_U<uptimeS>`（例如 `DIAG_BOOT391_U42`），并在 `manifest.json` 标 `rtcValid:false`；
  - 若同名目录已存在，追加 `_2`、`_3`… 直到找到不存在的新目录（用 `opendir` 检查），**绝不覆盖上一次导出**。
- 文件夹完整路径在设备挂载点下为 `/sdcard/<目录名>/`；UI 文案写「TF 卡 / `<目录名>`/」让普通用户易懂。
- **读取与拷贝指引安全提示**：导出完成页固定写明「建议先关机再取卡（或用读卡器），切勿在设备开机运行时直接拔卡」。原因是 FATFS 挂载状态下直接拔 TF 卡有文件系统损坏与丢录音风险，不能引导用户带电拔卡。
- 包体积估算：常规 6 个 JSON/TXT 数据文件合计约 80～200KB（运行日志上限 64KB，其余 JSON 合计通常 <100KB，任务列表与文件清单给上限截断保护），加 `core_dump.elf`（典型 20～64KB）与 `manifest.json`（几 KB），总计约 **180～280KB**，设计硬上限 **< 2MB**（对每个子项设条数/字节上限，见下表）。在 SDMMC 1-bit FAT32 上用 4KB 块顺序写并逐文件 `fflush+fsync`，预计写卡耗时数秒量级（实机验收实测记录真实耗时，不在原型承诺固定秒数）。

### 7.2 导出文件清单（共 7 或 8 个文件；`manifest.json` 永远最后写）

固定数据文件 **6 个**，加可选 **`core_dump.elf`（1 个）**，最后加 **`manifest.json`（1 个）**：

- 有有效 core dump 时总数 = `6 + 1 + 1 = 8` 个文件；无 core dump（设备从未保存过有效崩溃转储，属正常）时总数 = `6 + 0 + 1 = 7` 个文件。
- UI 上 `filesTotal`（分母）= 本次预期落盘文件总数（含 `manifest.json`），`filesDone`（分子）= 已成功写完并回读 CRC 校验一致的文件数；无 core dump 且全部成功时显示 `7/7 成功` 并在明细写「无历史崩溃转储（正常）」，**绝不把没有 core dump 当成 partial 失败**。

| 顺序 | 文件名 | 内容与字段（只读白名单采集） | 大小/条数上限 | 失败处理口径 |
|---|---|---|---|---|
| 1 | `boot_history.jsonl` | 首行 `{"type":"diagExportInfo",...}`；随后复用现有启动 JSON 字段结构输出 `diag_history` 全部有效启动记录（`type:"boot"`：seq、resetReason、resetName、pmicOn/pmicOff、slot、firmware/build、board、rtcValid/rtcLocal/epoch、lastTrustedEpochS、vbatMv、batteryPct、charging、errors），附后台已判定的 `powerReview` 结论 JSON（kind、触发原因码、是否预期人为关机、事故槽样本时间与电压电量、时间对齐是否通过） | 16 条启动（固定容量上限），约 10KB | 失败记错误码，计入 partial，继续写后续文件 |
| 2 | `power_windows.jsonl` | `powerHistory` 汇总行（saveOk、saveErrors、rejected、periodicSaveS）＋ 所有有效槽 `powerWindow`（含 `incident`/`current` 标记、PMIC 配置、initial ADC ctrl、errorMask）＋ 全部 `powerSample`（现有 `diag_esp.c` 同结构字段：seq、uptimeS、rtcLocal、vbat/vbus/vsys 及各自 `valid` 位、batteryPct、charging、recState、flags、dieTempC/tsVoltageValid/espTempC、sampleErr/adcErrorMask、readOk/readErrs、internalFree/internalMin、saveReason、status/protection/dcdc 十六进制串） | 5 槽 × 12 条 = ≤60 条样本，约 40KB | 同上；采集阶段在 `diag` 短锁内把结构体拷到 PSRAM 缓冲即解锁，锁外格式化成文本 |
| 3 | `runtime_logs.txt` | 本次启动以来的 PSRAM 日志环快照文本；文件头加 `#` 注释行写明：`ringCapacityBytes`、环内保留字节数、最早保留日志对应的 `uptime_ms`（解析行内 IDF 时间戳得到）、累计被覆盖丢弃字节数 `droppedBytes`、ISR 跳过计数 `isrSkipped`、日志环是否启用；随后按时间顺序写原始格式化后的日志行 | 固定上限 = 环容量（默认 64KB）＋ 1KB 头注 | 若日志环未启用（内存分配失败或配置关闭），仍写出说明文件并标 `ringEnabled=false`（属已知降级，不算 partial，manifest 注明） |
| 4 | `system_snapshot.json` | 系统与电源综合快照（单次导出时刻采集，字段带采集时刻 `uptimeMs` 与 `snapshotAgeMs`）：① 电源全量现场（与 `pwr detail` 同源的 VBAT/VBUS/VSYS/PCT/rawPct/smoothedPct/charging/flags/adcCtrl/dieRaw/tsRaw/espTempC/adcRaw/protection/dcdc/status/adcValidMask/adcErrorMask/sampleErr/VBUS_GOOD 及 `pwrw` 三态与电池计时结果）；② 轨守护当前 DCDC 寄存器与期望基线、`drift/fixOk/fixFail`；③ I²C 三计数与电源窗口落盘计数；④ `power_guard`/`power` 低电状态（`low_confirmed`、`vlow_confirmed`、`low_track`、阈值参数）；⑤ 低功耗与屏幕（`lpm_service` `pm status` 同源字段、`screen_lvgl_lp_diag_t`、`SCREEN_OFF_S`、`metronome` 运行/阻断摘要、`screen_pwr_is_off()` 及最近 LVGL LP trace 若干条拷贝数组）；⑥ 内存（internal/PSRAM/default 各 caps 的 free、min free、largest free block）；⑦ FreeRTOS 任务数组（`uxTaskGetSystemState`：name、taskNumber/state、当前优先级、base 优先级、栈高水位换算字节、运行时间计数（若配置开启）；加 `diag_worker` 自身的栈高水位字段） | 任务数组上限 48 个（超出记 `tasksTruncated:true`）；LP trace 上限 32 条；总计 ≤ 60KB | 某子项读取失败只将该子项写为 `{"error":<代码>}` 并在 manifest 标该文件 `status:"partial_fields"`，不拖垮整包 |
| 5 | `module_counters.json` | 各业务模块只读计数与状态子对象：① `audio`：`buzz_audio_diag_t` 全字段＋`beep_play_diag_t` 全字段＋麦克风事件时间线最近若干条只读拷贝；② `recorder`：`buzz_recorder_state`、是否 busy/starting、当前路径、已录时长/字节/marks、最近电平 rms last/min/max、最近一次或当前录音管线 `frames/samples_in/bytes_out/encode_errs`（如 `buzz_recorder` 尚未暴露 pipe stats getter，适配层补一个纯 RAM 只读 getter，不新算重统计）；③ `storage`：挂载态、`buzz_sdcard_last_error()`、总容量/可用字节、录音文件数/总索引数/待同步数、TF 卡根目录文件名＋大小列表（只文件名和大小与是否有同名 sidecar `.json`，最多 512 个条目，超出记 `truncated:true`；**不导出 `.OGG` 音频本身**）；④ `ble`：状态、模式、窗口剩余秒、connected/subscribed/MTU、`device_snapshot_t` 的传输状态/已发块/总块数/存储错误码；⑤ `ota`：`buzz_fw_info_json` 解析或直接内嵌其 JSON 对象、`buzz_fw_busy()`、`fw_update_state_name` 与数值、`fw_update_error_name` 与数值（来自 `buzz_fw_context()`）、运行分区 label/offset/size、`esp_ota_get_next_update_partition` 信息；⑥ `touchAndKeys`：`ui_touch_indev_stats` 读总数/错误数；⑦ `settings`：`settings.h` 全部非敏感设置项数值（`rec_quality`、`mic_gain_db`、`beep_enabled`、`brightness`、`screen_off_s`、时间上下文有效标志与 utc_offset_min、`ble_mode`、`theme`、`auto_rotate`） | 根目录文件列表 ≤512 项、麦事件 ≤48 项，总计 ≤ 60KB | 子项失败写 `{"error":...}` 并记 `partial_fields` |
| 6 | `medical_events.json` | 用药诊断子集：计划版本 `planVersion`、`hasPlan`、`timeValid`、`timeSuspect`、`today` 计数、`buffered`/`unsaved`/`maxSeq`/`ackedSeq`/`oldestSeq`/`dropped` 汇总；各提醒槽 `slot_id`、时段标签 `label`、本地时间、启用状态、当日聚合状态、`prompt_count`、`finished`、`snoozed`；缓冲事件列表（`seq`、类型/动作码、对应本地日期与 epoch/时间偏移、`prompt_count`、创建时间，按 `med_store` 容量上限）；NVS 统计 `nvs_get_stats`（total/available 条目数）与 `med_store_esp_get_stats`。**脱敏规则**：当 `redact_names=true`（默认）时把所有药品明细名称 `items[].name` 写为 `"<redacted>"`，**保留时段 `label`（如「早餐后」这类时段名）**、`slot_id`、剂量数值是否保留？剂量如「1 粒」不指向具体药品但也可能泄露处方细节——首版默认脱敏模式下把 `name` 与 `dose` 都替换为 `"<redacted>"`（保留状态/时间/次数/数量足以诊断提醒时序问题），关闭开关时才输出原文 | 受 `med_store` 现有事件容量自然封顶，预估 ≤ 40KB | 若 NVS 读取超时等失败：该文件未写出或标失败，计入 `partial`（原型 `pwr-export-partial` 场景即演示此类单项失败） |
| 7（可选） | `core_dump.elf` | 用 `esp_core_dump_image_check()` 与 `esp_core_dump_image_get(&addr, &size)` 校验镜像；**按 IDF flash ELF 布局切出纯 ELF 字节流**：分区起始为 `core_dump_header_t`（首 u32 为 `tot_len`、次 u32 为 `ver`，含 chip_id 高 16 位与 dump 版本低 16 位），ELF 头从 `hdr_size` 偏移开始（按 `ver & 0xFFFF` 映射：CRC32 V2.1 `0x0102`→头 24B/尾 CRC 4B、CRC32 V2 `0x0100`→20B/4B、SHA256 各版按 `0x0101/0x0103`→20 或 24B/32B、`0x0104`→12B/32B；`tot_len` 含头与尾校验），纯 ELF 长度为 `elf_len = tot_len - hdr_size - cksum_size`，落盘范围 `[elf_off = hdr_size, elf_off + elf_len)`（与 IDF 官方 `esp_coredump` Python 加载器 `loader.py` 的 `data` 切片逐字节一致），并在写文件前预读 4 字节核对 `\x7FELF` magic；用 `esp_partition_read` 按 4KB 分块读原始 ELF 字节写入 TF 卡（4KB PSRAM 缓冲，禁止在栈上放大数组）。注：空白分区首 u32 为 `0xFFFFFFFF` 或 `0` 判为 `absent`（`esp_core_dump_image_check` 对空白分区返回 `ESP_ERR_INVALID_SIZE`，不能仅凭该错误码误判为损坏）；`sizeBytes` 与 manifest `files[]` 的 `bytes` 均等于写出的纯 ELF 字节数，`console_cmd.c` 旧 `diag coredump base64` 裸读分区的行为本轮不改 | 实际有效 `size` 字节（受 64KB 分区物理上限封顶） | `check==ESP_OK && get==ESP_OK` 才导出并标 `status:"present"`；分区无有效镜像（空分区/未存过崩溃，`NOT_FOUND` 类）标 `status:"absent"` 正常不生成文件；checksum 错或读失败标 `status:"error"` 记 `coreDumpError`，**判为 partial**（提示可能正是故障现场但未能导出，建议重试或串口兜底） |
| 最后 | `manifest.json` | **原子收尾与完整性凭证**（格式见 §7.4）。**只有前面应写的文件全部处理完（无论全成或部分失败收尾）才最后写入并 `fsync`**；若导出任务中途被取消（用户主动取消）或设备断电重启，`manifest.json` **不存在**，该目录一眼可判为未完成目录，绝不冒充有效诊断包 | ≤ 16KB | 若连 `manifest.json` 都写失败，UI 报 `error`（不是 partial），并如实告知目录可能不完整、无 manifest 不应使用 |

> 注意关于 `core_dump.elf` 单独文件与 `medical_events.json` 拆分的好处：用户若只想反馈普通功能问题、不愿分享用药记录，可以**在电脑上整个删掉 `medical_events.json` 再发剩余文件**（或在导出前不开脱敏开关关）。为让这种删减不破坏校验工具判断， `manifest.json` 里明确声明 `optionalFiles:["medical_events.json","core_dump.elf"]`（把 `medical_events.json` 也列为可人工剔除的隐私可选件），分析脚本看到缺少 `optionalFiles` 中某个文件时只提示「用户选择未附带」而不报包损坏！这个细节让隐私保护和机器校验两不误。

### 7.3 运行时日志环（PSRAM）安全实现规范

固件现状没有日志环形缓冲（`esp_log` 默认输出控制台，默认级别 `INFO`），用户设备没接串口时，过去几十分钟的告警日志全部丢失。要满足“完整日志取证”，新增轻量 PSRAM 日志环：

1. **存储分配与尺寸**：
   - 默认 `BEECORD_LOG_RING_SIZE = 65536` 字节（64KB，Kconfig `BEECORD_LOG_RING_SIZE` 可配 16KB～256KB，0 表示关闭），在 `pwrw_bridge_init`（开机初始化阶段）用 `heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)` 分配；**只分配一次，永不 realloc**。
   - 分配失败 → `s_ring_buf = NULL`、置 `ring_enabled=false` 并打一条普通 `ESP_LOGW`（走原 vprintf 正常输出，不会递归入环因为判空直接转发），**设备启动与录音完全不受影响**（PSRAM 实机空余约 8MB，64KB 占约 0.8%，通常必成功，但仍写降级路径）。
   - 环形控制元数据（`head/tail` 写游标、当前有效字节数 `used`、累计丢弃字节 `dropped_bytes`、总入环字节 `total_bytes`、自旋锁 `portMUX_TYPE mux`、ISR 跳过计数 `isr_skip_count`）放内部 SRAM `static`（`DRAM_ATTR`），总量 < 64B。
2. **钩子安装与串口零变化**：
   - 尽早调用 `s_orig_vprintf = esp_log_set_vprintf(&pwrw_log_vprintf)` 保存原函数指针（IDF `esp_log_set_vprintf` 返回旧指针——实施时核对 IDF 5.5 头文件 `esp_log.h` 返回类型，若不返回旧指针则默认用标准 `vprintf` 并在安装前记录，写代码时以头文件签名为准）；**绝不改变控制台输出内容与默认日志级别**。
   - 钩子里第一件事做 **`va_list ap_copy; va_copy(ap_copy, ap);`**：用原 `ap` 调 `s_orig_vprintf(fmt, ap)`（或直接返回原 `vprintf` 结果并另用 `ap_copy`），`ap_copy` 用完后 `va_end(ap_copy)`。保证 `va_list` 只被各自路径消费一次，串口输出不受影响。
3. **ISR 与上下文安全**：
   - 先判 `s_ring_buf == NULL` 或 **`esp_cpu_in_isr_context()`**（IDF 提供的中断上下文判断宏/函数）→ 只转发原 `vprintf` 并用原子/无锁自增计数 `isr_skip_count`（仅对内部 SRAM 标量做简单 `++` 或原子加），**绝不在 ISR 中调 `vsnprintf`、绝不写 PSRAM、绝不拿自旋锁做重活**。
4. **非 ISR 入环流程**：
   - 在栈上开 `char line_buf[192]`（固定 192B 小栈缓冲，长行 `vsnprintf` 截断并在末尾补 `…` 或直接截断到 `191B` 后加 `\n`）；
   - `int n = vsnprintf(line_buf, sizeof(line_buf), fmt, ap_copy);`（若原 `fmt` 本身尾部含 `\n` 保持原样，无换行则补一个 `\n` 便于导出文本逐行可读）；
   - 进入极短临界区 `portENTER_CRITICAL(&s_ring_mux)`（或 FreeRTOS `taskENTER_CRITICAL` 对应 `portMUX_TYPE` 版本，使用 IDF `esp_cpu`/`freertos` 在任务与钩子中共用的标准临界宏）：
     - **临界区内只做整数游标计算与两段 `memcpy` 字节拷贝到 PSRAM**（环形回绕分两段拷），更新 `tail/head/used`，若覆盖未读旧数据则同步增加 `dropped_bytes`；
     - **临界区内绝不调用 `ESP_LOG`、`vTaskDelay`、I²C、SD、newlib 锁或浮点格式化**（`vsnprintf` 已在进临界区前算好），拷贝 ≤192B 耗时在微秒级。
   - 立即退出临界区返回原 `vprintf` 的返回值。
5. **Flash cache 关闭期安全性论证**：
   - ESP-IDF 在 Flash 擦写关 cache 期间，驱动内部打印使用 ROM `ets_printf` 通道，**不经过 `esp_log` 的 vprintf 钩子**；同时 IDF 规则禁止应用在关 cache 段调用 `esp_log`（本身会访问 flash 中的格式串）。因此本钩子不会因 NVS 写盘关 cache 而在 cache 关闭时去 `memcpy` PSRAM 触发 cache 异常。实现验收时增加「NVS 连续写压测＋日志环开启并发测试」实测验证零 `Cache disabled but cached memory region accessed` 异常（列进 §10 验收清单）。
6. **导出读取一致性（分块短拷）**：
   - 导出时不一次性长时间持锁拷 64KB，而是**按 4KB 一块分块拷贝**：每次进临界区从快照读游标拷 ≤4KB 到 PSRAM 中转块即出临界区（临界区几十微秒），写 TF 卡时不持锁；
   - 为保证导出过程中新日志还在写入不把首尾拷乱：进入导出日志文件步骤时先在临界区固定一个快照 `end_tail` 游标与起始游标 `start_head`（按 `used` 计算最旧保留位置），之后只拷贝 `[start_head, end_tail)` 这个固定区间的字节（按环大小取模），新写入超出该区间的部分本次不取——这样导出的 `runtime_logs.txt` 是一个**逻辑上冻结的连续字节切片**，无重复无跳跃撕裂，文件头注如实写明切片起止 `uptime` 范围与 `droppedBytes` 说明（切片起点即快照时刻环内最旧保留日志的位置，`droppedBytes` 反映历史覆盖情况，不再二次变化）。简洁且完全自洽！

### 7.4 `manifest.json` 结构（schema v1）

```json
{
  "schemaVersion": 1,
  "bundleKind": "beecord-diag-bundle",
  "status": "ok | partial",
  "createdRtcLocal": "2026-12-25 09:15:00",
  "createdEpochS": 1798187700,
  "rtcValid": true,
  "timeSynced": true,
  "uptimeMsAtManifest": 123456,
  "redactMedicationNames": true,
  "board": "2.16",
  "deviceName": "BCD-XXXX",
  "firmware": {"version": "0.6.1", "build": 644, "idfVersion": "v5.5.x", "otaSlot": "ota_0"},
  "runningAppElfSha256": "<当前运行 ELF sha256（esp_app_get_elf_sha256_str）>",
  "ota": {"state": 0, "stateName": "idle", "lastError": 0, "lastErrorName": "...", "busy": false},
  "coreDump": {
    "status": "present | absent | error",
    "sizeBytes": 24576,
    "task": "ui_task",
    "pc": 1074200000,
    "excCause": 0,
    "panicReason": "...",
    "crashAppElfSha256": "<summary.app_elf_sha256，崩溃当时固件的 ELF 哈希>",
    "note": "coreDump.appElfSha256 与 runningAppElfSha256 不同时须用对应崩溃版本 ELF 解析"
  },
  "logRing": {"enabled": true, "capacityBytes": 65536, "exportedBytes": 64120, "droppedBytesTotal": 0, "isrSkippedCount": 0},
  "countScope": "data_files_excluding_manifest",
  "filesExpected": 7,
  "filesSucceeded": 7,
  "optionalFiles": ["core_dump.elf", "medical_events.json"],
  "files": [
    {"name": "boot_history.jsonl", "status": "ok", "bytes": 9120, "crc32": 123456789, "error": 0}
  ],
  "fieldErrors": [{"section": "module_counters.storage", "errorCode": 259}],
  "warnings": ["core_dump 为旧版本固件崩溃遗留，与当前运行 ELF sha256 不同（如有）"]
}
```

> **manifest 计数口径（防自引用 CRC 悖论）**：`files[]` 与 `filesExpected`／`filesSucceeded` 统计的都是**数据文件（不含 `manifest.json` 自身）**，因此 `countScope` 固定为 `"data_files_excluding_manifest"`——`manifest.json` 的 CRC 无法在写入自己之前写入自己。无 `core_dump.elf`（`coreDump.status="absent"`）时 `filesExpected=6`，有或应有但导出失败的 `core_dump.elf` 时 `filesExpected=7`；`status` 自动推导为：全部数据文件成功且 `fieldErrors` 为空且 `coreDump.status` 非 `"error"` 时为 `"ok"`，否则为 `"partial"`（若 `manifest.json` 自身写盘失败则根本不报完成态，UI 报 `error`）。**UI 进度与结果页的 `X/Y` 文件口径含 `manifest.json`**：由于 `manifest.json` 在最后成功写入并 fsync 后才向 UI 报 done／partial，`X = filesSucceeded + 1`、`Y = filesExpected + 1`（所以无 core 全成功 UI 显示 `7/7`／`7 个文件回读一致`，有 core 全成功显示 `8/8`，含 core 但 `medical_events.json` 失败时 UI 显示 `7/8 成功`——与原型 `pwr-export-partial` 完全一致）。

- **`runningAppElfSha256` 与 `crashAppElfSha256` 分离**（关键设计）：`summary.app_elf_sha256` 是产生 core dump 那一刻固件的哈希，而 `esp_app_get_elf_sha256_str()` 是当前正在运行固件的哈希。本机现在就存在「flash 里 `core_dump` 是旧固件的 `orient` 栈溢出，当前运行已是 `0.6.1/644`」的真实情况——若只记一个哈希，开发者用错 ELF 解析得到的是错误行号。两者不等时 `warnings` 自动追加提示，导出 UI 的 `崩溃转储` 行也可标「已包含（来自旧版本固件）」。固件跨 OTA 升级后旧 core dump 若仍在分区里未擦除，这一提示直接避免误判。
- **CRC32 算法**：采用与 `diag_power.c` 一致的 IEEE 802.3 CRC-32（多项式 `0xEDB88320`、初值 `0xFFFFFFFF`、末次取反），纯 C 函数进 `pwrw_export` 宿主可测；写入每个文件时流式更新 CRC32，写完后重新 `fopen(...,"rb")` 读回同样字节数计算回读 CRC32，两者一致且字节数等于预期才计该文件 `status:"ok"` 并记入 manifest。回读校验能抓到 FAT 写坏／卡接触不良／提前掉电未落盘等“`fwrite` 表面成功但读回不对”的问题，成本在 250KB 规模下很低。

### 7.5 一致性、锁顺序与后台执行模型

1. **统一后台工作器 `diag_worker`**：
   - **Phase 1 已选定并实现：常驻休眠队列任务**（首次投递请求或电源 1Hz tick 预热时一次性创建，之后永不退出/不删除，彻底避免反复建删竞态与外部 `vTaskDelete` 带锁强杀风险；栈 **8192B 用 `xTaskCreateWithCaps(..., MALLOC_CAP_INTERNAL)` 强制分配在内部 SRAM**，优先级 `tskIDLE_PRIORITY + 1`（=1），任务名 `"diag_worker"`）。平时阻塞在 `xQueueReceive(portMAX_DELAY)` 上零 CPU 占用；队列长度 **1**，投递一律非阻塞 `xQueueSend(..., 0)` 并由状态原子 CAS（仅终态/IDLE 可迁入 `QUEUED`）保证任何时刻最多一个写卡任务在跑；导出运行中重复启动返回 `export_running` 幂等忽略。取消只置原子 `s_cancel_req` 水位（排队项由 worker 出队后立即收尾并释放队列槽位，不留占满队列的陈旧 token）。
   - 任务结束自报 `uxTaskGetStackHighWaterMark(NULL)` 换算字节写入状态快照供余量核对；`stalled`（>60s 无进展）在 `pwrw_export_esp_get_status` 中按当前时间动态计算，只做提示绝不强杀写卡任务。
   - `pwr_slog` 记录 CSV 由 `power_axp` 自己的 `pwr_slog` 任务写（既有内部 SRAM 6KB 栈），不与 `diag_worker` 抢同一文件；`diag_worker` 只在 `pslog` 已停止关闭文件后才读 CSV 做收尾分析。导出包任务运行时若收到体检启动请求，门禁 G3 直接拒绝体检启动（两个重活互斥不同时跑）。
2. **LVGL 零阻塞**：点击「开始导出」仅向 `diag_worker` 队列投递一个参数小结构体（含 `redact_names`），耗时微秒级；导出页进度刷新挂到现有 LVGL 页面定时器或电源 1Hz UI 消息触发的页面渲染（脏检查 `pwrw_snapshot` 版本号变化才改控件文本与进度条宽度），不在 LVGL 任务里做 `fopen/fwrite/fflush/fsync/vTaskDelay`。
3. **先快照后写卡（锁纪律硬约束）**：
   - 导出每个文件的数据**先采集到内存**再写卡：
     - `boot_history` / `power_windows`：进 `diag` 锁 → `memcpy` 原始 C 结构体（启动 16×`diag_boot_record_t` ≈ 1KB；电源 5 槽信息＋≤60 个 `diag_power_sample_t` ≈ 7KB）到 PSRAM 缓冲 → **立即出锁** → 在锁外用 JSON helper 格式化成文本写文件。绝不在持 `diag_mux` 时写 SD 或 `fsync`（`diag_lock` 超时为 5000ms，持锁写卡一旦卡 5s 会把 `power_poll_task` 30s 落盘拖到失败！）。
     - 各模块计数快照：分别调用各自 getter 拷入一个 `pwrw_full_snap_t` 大结构体（放 PSRAM，一次静态分配复用约 16～32KB 临时缓冲，导出完释放或静态保留复用），采集全程无 SD 写；格式化字符串写入 4KB 输出缓冲后增量 `fwrite`。
   - **日志环锁是叶锁**：`s_ring_mux` 内只读/写日志环字节与游标，绝不嵌套 `diag_mux`、LVGL 锁、FatFS 锁或堆锁。
   - **I²C 不在导出路径**：导出全程使用已缓存的 1Hz/30s 电源快照值（附 `snapshotAgeMs` 龄期供分析者判断新鲜度），**导出过程不额外触发 `power_axp_diag_sample` 或新 I²C 读取**（避免导出时 I²C 争用影响录音或电源轮询）；如果打开电源页触发了异步补采，那是页面自己的低频防抖请求，与导出任务解耦。因此导出的电源数值注明“取自电源后台缓存快照（附采集龄期）”，开发者看 `snapshotAgeMs` 即知其滞后程度（常规 0～30s）。
4. **导出目录清理与边界**：
   - 任何环节被取消／异常退出：关闭当前 `FILE*` 并 `fflush`（只 close 已打开句柄，不做多余删除），**不写 `manifest.json`**，把 RAM 状态置为 `cancelled`（附「目录 `<name>` 无 manifest，属未完成导出，可手动在电脑删除」）。下次导出仍新建目录，不碰旧目录。
   - 不提供自动删除旧导出；可在导出确认页（可选二期或首版附加小按钮，首版原型未放保持简洁）不做清理按钮——用户可在电脑读卡器里自行删除 `DIAG_*` 文件夹，职责干净。

### 7.6 导出互斥矩阵（启动门禁与运行中抢占）

#### 7.6.1 启动时门禁（不满足则「开始导出」按钮 `disabled` 并显示原因，后台接口也硬拒）

| 条件 | 判定接口／字段 | UI 文案（≤ 26 字优先一行显示） |
|---|---|---|
| 无 TF 卡或未挂载／格式化中 | SD 挂载态、`buzz_sdcard_last_error`／格式化状态 | `未检测到存储卡：请插入 FAT32 存储卡`（`pwr-export-nocard`） |
| 剩余空间不足 | 可用字节 `< max(4MB, 预估上限×4)`（首版固定阈值下限 4MB 足够，直接统一 `free < 4MB` 判定并写明） | `存储空间不足：请清理后重试`（需预留 ≥4MB 给诊断包） |
| 录音中或正在起停录音 | `buzz_recorder_rec_busy_or_starting()`（含录音、暂停、start_guard） | `录音进行中：停止录音后再导出`（`pwr-export-rec`） |
| OTA 固件更新中 | `buzz_fw_busy()` | `固件升级中：升级完成后再导出` |
| BLE 文件同步传输中 | `buzz_ble`／服务层只读传输会话状态（文件块传输进行中；仅 BLE 广播或已连接空闲**不阻止**导出） | `文件同步传输中：同步完成后再导出` |
| 诊断导出已在运行／体检 CSV 正在记录 | `diag_worker` 导出进行中标志；或串口 `pwr slog`／UI 体检正在 `pslog` 记录 | 导出运行中时按钮区显示当前进度（不允许重复开第二个导出）；若 `pslog` 正在记录，提示「电源曲线记录中，记录结束后再导出」——防止导出写卡 I/O 干扰正在进行的 1Hz 电源测试 CSV 每秒 fsync！ |

> 为什么把「`pslog` 记录中」也列入导出启动互斥：`pwr slog` 设计要求每秒准时 `fflush+fsync` 测纯电池 1Hz 曲线，导出几十~几百 KB 写卡可能造成其中某 1～2 秒 SD 写延迟抖动，污染正在进行的曲线测试时间轴。两者都是用户低频主动启动的工具，互斥最简单可靠。反过来体检运行中若用户去导出，同样按此门禁拒绝并提示「待机体检记录中，结束体检后可导出」——保持两个 SD 密集写入功能永不并发！体检运行时用户只想进导出页看说明可以进（只读页面），只是开始按钮禁用。

#### 7.6.2 运行中抢占与并发事件处理

| 事件发生在导出运行中 | 处理规则 | 理由与用户体验 |
|---|---|---|
| 用户离开导出页／切其他一级页／按 PWR 熄屏 | **导出后台继续**，不取消；熄屏 LVGL 暂停后 UI 不刷新，完成时**不强制亮屏、不响提示音** | 导出只写几十 KB～几百 KB，几秒即完；不打扰熄屏底噪。下次进入导出页（无论从哪个入口）读到 `export` 状态为 done/partial 即可看到结果（RAM 状态保留到下次重启；重启后 SD 上完整目录仍在） |
| 导出进行中用户按实体键／录音键开始录音（核心冲突！） | **录音优先，导出让路**：① 录音 start 路径**不等待导出任务退出**，正常执行开录流程；② 在录音 start 入口处置原子抢占标志 `s_export_abort_for_rec = true`；③ 导出任务在**每写一个 4KB chunk 前、每打开一个新文件前、每次 `fsync` 后**检查该标志，一旦置位立即跳出循环、`fclose` 当前文件、不写 `manifest.json`、把状态写为 `aborted_rec` 后退出任务释放栈 | FatFS 卷锁会把正在进行的单次底层扇区写串行化（毫秒级），导出循环在毫秒～几十毫秒内即可退出并释放文件句柄，绝不在开录关键路径同步 `join` 等待导出完成。被取消的目录无 `manifest.json`，天然可识别为未完成 |
| 导出进行中触发用药提醒 | 导出继续后台跑（通常数秒内完成），**提醒正常亮屏、正常响铃、正常弹浮层**；导出页不弹 toast 抢屏，完成后也不响铃 | 导出任务从不触碰 `beep_play`／`screen_pwr_set_on`，不干扰提醒；用户关完提醒回来可见结果或已后台完成 |
| 导出进行中开始 OTA／格式化存储卡 | 这些业务在开始前检查诊断导出占用（复用 `buzz_fw` `business_idle` 钩子或格式化前的 `formatBusy` 条件），若导出在跑：提示「正在导出诊断，请稍候」并延迟/拒绝（格式化绝不在导出写卡时执行） | 防止格式化删包或 OTA 重启打断写卡；OTA 本身体积大、更新窗口重要，让用户等几秒导出完即可（导出超时兜底见下） |
| 导出任务卡死兜底 | 每个文件读写、目录创建与回读校验记录 `last_progress_uptime_ms`；若后台监控（电源任务 1Hz 只做只读时间差检查）发现进度超过 **60s** 无进展，把导出状态标 `stalled` 供 UI 显示「写入缓慢或存储卡异常，建议检查存储卡」——**不在非拥有者任务里强杀写 FatFS 的任务**（强杀会带锁死 FATFS 互斥锁！），仅提示用户重启设备恢复 | 在 RTOS＋FatFS 下，外部任务 `vTaskDelete` 一个正持 FS 锁的任务会造成死锁。因此只做检测与提示，靠 FatFS 自身超时（SDMMC 命令超时）自然返回错误码退出；重启兜底是最后手段 |

---

## 8. 资源预算、持久化磨损与功耗影响评估

| 项目 | 预算与实现约束 | 评估 |
|---|---|---|
| PSRAM 占用 | 常驻 PSRAM 日志环 64KB；`pwrw` 快照双缓冲约 1.5KB（若放 PSRAM）；导出时按需分配 PSRAM 快照与格式缓冲约 32KB（导出完释放） | 常态约 **66KB PSRAM**（8MB 总量 < 1%）；导出峰值瞬时 < 120KB PSRAM；不碰 PSRAM 录音环形缓冲（按 `MALLOC_CAP_SPIRAM` 分配失败自动降级） |
| 内部 SRAM 占用 | 静态新增：日志环控制结构 <64B、原子指针与计数 <100B、`pwrw` 少量状态结构约 200B；按需任务栈：导出 `diag_worker` 8KB（仅运行期间存活）、`pwr_slog` 已有 6KB（仅体检期间存活）；LVGL 侧新增页面沿用 `desk_shell` `s_pages` 既有模式：页面只创建一次、切页只 `hidden` 复用、零 `malloc`、禁 `lv_obj_clean`；卡槽复用现有 `WLIST_POOL=4` 不新增 `wcard_t` | 常态空闲内部 SRAM 增量 **< 1KB**；峰值任务栈占用时（单独导出 8KB 或单独体检 6KB，两者互斥不同时跑）约 **≤ 8KB 临时内部 SRAM**，实机当前 internal free 约 95KB、min 约 94KB，余量充足；`diag_worker` 栈高水位实测写入自诊断供核对 |
| Flash 占用 | `st-power` 40×40 `RGB565A8` 贴纸位图精确 **`4,800 B`**（`stride=80`；加入 `gen_widget_icons.py` 与 `check_widget_icons.py` 后贴纸总量由 `40,248 B` 增至 **`45,048 B`**）、`pwrw_*` 纯逻辑与 ESP 适配代码、`desk_pwr` 页面代码、字表补字（实现时用 `firmware/tools/check_font_charset.py` 比对 `charset.txt` 统计缺口字数，用项目固定 `lv_font_conv` 流程补字并重生成字库） | 预估 Flash `.rodata`＋代码增量在数十 KB 量级（准确值以构建后 `idf.py size` / `size-components` 实测并写入验收记录）；字表按 W5 同款 `fontcheck` 门禁：只认 `charset.txt`（标题/按钮/pill 用 `cjk13b/cjk16b/cjk18b`），且会扫描 `desk_console.c` 调试帮助字符串——新增串口调试命令帮助文本一律用英文避免额外加字；共享 `cjk*` 字体用固定 `lv_font_conv` 重生成后按 W5/H1 惯例做双板 `idf.py size` 核量与 2.06 开机字体/短录冒烟 |
| NVS 空间与磨损 | 新增键 ≤3 个：`pwr_rev_ack`（4B，用户确认复盘才写一次）、供电区间恢复小 blob（≤24B，VBUS 沿变化且距上次写 ≥60s 才写）；均放既有 `bee_diag` 命名空间 | 增量 NVS 占用 < 128B（24KB 分区绰绰有余）；日常写入次数每天个位数到几十次，磨损可忽略；不新增电源历史窗口容量、不后台周期写 NVS |
| TF 卡磨损 | 仅用户手动触发：体检 1Hz CSV（每秒 `fflush+fsync` 是 `pwr slog` 既有行为，单次 ≤20 分钟约几十 KB）；导出每次约 200KB 一次性顺序写后结束 | 无后台自动落盘，不增加日常待机 SD 写入与唤醒（SDMMC 卡长时间无访问保持空闲） |
| 运行期功耗与 I²C | ① 零新增常驻 I²C 轮询（`vbus_present` 来自 1Hz 已读的 `st1`；30s VBUS/VSYS/温度来自既有 guard 样本；补采请求冷却 ≥10s 且页面打开时缓存 <15s 不触发）；② 日志环钩子只在有日志产生时做一次 ≤192B `vsnprintf` 与 PSRAM `memcpy`，INFO 级常态日志极稀疏（实机 8h 运行 1Hz 基础采样零日志打印成功路径）；③ 熄屏 LVGL 暂停、`effMask=0x03` 空闲关麦逻辑不改，W2 卡只在小组件页前台且 `seq` 变化时重绘；④ 体检/导出不申请屏幕保亮 hold、完成不亮屏 | 熄屏待机电流与 P1a/P1b 基线相比预期无可测回退；验收用实机对比熄屏电源样本 VBAT/VSYS 与 LVGL 暂停计数、空闲关麦计数及 I²C `readErrs` 增量确认零退化（验收口径见 §10） |

---

## 9. 隐私、安全与开源合规约束

1. **白名单采集，禁止全 NVS 暴力 dump**：不遍历导出整个 NVS 分区（防未来新增凭证、配对信息或用户私密配置被带出）；只按 §7.2 明确列出的白名单结构字段导出。当前 BuzzLink 无配对 token（见仓库安全说明），本方案也不导出任何密钥、BLE LTK 或证书类数据（本设备本无此类业务）。
2. **设备标识最小够用**：导出设备型号 `board="2.16"`、设备广播名 `deviceName`（用于多台设备区分）与固件版本/构建号/分区/ELF SHA256、IDF 版本字符串；**不额外导出完整蓝牙 MAC 原始字节、EFUSE 唯一序列号**（派生设备名已足够区分多台测试/用户设备）。UI 与 manifest 明示导出包含设备标识与录音文件名（录音文件名本身含录制日期时间）。
3. **药品与剂量默认脱敏**：默认 `redact_names=true` 时 `medical_events.json` 内药品名称与剂量写 `"<redacted>"`，只保留时段标签、slot_id、时间、状态、提醒次数与事件序列；用户可显式关闭开关导出原文。`medical_events.json` 在 manifest `optionalFiles` 中声明，用户发送前可单独删除该文件而不影响其余文件的完整性校验说明。
4. **录音内容不外流**：导出只含录音文件名、大小、时长/索引元数据摘要与计数，**绝不复制 `.OGG` 音频文件到诊断目录**（避免包体暴涨与语音隐私泄露）。
5. **分享渠道提示**：导出确认页与完成页提示「请仅发给需要排障的人员」；文档中建议对外反馈时优先走私下安全渠道而非把含日志的压缩包直接贴到公开评论区（与 `SECURITY.md` 漏洞私下报告指引一致）。如果用户要把诊断目录打包发给别人，在电脑上自行右键压缩成 zip 即可（设备端不引入 zip 压缩库与 CPU 峰值）。
6. **开源隔离与第三方合规**：所有新增代码、注释、文档、原型文案、commit message 遵守 [`../CONTRIBUTING.md`](../CONTRIBUTING.md)（无第三方商标宣传、无专有协议常量、无逆向叙述、不引用外层私有仓相对路径链接、不含任何禁用词子串）；commit 仅在用户明确要求后按仓库规范带 `Signed-off-by` 创建，绝不主动 commit／push。测试向量全部用合成示例设备名（如 `BCD-XXXX`）与合成任务/寄存器值，不写入任何实机 SN／MAC／UUID 常量。

---

## 10. 分阶段实施计划与验收门禁（须用户明确授权后才开始 PR0）

> **当前进度（2026-12-25）**：用户已明确下达启动开发指令（跟踪 issue <https://github.com/scottli139/beecord/issues/35>），**Phase 0 已完成本地实现与全部门禁并已本地提交（未 push）**，证据见 [`TESTING.md`](TESTING.md) §2.38；**Phase 1 已完成本地代码实现、clang/gcc-16/ASan 与双板构建门禁及 2.16 实机串口灰度验证，并已恢复原正式 `0.6.1/644`（Phase 1 已按维护者授权本地提交，未 push，未改生产小组件 UI）**，证据见 [`TESTING.md`](TESTING.md) §2.39。后续 Phase 按门禁与维护者指令推进；**Phase 2 电源贴纸卡、四个二级页（主页/复盘/体检视图/导出）与设置「诊断与导出」双入口已在本地工作区完成，离线/仿真/ASan/双主题读图对比与双板串行构建门禁通过，已本地提交（未 push，提交哈希见 git 历史）、未刷 2.16 实机；2.06 实机开机字体与短录冒烟因 2.06 当前未接 USB 待补**，证据见 [`TESTING.md`](TESTING.md) §2.40。后续 Phase 按门禁与维护者指令推进；双板本机构建严格串行（2.16 用项目激活脚本 `activate_idf_*.sh`，2.06 用 `~/esp/esp-idf/export.sh`，各自独立 Bash 环境、独立 `-B` 构建目录与独立 `SDKCONFIG`），避免共享组件缓存互清与配置污染。

### Phase 0：纯逻辑模块与宿主测试向量（零 UI 变更、零行为变化）

- **状态**：**本地实现与门禁已完成并本地提交（2026-12-25，未 push）**。新增模块文件名定为 `firmware/main/sys/pwrw_{model,review,test,export}.{c,h}`，测试为 `firmware/test_host/test_pwrw_*.c` ＋ Python 交叉校验脚本 `verify_pwrw_samples.py`（已挂入 `make test` 自动随 CI 执行）。详细计数与双编译器／目标构建证据见 `TESTING.md` §2.38。

- 交付：`pwrw_model`（三态/卡面优先级/区间格式化）、`pwrw_review`（含事故槽时间对齐与 `SW`/`USB` 防误报）、`pwrw_test`（分段固定效应斜率与门禁）、`pwrw_export`（JSON 转义、CRC32、manifest 构造、路径与药名脱敏）纯 C 文件与 `test_host/test_pwrw_*.c`。
- 关键合成测试用例（必须全部通过）：
  - 供电三态：`VBUS_GOOD=1, charging=false, pct=100` → `USB 供电` 满充停充；`pct=85` 非充电 → `已接 USB · 暂未充电`；`vbus=16374` 原始值在 `VBUS_GOOD=0` 时显示 `未连接` 绝不显示 16.37V；
  - 低电边界：`14%` 显示低电预警但文案不误称立即停录、`10%` 不触发 `<10%` 严格小于、`9%` 未充电连续确认后触发保护语义说明、充电中不报低电；
  - 复盘真值表：`POWERON + expected_manual_poweroff` → 正常手动关机（不亮复盘卡）；`POWERON + 无标记 + 事故槽 VBAT 4146` → `loss` 有电意外断电；`POWERON + 无标记 + 事故槽 3440` → `lowvolt`；`BROWNOUT` → `lowvolt`；`PANIC` 且 `reason` 含 `stack overflow` → `panic` 映射「程序栈空间溢出」；`SW` → 列表「软件重启」不亮复盘卡（OTA 切槽不误报）；`USB` → 不亮未读琥珀卡、列表可点详情；事故槽时间晚于本次启动或差 >24h → 电压降级 `--` 不误配旧快照；`pwr_rev_ack == cur.seq` 重启后不重复提醒；
  - 斜率固定效应：构造两段不同基线偏置（段 A 基线 4080mV、段 B 基线 4010mV，模拟亮屏耗电阶跃）但段内真实斜率同为 `-1.25 mV/min` 的合成数据＋亮屏点＋首 60s 弛豫段＋ USB 行＋坏 `err` 行，输出斜率误差 `<0.01 mV/min`；有效熄屏 `<180s` 返回无斜率；`S_tt==0`（所有点时间相同或单点）安全返回不除零；
  - manifest 与 CRC32：已知字节向量 CRC32 与 Python `zlib.crc32` 对齐；文件名含引号/反斜杠/UTF-8 中文时 JSON 转义合法（用 Python `json.loads` 在测试脚本或测试后脚本验证解析通过）；无 core dump 时 `filesExpected=7`、`status` 可为 `ok`；缺 `manifest` 模拟中断目录判未完成；`optionalFiles` 中文件被删掉后校验器不误报损坏；
  - `pslog` 假 CSV 解析：带表头与 1200 行边界、末行缺换行、半行写入截断容错跳过。
- 门禁：`make -C firmware/test_host test`（含 clang/gcc 对应套件与 ASan，按 `TESTING.md` §2）全过；既有 38+ 套件零回归。

### Phase 1：后台快照桥、PSRAM 日志环、全量导出后端与串口灰度入口（暂不改生产小组件页）

- **状态**：**本地实现、双编译器/ASan/双板构建门禁与 2.16 实机串口灰度已完成并已本地提交（2026-12-25，未 push）**，详见 [`TESTING.md`](TESTING.md) §2.39。快照结构名定为 `pwrw_bridge_snapshot_t`；`diag_worker` 采用常驻休眠队列任务；core dump 导出按 `core_dump_header_t`＋版本头长切纯 ELF（已在 §7.2 更正）；日志环尺寸由 `BEECORD_LOG_RING_SIZE` 宏控制（暂未新增 Kconfig 项）；纯电池区间恢复纯逻辑与 KV 编解码已宿主测试，实机拔插 USB 跨重启恢复留待 Phase 2 物理联调；同 `crashAppElfSha256` 匹配 ELF 的 gdb 源码行回溯因旧 ELF 不在本机暂只完成到 13 线程/寄存器/栈内存级验证（见 §2.39 边界说明）。

- 交付：`power_axp` 缓存 `vbus_present` 与 30s ADC 字段到只读快照、`power_axp_pslog_start_ex`（`suppress_med` 参数化）与无 `printf` 运行状态 getter、`pwrw_bridge_esp`（快照发布＋异步补采＋复盘后台计算＋供电区间持久化）、PSRAM 日志环、`pwrw_export_esp`（目录包写卡、CRC32 回读、core dump 二进制导出、`diag_worker`）＋ 一个**纯诊断串口灰度命令** `diag exportsd`（在 `console_cmd.c` 注册，走同一后台 `pwrw_export_request_start` 接口而非另写一份逻辑，打印导出开始/完成状态文本）与只读状态查询命令（实际落地为 `pwrw [status|ack|refresh]` 顶层命令及 `diag pwrw [ack]`，另提供 `diag exportsd [redact|full|cancel]` 与严格白名单受限拉取 `diag exportread <DIAG_dir> <file>`；全部包在 `#ifdef BEECORD_HAS_PWR_WIDGET` 内，2.06 不编译不注册）。日志环拆为纯核心 `sys/pwrw_log_ring.{c,h}`（进 `test_host` 穷举回绕/冻结区间/并发覆盖守恒测试）与 2.16 钩子适配 `sys/pwrw_log_ring_esp.{c,h}`（在 `diag_esp_init` 最前面早期安装 `esp_log_set_vprintf` 包装钩子，`xPortInterruptedFromISRContext` 判 ISR 只计数跳过；`diag_esp.h` 增补 `diag_esp_copy_boot_history`／`diag_esp_copy_power_slot`／`diag_esp_copy_all_power_slots`／`diag_esp_get_store_stats`／`diag_esp_expected_poweroff_consumed` 短锁拷贝接口，`med_service` 增补 `med_service_diag_copy_snapshot` 短锁纯内存拷贝接口）。
- **串口灰度验证便利**：现有 `get` 命令（`console_cmd.c:263`）拒绝文件名含 `/`，无法直接导出子目录内文件——灰度阶段验证用 **TF 卡读卡器在电脑上直接读取 `DIAG_*` 目录**（最贴近真实用户使用方式）；如确需串口拉取单文件，新增受限只读 `diag exportread <目录名> <文件名>` 仅允许 `DIAG_` 前缀目录与上述白名单固定文件名（拒绝任何 `.`/`..`/`/` 路径穿越），不放宽通用 `get` 的安全边界。
- 实机（2.16）灰度验收重点：
  - 导出包在 Mac 上用 Python `json.loads` / `jsonlines` 全部解析通过、逐文件 CRC32 与 manifest 一致、`core_dump.elf` 文件头 ELF magic 正确、大小等于有效镜像字节数；
  - **gdb 符号解析实测**：用与 `crashAppElfSha256` 匹配构建版本的 `beecord.elf` 配合 `xtensa-esp32s3-elf-gdb`（或 IDF 自带 `idf.py coredump-info`/`gdb` 流程）打开导出的 `core_dump.elf` 与诊断目录，能正确解析崩溃任务栈回溯，验证 raw ELF 与 `app_elf_sha256` 元数据真实可用（不只是文件存在）；
  - PSRAM 日志环开启后 USB 串口日志输出与未开启前一致（逐行比对无丢行变形），环满回绕时 `droppedBytes` 正确累加、导出文本顺序连续无撕裂；
  - NVS 高频写压测并发日志输出无 cache 异常、无栈溢出（`diag_worker` 自报栈高水位 ≥ 安全余量，建议 ≥ 1.5KB 余量）、全程 TWDT 0；
  - 导出耗时实测记录（正常卡、不同剩余空间）；无卡、空间不足模拟（注入 free 阈值）、写失败注入（或拔卡瞬间写失败的安全测试环境模拟错误码）下均不写 `manifest.json` 冒充成功、既有录音文件 CRC16 抽测无损坏。

### Phase 2：W2 电源卡、电源主页与异常复盘 UI（含设置导出确认/进度/结果页后端联动可先通导出）

- **状态**：**本地实现、离线/sim/构建门禁已完成并已本地提交（2026-12-25，未 push，提交哈希见 git 历史）**；完整计数、32×2 双主题 MAE 与读图结论、双板 `nm`/`size` 核量及 2.06 实机冒烟待设备接入说明见 [`TESTING.md`](TESTING.md) §2.40。要点：生产四卡 `W1 → 节拍器 → W2 → 汉诺塔`（mock `wlist-sim-*` 仍 3 卡）与列表往返滚位保持；设置「诊断与导出」行位于对时状态与关于之间、双入口返回与高亮分流；导出 UI 接真实 Phase 1 后端并用补齐的 4 个展示状态字段渲染进度/结果；体检页复用真实 `pwrw_test` 门禁/徽标/格式化，目标端「开始测试」在 Phase 3 后端接入前仅 toast 提示下一阶段开放不伪造运行（sim 端有模拟推进供 flows）；字表注意已闭环（`check_font_charset.py` 扩展扫 `sys/pwrw_{model,review,test,bridge_esp}.c` 并补 137 字，`fontcheck` 611 字通过）；2.06 `nm` 对 `pwrw_`/`desk_pwr`/`wicon_st_power_40`/`ui_font_num36`/`metronome` 全 0。既有卡槽相关 flows 回归点已在 Phase 2 同步处理：`card-hanoi`/`card-metronome` 走动态槽位，生产卡数断言更新为 4，W2 占第 3 位后汉诺塔为第 4 张。

- **字表注意（Phase 0/1 实测）**：`fontcheck` 只扫 `main/ui/*.c` 与 `main/ui/desktop/*.c`，而 `sys/pwrw_model.c`、`sys/pwrw_review.c`、`sys/pwrw_bridge_esp.c` 中上屏文案合计有 **55 个独有汉字尚未收录进 `tools/font_gen/charset.txt`**（`pwrw_model` 缺 7、`pwrw_review` 缺 51、`pwrw_bridge_esp` 的列表标签也有未收录字，合并去重后 55 个）。Phase 2 实现 `desk_pwr` 时须确保最终上屏文案字面量落在 `main/ui/desktop/*.c` 让 `fontcheck` 直接扫描，或扩展字表生成脚本把 W2 上屏字符串显式纳入后再按固定 `lv_font_conv` 流程重生成字体并过 `fontcheck`；同时新增 `type_label` 标签若由桥生成中文串须同步核对字表。
- 交付：生成 `st-power` 贴纸位图并过图标检查、字表补字过 `fontcheck`、`BEECORD_HAS_PWR_WIDGET` CMake/sim 宏隔离、`desk_pwr`（主页＋复盘详情＋导出页）、`desk_widgets` 权重 40 插入与 `s_hash` 增量、`desk_shell` 导航/高亮/返回来源与设置「诊断与导出」行、sim 同名场景与 `--ptr` flows。
- sim 与宿主 flows 必测：
  - 小组件生产 4 卡顺序 `W1 → 节拍器 → W2 → 汉诺塔`、`4 项` 副标题、卡高 126/间距 8、第 3 张电源卡露出标题行约 48px 不切标题文字；点第 3 张电源卡进入电源主页、返回后列表滚动位置保持；
  - 32 个 `pwr-` 场景同名在固件 sim 中实现并由真实 `pwrw_*` 模型＋假快照驱动（不是只画 mock 字符串），关键状态流转 flow：三态切换实时刷新卡片、未读复盘卡→复盘详情→知道了清未读且 NVS `ack_seq` 持久化重启不再弹、复盘列表 USB 行点入详情、体检运行卡优先显示进度、导出从设置与电源两个入口进入返回各自来源且导航高亮正确；
  - **双主题窗口实拍与原型逐场景对比**：按项目规则实拍 sim 窗口 PNG 与对应 `prototype-desktop-pwr-*` 原型同场景并排核对（布局、间距、字号层级、徽章色、按钮禁用对比度、无文字截断/豆腐块），逐张读图通过并记录像素/结构差异说明；
  - 2.06 `sim watch` flows 全过、`2.06` 目标 `.map`／`nm` 检查 **`pwrw_`、`desk_pwr`、`wicon_st_power_40` 专属业务/UI 符号计数为 0**（用精确前缀，不误伤两板共用的 `power_axp`）；共享 `cjk*` 字体因补字产生的字节变化按 W5 同款惯例记录 `idf.py size` 核量，并补做 2.06 开机字体显示与短录冒烟测试。

### Phase 3：待机体检 UI 全流程与实机 L4 中断/抢占/功耗矩阵

- 交付：体检页（intro/阻断/running/done/stopped）与 `pwr_slog` 后台记录、提醒不静默联动终止、CSV 两遍流式斜率分析与 `.json` sidecar 落盘、上次结果回看与断电未完成提示、全量导出页完整交互。
- **2.16 实机 L4 验收清单**（全部在实机上验证，物理动作由用户协助，其余在安全规程内用串口触发）：
  1. **三态与计时**：插 USB 电池满充停充时卡片与主页显示「USB 供电 / 满充停充」，拔掉 USB 1～2s 内变「电池供电」且电池计时开始；再插 USB 计时切 USB 区间；跨重启电池区间计时按 NVS 恢复不跳零。
  2. **复盘准确性**：正常长按 PWR 关机再开机 → **绝不**出现意外断电复盘卡（预期标记生效）；模拟断电（电池供电下安全断电/PMIC 测试手段在验收规程允许下执行）再开机 → 出现对应复盘卡，电压与最后落盘样本一致并标滞后说明；OTA 软件切槽重启 → 只显示「软件重启/升级」不误报；USB 串口打开复位 → 不弹琥珀复盘卡但列表可点进 USB 说明页。
  3. **健康哨兵不误报与恢复可见**：正常机 `i2c recoverOk` 偶发自愈（无 `resyncFail`）时健康卡保持绿色 `正常`（文字如实列次数）；`rail_fix_fail > 0`、连续采样失败 ≥3 或 `resyncFail > 0` 且最新采样仍失败映射为 `需检查` 强告警；`resyncFail > 0` 但采样已恢复成功（`consec_sample_errs == 0`）在方案 1 修订规则下映射为 `已自愈`（暖瓷/石墨原型场景 `pwr-health-bus-recovered` 与 sim 同名场景覆盖并读图；注意已发布 `0.6.2` 仍为旧的 `resyncFail` 锁存规则，方案 1 随下一版生效，宿主真值表与 sim 验证见 [`TESTING.md`](TESTING.md) §2.42）。
  4. **体检不静默提醒实测**：在有用药计划的时段安排一个 2 分钟后到点的测试提醒并启动 5 分钟体检 → 到点**提醒正常亮屏、正常响铃、正常弹出三选浮层**，提醒不被 suppress；体检在 1s 级轮询内自动终止并保留 CSV、sidecar `reason="med"`；提醒完成后回到页面看到「因用药提醒自动结束 · 提醒已正常响铃」。测试后恢复用药计划原状不污染用户数据。
  5. **体检互斥矩阵实测**：未拔 USB（含满充 `charging=false` 但 `VBUS_GOOD=1`）拒启；录音中拒启；电量 <20% 拒启；串口 `pwr slog` 在跑拒启；运行中手动 PWR 熄屏→测试继续→熄屏到时结束→设备保持熄屏不亮不响；运行中插 USB 自动终止；运行中按实体录音键开录→录音正常开录提示音与编码、体检立即终止；提前结束与取消删除分支验证 CSV 保留/删除与 sidecar 内容一致；合成/实机 CSV 斜率用 Mac 上 Python 独立 OLS 复核与设备 `.json` 计算结果一致（误差 <0.01 mV/min）。
  6. **导出与录音抢占实测**：开始全量导出后立刻按实体录音键开录 → 录音正常启动、提示音完整、OGG 文件 CRC16/时长/可解码验证无损，导出目录无 `manifest.json`（或按取消清理）且 UI 显示因开录终止，随后停录重新导出成功；导出中熄屏→后台完成→保持熄屏；OTA 中/同步传输中/格式化中/无卡/低电空间不足门禁逐项拒启。
  7. **低电保护链路无回退**：W2 上线后复测现有 `<15%` H1 橙条与提示条、`<10%` 自动保存停录保护、长按关机 2.5s 警告与取消、节拍器与录音互斥回归（确认小组件新增第 3 位电源卡后既有三卡 flows 中节拍器/汉诺塔位置假设同步更新，W5 既有 flows 里按固定卡槽下标找汉诺塔第 3 张的测试断言必须同步改为按卡片 target/标识定位或更新为第 4 张——**这是改卡数最容易踩的既有测试回归点，实施时全仓 grep 小组件卡槽下标断言统一核对**）。
  8. **长稳与功耗无退化**：W2 版本熄屏待机与开 PSRAM 日志环长稳运行（参考 W5 10 分钟长稳扩展至 ≥30 分钟含多次亮屏/切页/体检查看）TWDT 0、零非预期重启、`power` 任务与 `lvgl_worker` 无锁车队；电源样本 `readErrs` 无异常增长、DCDC `drift=0`；熄屏纯电池段 VBAT/VSYS 曲线与 `0.6.1` 基线对比无可见抬升（记录同电量区间斜率对照）；日志环开关开/关的 CPU 占用与空闲任务运行时间对比无异常。
- **Phase 3 实施交付要点（2026-12-25）**：新增 `sys/pwrw_test_esp.{c,h}`（`power_poll_task` 1 Hz 单写者状态机、原子请求标志、`suppress_med=false`、FAT ≥4 MB 实测 gate、双向导出互斥、`pwrw_diag_worker_post` 共享 worker 收尾与 sidecar `.tmp`+rename+回读校验、报告扫描与孤儿 CSV 提示，宿主专用 `reset_for_test` 不进目标 ELF）；`pwrw_test` 补 sidecar 严格扁平解析／canonical 斜率量化／文件名严格匹配与斜率文本格式化；`desk_pwr.c` 删除目标端 Phase 2 toast 占位并统一接真实体检后端（sim 经 `sim/pwrw_test_sim.*` 适配同名接口），报告用 canonical OLS 与徽标，`ABORTED`／`EARLY` 完整横幅映射，主页折叠线 `margin_top` 微调；串口补 `pwrw test ...`／`pwrw restart` 与 `ui page pwr-*`／`ui set 7` 调试入口；补 3 个 CJK 字后 `fontcheck` 614 字通过，新增纯 Python 独立 OLS 复核工具 `tools/check_pwrw_test_csv.py`。离线门禁（宿主 48 套件 clang/gcc-16/恢复 clang、ASan+UBSan 目标套件、desk sim 207 flows、watch 10 flows、ASan sim flows、双板串行目标构建与 `nm`/`size`）与 2.16 实机灰度结果详见 `TESTING.md` §2.41。
- 测试与文档闭环：新增 `TESTING.md` 章节如实记录通过项与未做物理/主观项；`WIDGETS_AMOLED_2_16.md`／`ux-desktop-2.16.md`／`DESIGN_SYSTEM.md` 状态从「原型评审稿」更新为实际交付状态；用户已明确授权 Phase 3 全部完成后 push 并继续 `0.6.2` 固件专用发布（微雪页面仅保存草稿做强校验，提交审核须用户另行明确授权）。
- **Phase 3 实机 L4 与长稳补充结论（2026-12-25，全部在 commit/push 前实测，详见 `TESTING.md` §2.41）**：USB 综合物理批（35 项）、5 分钟自然完成与亮屏剔除（15 项）、提前结束与取消删除（15 项）、插 USB／录音键自停（20 项）、用药提醒不静默（临时时段 BLE 设置＋`ble off` 纯电池下 `reason=med` 准时自停、`medmute=0`、横幅实拍、整片 NVS `verify_flash` 字节级回滚）、正常长按关机再开机（13 项，`reset=1`、`kind=normal expectedOff=1`、区间 NVS 恢复日志齐）以及 **32 分 40 s 纯电池长稳＋20 分钟体检**（16 项全 PASS）均完成并恢复官方 `0.6.1/644` 核验。长稳零自发重启、零 TWDT、`readErrs` 增量 0、`drift/fixFail/resyncFail` 全 0，`power/lvgl/diag_worker` HWM `2,800/8,324/4,916 B`，命令往返 `191.6～243.0 ms` 无锁车队，与 `0.6.1` 基线同 `VBAT` 区间（`4114～4149 mV`）斜率与同 `VSYS−VBAT` 差值（偏移差仅 `+0.23 mV`）对照无抬升。未做破坏性／低电物理放电／`loss` 带电拔电池／`ota_busy`（`0.6.1` 发送端无 W2 命令）等物理注入子项由宿主真值表与 sim 场景覆盖；`rail_fix_fail` 无注入 CLI 但 `b3` 实机遇既有 PMIC 上电 I²C 间歇异常时健康卡真实进入红色 `需检查`（两图已读图）；PLAN 项 8「日志环开/关 CPU 占用」因未编译 `GENERATE_RUN_TIME_STATS` 且无日志环运行时开关，改用日志速率（`12.48 行/min`、环 `dropped=0`）、延迟与曲线指标佐证而不报虚假 CPU%；提醒铃声主观听感未单独评分（浮层存在与自停、`medmute=0` 均已确认）。

---

## 11. 用户拍板结果（2026-12-25 已锁定：8 项全部选 A）

用户于 2026-12-25 对 Gate 0 评审稿明确回复 `1 A 2 A 3 A 4 A 5 A 6 A 7 A 8 A`，8 项决策全部按推荐 A 拍板锁定，作为后续实现唯一口径（备选 B／C 不再作为实现依据）。以下锁定值已同步落进 HTML 原型与 64 张双主题图版。

| 项 | 拍板 | 锁定实现口径 |
|---|---|---|
| 1 | A：排序与权重 | 四卡顺序 `W1 吃药打卡(10) → 节拍器 W5(30) → W2 电源状态(40) → 汉诺塔(90)`；工具在前娱乐在后；第 3 张电源卡首屏露标题行；页头 meta 不变 |
| 2 | A：低电禁用体检门槛 | 未充电且 `pct<20%` 或电量未知（`pct_known=false`）禁启体检；测量中电量 `<15%`（或低电确认触发）自动终止（reason=`low`） |
| 3 | A：导出入口双入口 | 设置页「诊断与导出」行（在「对时状态」与「关于」之间，返回 `< 设置`、高亮「设置」）＋ 电源主页／复盘页「导出诊断」按钮（返回 `< 电源`、高亮「小组件」）共用同一导出页 |
| 4 | A：默认药名/剂量脱敏 | 默认 `redact_names=true`：`items[].name` 与剂量写 `"<redacted>"`，保留时段标签、`slot_id`、时间与状态次数；页面开关可关（开关高 ≥48px） |
| 5 | A：PSRAM 日志环 64KB | 默认 `65536` 字节（64KB，Kconfig 范围 16～256KB）；PSRAM 分配失败自动降级不影响启动/录音/串口日志；ISR 跳过并计数 |
| 6 | A：琥珀复盘触发范围 | 仅 `loss`、`lowvolt`、`panic` 触发未读琥珀卡；`USB` 复位只进「最近开关机」列表（行可点看详情）不弹琥珀卡；`SW` 软件重启只标「软件重启」；已读 `boot_seq` 存 NVS 去重 |
| 7 | A：体检后卡片回常态，入口看报告 | 体检运行中卡 `pill="体检"` 显示剩余进度；完成/结束后卡片回常态供电优先级（不留特殊 pill、不额外弹窗、不主动亮屏）；报告入口为：①用户正亮屏停留体检页时直接展示报告视图；②体检说明页（intro）底部「上次体检报告」可点行（有最近有效报告时显示） |
| 8 | A：事实型 badge 标签 | 只用 `完整测量`（绿）／`参考有效`（蓝）／`参考结果`（琥珀，提前结束或中断且有效熄屏 ≥180s）／`样本不足`（琥珀，<180s 不算斜率，显示 `--`）；首版不做「平缓/偏快」健康定性、不设拍脑袋阈值 |

**拍板后原型同步落点（已渲染核对）**：

- `pwr-test-intro` 说明页从上到下固定为：规则卡（3 条要点：`拔 USB 熄屏静置，测电压变化率（非 mA）`／`提醒照常响铃；提醒或开录发生自动结束`／`熄屏与离页不中断 · 完成不自动亮屏`）→ `测试时长`（5／10 默认高亮／20 分钟）→ `开始测试` 主按钮（48px）→ 条件行 `上次体检报告`（48px 高，左侧文字＋右侧最近斜率 `-1.10 mV/min ›`；无报告时不渲染该行）。`pwr-test-intro` 场景演示有上次报告态，双主题均一屏完整可见，`开始测试` 按钮已纳入 `fullyVisible` 硬断言并通过。
- 交互闭环：一次体检完成后再点「再测一次」回 intro 时更新 `hasLastReport=true` 与最近斜率文案，用户点「上次体检报告」行即可回看报告视图。

> **启动边界**：本节锁定的是产品与交互决策。按仓库「UI 原型先行＋明确启动开发指令」纪律，**仍须用户明确下达启动开发指令（如「开始开发」）后才进入 Phase 0 编写 C 代码**；在此之前固件与仿真器 C 代码、生产界面均保持不动。

## 12. 原型验证记录与后续门禁（HTML 原型结果，非固件或实机证据）

**原型验证记录（2026-12-25，无头 Chrome CDP `Emulation.setDeviceMetricsOverride` 480×480@2x + `capture=screen` 直出 PNG）**：

- **截图与旧基线零回归**：
  - 32 个新场景 × 暖瓷/石墨 = **64 张** `docs/images/prototype-desktop-pwr-*-{porcelain,graphite}.png`，PNG IHDR 尺寸逐张断言 **960×960**，全部生成并拼 4 组对照总览图＋代表单图读回检查（中文正常、无豆腐块、无文字重叠、无横向越界、首屏折叠线无半截元素跨切）。
  - 改造前对 **17 个既有代表场景**（`home`、`home-charging`、`home-low`、`widgets-med`、`widgets-metronome`、`widgets-metronome-scrolled`、`med-today`、`med-reminder-recording`、`hanoi`、`hanoi-won`、`settings`、`about`、`power`、`widgets-three-preview`、`widgets-four-preview`、`metro`、`metro-bell-off`）拍暖瓷基线 PNG，全部改动完成后用**完全相同的 Chrome CLI 参数**重拍逐字节 `cmp`：**`17/17` 逐字节一致，`0` 差异**；拍板第 7 项 A 补充「上次体检报告」行后再次复跑仍为 `17/17` 一致（SHA256 与最终 HTML sha256 记录在 `build/w2-pwr-gate0/baseline17_compare.json`）。这也覆盖验证了五槽卡、W1/节拍器/汉诺塔、设置页、旧 `power` 草案页、扩展预览页均未发生像素变化。
- **自动化布局与状态断言全过**（`sceneProblems: 0`）：
  - Runtime 未捕获 JS 异常 `0`；`#screen` 视口精确 `480×480`；所有可见 HTML 元素左/右边界均在屏幕内（`horizOut = 0`）；卡片 `pill` 无横向溢出；`u=0` 未滚动首屏 `.subpage-content` 底部折叠线（`388px`）**零元素跨切**（`STRADDLE = 0`）。
  - 四卡首屏顺序精确为 `吃药打卡 / 节拍器 / 电源状态 / 汉诺塔`，第 3 张电源卡可见高度落在 `[42, 62]`px 内（露完整标题行提示下滑）；主页 `7` 个首屏变体（常态、充电、USB 满充、低电、未知、已自愈、修复失败）的提示条按钮完整落在折叠线之上且后续内容整体在折叠线之下。
  - 各报告页/确认页/复盘页以及含「上次体检报告」行的体检说明页（`pwr-test-intro`）的关键主按钮全部完整可见（`fullyVisible=true`），包括 `待机体检`、`开始测试`、`开始导出`、`导出诊断`／`知道了`、`再测一次`／`完成`／`提前结束出报告`／`取消导出` 等；禁用按钮（未拔 USB、录音中、无卡、低电）位置完整可见且禁用文案实色清晰可读（无双重降透明导致的隐形文字）。
- **浏览器真实点击流程测试（4/4 通过，JS 异常 0；含拍板第 7 项 A 的回看入口流程）**：
  1. `flow_card_to_test_and_export`：四卡首屏点击第 3 张电源卡 → 进 `pwr` → 点「待机体检」 → 选 `20 分钟`（`durMin` 更新为 20） → 「开始测试」进 running → 「提前结束出报告」进 done → 返回 `pwr` → 「导出诊断」进 confirm → 切换药名脱敏开关 → 「开始导出」进 running（真实定时器推进） → 约 1.5s 后自动进 `done` → 「完成」回 `pwr`。
  2. `flow_settings_entry_and_back`：从 `pwr-settings-entry` 点击「诊断与导出」设置行 → 进导出确认页（`pwrExportFrom="settings"`） → 返回键文案为 `< 设置` 且点击后回 `settings` 页。
  3. `flow_incident_card_review_ack`：从 `pwr-widgets-incident` 点击琥珀复盘卡 → 直接进 `pwr-review`（loss） → 点「知道了」 → 回 `pwr` 且未读标记 `reviewUnread` 清为 `false`。
4. `flow_a7_last_report_entry`（第 7 项 A 拍板后补）：从体检报告点「再测一次」回 intro → 出现 `上次体检报告` 行且 `hasLastReport=true` → 点击该行 → 正确进入 `pwr-test` 报告视图（`view='done'`）回看结果。
- **固件实施进度对照（2026-12-25 完结更新）**：§11 八项决策全部按 A 锁定并落地；Phase 0（纯逻辑与宿主测试，`TESTING.md` §2.38）、Phase 1（快照桥、PSRAM 日志环、`pwrw_bridge_esp`、常驻 `diag_worker` 全量导出与串口灰度，§2.39）、Phase 2（`st-power` 贴纸、`desk_pwr` 四页与双入口导出 UI、四卡生产列表、`charset.txt` 补字、`sim` 32 个同名场景与 flows、双主题 MAE 对照，§2.40）与 Phase 3（体检后台状态机与 sidecar／OLS／回看、双向互斥、调试 CLI、离线全门禁与实机 L4 矩阵，§2.41）均已实现；CI、本地与线上 BLE OTA、7 项资产与生产渠道切换等发版证据见 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) 与 [`releases/v0.6.2.md`](releases/v0.6.2.md)。
