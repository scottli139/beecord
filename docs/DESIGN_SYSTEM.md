# Beecord UX 设计系统（Design System）v1.49

> 状态：**v1.49（2026-12-20：2.16 蓝牙启动崩溃与主页日期观感修复）**：2.16 的 LVGL 对象/文本/样式堆迁至 PSRAM（`ui/desktop/lv_mem_esp.c`），修复主题版内部 RAM 耗尽导致 BLE 启动时 `Malloc failed`／堆损坏崩溃；主页暖瓷／石墨日期改为 16/400、时间与日期间距 16px。宿主 553 checks、仿真操作流与 2.16 实机蓝牙启停／连接通过，已随 v0.5.7 热修复发布，详见 `TESTING.md` §2.10 与 `HARDWARE_PORT_AMOLED_2_16.md`。
> v1.48（2026-12-20：2.16 外观主题 P3 完成实机功能验证）：实机确认设置／外观页渲染、点击石墨切换与 toast、重启恢复 `theme=2` 持久化；修复 P2 遗留的 `apply_theme` 栈上大快照溢出（改共享 PSRAM 快照、2.16 主任务栈 8192）与 LVGL PSRAM 栈直写 NVS 断言（持久化改经 `buzz_cmds` 服务任务与设备通知）；实机状态保留，验证后曾恢复原 0.5.5；随后按要求保留 P3 测试固件完成 30 分钟 UI 稳定性冒烟（无 PANIC／WDT／重启，内存稳定；复现既有共享 I²C／PMIC 异常）。AMOLED 功耗与长期稳定性仍未验收，Studio 远程选择未开放。
> v1.47（2026-12-20：2.16 外观主题 P3 实现并完成宿主与构建验证）：设置首行新增「外观」，外观页用 LVGL 绘制暖瓷／石墨色板与选中标记；轻点立即应用并写入 NVS（`bee_cfg/theme`），保存失败 toast「已应用，保存失败，重启后可能恢复」；启动从持久化值恢复主题（缺省暖瓷）。双主题各 64 张场景（共 128 张）与全部操作流通过，100 次切换对象数 257/257，双板构建通过；未做新固件实机烧录、AMOLED 功耗或长期稳定性验收，Studio 远程选择未开放。
> v1.46（2026-12-20：2.16 全页面 P2 迁移完成）：录音、列表、同步、小组件、用药、关于及剩余浮层均已使用当前主题；124 张双主题场景与全部操作流通过，100 次切换对象数 230/230，双板构建通过。classic 仅保留开发对照；正式外观设置入口与 NVS 持久化属于后续 P3，Studio 远程选择未开放。
> v1.45（2026-12-20：2.16 外观主题 P1 技术试验完成）：主页／设置页及共享导航已完成暖瓷／石墨集中刷新，未迁移页和独立录音屏统一回退经典外观；62 场景与全部操作流通过，100 次连续切换对象数 229/229，双板构建通过。正式外观设置入口、全量页面迁移和 Studio 远程选择尚未开放。
> v1.42（2026-12-20：Studio UI 设计系统一致性收敛）：补齐 `onAccent`、Toast、终端控制台、`Waveform`、控件字号/阴影/列宽等令牌；`DSComponents` 与 `DSSharedComponents` 内部魔数迁移到令牌，`DSConfirmDialog` 支持自定义标题/说明 AX id；设备页删除弹窗/结果条/进度条与用药提醒确认弹窗统一复用 `DSConfirmDialog`、`DSResultBanner`、`DSInlineProgress`；协议控制台、播放器、Toast、空态、录音库选中行与波形绘制不再硬编码样式。
> v1.41（2026-12-18：录音库多选与本地批量删除实现落地）：`LibraryView` 已接入 `DSSelectableRow`、`DSInlineProgress`、`DSResultBanner`、`DSConfirmDialog`，单条与批量共用删除管线。
> v1.40（2026-12-18：录音库多选与本地批量删除原型评审通过）：7 个场景、5 项交互决策、§2/§2.5 组件规格与共享组件设计均已确认；共享组件已落地，随后于 v1.41 完成功能实现。
> v1.39（2026-12-18：共享组件落地）：`DSSelectableRow`、`DSInlineProgress`、`DSResultBanner`、`DSConfirmDialog` 已按 §2 与 §2.5 规格加入 `Common/DSSharedComponents.swift`，并补充 `selectionSoft`／`toolRowStrong`／`inlineProgressHeight` 令牌；现有页面暂未迁移，待录音库多选实现时接入。
> v1.38（2026-12-18：录音库多选与本地批量删除原型）：§2 增补录音库多选工具行、多选行、批量删除结果条与确认框规格，§2.5 记录多选工具区布局；原型已于 v1.40 评审通过。
> v1.37（2026-12-17：页头与组件一致性统一）：§1.2 与 §2.1 明确所有 Mac 页面页头统一为 h52 标题栏 + `detailTitle` 17/600、
> 副标题块在 52pt 贯通横线下方、页头固定在滚动区之外；`pageTitle` 22/700 不再用于 Mac 页头；§6 新增规则 15（禁止自绘页头）与
> 规则 16（优先复用 DS 组件、自定义组件度量必须对齐）。用药提醒页按此统一（见 ux-design §3.7）。
> v1.36（2026-12-17：2.16 用药提醒 W1）：五项导航与小组件页 W1 用药卡已实现；用药卡片、提醒浮层与状态横幅规范见 §3A，交互与验收见 ux-desktop §4.6 与 MEDICATION_PLAN §12.6–§12.8。
> v1.34（2026-12-14：Studio App 自动更新）：设置／菜单入口、14 个更新场景、关键任务等待与失败恢复原型已评审通过；自动检查默认启用，下载、安装和重启显式确认，技术术语不进入普通用户提示。详见 ux-design §3.6 与 APP_UPDATE_PLAN.md。
> v1.33（2026-12-11：2.16 充电状态）：桌面主页在充电时显示 14×14 尖头闪电，非充电隐藏；核心场景由 29 增至 30，详见 ux-desktop §4.1。
> v1.32（2026-12-10：手表录音页对齐已评审原型）：§3「标记点刻度」修订为原型
> 「◆ mm:ss」文字标记行（watch.html 录音页为唯一视觉基准，旧计时条 2×8 刻度轨道废止）；
> 录音页 REC 状态区（红点 + REC/PAUSED 独立行）、电平区（56px 高、间距 3）与
> 暂停／标记／按住停止三操作区均按原型实现；三操作统一 55px 固定等高
>（取两文本钮实际内容高度，遵循 §3 触控目标 ≥48×48 与等高对齐，不改变原型其他设计）。
> v1.31（2026-12-07：设备文件批量删除定案）：设备页新增双行批量操作、独立删除确认与部分完成结果规范；原型已确认，生产实现已落地；验收记录见测试文档。
> 2.16 增补（2026-12-08）：§3A 的 **30 个核心场景已确认**，可作为核心 LVGL 实施基线；另有 7 个小组件场景为未确认草案，本期隐藏入口、不实施。小组件后续优先级见 [专项规划](WIDGETS_AMOLED_2_16.md)。
> v1.30（2026-12-03：实现一致性复核）：校正标题 17pt、侧栏 Phosphor 图标、DSMenuButton/原生 Slider 和当前 AX 锚点规则；补充窗口真实 AX 标题与精确审计豁免，不改变既有视觉。
> v1.29（2026-12-03：原生 Slider 与行状态标签定案）：播放进度使用原生 `Slider` 暴露连续 `AXValue`；macOS 26 隐藏圆钮，旧系统保留原生外观。录音行显式提供标题、时间与当前状态的可读标签。
> v1.28（2026-12-03：AX 容器几何锚点定案）：带子控件的容器同时保留稳定 id 与真实外框；透明几何锚点承载容器 id，实际控件作为兄弟子元素暴露，避免 id 吞并和 AX frame 退化。视觉布局不变。
> v1.27（2026-12-03：侧栏光学尺寸微调）：品牌行在原 52pt 内下移 2pt，改为 22＋28＋2；折叠图标 22pt，其余侧栏功能图标 20pt。Logo、8pt 间距、216／72 宽度与业务行为不变，不添加自定义焦点框。
> v1.26（2026-12-03：侧栏品牌与折叠入口同行定案）：Logo 移入原 52pt 顶栏，折叠按钮始终与 Logo 同行且只属于侧栏；不再进入录音列表。侧栏功能图标统一为 Phosphor Regular 18pt，展开／折叠宽度和业务状态不变。
> v1.25（2026-12-03：局部波形范围与统一时间映射定案）：局部视窗右上角显示“当前范围／总时长”，不增加播放器高度。波形柱、刻度、播放头、点击与拖动共用 `WaveformViewport`；播放和 ±15s 跳转后跟随到真实可见范围。
> v1.24（2026-12-02：共享顶栏坐标系与 DS 菜单触发器定案）：窗口仅在统一坐标系绘制一条 52pt 贯通横线，折叠按钮与红绿灯同排；“录音库”与详情标题同为 20pt 左对齐。导出触发器直接复用 DSButton，点击后弹原生 NSMenu，不再给 SwiftUI Menu 补贴样式。转写正文上方只保留固定间距，弹性空间仅用于把元数据推到底部。
> v1.23（2026-12-02：原生交通灯与窗口级折叠入口定案）：恢复原生红绿灯，折叠按钮紧邻交通灯，收起后顺移到录音列表顶栏。导出／Finder／删除统一 h28、底色与 1pt 描边。
> v1.22（2026-12-02：原生 Source List 折叠与分隔线几何定案）：导航可收起为 72pt 图标栏，保留设置入口、tooltip、键盘与 AX 标签，折叠只改变布局；三栏顶线与竖向交界以共享几何和自动断言验收。18 个保留场景已逐页渲染检查，旧操作方案与旧波形页面已删除。
> v1.21（2026-12-02：macOS 原生视觉体系与标题置顶定案）：录音库主流程按用户提供的《Beecord Studio macOS 重设计（标题置顶）》更新；白色平铺主区、原生侧栏材质、无描边列表、分段页签与轻量播放器替代多层卡片。尺寸沿用本文令牌，色彩以系统语义色为准。
> v1.20（2026-12-02：独立列头与正文优先详情定案）：§2.5 已获用户评审确认，录音库常态场景与生产实现统一使用；历史操作／波形场景仅作对照。
> v1.18（2026-12-01：连续流动波形定案）：§2.4 改为固定 20ms 绝对时间柱、6 秒居中视口与同步总览播放头；交互原型已评审，色彩按用户反馈沿用设计系统 accent。
> v1.17（2026-11-30：Mac DS 功能组件化）：新增 `DSButton/DSFieldRow/DSBadge/DSHoverRow/DSPanel/DSTabs/DSTransport/DSTranscriptList`，统一组件尺寸与状态；录音详情改为固定标题／播放器／Tab + 单正文滚动，元数据与时间说明收进次级信息区。波形多级视窗优化另立待办，不在本轮改变绘制算法。
> v1.16**（2026-11-25：修正“Montserrat 数字天然等宽”的错误假设——源字体实际是比例数字；
> num56/num64 必须在生成后统一 `0–9` 的 advance 并将字形在固定位宽内居中，避免表盘时间与录音计时
> 随数字变化左右移动；字号、字形、冒号、颜色和基线不变。）
> v1.15（2026-11-25：表盘大时间统一为 **HH:MM:SS / display 64**——时、分、秒及两个冒号
> 同字号、同颜色、同基线；不再使用右侧小号秒，未对时占位同步改为 `--:--:--`。）
> v1.14（2026-11-25：手表字体与卡片布局按 410×502 原型复核——补齐 subtitle 14、
> bodyStrong 13/600、callout 12；状态栏/横幅/Toast/设置值不再以 caption 11 替代 12px。
> 录音列表文字成组垂直居中；同步页恢复卡片标题 + 键值行结构，卡片按内容取高、padding 14、
> 卡间距 10，空闲时隐藏进度区，消除固定高度造成的多余留白。）
> v1.13（2026-11-22：播放器波形由绝对线性幅值改为固定 **-60～0 dBFS** 映射，
> 保留原始 min/max 缓存；低电平语音可辨、提示音高峰仍保留，3% 最小高度仅用于近静音列。）
> v1.12（2026-11-22：M5.5 数据接真——录音列表增加独立垂直滚动区与存储错误/刷新状态，
> 保留 tileview 横向换页；同步进度只表达设备可证实的当前文件入队进度与完成确认；
> 设置值统一 text.secondary，亮度与抬腕亮屏在无可验证应用路径时不提供交互。）
> v1.11（2026-11-22：规则 14 字体门禁补数字字体生成物检查——num56/num64
> 必须包含 `0-9:-`，覆盖未对时 `--:--`；修复仅扫描非 ASCII 导致数字字体漏连字符的盲区。）
> v1.10（2026-10-30：§3 大时间补真实时钟与秒显示——HH:MM 保持 display64，
> 小号秒贴基线右侧；RTC 无效时时间与日期均显式进入未对时态，不展示伪造时间。）
> v1.9（2026-10-21：§3 手表组件表新增"页面标题"行——居中（手表惯例，
> 规避 r≈44 圆角弧对左上角的物理裁切；M5.2 实机快照确认居中间距安全）；同批
> 移除 v1.7 遗留项"标题左上角裁切"。）
> v1.8（2026-10-21：§6 新增规则 13——手表等分栏用「宽 0 + flex_grow」均分，
> 禁 LV_PCT 固定百分比+间隙组合（LVGL flex 无 shrink，溢出部分被父边界硬裁；
> M5.1 主页小件卡右缘裁切实机案例，快照像素级测量证实）。）
> v1.7（2026-10-20：§1.3 手表安全区按 M5.1 实机多轮实测修订——r≈44 圆角弧
> + 表壳边框对四角裁切远超理论值：**上安全区 14→24、左右 16→20**，贴顶行（状态栏）
> 两端再内缩 8（=28）；§1.2 提示语字号实测修订：tiny 10 在 410×502 AMOLED 上偏小，
> 页面提示语提级 **caption 11**（tiny 10 保留给更弱装饰文本）。
> 页面标题左上角裁切由 v1.9 居中方案根治。）
> v1.6（2026-10-20：§3 新增 5 行手表组件——**告警浮层 / 确认浮层·格式化场景 /
> 关机警告层 / 熄屏层 / 标记点刻度**；起因：M5 规划（`docs/beecord/M5_PLAN.md` §2）设计系统
> 充分性评估发现的缺口 G1~G5：告警浮层原仅在 §5 状态模式引用无规格行、关机/熄屏层只有
> z 层级号无规格、新卡格式化弹窗（2026-10-20 决策）未登记、标记刻度样式未定义。
> 图版 ds-watch-components 同步扩展。）
> v1.5（2026-10-18：§4 新增 **R10 语义色对比度政策**——Mac 系统语义色=平台基准
> （浅色 secondary 3.44:1 与 Apple 自家 app 同水平，深色实测 5.3~6.0 达标）；tertiary
> 不得用于正文/状态信息（一律 text.secondary 起，保留给纯装饰图形）；豁免登记制度
> （豁免表即"有意不修复"唯一清单，新增豁免须同步 AccessibilityAuditUITests 豁免表）。
> 同步修订：§1.1 对比度底线加 Mac 语义色豁免注记、§2 状态徽标"未下载"与库列表行 meta
> 由 tertiary 提级 secondary）。
> v1.4（2026-10-18：§2 新增"工具行控件"分级——辅助/过滤/发送类工具行统一
> `.controlSize(.small)` + `toolRow`/`toolRowMono` 令牌（macOS HIG 工具行惯例；例外=
> 内容主操作保持 regular）；起因：控制台工具行 5 种尺寸并存的用户评审反馈）。
> v1.3（2026-10-17：§2 新增"下拉按钮（Menu）"组件行——触发钮 h28 次按钮样式 +
> 下拉箭头（系统自带），菜单项 13px 左对齐、分隔线 4px；AX 两级：触发钮
> `library.exportButton` / 菜单项 `library.exportMenuItem.{m4a,wav,ogg}`。库页详情操作行
> 定案为"导出合并"方案A，"窄宽断两行"兜底废弃。）。
> v1.2（2026-10-17：§2 新增"库列表行"与"确认对话框（自绘）"组件行——自绘对话框按
> NSAlert 语义复刻（红字删除/取消默认聚焦 prominence），因 SwiftUI `.alert` 挂不了
> AX id；§1.3 窗口规格修订 1280×800 / 最小 1140×680）。
> v1.1（2026-10-16：新增 §2.1 页面骨架与布局规则、§2.2 交互状态与 `fill.hover` 令牌；
> 主按钮 disabled 由"透明度 45%"修订为系统灰化）。v1.0 定稿于 2026-10-14。
> 适用范围：**Beecord Studio（macOS）** 与 **手表固件 UI（LVGL）**。
> 本文是 UI 实现的唯一依据；实现与本文冲突时，先改文档再写代码。
> 关系：[`BRAND.md`](BRAND.md)（品牌：为什么长这样）→ **本文**（令牌+组件：长什么样）
> → [`ux-design.md`](ux-design.md) / [`ux-device.md`](ux-device.md) / [`ux-desktop-2.16.md`](ux-desktop-2.16.md)（流程：怎么用；桌面核心已确认，小组件草案未确认）。
> 图版：§7 三张 PNG（源文件 SVG 同目录）。
> 演进储备：[UI 与主题架构演进储备](UI_THEME_STRATEGY.md)（非现行规范；后续实施须独立评审）。

