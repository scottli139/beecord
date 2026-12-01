# Beecord UX 设计系统（Design System）v1.0

> 状态：**v1.18（2026-12-01：连续流动波形定案）**：§2.4 改为固定 20ms 绝对时间柱、6 秒居中视口与同步总览播放头；交互原型已评审，色彩按用户反馈沿用设计系统 accent。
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
> → [`ux-design.md`](ux-design.md) / [`ux-device.md`](ux-device.md)（流程：怎么用）。
> 图版：§7 三张 PNG（源文件 SVG 同目录）。
> 演进储备：[UI 与主题架构演进储备](UI_THEME_STRATEGY.md)（非现行规范；后续实施须独立评审）。

## 1. 设计令牌（Design Tokens）

### 1.1 色彩

Mac 端优先用系统语义色（自动适配深浅色）；下表"品牌令牌"只在规定的品牌点使用。

| 令牌 | Mac Light | Mac Dark | 手表（AMOLED） | 用途 |
|---|---|---|---|---|
| `brand.primary` | #F5A623（浅底上的文字用 #D9820B） | #F5A623 | #F5A623 | 品牌露出点；**手表主操作色** |
| `accent.system` | systemBlue | systemBlue | —（用 brand.primary） | **Mac 常规主操作**（HIG） |
| `state.recording` | #E5484D | #E5484D | #E5484D | 录音态 / REC 指示 |
| `state.sync` | systemBlue | systemBlue | #0A84FF | 连接 / 同步 |
| `state.success` | systemGreen | systemGreen | #30D158 | 校验通过 / 完成 |
| `state.warning` | systemOrange | systemOrange | #FF9F0A | 低电 / 告警 |
| `state.danger` | systemRed | systemRed | #E5484D | 删除 / 错误 |
| `surface.bg` | windowBackground | （系统） | **#000000（纯黑省电）** | 页面背景 |
| `surface.card` | #FFFFFF | #1C1C1E | #1C1C1E | 卡片 |
| `surface.card2` | #F5F5F7 | #2C2C2E | #2C2C2E | 次级填充 / 轨道 |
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
| 页面标题 | `.title2`（bold） | 22/700 | 各页 H1 |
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
- Mac：窗口默认 **1280×800**（最小 **1140×680**）；主区 padding 22×26；侧栏宽 216（可调 180~240）。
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

- Mac：**SF Symbols**（weight regular；列表 16、按钮 14、空态 40）。约定用名：
  设备 `applewatch`、录音库 `waveform`、控制台 `terminal`、设置 `gear`、下载 `arrow.down.circle`、
  播放 `play.fill`、暂停 `pause.fill`、删除 `trash`、刷新 `arrow.clockwise`、校验 `checkmark.seal.fill`、
  同步 `antenna.radiowaves.left.and.right`、导出 `square.and.arrow.up`。
- 手表：**2px 圆头线性图标**（LV_SYMBOL_* 优先，缺位用同风格位图）；尺寸 16/20/24 三档。
- 两端都不混用"填充+线性"两套风格；不用 emoji 当功能图标。

### 1.6 反馈

- 手表：**提示音 + 屏幕视觉**（无震动马达），提示音事件表见 `ux-device.md` §8；可全局关。
- Mac：视觉反馈为主（toast/状态徽标）；完成类操作可放系统提示音（`NSSound`），不新增自定义音效。

## 2. Mac 组件规范（Beecord Studio / SwiftUI）

| 组件 | 规格 | AX id 示例（见 §4） |
|---|---|---|
| 侧栏导航项 | h28，r6；active：accent 15% 底 + accent 字；hover：`fill.hover` 底（active 优先） | `sidebar.navItem.devices` / `.library` / `.console` |
| 侧栏脚标行 | 状态点 8 + 12px 状态文字（截断）+ 右侧设置齿轮（13px，次色，hover `fill.hover` 底 r6）；card2 底 r6；齿轮=打开标准 Settings 窗口 | `sidebar.deviceStatus`、`sidebar.settingsButton` |
| 主按钮 | h32，r7，accent 填充白字（`.borderedProminent`）；disabled 系统灰化（§2.2） | `device.downloadButton` |
| 次按钮 | h32，r7，1px 边框白底（`.bordered`）；disabled 系统灰化（§2.2） | `device.refreshButton` |
| 危险按钮 | 红字；确认对话框内才允许红填充 | `library.deleteButton` |
| 小按钮 | h24，12px 字 | `library.exportButton` |
| 下拉按钮（Menu） | 触发钮 = 次按钮样式 h32 + 系统下拉箭头（Menu 系统控件自带 hover/展开）；菜单：13px 左对齐、行高 6px 10px、分隔线 1px 4px 边距；破坏性项红字置底（分隔线上）。**适用范围：仅纯 Button 菜单项**——菜单弹层内 Toggle 的 AX id 不透传（Button 可；TESTING.md §4 固化），多选/复合控件用内联展开面板 | 触发钮 `library.exportButton`；菜单项 `library.exportMenuItem.{m4a,wav,ogg}` |
| 内联展开多选面板 | 触发钮（工具行 small 级，标题带选中数"（N）▾"）→ 面板内联过滤行下方展开：网格 3 列、行距 2px、面板卡 s3 内边距；**完成钮内联过滤行**（触发钮旁——`Text+Spacer+尾部按钮` 标题行结构尾部钮在 CI 测试窗 AX 缺席，run 39102093567）；勾选态即 AX value | 触发钮 `console.typeFilter`；面板 `console.typeFilter.panel`；项 `console.typeFilter.item.{TYPE}`；完成 `console.typeFilter.done` |
| 工具行控件 | **辅助/过滤/发送类工具行统一 `.controlSize(.small)`**（h24 级）；文字 `toolRow`（12/400）；等宽输入用 `toolRowMono`；间距 s2；主操作类按钮（发送/确认）允许 `.borderedProminent` 提级但**尺寸仍 small**。**例外（不算工具行，保持 regular 默认）**：内容主操作（设备页【下载所选】、走带播放钮、空态卡主按钮、设置行控件） | 过滤行/操作行/发送行（`console.*`、`library.exportButton.*`、`device.selectAllCheckbox` 等） |
| 开关 / 复选 | 系统控件，不改样式 | `settings.autoSyncToggle`、`device.selectAllCheckbox` |
| 卡片 | r10，1px 边框，padding 16，卡间距 16 | — |
| 文件表行 | h28；选中 accent 6% 底；状态右对齐 | `device.fileTable.row.{fileName}` |
| 状态徽标 | 12px 文字：未下载 secondary（R10） / 下载中 accent / ✓已校验 success / 失败 danger | `device.fileTable.row.{fileName}.status` |
| 进度条 | h6，r3，轨道 card2，填充 accent | `device.downloadProgress`（AXValue 0-1） |
| 标签页 | **下划线页签**：accent 2px 下划线 + active 字重加重（2026-10-17 评审修订，替换 `.segmented`；设备页无标签页） | `library.detailTabs` |
| 播放器 | 主波形 h180 + 总览 h36；固定 20ms/柱，默认 6 秒居中视口；固定 **-60～0 dBFS** 映射 min/max 幅值，近静音最小高度 3%，不逐文件归一化；已播 accent、未播／总览 35% accent；走带按钮与滑块 h32；倍速菜单 1/1.5/2；±15s | `library.player.playButton`、`.progressSlider` |
| Toast | 底部居中胶囊，12px，2s（错误 3s） | `common.toast` |
| 空态 | 图标 40 + 标题 15/600 + 说明 13 + 主按钮 | `{page}.emptyState` |
| 设置行 | 左标签右控件，行距 12 | `settings.aiProviderPicker` 等 |
| 控制台行 | Menlo 12；方向符号 →（上行）←（下行）；行点击展开 hex | `console.logTable` |
| 权限面罩 | 全局面罩：图标 40 + 标题 15/600 + 说明 13 + 主按钮（跳系统设置）+ 次按钮（重试） | `common.permissionOverlay`（蓝牙实例 `device.bluetoothOverlay`） |
| 库列表行 | 列表列宽 280；行 r8、padding 10×12、卡底 1px 边框；标题 13/600 单行截断；meta 11 secondary（日期·时长，R10）；**右列双徽标两行**（10px，右对齐：上行转码态、下行转写态）；选中：accent 1px 边 + 外环 1px（r8）；hover：accent 40% 边（选中优先，§2.2） | `library.recordingTable.row.{id}` / `.title` / `.meta` / `.transcodeBadge` / `.transcribeBadge` |
| 确认对话框（自绘） | NSAlert 语义：图标? 无；标题 14/600；描述 12 secondary；按钮右对齐——破坏性动词红字（"删除"）+ **取消默认聚焦**（accent 3px 聚焦环）；遮罩 rgba(0,0,0,.16) | `common.confirmDialog`（按钮 `library.deleteConfirmButton` / `library.deleteCancelButton`） |

### 2.1 页面骨架与布局规则（Mac / SwiftUI）

**页面骨架**（主区所有页面统一，自上而下）：