## 1. 设计令牌（Design Tokens）

### 1.1 色彩

Mac 端优先用系统语义色（自动适配深浅色）；下表"品牌令牌"只在规定的品牌点使用。

| 令牌 | Mac Light | Mac Dark | 手表（AMOLED） | 用途 |
|---|---|---|---|---|
| `brand.primary` | #F5A623（浅底上的文字用 #D9820B） | #F5A623 | #F5A623 | 品牌露出点；**手表主操作色** |
| `accent.system` | systemBlue | systemBlue | —（用 brand.primary） | **Mac 常规主操作**（HIG） |
| `state.recording` | systemRed | systemRed | #E5484D | Mac 使用系统动态红；手表录音态 / REC 使用固定红 |
| `state.sync` | systemBlue | systemBlue | #0A84FF | 连接 / 同步 |
| `state.success` | systemGreen | systemGreen | #30D158 | 校验通过 / 完成 |
| `state.warning` | systemOrange | systemOrange | #FF9F0A | 低电 / 告警 |
| `state.danger` | systemRed | systemRed | #E5484D | 删除 / 错误 |
| `surface.bg` | windowBackground | （系统） | **#000000（纯黑省电）** | 页面背景 |
| `surface.card` | #FFFFFF | #1C1C1E | #1C1C1E | 卡片 |
| `surface.card2` | #F5F5F7 | #2C2C2E | #2C2C2E | 次级填充 / 轨道 |
| `separator` | separatorColor（浅色参考 #E5E5EA） | separatorColor | — | 普通发丝分隔线，不承担按钮辨识 |
| `control.border` | 浅色参考 #C5C5CA | 深色参考 #515259 | — | 按钮／输入框专用描边，比 separator 深一档 |
| `control.background` | controlBackgroundColor | controlBackgroundColor | — | 原生次按钮与分段选中项底色 |
| `text.primary` | labelColor | labelColor | #ECECF1 | 正文 |
| `text.secondary` | secondaryLabel | secondaryLabel | #9A9AA2 | 辅助 |
| `text.tertiary` | tertiaryLabel | tertiaryLabel | #6E6E73 | 弱提示 |
| `scrim.overlay` | rgba(0,0,0,.35) | rgba(0,0,0,.45) | rgba(0,0,0,.66) | 浮层遮罩 |
| `fill.hover` | labelColor 5% | labelColor 5% | —（无 hover） | 自绘控件 hover 底（§2.2） |

对比度底线：正文文字与背景 ≥ 4.5:1（琥珀底上的文字一律用墨黑 #101014，不用白）。
Mac 端系统语义色（label/secondaryLabel/tertiaryLabel 系）按 **R10 平台基准豁免**处理。

### 1.2 字体

**Mac（SwiftUI 映射）**——一律用系统样式，不写死字体名：

| 级别 | SwiftUI | 参考值 | 用途 |
|---|---|---|---|
| 页面标题（页头） | `.system(size: 17, weight: .semibold)`（`FontToken.detailTitle`） | 17/600 | **所有 Mac 页面页头**，置于 h52 标题栏内（设备／录音库／控制台／用药） |
| 独立内容页 H1 | `.title2`（bold，`FontToken.pageTitle`） | 22/700 | 仅独立内容页 H1；Mac 端页面页头不使用 |
| 分组标题 | `.headline` | 13/600 | 卡片标题、表单分组 |
| 正文 | `.body` | 13/400 | 列表、说明 |
| 辅助 | `.callout` | 12/400 | 次级信息、表单注释 |
| 弱提示 | `.caption` | 11/400 | 表头、时间戳 |
| 等宽 | `.monospaced`（Menlo 12） | 12/400 | 控制台 hex、帧日志 |
| 数字 | `.monospacedDigit()` | 随级别 | 计时、进度、数值（禁止跳动变宽） |

**手表（LVGL）**：

| 级别 | 字体 / px / 字重 | 用途 |
|---|---|---|
| `display` | Montserrat 64 / 200（Light） | 表盘时间 |
| `timer` | Montserrat 56 / 200 | 录音计时 |
| `title` | 思源黑体 CN 15 / 600 | 页面标题 |
| `subtitle` | 思源黑体 CN 14 / 400 | 表盘日期、次按钮文字 |
| `bodyStrong` | 思源黑体 CN 13 / 600 | 卡片标题、告警标题 |
| `body` | 思源黑体 CN 13 / 400（英文数字走 Montserrat 13） | 列表、正文 |
| `callout` | 思源黑体 CN 12 / 400 | 状态栏、横幅、键值行、设置值、Toast |
| `caption` | 思源黑体 CN 11 / 400 | 列表副标题、页面弱提示 |
| `tiny` | 思源黑体 CN 10 / 400 | 状态小件标签、标记与弱装饰文本；禁用于正文、卡片标题与设置值 |

- 数字必须 tabular；项目使用的 Montserrat 源字体是比例数字，不得直接沿用各字形的原始 advance。
  num56/num64 经 lv_font_conv 生成后，统一 `0–9` 的 advance，并将各字形在固定位宽内居中；
  该后处理必须保留在字体生成脚本与 fontcheck 中，确保重新生成后表盘和计时仍不跳动。
  中文用 lv_font_conv 按项目词表生成子集；600 档沿用现有生成策略，以 Source Han Sans Bold 700
  代替；不得再用小一号 Regular 替代字重或字号。
- 行高：单倍行距 ×1.3；手表列表行内文字单行截断（…），不换行。

### 1.3 间距与圆角