1. 页头：标题（`pageTitle`）+ 副标题（`body` / `textSecondary`），**左对齐**，padding 取 `Layout.mainPadding*`；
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

原则：**原生控件的交互状态委托 macOS 系统行为**——开关 / 复选 / 分段 / 菜单自带按压反馈、禁用灰化与 focus ring。DS 按钮为保证 24/32pt 精确高度使用自绘视觉样式，由组件补齐 hover、pressed 与 disabled；其他自绘控件也必须按下表自补 hover。

| 组件 | hover | pressed | disabled | focus |
|---|---|---|---|---|
| DS 主/次/危险/小按钮 | primary 92% 底；secondary/destructive `fill.hover` 底；ghost `fill.hover` 底 | primary 82% 底 | 45% 透明度 | Button 键盘焦点 |
| 侧栏导航项（自绘） | `fill.hover` 底（active 优先，互斥） | 不规定 | — | 系统 focus ring |
| 脚标设置齿轮（自绘） | `fill.hover` 底 r6 | 不规定 | — | 系统 focus ring |

- `fill.hover` = labelColor 5%（深浅色自适应，§1.1）；hover 瞬时生效，不加动画。
- web 原型按钮的具体 hover 色值（#f2f2f5、primary hover #0060d6）不在 Mac 端复刻；DS 按钮与自绘控件统一使用本规范的语义色和透明度令牌。

### 2.3 Mac DS 功能组件（v1.17）

页面不得直接写按钮、字段、徽章、行、面板、Tab、走带和转写列表的几何／颜色／状态；统一使用下列组件。组件只负责视觉与交互，不持有业务状态。同一行的按钮、菜单、复选、滑块与输入框必须使用同一高度令牌（工具行 24、常规 32、表单 32），不得依赖系统控件默认高度。

| 组件 | 规格 | 替代范围 |
|---|---|---|
| `DSButton` | primary/secondary/ghost/destructive；regular h32、form h32；圆角 7；禁用系统灰化 | 页面原生按钮 |
| `DSFieldRow` | 标签列 92，控件列最大 360，字段 h32；帮助／错误文本 11，间距 4 | 设置与时间编辑字段 |
| `DSBadge` | neutral/accent/success/warning/danger；10px，r5，padding 7×2，语义色 12% 底 | 列表与状态徽标 |
| `DSHoverRow` | h58，r8，padding 10×12；hover 5% 底；selected accent 12% 底 + 1px accent 边 + 1pt 外环 | 录音列表行 |
| `DSPanel` | r12，1px separator，surface.card，padding 16；不叠加阴影 | 详情与设置卡片 |
| `DSTabs` | 下划线 2px accent，active 13/600，非 active 13/400；高度 32 | 详情 Tab |
| `DSTransport` | 播放／±15s／倍速／进度／时间；控件统一 h32，时间 tabular | 播放器走带 |
| `DSTranscriptList` | 正文最大宽 920，时间列 48，行距 10；时间与正文首行基线对齐；懒加载；由页面提供一个滚动容器 | 转写分段列表 |

**录音详情布局**：标题 17/600 与录制时间同一行；播放器紧凑卡片固定；Tab 固定；正文区为唯一纵向滚动区。来源／大小／格式收进次级信息区，时间说明默认折叠，仅未知时间或手动修正时显示。页面高度优先保证“标题 → 播放器 → Tab → 正文”同屏，元数据不得把正文推到首屏之外。

### 2.4 连续流动波形（2026-12-01 已评审定案）

播放器保留 10ms min/max 基线与多级金字塔缓存；录音加载时一次性生成固定 **20ms/柱** 的细节数组和 720 列静态总览。主波形不得按播放视口或宽度重新分桶，逐帧只更新柱子、刻度和播放头的屏幕坐标。

- 主波形固定 20ms 绝对时间网格；切换 28 秒、5 分钟、2 小时录音，柱时长不变。默认细节窗 6 秒，播放头位于 50%；起止边界内容不足时允许播放头离开中心。
- 主波形、绝对时间刻度与总览播放头共用同一连续显示时钟；播放中以 60Hz `TimelineView` 插值，10Hz 音频进度只用于校正锚点，不触发峰值重算。
- 缩放范围为 3～10 秒，只改变像素／秒；拖动主波形或总览用于定位播放时间，不再提供独立平移、视口范围框或暂停跟随状态。
- 总览为静态缩略包络，不承担细节柱时长语义；蓝色竖线表达当前播放位置。
- 色彩沿用设计系统：已播 accent、未播／总览 35% accent、播放头 accent，不引入参考视频的灰黑配色。主区 h180、总览 h36、时间尺 h28；细柱使用固定柱时长对应的横向步距，上下保留波形留白。
- 金字塔缓存 `waveform-pyramid-v1.bin` 与录音同目录，来源变更或损坏时重建；解码与加载期聚合离主线程，播放进度刷新不触发全量重算。
- 2 小时音频 Release 冷构建目标 <10s，热缓存 <100ms，缓存 <16MiB。