- 间距刻度（4 的倍数）：`space.1=4 .2=8 .3=12 .4=16 .5=20 .6=24 .8=32`；组件内边距/间距只允许取这几个值。
- Mac：窗口默认 **1280×800**（最小 **1140×680**）；主区 padding 22×26；Source List 展开 216，可收起为 72 图标栏。
  尺寸缘由（2026-10-17 修订）：库页两栏布局的详情区承载走带/操作行与**转写·纪要长文本**——
  最小宽 1140 时详情区 ≈564pt（不截断 + 基本可读），理想宽 1280 时 ≈704pt 舒适阅读
  （13" MacBook 逻辑 1440×900 可容）；最小高 680 保播放器卡 + Tab 卡纵向同屏。
- 手表：安全区内缩 上 24 / 左右 20 / 下 26（底部留给页面指示点）；页面 padding 20/24/30。
  **四角圆角补偿**（M5.1 实机多轮实测）：r≈44 圆角弧 + 表壳边框对四角裁切远超理论值——
  贴顶行（状态栏）两端需在页面安全区之外再内缩 8（=28）。页面标题居中避让左上角裁切（§3，v1.9）。
- 圆角：`radius.sm=6`（Mac 控件）、`.md=10`（Mac 卡片 / 手表行）、`.lg=14`（手表卡片）、`.xl=20`（浮层卡片）、`.full`（圆形/胶囊）。

### 1.4 动效

| 令牌 | 时长 | 用途 |
|---|---|---|
| `motion.micro` | 100ms | 按压反馈、开关 |
| `motion.fast` | 150ms | toast 进出、hover |
| `motion.normal` | 250ms | 页面切换、浮层 |
| `motion.slow` | 400ms | 大区域过渡（尽量少用） |

- 缓动：默认 ease-out；手表页面横滑 200ms ease-out；REC 点 pulse 1200ms 循环（透明度 1→0.25）。
- **禁止**：手表端弹性过冲（overshoot spring）；任何 >400ms 的动画；Mac 端与系统不一致的自定义窗口动画。

### 1.5 图标

- Mac：业务与播放器图标使用 **SF Symbols**（weight regular；按钮 14、空态 40）；侧栏统一使用
  **Phosphor Regular SVG**：设备 `Watch`、录音库 `Waveform`、控制台 `Terminal`、设置 `GearSix`、
  折叠 `SidebarSimple`。折叠图标 22pt，其余侧栏图标 20pt，点击区仍为完整导航行或 28pt。
  SF Symbols 约定：下载 `arrow.down.circle`、播放 `play.fill`、暂停 `pause.fill`、删除 `trash`、
  刷新 `arrow.clockwise`、校验 `checkmark.seal.fill`、同步 `antenna.radiowaves.left.and.right`、
  导出 `square.and.arrow.up`。
- 手表：**2px 圆头线性图标**（LV_SYMBOL_* 优先，缺位用同风格位图）；尺寸 16/20/24 三档。
- 两端都不混用"填充+线性"两套风格；不用 emoji 当功能图标。

### 1.6 反馈

- 手表：**提示音 + 屏幕视觉**（无震动马达），提示音事件表见 `ux-device.md` §8；可全局关。
- Mac：视觉反馈为主（toast/状态徽标）；完成类操作可放系统提示音（`NSSound`），不新增自定义音效。

## 2. Mac 组件规范（Beecord Studio / SwiftUI）

| 组件 | 规格 | AX id 示例（见 §4） |
|---|---|---|
| 侧栏导航项 | h32，r6；active：accent 实底白字；hover：`fill.hover` 底（active 优先）。展开宽 216，可手动收起为 72pt 图标栏；收起后隐藏品牌文字、导航文字与连接状态文字，保留图标和设置齿轮，tooltip／键盘／AX 标签不变 | `sidebar.navItem.devices` / `.library` / `.console` |
| 侧栏脚标行 | 状态点 8 + 12px 状态文字（截断）+ 右侧设置齿轮（13px，次色，hover `fill.hover` 底 r6）；透明底 + 顶部发丝线；齿轮=打开标准 Settings 窗口 | `sidebar.deviceStatus`、`sidebar.settingsButton` |
| 主按钮 | h28，r7，accent 填充白字（`.borderedProminent`）；disabled 系统灰化（§2.2） | `device.downloadButton` |
| 次按钮 | h28，r7，`controlBorder` 0.5～1px 边框 + `controlBackground` 底；disabled 系统灰化。控件描边比普通 separator 深一档，禁止用近乎隐形的分隔线代替按钮边 | `device.refreshButton` |
| 危险按钮 | 红字；确认对话框内才允许红填充 | `library.deleteButton` / `device.deleteButton` |
| 小按钮 | h24，12px 字；仅辅助工具行使用，录音详情导出仍为 regular h28 | `console.typeFilter` |
| 下拉按钮（Menu） | 触发钮 = 次按钮样式 h28 + SF Symbol 导出图标与下拉箭头；菜单：13px 左对齐、行高 6px 10px、分隔线 1px 4px 边距；破坏性项红字置底（分隔线上）。**适用范围：仅纯 Button 菜单项**——菜单弹层内 Toggle 的 AX id 不透传（Button 可；TESTING.md §4 固化），多选/复合控件用内联展开面板 | 触发钮 `library.exportButton`；菜单项 `library.exportMenuItem.{m4a,wav,ogg}` |
| 内联展开多选面板 | 触发钮（工具行 small 级，标题带选中数"（N）▾"）→ 面板内联过滤行下方展开：网格 3 列、行距 2px、面板卡 s3 内边距；**完成钮内联过滤行**（触发钮旁——`Text+Spacer+尾部按钮` 标题行结构尾部钮在 CI 测试窗 AX 缺席，run 39102093567）；勾选态即 AX value | 触发钮 `console.typeFilter`；面板 `console.typeFilter.panel`；项 `console.typeFilter.item.{TYPE}`；完成 `console.typeFilter.done` |
| 工具行控件 | **辅助/过滤/发送类工具行统一 `.controlSize(.small)`**（h24 级）；文字 `toolRow`（12/400）；等宽输入用 `toolRowMono`；间距 s2；主操作类按钮（发送/确认）允许 `.borderedProminent` 提级但**尺寸仍 small**。**例外（不算工具行，保持 regular 默认）**：内容主操作（设备页【下载所选】【删除手表文件】、走带播放钮、空态卡主按钮、设置行控件） | 过滤行/操作行/发送行（`console.*`、`library.exportButton.*`、`device.selectAllCheckbox` / `device.selectVerifiedButton` 等） |
| 开关 / 复选 | 系统控件，不改样式 | `settings.autoSyncToggle`、`device.selectAllCheckbox` |
| 卡片 | r10，1px 边框，padding 16，卡间距 16 | — |
| 文件表行 | h28；选中 accent 6% 底；状态右对齐。删除方案落地后，勾选表示通用行选择，下载中行不可选，其他状态均可选 | `device.fileTable.row.{fileName}` |
| 设备批量操作行 | 两行：选择／同步、选择摘要／动作；摘要显示已选条数与逻辑大小。下载与删除分别按可用项计数，同步中禁用删除 | `device.selectAllCheckbox` / `device.selectVerifiedButton` / `device.selectionSummary` / `device.deleteButton` |
| 状态徽标 | 12px 文字：未下载 secondary（R10） / 下载中 accent / ✓已校验 success / 失败 danger | `device.fileTable.row.{fileName}.status` |
| 进度条 | 页面级文字/进度条使用 h6，r3，轨道 card2，填充 accent；窄列内联进度使用 `DSInlineProgress`（h4 胶囊轨道，AXValue 0–1，文字 11 monospacedDigit） | `device.downloadProgress` / `device.deleteProgress` / `library.deleteProgress`（共享 `DSInlineProgress`） |
| 设备删除结果 | 卡内结果条：标题 13/600 + 说明 12 secondary；部分完成为 warning 浅色底，全部成功为 success 浅色底；剩余项重试为右侧 small 次按钮 | `device.deleteResult` / `device.deleteRetryButton` |
| 标签页 | **原生分段样式**：h32，灰底 r6，选项 104×28；active 为 controlBackground 白底 + 主文字 + 轻阴影，非 active 为 secondary；不使用整宽下划线 | `library.detailTabs` |
| 播放器 | v1.21 起无卡片容器：单层主波形 h96 + 走带 h44 + 2pt 全程进度轨道；固定 20ms/柱，默认 6 秒居中视口；固定 **-60～0 dBFS** 映射 min/max 幅值，近静音最小高度 3%，不逐文件归一化；已播 accent、未播 88% accent；倍速 1/1.5/2；±15s SF Symbols | `library.player.playButton`、`.progressSlider` |
| Toast | 底部居中胶囊，12px，2s（错误 3s） | `common.toast` |
| 空态 | 图标 40 + 标题 15/600 + 说明 13 + 主按钮 | `{page}.emptyState` |
| 设置行 | 左标签右控件，行距 12 | `settings.aiProviderPicker` 等 |
| App 更新设置与提示 | 关于组复用设置行；等待与错误提示复用 NSAlert 语义并列出可操作恢复路径；检查、版本说明、下载与安装优先使用 Sparkle 原生窗口 | `settings.about.checkAppUpdatesButton`、`app.update.waiting` 等 |
| 控制台行 | Menlo 12；方向符号 →（上行）←（下行）；行点击展开 hex | `console.logTable` |
| 权限面罩 | 全局面罩：图标 40 + 标题 15/600 + 说明 13 + 主按钮（跳系统设置）+ 次按钮（重试） | `common.permissionOverlay`（蓝牙实例 `device.bluetoothOverlay`） |
| 库列表行 | 列表列宽 280；行 h60、r6、padding 10×12；标题 13/600 单行截断；meta 11 secondary。未选中透明底 + 发丝行分隔，无卡片描边；选中 accent 实底白字；hover `fill.hover`。就绪时只显示转写状态，已转写为绿色小图标 + secondary 文字；转码未就绪保留文字状态 | `library.recordingTable.row.{id}` / `.title` / `.meta` / `.transcodeBadge` / `.transcribeBadge` |
| 录音库多选工具行 | 常态次工具行右侧【选择】h24 small；进入多选后替换为双行：第一行“已选 N 条”＋全选／取消全选＋清除＋完成（h24）；第二行提示“删除后无法恢复”＋危险【删除（N）】；删除中禁用并在下方显示进度条（`DSInlineProgress`，当前标题与 x/N）。仅影响中列列表工具区，不挤压右列详情 | `library.selectModeButton` / `library.selectionSummary` / `library.selectAllButton` / `library.clearSelectionButton` / `library.selectDoneButton` / `library.deleteSelectedButton` / `library.deleteProgress` |
| 录音库多选行 | 仅多选模式显示左侧原生 checkbox（共享组件 `DSSelectableRow`）；行点击与 checkbox 均切换勾选、不改变详情；已勾选 accent 浅底（`selectionSoft`），当前详情保持 accent 实底；当前详情同时被勾选时复选框须保持可辨的蓝勾白底，删除中禁用。checkbox 标签“选择 <title>” | `library.recordingTable.row.{id}` / `.checkbox` |
| 录音库批量删除结果条 | 仅部分失败时内联于列表列顶部：使用共享组件 `DSResultBanner` 的 compact 样式（标题 12/600 `toolRowStrong`＋失败录音标题说明 11 secondary＋small 次按钮【重试失败项】）；warning 浅底；全部成功不显示结果条，退出多选并用 toast 汇总 | `library.deleteResult` / `library.deleteRetryButton` |
| 录音库批量删除确认框 | 复用自绘 NSAlert 语义与共享组件 `DSConfirmDialog`（w380）：标题“从录音库删除 N 条录音？”；说明数量、不可恢复且仅影响本机录音库、不删除设备文件；取消默认聚焦；与单条删除及设备删除 AX id 独立 | `library.batchDeleteDialog` / `library.batchDeleteConfirmButton` / `library.batchDeleteCancelButton` |
| 确认对话框（自绘） | NSAlert 语义：图标? 无；标题 14/600；描述 12 secondary；按钮右对齐——破坏性动词红字（"删除"）+ **取消默认聚焦**（accent 3px 聚焦环）；遮罩 rgba(0,0,0,.16) | `common.confirmDialog`（按钮 `library.deleteConfirmButton` / `library.deleteCancelButton`） |
| 设备删除确认框 | 复用自绘 NSAlert 语义，w420；标题明确“从手表删除 N 条录音？”，三列汇总已校验／未校验数与预计释放空间；含未校验项用 warning 文案，取消默认聚焦。与录音库删除状态、AX id 均独立 | `device.deleteDialog` / `device.deleteConfirmButton` / `device.deleteCancelButton` |

### 2.1 页面骨架与布局规则（Mac / SwiftUI）

**页面骨架**（主区所有页面统一，自上而下）：

1. 页头（**固定在滚动区之外**）：h52 标题栏（`Layout.libraryTitleBarHeight`，标题用 `detailTitle` 17/600，
   `.padding(.horizontal, Space.s5)`，右侧可放状态点）＋ 窗口 52pt 贯通横线下方的副标题块
   （`control` 12 / `caption` 11，`.padding(.horizontal, Space.s5)` + `.padding(.vertical, Space.s3)`）；
   内容区 padding 取 `Space.s5` / `Space.s4`；
2. 内容区：**顶对齐**卡片流（`cardStyle()`，卡间距 16）；
3. 底部条：可选（如设备页整体进度条）。

**对齐规则**：

- 主内容一律**顶对齐**；**垂直+水平双居中仅限"满屏状态"**：扫描中、权限面罩。
- 空态卡片：顶对齐贴页头（卡片不随窗口纵向拉伸，下方留白），min-height 400
  （`Layout.emptyCardMinHeight`），卡内"图标+标题+说明+主按钮"聚簇居中。
- Web 原型默认文档流自顶向下，SwiftUI 容器默认居中——从原型落地时对齐方式必须**显式声明**，
  依赖默认值必然跑偏。

**SwiftUI 落地陷阱**（2026-10-16 设备页三个布局 bug 实录，均发生在 AX 全绿的代码上）：

1. 复用组件内部**禁止** `.frame(maxWidth/maxHeight: .infinity)` 贪婪扩张——组件一旦与兄弟
   视图组合，内部贪婪框架会吃掉全部剩余空间（空态按钮被挤到底部的根因）。**扩张归调用点**。
2. `VStack(alignment: .leading)` 只对齐子视图，不决定容器自身在父级中的位置；容器要靠
   `.frame(maxWidth: .infinity, alignment: .leading)` 或 Spacer 定位（页头被居中的根因）。
3. 单卡片放入带 `maxHeight: .infinity` 的容器时默认垂直居中，需 `Spacer(minLength: 0)`
   顶对齐（卡片悬空、距页头过远的根因）。

### 2.2 交互状态（Mac）

原则：**原生控件的交互状态委托 macOS 系统行为**——开关 / 复选 / 分段 / 菜单自带按压反馈、禁用灰化与 focus ring。DS 按钮为保证 24/28/32pt 精确高度使用自绘视觉样式，由组件补齐 hover、pressed 与 disabled；其他自绘控件也必须按下表自补 hover。

| 组件 | hover | pressed | disabled | focus |
|---|---|---|---|---|
| DS 主/次/危险/小按钮 | primary 92% 底；secondary/destructive `fill.hover` 底；ghost `fill.hover` 底 | primary 82% 底 | 45% 透明度 | Button 键盘焦点 |
| 侧栏导航项（自绘） | `fill.hover` 底（active 优先，互斥） | 不规定 | — | 系统 focus ring |
| 脚标设置齿轮（自绘） | `fill.hover` 底 r6 | 不规定 | — | 系统 focus ring |

- `fill.hover` = labelColor 5%（深浅色自适应，§1.1）；hover 瞬时生效，不加动画。
- web 原型按钮的具体 hover 色值（#f2f2f5、primary hover #0060d6）不在 Mac 端复刻；DS 按钮与自绘控件统一使用本规范的语义色和透明度令牌。

### 2.3 Mac DS 功能组件（v1.17）

页面不得直接写按钮、字段、徽章、行、面板、Tab、走带和转写列表的几何／颜色／状态；统一使用下列组件。组件只负责视觉与交互，不持有业务状态。同一行的按钮、菜单、复选、滑块与输入框必须使用同一高度令牌（工具行 24、常规 28、表单 32），不得依赖系统控件默认高度。页面只使用语义／组件令牌；原始色值不得散落，普通分隔线与控件描边分别取 `separator` 和 `controlBorder`。

| 组件 | 规格 | 替代范围 |
|---|---|---|
| `DSButton` | primary/secondary/ghost/destructive；small h24、regular h28、form h32；圆角 7；禁用系统灰化 | 页面原生按钮 |
| `DSMenuButton` / `DSIconButton` | 与同级 DSButton 共用高度、底色、描边和状态（`DSIconButton` 支持 regular h28／small h24）；菜单触发器弹原生 NSMenu | 导出、Finder、删除、刷新等详情/工具行操作 |
| `DSToolTextField` / `DSSegmentedControl` | 工具行输入 h24（12px 字、自绘圆角描边）；工具行分段外框 h24（选项 h20 + 2px 内边距）——原生输入框/分段在 small 档实际只有 20–22px，不得靠 frame 硬拉 | 过滤行、发送行（`console.filterField`、`console.hexField`、`console.directionFilter`） |
| `DSDateField` | 表单日期/时间字段 h32（`NSDatePicker` 无边框 + 自绘 controlBackground/controlBorder 外框）；原生 DatePicker 字段实际只画 24px | 录制时间编辑、用药计划时间、历史日期导航 |
| `DSProgressSlider` | 原生 Slider；macOS 26 隐藏圆钮，旧系统保留原生外观；真实 AXSlider + 连续 AXValue | 全程播放进度 |
| `DSFieldRow` | 标签列 92，控件列最大 360，字段 h32；帮助／错误文本 11，间距 4 | 设置与时间编辑字段 |
| `DSBadge` | neutral/accent/success/warning/danger；10px，r5，padding 7×2，语义色 12% 底；不用于录音库已转写状态的大面积绿底 | 设备列表与状态徽标 |
| `DSHoverRow` | h60，r6，padding 10×12；hover 5% 底；selected accent 实底白字，无描边和阴影 | 录音列表行 |
| `DSPanel` | r12，1px separator，surface.card，padding 16；不叠加阴影；录音详情正文／播放器不再使用 | 设备与设置卡片 |
| `DSTabs` | h32 灰底分段，选项 104×28；active 白底主文字 + 轻阴影，非 active secondary | 详情 Tab |
| `DSTransport` | 播放／±15s／倍速／2pt 进度／时间；播放钮 44 圆形，其余常规 h28，时间 tabular | 播放器走带 |
| `DSTranscriptList` | 正文最大宽 920，时间列 48，行距 10；时间与正文首行基线对齐；懒加载；由页面提供一个滚动容器 | 转写分段列表 |

**录音详情布局**：标题 17/600 与操作共用 h52 顶栏；播放器无卡片容器；Tab 为左对齐分段控件；正文区为唯一纵向滚动区。来源／大小／格式收进次级信息区，时间说明默认折叠，仅未知时间或手动修正时展开。页面高度优先保证“标题 → 播放器 → Tab → 正文”同屏，元数据不得把正文推到首屏之外。

### 2.4 连续流动波形（2026-12-01 已评审定案）

播放器保留 10ms min/max 基线与多级金字塔缓存；录音加载时一次性生成固定 **20ms/柱** 的细节数组和 720 列静态总览。主波形不得按播放视口或宽度重新分桶，逐帧只更新柱子、刻度和播放头的屏幕坐标。

- 主波形固定 20ms 绝对时间网格；切换 28 秒、5 分钟、2 小时录音，柱时长不变。默认细节窗 6 秒，播放头位于 50%；起止边界内容不足时允许播放头离开中心。
- 主波形与绝对时间刻度共用同一连续显示时钟；播放中以 60Hz `TimelineView` 插值，10Hz 音频进度按同一居中规则校正 `WaveformViewport`，不触发峰值重算。
- 缩放范围为 3～10 秒，只改变像素／秒；波形柱、刻度、播放头、点击与拖动统一使用 `fraction(for:)`／`normalizedTime(for:)` 换算，不再各自维护窗口公式。刻度按可见跨度和可用宽度选择 1／2／5 序列间隔，短录音使用小数秒，避免重叠或重复文字。滚轮监听不得拦截点击／拖动命中。
- 加载期仍保留静态总览数据供算法与缓存兼容；界面不恢复独立总览。局部视窗右上角显示 `当前范围／总时长`（如 `0:00–0:06 / 1:35`），播放与 ±15s 跳转后同步更新，不额外占用垂直高度。
- 色彩沿用设计系统：已播 accent、未播 88% accent、播放头 accent。v1.21 主区 h96、时间尺区域 h18，不画背景框和刻度竖线；细柱使用固定柱时长对应的横向步距，上下保留波形留白。
- 金字塔缓存 `waveform-pyramid-v1.bin` 与录音同目录，来源变更或损坏时重建；解码与加载期聚合离主线程，播放进度刷新不触发全量重算。
- 2 小时音频 Release 冷构建目标 <10s，热缓存 <100ms，缓存 <16MiB。

现行交互已并入 `prototype/index.html?state=library-detail-compact` 的可播放主波形；独立旧波形场景已删除，不再保留失效入口。

### 2.5 录音库 macOS 原生布局（v1.22 已定案）

> 布局以用户提供的《Beecord Studio macOS 重设计（标题置顶）》为准；名称、数量、时长与波形均为示例，不得硬编码。常态原型与生产 UI 同步更新；旧操作方案与旧波形页面已删除。

**目标**：转写与 AI 纪要是详情页主体。主区使用白色平铺分栏和发丝分隔线表达结构，不再把列表行、播放器、正文与元数据重复包成描边卡片。