已评审原型：`prototype/index.html?state=library-waveform-flow`（`&demo=play` 自动播放）；旧版 `library-waveform-viewport` 仅保留作历史对照。

## 3. 手表组件规范（固件 / LVGL 9.5）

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
| 标记点刻度 | 计时条上方叠 2×8px 竖刻度（r1），brand.primary；按标记时刻占全程比例定位，多标记并列不合并 | 录音页；功能键长按 1.5s 打点 |
| 状态图标 | 电池 <15% 橙、充电加闪电；BLE 空心/实心；无 SD 卡红条 | — |

触控目标：可点区域 **≥48×48px**；主操作 ≥64px。无 hover 态；按压态=缩放 0.95 或加深 10%。

## 4. 无障碍（AX）与可测试性（Mac）

**双目标**：① VoiceOver 基本可用；② **P0 流程 100% 可由 AX 树驱动**（不依赖坐标/截图识别），
供 AI 助手与自动化做手工/回归测试。

### 4.1 规则（强制）

- **R1 标识符**：所有可交互控件设 `accessibilityIdentifier`，命名 `{page}.{name}[.{qualifier}]`（lowerCamel）。
  页面前缀：`device.` / `library.` / `console.` / `settings.` / `sidebar.` / `common.`。
- **R2 稳定 id**：动态列表行用**稳定业务 id**（如文件名），禁止用行索引。
- **R3 标签**：图标按钮必须有中文动词短语 `accessibilityLabel`（"连接设备"、"下载所选"）。
- **R4 值**：进度/开关/滑块暴露 `AXValue`（0-1 / bool）；状态徽标为可读静态文本（测试可断言）。
- **R5 自定义绘制**（波形、电平）：包一层 `accessibilityElement`，暴露 label + value（如播放进度 0-1）。
- **R6 真控件**：行内操作必须是真实 button，不靠双击/手势等隐式交互。
- **R7 键盘可达**：Full Keyboard Access 下所有功能可操作；快捷键：⌘1/2/3 切侧栏页、⌘D 下载所选、
  ⌘R 刷新、空格 播放/暂停、⌘←/⌘→ ∓15s、⌘, 设置。
- **R8 Toast**：identifier `common.toast`，文本可被轮询断言。
- **R9 容器 id 吞并**（2026-10-18 实录，CI run 39096993559）：带 `accessibilityIdentifier` 的
  Group/容器会被 SwiftUI 合成为单个 AX 元素，**其内部子视图的 id 全部被吞并不可达**
  （同族陷阱：列表行 `children: .contain` 合并）。规则：容器 id 与其内部元素的 id 必须
  互斥分配——两态视图把各自 id 挂到对应分支上（如 `console.logTable` 挂非空分支的
  logList、`console.emptyState` 挂空态分支），不要把父 id 罩在带子 id 的子树上。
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
14. 新增/修改手表 UI 文案（main/ui/*.c 的字符串字面量）必须同步
    `firmware/tools/font_gen/charset.txt` 并重跑 `gen.sh` 重新生成字体子集；
    `cd firmware/test_host && make fontcheck`（已挂进 `make test`）做构建期拦截——
    除比对中文/非 ASCII 词表外，还直接检查 num56/num64 生成物包含 `0-9:-`，
    并校验 `0–9` advance 一致且字形在固定位宽内居中；缺字或比例数字回潮均报错
    （M5.3 实机"继续"豆腐块事故设立的防再发机制，M5.4 未对时 `--:--` 缺连字符、
    后续时间数字左右跳动后补门禁）。
    固定百分比 + 列间隙组合——LVGL flex 无 shrink，122×3+16=382>370 的 12px 溢出会被
    父边界硬裁（M5.1 主页右小件卡右圆角被裁的实机案例）。

## 7. 图版（实现对照用）

| 图版 | 内容 |
|---|---|
| [`design-system/ds-tokens.png`](design-system/ds-tokens.png) | 色彩 / 字体 / 间距圆角 / 动效令牌 |
| [`design-system/ds-mac-components.png`](design-system/ds-mac-components.png) | Mac 组件库（含状态与关键测量） |
| [`design-system/ds-watch-components.png`](design-system/ds-watch-components.png) | 手表组件库（410×502 1:1 解剖 + 组件） |