- **标题置顶**：沿用系统窗口交通灯与侧栏，不绘制假交通灯。录音库使用隐藏标题栏的原生窗口，内容忽略顶部 container 安全区并显式保留原生窗口按钮；隐藏标题栏后仍向 AX 暴露“Beecord Studio”窗口标题。折叠按钮始终留在侧栏品牌头并与 Logo 同行，不再移到录音列表。中列 h52 顶栏以 17pt Semibold 左对齐显示“录音库”，右列同高顶栏放可编辑录音标题及操作。两栏标题各自从顶部开始，以底部分隔线衔接内容；窗口不显示重复的应用详情标题。
- **左右独立列**：左列固定 280pt，顶栏下方 h40 次工具行显示“N 条录音”、排序规则与右侧【选择】入口；列表独占剩余高度。右列从顶部开始，竖向只保留一条列分隔线，主区无额外外边距和灰色标题底。
- **多选工具区（v1.33 已实现）**：进入多选后，中列次工具行替换为双行工具区（约 h64）：第一行已选计数、全选／取消全选、清除、完成；第二行“删除后无法恢复”与危险【删除（N）】。删除中禁用工具区与行复选框，并在工具行下方显示进度条；部分失败结果条内联在列表顶部。多选只改变中列列表区域，右列详情与顶栏几何保持不变；行左侧 checkbox 仅多选模式出现，当前详情与勾选状态用实底／浅底区分。
- **平铺列表**：行高 60，标题 13/600、meta 11 secondary；未选中行无卡片底色和描边，以发丝线分隔。选中行使用 accent 实底白字、r6；hover 使用 `fill.hover`。就绪行只显示转写状态，已转写用绿色小图标 + secondary 文字，不用大面积绿色底；转码未就绪时保留对应文字状态。
- **详情层级**：标题与操作共用 h52 顶栏；标题下方显示一条真实录制时间、时长与来源摘要。导出为带 `square.and.arrow.up` 的 secondary 下拉，Finder 为同级 secondary，删除为红色 trash 图标按钮。三者统一 h28、`controlBackground` 与 1pt `controlBorder`。`DSMenuButton` 直接复用 `DSButton` 触发器，并通过 `NSView` 锚点弹出原生 `NSMenu`；不再给 SwiftUI Menu 外层或 borderless label 补贴背景与描边。
- **轻量播放器**：不使用卡片背景或描边。单层主波形 h96，无底色、无外框、无刻度竖线；只保留时间文字、细播放头与真实波形。走带使用 ±15s SF Symbols、44pt 圆形主播放钮、倍速与右侧等宽时间；全程进度为 2pt 发丝轨道并保留拖动与 AXValue。播放、跳转、缩放和倍速逻辑不变。
- **正文优先**：Tab 改为左对齐 h32 分段控件，不再使用整宽下划线。转写／纪要是唯一正文滚动区，无卡片边框；空态以波形图标、标题、说明和操作聚簇居中。次级录音信息无独立卡片，使用顶部分隔线，短内容时落在正文底部，长内容时随正文滚动。
- **原生色彩**：主区 `windowBackground`/白色，侧栏使用系统 sidebar material；文字使用 label/secondaryLabel/tertiaryLabel，分隔线使用 separatorColor，常规操作使用系统 Accent Color。危险操作仅使用系统红；状态文字仍用 secondary，成功图标使用语义绿。深浅色均由语义色适配，不新增平行主题。
- **Source List 折叠与品牌头**：开关在展开 216pt 与收起 **72pt** 之间切换，单一按钮实例始终位于侧栏并与 Logo 同行，不再进入录音列表。原 52pt 顶栏内部使用 22pt 系统红绿灯安全区＋28pt 品牌行＋2pt 底间距，品牌行光学中心由 34pt 调整为 36pt，贯通横线位置不变。展开时 Logo 20pt、应用名 13pt Semibold、按钮 28×28pt，右边距 16pt；收起时隐藏应用名，Logo 20pt＋8pt 间距＋按钮 28pt 在 72pt 内居中。列表标题不再为按钮预留 52pt。侧栏折叠、设备、录音库、控制台和设置分别使用 Phosphor `SidebarSimple`／`Watch`／`Waveform`／`Terminal`／`GearSix` 的 Regular SVG，统一 256 ViewBox 和模板色，折叠图标 22pt，其余功能图标 20pt（1× 下同 px）；点击区域不变，选中只改变背景与前景色。品牌 Logo 与系统红绿灯不替换。按钮保留 tooltip、中文 AX 名称与 ⌃⌘S，不绘制自定义蓝色焦点框；折叠不得重建页面、播放器、转写或同步状态。原型可用 `&nav=closed` 复现。
- **分隔线几何**：三栏顶栏统一 h52，左／中／右底边 `maxY` 必须相同；侧栏右缘、列表左缘与中栏顶栏左缘共用同一 x，列表右缘、详情左缘与右栏顶栏左缘共用同一 x。竖线跨顶栏与正文交界不得断线、双线或错位。详情播放器与元数据的横向分隔线统一左右 20pt 内缩。展开与 72pt 收起均需自动几何断言 + 读图。
- **验收**：以浅色 1280×800 和 1140×680 实拍对照参考图，检查标题栏、分栏、行选中、按钮、分段控件、正文高度及元数据；深色只检查语义色回归。AX 全绿不能替代截图验收。

**v1.27 实现实拍（隔离样本库）**：

![展开侧栏的实际实现](images/studio-sidebar-expanded.png)
![折叠侧栏的实际实现](images/studio-sidebar-collapsed.png)

### 2.6 文案分层：用户可见 vs 开发/评审（v1.35 新增）

产品界面（Studio 与设备端）**只使用用户语言**；协议、存储、序列化与内部结构术语一律不得出现在
用户可见文案中。开发/评审信息只放在原型"评审备注"区或设计/协议文档。

| 内部术语 | 用户可见文案 |
|---|---|
| 字节上限（时段 24 / 名称 32 / 剂量 16 / 计划 3600） | 不显示"字节"；计数仅 `n / 上限`；超限提示"过长，请缩短" |
| 序列化 / 规范 JSON / `\uXXXX` | 不出现；超限统一"内容过长，无法保存" |
| `seq` / ACK / `storeEpoch` / `dropped` / `oldestSeq` | 不出现；用"待同步／已同步／记录被重置／存储不足未能同步" |
| 落盘 / 未落盘 | "待保存／已保存"；录音期"暂存，停止后自动保存" |
| 聚合表 / "日期→时段组→药品行" | 不出现；用"按天查看每种药的记录" |
| 时间可疑 / 检测到跳变 | "时间异常" |
| 跨午夜 / 归属 | "跨天 / 属于" |
| `INFO.med.supported` / `MED_*` / 错误码 4500 等 | 不出现；用"设备不支持／保存失败" |

- 错误文案必须给可操作下一步（"请缩短标红内容后再保存""请检查设备后重试"），不暴露错误码。
- 评审原型的产品页脚/侧栏只放用户文案；门控、脱敏、字节 enforcement、协议纪律等移入"评审备注（不会出现在产品界面）"。

### 2.7 同行控件高度对齐（v1.35 新增）

- 同一工具条/行内的按钮、输入框、分段控件**必须同高**；禁止 24px 按钮与 32px 原生输入混排。
- 工具行默认 small **h24**；**含原生日期/时间输入或分段控件的导航条统一 h32**（与原生控件对齐），
  作为 h24 的显式例外（例：历史日期导航条的前一天/后一天/今天/日期输入/分段控件均 h32）。
- 分段控件外框 h32（选项 h28 + 2px 内边距），与同条 h32 按钮/输入对齐。
- 落地 SwiftUI 用 `.controlSize` + 固定 frame 高度保证；web 原型用统一 `height`，不得仅靠 `min-height`。

## 3. 手表组件规范（固件 / LVGL 9.6）

屏幕模型：410×502，圆角 r≈44；层级（z）：页面 0 < 指示点 5 < 熄屏层 60 < 确认 70 < 告警 75 < 关机层 80 < toast 90。

| 组件 | 规格 | 备注 |
|---|---|---|
| 状态栏 | h28，12px；BLE 点 8px（空心/实心）；电池壳 20×10 | 录音红/低电橙按令牌 |
| 大时间 | display 64/200，tabular；**HH:MM:SS 统一显示**（如"14:05:42"），时、分、秒及两个冒号同字号、同颜色、同基线；日期取 subtitle 14；**未对时/RTC 无效显 "--:--:--"**，日期显"未对时"，不伪造时间 | 表盘主页 |
| 页面标题 | title 15/600，text.secondary，**水平居中**于页面安全区内，下留白 10；录音列表标题带实时条数 | 录音列表/同步/设置/关于等各页 H1 |
| 状态小件 | 3 等分卡片，r14；标签 10 + 值 16/600 | 存储/待同步/最近录音 |
| 录音中横幅 | h36，r12，红边 1px + 深红底，callout 12 | 点击进入录音页 |
| 页面指示点 | 6px 圆点 gap 6；当前=text.primary | 仅 3 个主页面 |
| 主按钮 | h56~64，r14 或圆形；琥珀底墨黑字 | 录音页/播放页主操作 |
| 按住确认 | 进度填充从左至右 **800ms** 完成才触发；文案"按住 XX" | 停止录音等高危操作 |
| 列表行 | h56，r12，padding 10×12；标题 13/500 + 副标题 11 组成整体垂直居中，行间距 4；右侧已同步 ✓ 用 success；行间距 8 | 禁止标题/副标题分别贴卡片上下边 |
| 列表滚动区 | 标题下方独立垂直滚动，单行截断；空态/存储错误/刷新中使用真实状态文案；保留 tileview 横向换页 | 不让 UI 任务扫卡，只渲染已发布快照 |
| 卡片 | r14，`surface.card`，padding 14，卡间距 10，按内容取高并顶对齐；标题 bodyStrong 13/600、下留白 8；空闲时隐藏进度区，不保留空白 | 同步页等 |
| 卡片键值行 | 左标签右值，callout 12；标签 text.secondary、值 text.primary；上下 padding 3，长值右侧截断 | BLE 状态、文件同步、对时状态 |
| 设置行 | h48，r12；左 13 / 右 12 secondary + ›；无可验证应用路径的项不显示为可点击 | 点击循环取值，保存失败须明确反馈 |
| 进度条 | h4~6，r2~3；填充 brand 或 sync | 下载/同步 |
| 电平条 | 24 根，w6，r3，高 6%~100%，录音红 | 录音页 |
| Toast | 顶部居中胶囊，12px，1.6s；有提示音时前缀 ♪ | — |
| 确认浮层 | 中央卡片 w240，r16，padding 18；双按钮（取消 / 警告） | 删除等 |
| 告警浮层 | 中央卡片 w240 r16 padding 18；danger 图标 28 + 标题 13/600 + 说明 12（text.secondary）；**单按钮**"知道了" h36 r10 card2 底 | z75；系统级告警（录音中写满 / SD 异常 / 存储错误） |
| 确认浮层·格式化场景 | 复用确认浮层：danger 图标 28、标题"无法识别存储卡"、说明"格式化为 FAT32？卡上全部数据将被清除"、双钮 取消 / 格式化（红填充） | z70；启动挂载失败弹；**必须显式确认，禁止自动格式化** |
| 关机警告层 | 全屏纯黑底 + 居中"即将关机…" 13/600 + 剩余秒数（timer 级数字 tabular）；不可交互不可取消（AXP2101 硬件断电行为） | z80；PWR 长按 ~4.5s 触发，~6s 硬件断电 |
| 熄屏层 | 纯黑 #000000 无内容（AMOLED 像素全灭）；**触控关闭**；进入=熄屏定时（10/30/60s/关，设置项）或 PWR 单击；退出=功能键 / PWR 单击（抬腕亮屏 P1）；录音中熄屏录音不中断 | z60；低于确认/告警/关机层——高优先级层可穿透点亮 |
| 标记点列表 | 电平条下方 brand.primary 10px 文字「◆ mm:ss」，gap 6 换行居中，按打点先后排列不合并；无标记时保留一行占位 | 录音页；功能键长按 1.5s 或触屏「标记」打点 |
| 状态图标 | 电池 <15% 橙、充电加闪电；BLE 空心/实心；无 SD 卡红条 | — |

触控目标：可点区域 **≥48×48px**；主操作 ≥64px。无 hover 态；按压态=缩放 0.95 或加深 10%。

## 3A. 2.16 桌面组件规范（核心已确认，小组件草案未确认）

> 本节核心规范已经用户评审，可作为 2.16 核心 LVGL 实现基线；W1 用药提醒已实现（见本节末与 ux-desktop §4.6），其余小组件草案未确认、不显示。
> 完整流程、实体键验证门槛与场景入口见 [`ux-desktop-2.16.md`](ux-desktop-2.16.md) 和
> [`prototype/desktop-2.16.html`](prototype/desktop-2.16.html)。2.16 是桌面录音终端，不继承手表的表盘、隐藏横滑、抬腕或佩戴语义。

屏幕模型：480×480，纯黑背景；页面内容安全区初值上 20／左右 24／下 20，固定导航独立距左右 16、距底 12。
上述尺寸均为原型基线，外壳圆角和实际裁切待到货复核。

| 组件 | 候选规格 | 备注 |
|---|---|---|
| 状态栏 | h28，12px；BLE 点 7px，电池 21×11 | 未对时、无卡和低电必须有文字，不只换颜色 |
| 桌面大时间 | Montserrat 56/200，HH:MM:SS，等宽数字 | 未对时显示 `--:--:--`，不伪造时间 |
| 固定底部导航 | h64，五项等宽；20px 图标＋11px 中文；当前项琥珀 | 桌面／录音／小组件／同步／设置；不依赖横滑；小组件页当前只承载 W1 用药卡 |
| 小组件卡片 | W1 用药通栏卡已实现；两列网格与其余卡片仍为草案 | 两列网格、电源诊断与水平仪卡片**未确认、不显示**；仅存档，不作为实现依据 |
| 页面标题 | 15/600，标题区 h48 | 列表／同步／设置；返回目标同样至少 48px 高 |
| 主页录音主按钮 | h68，r16，琥珀底墨黑字 | 录音中改为红边状态卡，显示计时并提供返回录音页入口 |
| 录音计时 | Montserrat 56/200；REC 红点；格式摘要 11px | 暂停时停计时、电平归零并取消闪烁 |
| 录音操作 | 三枚等高等宽按钮，h64；暂停／标记／停止 | 触屏停止弹确认；候选实体键单击直接停止 |
| 文件行 | h64，r12；文件名 13＋元信息 12；同步状态独立列 | 长文件名单行省略；纵向复用滚动；首版无播放／删除 |
| 同步状态卡 | r14，padding 12～14；主按钮 h48 | 保留按需 60s、同步禁关和等待 DL_END 语义 |
| 设置行 | h48，r11；左 13／右 12 secondary | 桌面默认熄屏 30s；包含手动格式化存储卡入口，超出一屏纵向滚动 |
| 确认／告警浮层 | 居中卡片，r20，padding 22；按钮 h48 | 格式化显式确认；执行期显示不确定进度；失败可重试 |
| 电平历史带 | 28 根，w7，r4，录音红 | 真实 RMS 历史，不绘制伪频谱 |
| Toast | 顶部居中胶囊，12px | 重要状态须配合文字页面，不仅靠瞬时 Toast |

触控目标：所有可点区域 **≥48×48px**；同排按钮必须等高等宽。间距沿用 4px 刻度，卡片不加阴影、发光或渐变。
用药提醒（W1 草案）补充：卡片三选、逐项 mini 按钮、回改/查看 link、返回、今日列表行统一 **≥48 高**且同排等宽；
说明文字 caption 11、按钮文字 12、卡内标题 13/600、页级 15/600；按压态缩放 .96；文案遵循 §2.6 分层。
实现后逐页对照 480×480 原型截图，同时保留 2.06 同场景截图检查共享样式回退。

## 3B. 2.16 外观主题（P0 已确认，P1／P2／P3 已实现并完成实机功能验证）

> 暖瓷／石墨、暖瓷默认和 64px 大时间已于 2026-12-20 获用户确认。P2 已把双主题覆盖到全部页面、动态内容与浮层；
> P3 已落地正式外观设置入口、即点即应用与 NVS 持久化，并完成 2.16 实机外观页／点击换肤／重启恢复验证；
> `classic` 只用于开发对照，不计为第三套正式主题；黑曜省电方向待功耗实测后另行评审。
> AMOLED 功耗与长期稳定性仍未验收。原型：[`prototype/desktop-2.16.html`](prototype/desktop-2.16.html)。

### 3B.1 共同原则

- 两套主题共用信息架构、字号、布局、图标、动效与最小触控区域；主题只替换语义色和表面表达。
- 录音红、同步蓝、成功绿、警告橙的产品含义不变，具体色值按最终合成背景分别校准。
- 操作填充色、操作前景色、状态文字色、状态底色分别定义，禁止只做背景明暗反转。
- 熄屏层始终为纯黑；主题切换不改变录音、连接、导航、滚动位置和未保存编辑。
- 首版手动选择，不引入自动昼夜切换、主题下载、用户配色编辑器或全屏位图皮肤。

### 3B.2 候选语义色

| 语义角色 | 暖瓷 `porcelain` | 石墨 `graphite` | 用途 |
|---|---|---|---|
| `surface.bg` | `#F7F7F8` | `#141416` | 页面背景 |
| `surface.card` | `#FFFFFF` | `#242427` | 卡片、列表行、浮层 |
| `surface.card2` | `#ECECEF` | `#323237` | 次按钮、轨道、禁用填充 |
| `text.primary` | `#101014` | `#F7F7F8` | 正文与标题 |
| `text.secondary` | `#5D5D64` | `#B8B8C0` | 辅助与元信息 |
| `action.fill` | `#F5A623` | `#F5A623` | 主操作填充 |
| `action.onFill` | `#101014` | `#101014` | 主操作上的文字与图标 |
| `accent.text` | `#8A5200` | `#F5A623` | 返回、当前导航、品牌强调 |
| `state.recording` | `#C9343C` | `#FF6B72` | 录音文字、描边与电平 |
| `state.danger.action` | `#C9343C` | `#D93642` | 危险操作实底；文字为白色 |
| `state.sync.text` | `#0066CC` | `#57A5FF` | 同步小字、图标与进度 |
| `state.sync.action` | `#0066CC` | `#0066CC` | 同步主按钮实底；文字为白色 |
| `state.success` | `#166B46` | `#30D158` | 成功文字与状态图标 |
| `state.warning` | `#A85000` | `#FF9F0A` | 低电与警告 |
| `separator` | `#DDDDE2` | `#3A3A40` | 卡片描边与分隔线 |
| `recording.bg` | `#FBE4E3` | `#3B1D22` | 录音中／危险浅底 |
| `recording.text` | `#A92D35` | `#FFB3B6` | 录音中／危险浅底文字 |
| `notice.bg` | `#FFF0D4` | `#382D17` | 琥珀提示底 |
| `notice.text` | `#7A4A00` | `#FFD48A` | 琥珀提示文字 |
| `success.bg` | `#DCF2E5` | `#1B3322` | 成功状态浅底 |
| `info.bg` | `#DEEBFA` | `#162A44` | 信息状态浅底 |
| `info.text` | `#005BB5` | `#7AB8FF` | 信息状态文字 |
| `nav.bg` | `#FFFFFF` | `#1D1D21` | 固定底部导航 |
| `nav.active` | `#FBE9C8` | `#3A2D16` | 当前导航项底色 |
| `control.border` | `#C5C5CA` | `#55555D` | 输入与次按钮描边 |
| `scrim.overlay` | `rgba(16,16,20,.38)` | `rgba(0,0,0,.66)` | 浮层遮罩 |
| `toast.bg` | `rgba(255,255,255,.97)` | `rgba(50,50,54,.97)` | Toast 表面 |

已检查的文字／背景组合均达到 4.5:1；同步文字色与同步按钮填充色分离，石墨同步小字不再直接沿用
`#0A84FF`。后续 RGB565 实机渲染仍须复核实际观感与边界值。

### 3B.3 桌面字体与密度候选

| 角色 | 候选规格 | 用途 |
|---|---|---|
| `display` | Montserrat 64/200（已确认）；72 仅留后续大字体评估 | 主页大时间，等宽数字 |
| `timer` | Montserrat 64/200 | 录音计时，等宽数字 |
| `title` | 思源黑体 CN 18/600 | 页面标题、浮层标题 |
| `body` | 思源黑体 CN 16/400 | 文件名、设置项、正文、主页日期 |
| `bodyStrong` | 思源黑体 CN 16/600 | 卡片标题、主要状态 |
| `subtitle` | 思源黑体 CN 14/400 | 次级说明、表单值 |
| `caption` | 思源黑体 CN 13/400 | 元信息、辅助说明、状态栏 |
| `tiny` | 思源黑体 CN 12/400 | 仅非关键说明，不用于主要操作或药品信息 |
| `button` | 思源黑体 CN 18/600 | 录音主按钮 |
| `nav` | 思源黑体 CN 12/400＋22px 图标 | 五项固定底部导航 |

| 组件 | 候选度量 | 组件 | 候选度量 |
|---|---:|---|---:|
| 主页时钟区 | 100px | 录音主按钮 | 76px |
| 主页状态卡 | 70px | 最近录音行 | 64px |
| 页面标题区 | 52px | 底部导航 | 68px |
| 文件行 | 76px | 设置行 | 56px |
| 同步主按钮 | 52px | 录音操作按钮 | 68px |
| 页面底部让位 | 92px | 最小触控目标 | 48×48px |

主页常态按时钟区、主按钮、状态卡、最近录音依次排列；低电／无卡提示出现时隐藏最近录音，
保留关键提示和主要操作。长列表与设置继续纵向滚动，不通过缩小字体塞回原有行数。

2026-12-20 实机观感修正：主页暖瓷／石墨日期由 14/400 调整为 **16/400**，时间／日期间距由 4px 调整为 **16px**
（原型同步为 16px）；时钟区仍为 100px。LVGL 对象、文本与样式堆改由 PSRAM 分配（`ui/desktop/lv_mem_esp.c`），
内部 RAM 留给 BLE 控制器与 OTA 二次验签。

### 3B.4 外观设置与异常（P3 已实现）

- 设置首行新增“外观”，右侧显示当前主题（`暖瓷 ›` / `石墨 ›`）；点击进入外观二级页，底部导航高亮仍归“设置”。
- 外观页页头为返回“设置”＋右侧“即时预览”；两张固定顺序卡片（暖瓷、石墨）用 LVGL 对象绘制 88×66 预览色板、
  名称与一行说明，选中卡片显示 2px `accent` 描边与勾选标记；不保存预览位图，不提供 classic 卡片。
- 轻点卡片立即应用运行态；NVS 持久化（`bee_cfg` 键 `theme`，1=暖瓷默认、2=石墨；classic 仅调试不持久化）
  经 `buzz_cmds` 服务任务异步执行（LVGL 任务栈在 PSRAM，不能直接写 Flash），结果以设备通知回传；
  无需重启或额外确认；成功 toast「已应用 暖瓷／石墨」（普通级 1.6s）。
- 两套主题切换时字号、布局、页面状态和底部导航不变；外观页自身色板、选中态、设置页行值与其他页面同步刷新。
- 保存失败反馈：「已应用，保存失败，重启后可能恢复」（重要级 toast 3s）：运行态已切换，持久化值保持旧值，
  不得显示虚假的持久化成功；下次启动沿用旧值。
- 启动在 UI 创建前从持久化值加载主题，非法／缺失值回退暖瓷；文案字符已补入字体词表（437 个 UI 中文字符）。
- 原型场景：`appearance`、`appearance-save-failed`；URL 参数：`theme=classic|porcelain|graphite`，
  `clock=72` 用于大时间对照，`capture=screen` 输出 480×480 设备屏幕。

### 3B.5 P1 技术试验边界（历史记录）

- 桌面主题描述与运行选择独立于 2.06；2.06 继续使用现有编译期常量与纯黑外观。
- 主页、设置页和共享导航支持暖瓷／石墨集中刷新；未迁移页由桌面外壳统一回退经典外观。
- 试验期通过仿真参数或调试路径切换主题，不新增正式外观设置行，不改变 BuzzLink 协议。
- 连续切换不得重置录音、BLE、文件索引、当前页面或列表滚动位置；图标与隐藏页面不得残留旧色。
- 退出条件已满足：两页双主题截图合格，连续切换 100 次对象数 229/229，双板构建与全部操作流通过；后续全量迁移另立 P2。

### 3B.6 P2 全页面迁移（宿主与构建验证完成）

- 全部页面、独立录音屏、列表、同步、关于、小组件、用药动态内容和系统／OTA 浮层均使用当前主题；取消未迁移页经典回退，classic 仅在调试时显式选择。
- 页面通过现有对象的主题应用入口和当前快照重绘；列表保存相对滚动位置，用药页及提醒层经既有重建路径恢复滚动位置。切换不重置录音、BLE、文件索引或当前视图。
- 新增 `ui_font_cjk16b` 与 `ui_font_med16`，分别承担 16px Bold 和动态药品名；字体门禁、553 项端到端宿主检查与 Ogg 对拍通过。
- 暖瓷／石墨各 62 张场景已逐张读图，全部操作流通过，100 次连续切换对象数 230/230。关于页使用独立纵向滚动区，双主题均通过真实触摸拖动确认底部两行说明完整可达。
- 双板串行构建通过：2.16 固件 `0x2a6450`，4 MiB 槽余量 `0x159bb0`，较 P1 增加 `0x89340`；2.06 固件 `0x1aeca0`，槽余量 `0x251360`。
- 本阶段仅完成宿主仿真与目标构建验证；正式外观设置入口、NVS 持久化和实机／功耗／长期稳定性验收不在已完成范围内。详细命令与容量证据见 `TESTING.md` §2.7。

### 3B.7 P3 外观设置与持久化（宿主与构建验证完成）

- 实现：`desk_settings` 首行「外观」、`desk_appearance` 二级页（页头返回／即时预览、暖瓷与石墨色板卡片、选中描边与勾选、说明文案）、
  `desk_theme_set`（运行态即时应用）、`buzz_cmds_set_theme`（服务任务持久化）与 `desk_theme_load_saved`（启动恢复）。
- 持久化：`settings` 框架新增 `SETTINGS_THEME`（合法值 1=暖瓷/2=石墨，默认 1）；NVS 键 `bee_cfg/theme`；2.06 默认不写该键且无外观入口。
  LVGL 任务栈位于 PSRAM，不可直接写 Flash；持久化由 `buzz_cmds` 服务任务执行并发布
  `DEVICE_NOTICE_THEME_SAVE_OK / DEVICE_NOTICE_THEME_SAVE_FAILED`，`desk_model` 据此显示结果 toast。
- 反馈：成功「已应用 暖瓷／石墨」普通 toast（1.6s）；失败「已应用，保存失败，重启后可能恢复」重要级 toast（3s）；
  toast 文本缓冲由 48 扩至 64 字节以完整容纳 16 个汉字（48B UTF-8）。
- 实机发现并修复：P2 新增的 `*_apply_theme()` 在栈上拷贝 6.3KB `device_snapshot_t`（`desk_med_apply_theme` 还叠加 2KB `med_snapshot_t`），
  2.16 主任务栈溢出；现以 `desk_shell_device_snapshot()` / `desk_shell_med_snapshot()` 共享 PSRAM 快照替代大栈本地副本，
  2.16 主任务栈由 3584 提至 8192。点击主题触发的 LVGL 任务 NVS 写入断言已由服务任务方案修复。
- 仿真：新增 `appearance`、`appearance-save-failed` 场景（`make themes` 暖瓷／石墨各 64 张，共 128 张）；
  `make flows` 覆盖设置行触摸进入、卡片点击换肤与持久化、启动恢复已保存主题、写失败（运行态切换而持久值不变）与返回设置；
  100 次连续切换对象数 257/257（较 P2 230 增加外观页常驻对象）。
- 回归：`make -C firmware/test_host test` 553 checks、Ogg 对拍与字体门禁（437 个 UI 中文字符）通过；2.06 仿真操作流通过。
- 双板串行构建：2.16 固件 `0x2ad650`（2,807,376 B，槽余量 `0x1529b0` = 1,386,928 B，较 P2 +`0x7200`）；
  2.06 固件 `0x1b3a50`（1,784,400 B，槽余量 `0x24c5b0` = 2,409,904 B，较 P2 +`0x4db0`，来自共享字体与设置表增量）。
- 实机验证（2026-12-20）：2.16 签名 P3 镜像写入 `factory` 槽（清空 `otadata` 保持 A/B 分区表、NVS、用药与录音）；
  实机抓帧核对 [设置暖瓷](images/2.16/p3-live-settings-porcelain.png) · [外观暖瓷](images/2.16/p3-live-appearance-porcelain.png)；
  用户点击「石墨」后 toast 与界面切换成功，重启后启动日志 `theme=2`、设置行 `石墨 ›` 与外观选中态恢复，
  抓帧 [设置石墨](images/2.16/p3-live-settings-graphite.png) · [外观石墨](images/2.16/p3-live-appearance-graphite.png)；
  用药计划 v17／4 条事件与存储保持。验证后曾写回原 factory／otadata／NVS 备份并确认恢复 `ota_1 / 0.5.5/615`。
  启动偶发一次 RTC 读取失败（既有共享 I²C 问题，随后恢复，不归因于本阶段）。
- 30 分钟稳定性冒烟（2026-12-20）：重刷 P3 签名镜像到 `factory`，单串口会话每 20s 保屏、每 40s 轮换 桌面→设置→外观页、每 5min 采样 `heap`／`tasks`；
  30.0 分钟无 PANIC／WDT／断言／栈溢出／重启；内部 RAM free 43,564～43,576 B（结束 43,292 B，min 42,828 B），PSRAM free 8,195,244 B 恒定，
  LVGL 栈高水位 9,152～9,232 B。期间复现既有共享 I²C／PMIC 异常（RTC 读取失败 2 次、PMIC 采样失败 7 次、PWR IRQ 读取失败 1 次），均恢复且未重启。
  按用户指示冒烟后保留 P3 测试固件与当前 NVS，未恢复 0.5.5（备份仍在 `~/beecord-artifacts/`）。
- 边界：30 分钟冒烟不等同长期稳定性验收；AMOLED 功耗未测（需外接功耗仪）；实机未注入写失败（失败提示由宿主／仿真覆盖）；Studio 远程选择未开放。证据见 `TESTING.md` §2.8。

## 4. 无障碍（AX）与可测试性（Mac）

**双目标**：① VoiceOver 基本可用；② **P0 流程 100% 可由 AX 树驱动**（不依赖坐标/截图识别），
供 AI 助手与自动化做手工/回归测试。

### 4.1 规则（强制）

- **R1 标识符**：所有可交互控件设 `accessibilityIdentifier`，命名 `{page}.{name}[.{qualifier}]`（lowerCamel）。
  页面前缀：`device.` / `library.` / `console.` / `settings.` / `sidebar.` / `common.`。
- **R2 稳定 id**：动态列表行用**稳定业务 id**（如文件名），禁止用行索引。
- **R3 标签**：图标按钮必须有中文动词短语 `accessibilityLabel`（"连接设备"、"下载所选"）。
- **R4 值**：进度/开关/滑块暴露 `AXValue`（0-1 / bool）；状态徽标为可读静态文本（测试可断言）。
  自绘进度轨道不得只提供视觉外观：优先使用原生 `Slider` 保证 `AXSlider` 与连续数值；macOS 26 可隐藏圆钮，
  旧系统保留原生外观。录音行的 AX label 必须包含当前播放／转码／转写状态，不只包含标题。
- **R5 自定义绘制**（波形、电平）：包一层 `accessibilityElement`，暴露 label + value（如播放进度 0-1）。
- **R6 真控件**：行内操作必须是真实 button，不靠双击/手势等隐式交互。
- **R7 键盘可达**：Full Keyboard Access 下所有功能可操作；快捷键：⌘1/2/3 切侧栏页、⌃⌘S 折叠导航、
  ⌘D 下载所选、⌘R 刷新、空格 播放/暂停、⌘←/⌘→ ∓15s、⌘, 设置。
- **R8 Toast**：identifier `common.toast`，文本可被轮询断言。
- **R9 容器 id 吞并**（2026-10-18 实录，CI run 39096993559）：带 `accessibilityIdentifier` 的
  Group/容器会被 SwiftUI 合成为单个 AX 元素，**其内部子视图的 id 全部被吞并不可达**
  （同族陷阱：列表行 `children: .contain` 合并）。规则：容器 id 与其内部元素的 id 必须
  互斥分配——两态视图把各自 id 挂到对应分支上（如 `console.logTable` 挂非空分支的
  logList、`console.emptyState` 挂空态分支），不要把父 id 罩在带子 id 的子树上。
  若容器 id 还必须保留真实外框，使用透明 `Color.clear` 几何锚点单独承载 id／label，实际控件
  作为兄弟子元素暴露；否则 AX frame 可能退化为子内容并集（52pt 顶栏变 28pt、216pt 侧栏变 200pt）。
  macOS 26 对这些透明锚点仍可能暴露 `Other`／Unknown role；`sidebar`、`sidebar.brand`、
  `library.detailHeader` 只允许按精确 id 登记豁免，必须同时断言可读标签、真实外框和子控件独立可达，
  不得扩大为匿名容器通用豁免。主窗口即使隐藏标题栏，也必须保留真实 AX 窗口标题。
- **R10 语义色对比度政策**（2026-10-18，T8 Accessibility Audit 收口定案）：① **Mac 系统
  语义色 = 平台基准**：`text.secondary` 等系统语义色浅色实测 3.44:1（WCAG AA 4.5 未达）
  但与 Apple 自家 app 同水平，深色实测 5.3~6.0 达标——**不为过审计改调色值、不引入
  preferredColorScheme**；② **tertiary 不得用于正文/状态信息**（一律 `text.secondary`
  起）：`text.tertiary` 浅色实测 1.73:1，仅保留给**纯装饰图形**（空态大图标等无信息
  负载的图形）；③ **豁免登记制度**：Accessibility Audit 中未修复即豁免的 issue
  （框架生成容器、系统控件误报、语义色浅色差距等）以
  `AccessibilityAuditUITests` 的**豁免表为唯一清单**——每条附中文理由，新增豁免必须
  同步更新豁免表与本节。

### 4.2 工具与验收

- 工具：Xcode **Accessibility Inspector**（Audit）、**XCUITest**（UI 测试 target）、
  AppleScript / System Events（需在系统设置授予"辅助功能"权限）。
- 验收：P0 流程（扫描→连接→列表→下载→校验→播放→转写设置）各有一段 AX 驱动脚本
  （XCUITest 或 AppleScript）可跑通；Audit 无 error 级问题。
- 手表端无 AX：测试入口为串口日志 + BuzzLink 协议控制台（见 ux-design §3.5）。

## 5. 状态模式

| 模式 | Mac | 手表 |
|---|---|---|
| 空态 | 图标 40 + 标题 + 说明 + 主按钮 | 居中两行 13px 文案 |
| 加载 | spinner 16；列表用骨架行 | spinner / 进度条 |
| 错误 | 行内 danger 文本 + 【重试】；连续失败→卡片级提示 | 告警浮层（单按钮） |
| 确认（破坏性） | NSAlert，默认焦点=取消 | 确认浮层（取消/警告双钮）或按住确认 |
| Toast | 底部胶囊 2s（错误 3s） | 顶部胶囊 1.6s（可带 ♪） |
| 断连/离线 | 设备卡片灰显 + 自动重连提示 | BLE 图标空心 + toast |

## 6. 防跑偏规则（实现前必读）

1. 颜色只取 §1.1 令牌；需要新语义色时**先加令牌再用**。
2. 字号只取 §1.2 标尺；手表 `tiny` 仅提示语。
3. 间距/圆角只取 §1.3 刻度；禁止随手写 7、13、18 之类的值。
4. 分工不越界：Mac 主操作=系统蓝、琥珀仅品牌点；手表主操作=琥珀；红=录音/危险（两端一致）。
5. 手表背景必须纯黑；卡片外禁加阴影/发光/渐变（品牌资产除外）；Mac 阴影用系统材质。
6. 图标两端各一套风格（§1.5），不混用、不用 emoji。
7. 动效只取 §1.4 四档；手表禁 overshoot。
8. 破坏性操作必须二次确认，确认文案=动词+后果（"删除该录音？未同步副本无法恢复"）。
9. Mac 新组件必须带 §4 的 AX id；没有 id 的交互控件视为未完成。
10. 新增/修改组件：先更新本文与 §7 图版，再写实现代码。
11. 页面骨架与对齐遵守 §2.1：内容区顶对齐，仅满屏态（扫描中/权限面罩）可双居中；
    从原型落地时显式声明对齐，不靠默认值。
12. 布局/样式改动必须做 TESTING §4.5 截图自检并汇报对比结论；
    编译通过、AX 全绿均不代表布局正确。
13. 手表等分栏布局：N 等分用「宽 0 + `flex_grow=1`」均分剩余宽，**禁止** `LV_PCT(33)` 这类
    固定百分比 + 列间隙组合——LVGL flex 无 shrink，122×3+16=382>370 的 12px 溢出会被
    父边界硬裁（M5.1 主页右小件卡右圆角被裁的实机案例）。
14. 新增/修改手表 UI 文案（main/ui/*.c 的字符串字面量）必须同步
    `firmware/tools/font_gen/charset.txt` 并重跑 `gen.sh` 重新生成字体子集；
    `cd firmware/test_host && make fontcheck`（已挂进 `make test`）做构建期拦截——
    除比对中文/非 ASCII 词表外，还直接检查 num56/num64 生成物包含 `0-9:-`，
    并校验 `0–9` advance 一致且字形在固定位宽内居中；缺字或比例数字回潮均报错
    （M5.3 实机"继续"豆腐块事故设立的防再发机制，M5.4 未对时 `--:--` 缺连字符、
    后续时间数字左右跳动后补门禁）。
15. Mac 页面页头必须复用 §2.1 的 h52 标题栏模式（标题 `detailTitle` 17/600、副标题块在 52pt 贯通横线下方、页头固定在滚动区之外）；
    禁止页面自绘页头、禁止把页头放进 `ScrollView`、禁止用 `pageTitle` 22/700 作页头
    （2026-12-17 用药页页头被窗口 52pt 横线切开的事故）。
16. 页面内控件优先复用 `Common/DSComponents.swift` 的 DS 组件；确需自定义时，度量（字号／高度／内边距／圆角／按下态）
    必须与对应 DS 组件一致，差异能力（help、焦点环、错误态、琥珀与危险样式）通过给 DS 组件扩参数解决，不在页面里另起一套。

## 7. 图版（实现对照用）

| 图版 | 内容 |
|---|---|
| [`design-system/ds-tokens.png`](design-system/ds-tokens.png) | 色彩 / 字体 / 间距圆角 / 动效令牌 |
| [`design-system/ds-mac-components.png`](design-system/ds-mac-components.png) | Mac 组件库（含状态与关键测量） |
| [`design-system/ds-watch-components.png`](design-system/ds-watch-components.png) | 手表组件库（410×502 1:1 解剖 + 组件） |
| 2.16 桌面核心原型（已确认）：[主页](images/prototype-desktop-home.png) · [录音](images/prototype-desktop-recording.png) · [列表](images/prototype-desktop-list.png) · [同步](images/prototype-desktop-sync.png) · [设置](images/prototype-desktop-settings.png) · [手动格式化](images/prototype-desktop-format-settings.png) · [未识别卡格式化](images/prototype-desktop-format-confirm.png) | 480×480 逻辑尺寸、2× PNG；30 个核心场景已确认 |
| 2.16 小组件草案：W1 吃药打卡已实现（[原型](images/prototype-desktop-medication.png)）；[入口](images/prototype-desktop-widgets.png) · [录音中提醒](images/prototype-desktop-medication-recording.png) · [电源](images/prototype-desktop-power.png) · [水平仪](images/prototype-desktop-level.png) 仍为未确认草案、不显示 | 生产界面显示第五项“小组件”导航，页面只承载 W1 用药卡；不纳入 2.06 |
| 用药提醒截图（2026-12-17，UI 测试模拟设备 BCD-DEMO，示例药品名）：[计划与记录](images/studio-medication-plan.png) · [计划与记录深色](images/studio-medication-plan-dark.png) · [近 7 天历史](images/studio-medication-history.png) · [计划编辑](images/studio-medication-editor.png) · [计划编辑深色](images/studio-medication-editor-dark.png) · [编辑校验失败](images/studio-medication-editor-validation.png) · [版本冲突](images/studio-medication-conflict.png) · [冲突确认](images/studio-medication-conflict-confirm.png) · [回改确认](images/studio-medication-amend.png) · [回改确认深色](images/studio-medication-amend-dark.png) · [离线待同步深色](images/studio-medication-offline-dark.png) | 浅色 + 深色；布局与状态对照用 |
| 用药提醒 2.16 实机抓帧：[今日计划](images/2.16/med-today-live.png) · [稍后状态](images/2.16/med-snoozed-live.png) · [时间可疑](images/2.16/med-time-suspect-live.png) | 480×480 实机帧；与 ux-desktop §4.6 对照 |
| 用药提醒设备与 Studio 拼图：[med-gallery.png](images/med-gallery.png) | 排版源 `images/src/render-med-gallery.html`；微雪 gallery-06 素材（暖瓷今日计划／石墨稍后 10 分钟为 2.16 宿主仿真示例，Studio 为模拟设备截图） |
| 2.16 桌面双主题六宫格（微雪 gallery-05 素材）：宿主仿真 [暖瓷主页](images/2.16/p2-home-porcelain.png) · [石墨录音库](images/2.16/p2-list-graphite.png) · [石墨同步](images/2.16/p2-sync-connected-graphite.png) ＋ 实机抓帧 [暖瓷设置](images/2.16/p3-live-settings-porcelain.png) · [暖瓷外观](images/2.16/p3-live-appearance-porcelain.png) · [石墨外观](images/2.16/p3-live-appearance-graphite.png) | 排版源 `images/src/render-desktop-2.16-gallery.html`，输出 `images/desktop-2.16-gallery.png`；图注区分宿主仿真与实机抓帧 |
| 用药提醒宿主仿真补充（**非实机**）：[空态](images/2.16/med-empty-sim.png) · [逐项补登](images/2.16/med-backfill-sim.png) · [逐项回改](images/2.16/med-amend-sim.png) · [录音中静音提醒](images/2.16/med-reminder-recording-sim.png) | 仅状态对照；实机帧见 ux-desktop §4.6 |
| **P0 已确认**：暖瓷 [主页](images/prototype-desktop-home-porcelain.png) · [录音](images/prototype-desktop-recording-porcelain.png) · [列表](images/prototype-desktop-list-porcelain.png) · [同步](images/prototype-desktop-sync-porcelain.png) · [设置](images/prototype-desktop-settings-porcelain.png) · [外观](images/prototype-desktop-appearance-porcelain.png) · [保存失败](images/prototype-desktop-appearance-save-failed-porcelain.png) · [用药](images/prototype-desktop-medication-porcelain.png) · [提醒](images/prototype-desktop-med-reminder-porcelain.png) · [格式化](images/prototype-desktop-format-confirm-porcelain.png) · [低电](images/prototype-desktop-home-low-porcelain.png) · [72px 时间](images/prototype-desktop-home-clock72-porcelain.png) | 候选浅色，480×480 逻辑尺寸、2× PNG；非实机 |
| **P0 已确认**：石墨 [主页](images/prototype-desktop-home-graphite.png) · [录音](images/prototype-desktop-recording-graphite.png) · [列表](images/prototype-desktop-list-graphite.png) · [同步](images/prototype-desktop-sync-graphite.png) · [设置](images/prototype-desktop-settings-graphite.png) · [外观](images/prototype-desktop-appearance-graphite.png) · [用药](images/prototype-desktop-medication-graphite.png) · [提醒](images/prototype-desktop-med-reminder-graphite.png) · [格式化](images/prototype-desktop-format-confirm-graphite.png) · [低电](images/prototype-desktop-home-low-graphite.png) | 候选深色，480×480 逻辑尺寸、2× PNG；非实机 |
| **P1 已完成技术试验**：暖瓷 [主页](images/2.16/p1-home-porcelain.png) · [设置](images/2.16/p1-settings-porcelain.png)；石墨 [主页](images/2.16/p1-home-graphite.png) · [设置](images/2.16/p1-settings-graphite.png)；[独立录音屏经典回退](images/2.16/p1-rec-stop-classic.png) | 真实固件 C 页面＋LVGL 仿真帧，480×480；非实机 |
| **P2 已完成全页面迁移**：暖瓷 [主页](images/2.16/p2-home-porcelain.png) · [停止确认](images/2.16/p2-rec-stop-porcelain.png) · [列表](images/2.16/p2-list-porcelain.png) · [同步](images/2.16/p2-sync-connected-porcelain.png) · [用药](images/2.16/p2-med-today-porcelain.png) · [OTA](images/2.16/p2-ota-receive-porcelain.png) · [关于页滚动后](images/2.16/p2-about-scroll-porcelain.png) | 真实固件 C 页面＋LVGL 仿真帧，480×480；非实机 |
| **P2 已完成全页面迁移**：石墨 [主页](images/2.16/p2-home-graphite.png) · [停止确认](images/2.16/p2-rec-stop-graphite.png) · [列表](images/2.16/p2-list-graphite.png) · [同步](images/2.16/p2-sync-connected-graphite.png) · [用药](images/2.16/p2-med-today-graphite.png) · [OTA](images/2.16/p2-ota-receive-graphite.png) · [关于页滚动后](images/2.16/p2-about-scroll-graphite.png) | 真实固件 C 页面＋LVGL 仿真帧，480×480；非实机 |
| **P3 已完成外观设置与持久化**：暖瓷 [设置](images/2.16/p3-settings-porcelain.png) · [外观](images/2.16/p3-appearance-porcelain.png) · [保存失败](images/2.16/p3-appearance-save-failed.png)；石墨 [外观](images/2.16/p3-appearance-graphite.png) | 真实固件 C 页面＋LVGL 仿真帧，480×480；非实机 |
| **P3 实机验证**：暖瓷 [设置](images/2.16/p3-live-settings-porcelain.png) · [外观](images/2.16/p3-live-appearance-porcelain.png)；石墨 [设置](images/2.16/p3-live-settings-graphite.png) · [外观](images/2.16/p3-live-appearance-graphite.png) | 2.16 实机 480×480 抓帧；点击石墨切换与重启恢复通过 |
