# Beecord Studio Windows 版规划（Issue #26）

> 状态：**草案 v0.1（2026-12-21，待评审）**，关联 [Issue #26](https://github.com/scottli139/beecord/issues/26)。
> 平台方案暂按**方案 A**：对外支持 Windows 11 22H2+；Windows 10 22H2 仅尽力兼容、不承诺。
> 本文是 Windows 客户端首版的规划与决策记录。产品交互、设计令牌与视觉实现仍须先按
> [`ux-design.md`](ux-design.md)、[`DESIGN_SYSTEM.md`](DESIGN_SYSTEM.md) 补齐 Windows 原型并评审后再实施。
> 上游约束：[`studio-tech-design.md`](studio-tech-design.md)、[`TESTING.md`](TESTING.md)、
> [`BUZZLINK.md`](BUZZLINK.md)、[`CODING_STANDARDS.md`](CODING_STANDARDS.md)、[`BRAND.md`](BRAND.md)。

## 1. 背景与目标

目前 Beecord Studio 仅提供 macOS 版本（当前 0.5.4 / build 17，macOS 15+，SwiftUI + Swift 6）。
Issue #26 要求提供 Windows 版客户端，核心录音管理与设备同步体验与 macOS 保持一致：

- 支持设备连接、断线重连与录音同步；
- 支持录音库浏览、音频播放与导出；
- 提供 Windows 安装包及基本使用说明；
- 核心流程有对应自动化测试或实机验收记录。

当前状态：**尚无 Windows 代码与原型**；本文仅完成方案规划，实施从 W0/W1 开始。

## 2. 决策记录

| 项 | 决策 | 状态 |
|---|---|---|
| 支持平台 | **方案 A**：官方支持 Windows 11 22H2+（x64 为主；ARM64 视 W1 实测决定是否纳入）；Windows 10 22H2 仅尽力兼容，不写入支持承诺与验收矩阵；不支持 Windows 10 21H2 及更早、Windows 7/8 | 暂定 |
| 技术栈 | `.NET 10 LTS + C# + WinUI 3`（Windows App SDK 2.7.2 稳定版，锁定版本）；协议/同步/音频/Sim 核心为独立 `BuzzLink.NET` 类库；W1 spike 若 WinUI 3 不达标（打包、UIA、媒体能力）则降级 WPF，核心层不变 | 暂定，W1 后定稿 |
| 不采用 | Swift on Windows（缺 SwiftUI/CoreBluetooth/AVFoundation）；Qt 6 / Electron / Tauri 暂不作为首选（依赖、许可、原生 UIA 与维护成本；Qt 仅在未来明确支持 Linux 时重新评估） | 已分析 |
| 共享核心 | C# 重写 `BuzzLinkCore` / `BuzzLinkSync` / Sim，与 Swift/固件共用同一份 JSON 测试向量与 `BUZZLINK.md`；不复制向量文件 | 规划 |
| 数据兼容 | Windows 录音库沿用 `<root>/Library/<recording-id>/` 布局与 `meta.json` schema 3（ISO8601）；写入时保留未知字段；不删除/篡改 macOS 生成的 `transcript.json`、`History/` 等文件 | 规划 |
| 默认库路径 | `%LOCALAPPDATA%\Beecord`（大文件不放 Roaming），允许用户选择自定义库根目录 | 规划 |
| 首版范围 | 见 §3：P0 为连接/重连/同步、录音库浏览、播放、导出、精简设置、安装包与文档；转写、用药提醒、固件 OTA、协议控制台、自动更新等后置 | 待评审确认 |
| 设计先行 | 编码前必须补齐 Windows UX 文档、`DESIGN_SYSTEM.md` Windows 章节与 `docs/prototype/` 可点击原型并评审；没有原型不实现 | 强制 |
| 发布 | 首版手动下载安装、无应用内自动更新；代码签名与版本序列待确认（§10） | 待确认 |

### 2.1 平台方案 A 说明

- **Windows 11 22H2+**：官方支持与验收基线；使用 WinUI 3 / Windows App SDK 2.x 的完整能力。Windows 版本本身仍按其生命周期维护，已结束生命周期的 Windows 11 版本虽保持技术兼容，但不承诺后续修复。
- **Windows 10 22H2**：Windows App SDK 2.x 技术上兼容 Windows 10 1809+，但微软明确仅在仍处于生命周期的 Windows 版本上支持 Windows 应用 SDK；Windows 10 家庭版/专业版已于 2025-10-14 结束支持（消费者 ESU 至 2026-10-13）。因此 Win10 22H2 仅作为“尽力兼容”：不得依赖 Win11 专属能力，不纳入验收矩阵，不承诺问题修复。
- **更老系统**：不支持；不为此降级 .NET 版本或重构技术栈。
- **ARM64**：当前开发/验收机为 Windows ARM64；Windows App SDK 2.7 支持 ARM64，但 BLE、媒体与安装包需在 W1/W6 实测后决定是否随首版发布 `win-arm64` 产物（默认先保证 `win-x64`）。

## 3. 首版范围

### 3.1 P0（首版必须具备）

| 模块 | 内容 |
|---|---|
| 设备连接 | 启动自动扫描/连接（按 BuzzLink Service UUID 过滤，名称仅展示）；连接中、未发现设备空态与“重新扫描”；蓝牙关闭/未授权面罩 + 打开系统设置；设备信息卡（型号/固件/电量/存储条）；侧栏连接状态脚标 |
| 断线重连 | 与 macOS 相同状态语义：活动同步异常断线自动重连（退避 `[1,2,4,8,10,10,10]s`）；空闲会话被设备休眠断开回 idle 不自动重连；首连失败不自动重试；取消合作式 `DL_ABORT` 并有界收敛 |
| 录音同步 | 设备文件表（勾选、起录时间、时长、大小、状态）；全选、下载所选、自动同步开关（默认开启）、刷新；分页列表；下载整体进度/速率/ETA/取消；整文件 CRC 校验；`.partial` 清理；重复同步按 recordingID/旧来源键幂等；自动对时 `TIME_SET`（失败降级）；低电量/存储将满告警；同步完成刷新录音库 |
| 录音库 | 三栏结构（Source List 可折叠 216↔72、录音列表按录制时间新→旧、详情）；空库/未选择空态；重命名；单条删除（二次确认，默认焦点取消）；录音元数据与时间展示（未知态明确显示“未知”）；转码状态（待转码/转码中/失败+重试） |
| 播放 | 入库即转码 + 存量补转 `ogg → m4a`（AAC 48 kbps，48 kHz）；波形（10ms min/max 基线 + 金字塔、20ms/柱、-60~0 dBFS 映射、6 秒居中视口、当前范围/总时长反馈）；播放/暂停、±15s、1×/1.5×/2×（变速不变调）、点击/拖动 seek；自然播完回起点并保持 paused、可直接重播 |
| 导出 | 导出 m4a / wav / ogg（原始）；系统保存对话框 + 覆盖确认；Windows 非法文件名清理；成功/失败 Toast；“在资源管理器中显示” |
| 设置（精简） | 录音库目录选择与切换；关于/版本；必要的通用选项；开发者模式等后置 |
| 安装与文档 | Windows 安装包、卸载、开始菜单快捷方式；中文使用说明（安装、蓝牙前置、首次连接、库位置、导出、卸载） |
| 质量 | xUnit 单测/集成测试、Sim 故障注入、UIA 自动化主流程、截图对比、实机验收记录；协议向量与 macOS/固件共用 |

### 3.2 P1（首版后按优先级排期）

- 设备文件批量删除（`FILE_DELETE` 协议已存在，移植客户端与 UI）；
- Studio 辅助固件 OTA（Ed25519 验签、A/B 槽、失败恢复；2.16 用户可能需要，优先级待确认）；
- 录音库多选与本地批量删除；
- 历史录制时间手动修正；
- 完整设置窗口（通用/AI 服务/转写/关于）；
- 云端转写（OpenAI 兼容接口 + 凭据管理）与转写 Markdown 导出；本地转写需 sherpa-onnx Windows 运行时/模型适配；
- 用药提醒（2.16 功能，模块较大，建议单独立项）；
- 应用内自动更新；协议控制台；英文 i18n。

### 3.3 明确不做（首版）

- AI 纪要生成（macOS 当前仍未实现，仅设置与占位）；
- 回收站；多设备发现卡片列表（macOS 同样为 P1）；实时转写；
- 非 BuzzLink 设备接入。

## 4. 技术方案

### 4.1 工具链与工程形态

- **语言/运行时**：C# + XAML，.NET 10 LTS（.NET 11 已发布但为 STS，不采用）。
- **UI 框架**：WinUI 3，随 Windows App SDK 2.7.2 稳定版（2026-12-08）交付；不使用 experimental 包；新控件（TableView/Charts/InkCanvas 等）仍为实验 API，不纳入首版。
- **SDK**：Windows SDK 10.0.26100.x / 28000.x；目标 TFM 采用 `net10.0-windows10.0.26100.0`，`TargetPlatformMinVersion` 设为 `10.0.22621.0`（Windows 11 22H2，方案 A 最低版本）。
- **IDE/工具**：主开发用 Visual Studio 2026（18.x）并安装“WinUI 应用开发”工作负载；CI 与轻量开发可用 `dotnet` CLI（`dotnet new` / `dotnet build` / `dotnet publish`）配合 WinApp CLI（公共预览）与 VS Code 扩展（公共预览）；WinUI 3 当前没有 XAML 可视化设计器，界面手写 XAML 并用原型/截图/UIA 校验。VS Code/WinApp CLI 属预览工具，不进入生产构建硬依赖。
- **打包**：首版采用未打包 + 自包含（`WindowsAppSDKSelfContained`）+ MSI/EXE 安装器（Inno Setup 或 WiX），避免 MSIX 证书/旁加载门槛；如后续选择 MSIX 再单独评估蓝牙能力声明与签名。安装包与签名方案在 §10 确认。
- **CI**：新增 `windows-test.yml`（GitHub Actions `windows-latest`）：构建、xUnit、Sim 集成测试、必要的 UIA 冒烟（UIA 在 CI 桌面会话中的稳定性于 W1 验证）；发布工作流首版可先手动构建安装包，稳定后再自动化。
- **目录**（与 `apps/mac/` 平行）：

```
beecord/apps/windows/
├── BeecordStudio.sln
├── src/BuzzLink.Core/       # 帧/CRC/重组/OggDemuxer/常量/模型/向量
├── src/BuzzLink.Sync/       # Client、BLE/Loopback Transport、SyncEngine、LibraryStore/Catalog、RecordingMeta
├── src/BuzzLink.Audio/      # 转码、波形金字塔、播放引擎、导出
├── src/BuzzLink.Sim/        # SimEngine + 故障注入 + loopback 服务
├── src/BeecordStudio.Win/   # 窗口、页面、DS 组件、ViewModel
├── tests/                   # xUnit；通过构建链接复用现有测试向量与音频夹具，不复制
├── installer/               # MSI/EXE 安装脚本
└── tools/
```

### 4.2 平台映射

| 能力 | macOS 现实现 | Windows 方案 | 风险 / 验证点 |
|---|---|---|---|
| UI | SwiftUI + AppKit + 自定义 DS 组件 | WinUI 3 + 自定义 DS 组件（XAML 手写） | 设计还原、深浅色、DPI、自定义标题栏；UIA 自动化可达性；W1 spike 验证打包/UIA |
| BLE | CoreBluetooth 扫描/连接/MTU 247/write-without-response/notify/背压 | WinRT `Windows.Devices.Bluetooth`（AdvertisementWatcher/DeviceWatcher、GATT、Notify、WriteWithoutResponse） | Windows 由系统管理连接间隔/PHY；MTU 协商值可能不同，按实际 ATT PDU 计算分片（最低接受 185）；吞吐、并发写、断连重连、蓝牙关闭/无权限/无适配器需实测 |
| 协议/Sync | Swift `BuzzLinkCore` / `BuzzLinkSync` | C# `BuzzLink.NET` 移植；共享 JSON 测试向量 | 第三份协议实现（Swift/固件 C/C#）漂移风险；用向量回放与状态机测试锁死；协议变更先改 `BUZZLINK.md` 与向量 |
| 虚拟设备/联调 | BuzzLinkSim（loopback TCP 40404 + BLE 外设 + 故障注入） | 移植 SimCore + loopback 服务（TCP 127.0.0.1:40404）为主；BLE 外设可选 | 覆盖 `TESTING.md §5` 故障注入矩阵；CI 不依赖硬件 |
| 音频 | AVFoundation + CoreAudio Opus 解码 + AVAudioEngine（`AVAudioUnitTimePitch` 变速不变调） | Ogg demux 移植 + Opus 解码（libopus 或纯 C# Concentus）+ AAC 编码/播放（Media Foundation）；播放引擎与波形抽取自研 | 最大技术风险：Opus 解码、AAC 48 kbps/48 kHz 参数、长音频 seek、倍速不变调、自然播完状态机；W1 先用现有 `sample-05s/30s/120s.ogg` 夹具 spike |
| 存储/设置 | Application Support + security-scoped bookmark | `%LOCALAPPDATA%\Beecord` 默认 + 用户可选库目录；设置 JSON；目录选择器 | 路径长度、非法字符/保留设备名、Unicode 标题、跨盘目录、磁盘满、时区/时间显示 |
| 凭据 | Keychain | Windows Credential Manager / DPAPI（转写/AI 接入时启用） | 首版无云端功能，暂不实现 |
| 日志 | `os.Logger` | EventSource / 文件日志，分级与脱敏 | 禁止 `print`；保留诊断能力 |
| 自动更新 | Sparkle 2 + appcast + EdDSA | 首版无应用内更新；手动下载安装 | 后续评估签名清单/WinSparkle/自研更新器；不复用 Sparkle 语义 |
| 分发 | Xcode + DMG + Developer ID 公证 | `.NET` 发布 + MSI/EXE；GitHub Actions | Authenticode 证书与 SmartScreen；x64/ARM64 产物与版本序列待确认 |

### 4.3 共享核心与协议契约

- 移植范围：`BuzzLinkCore`（帧编解码、CRC-16/CCITT-FALSE、分片重组、`OggDemuxer`、常量、测试向量模型、`FrameLogBuffer`）；`BuzzLinkClient`（连接/命令/下载全流程、超时与重试、取消、状态流）；`SyncEngine`（自动对时、分页列表、diff、队列化下载、CRC、入库、进度模型、重连与取消语义）；`LibraryStore` / `FileLibraryStore`、`LibraryCatalog`、`RecordingMeta`、`RateEstimator`；`SimEngine` 与故障注入。
- 复用同一份 JSON 测试向量（`apps/mac/Packages/BuzzLink/Tests/BuzzLinkCoreTests/Fixtures/`）与音频夹具（`BuzzLinkAudioTests/Fixtures/`），通过构建链接引用，不复制副本；任何协议行为变更同时更新 `BUZZLINK.md`、向量与两端实现/测试。
- 消息与工具链常量集中单点定义；禁止魔法数（按 [`CODING_STANDARDS.md`](CODING_STANDARDS.md)）。

### 4.4 音频契约

- 导入即转码 `ogg → m4a`（AAC 48 kbps，48 kHz 单声道），保留 `audio.ogg`；临时产物 `tmp-<名>.m4a`，完成后同卷原子移动，失败保留原文件并支持行内重试；存量缺 `audio.m4a` 自动补转（幂等）。
- 波形：`WaveformExtractor` 流式生成 10ms min/max 基线与多级金字塔，缓存文件 `waveform-pyramid-v1.bin`（magic `BWAVE001`）；固定 20ms/柱，固定 -60~0 dBFS 映射；`WaveformViewport` 统一可见范围、播放头与 seek 映射。
- 播放状态机与 macOS 对齐：播放/暂停、±15s、1×/1.5×/2×（变速不变调）、seek；自然播完回 0 并保持 paused，显式停止才回 idle。
- 导出：m4a（直拷）、wav（解码 PCM）、ogg（原件）；默认文件名清理 Windows 非法字符与保留名（`CON`/`NUL`/`AUX`/`PRN`/`COM1..9`/`LPT1..9` 等）。

### 4.5 数据与兼容契约

- 录音库布局与 macOS 一致：`<root>/Library/<recording-id>/{audio.ogg, audio.m4a, meta.json, waveform-pyramid-v1.bin, ...}`；`meta.json` schema 3，日期 ISO8601；旧 schema 可读；recordingID 幂等键与旧来源键兼容规则一致。
- **未知字段保留**：Windows 写回 `meta.json`（重命名等）时必须保留无法识别的 JSON 字段，避免丢失 macOS 写入的转写等元数据；以 macOS 合成的库样本作为兼容夹具做 round-trip 测试。
- **波形缓存**：优先实现并文档化 `BWAVE001` 二进制格式以与 macOS 共用；若格式差异无法保证兼容，则 Windows 使用独立缓存文件名，禁止破坏 macOS 缓存。W4 决策并写入本文件/技术设计。
- 禁止修改或删除 Windows 首版不展示的转录文档、历史目录等文件。

### 4.6 设计与无障碍（UIA）要求

- 遵循 [`DESIGN_SYSTEM.md`](DESIGN_SYSTEM.md) §1 令牌与防跑偏规则；新增 Windows 章节定义字体（Segoe UI / Microsoft YaHei UI）、色彩/深浅色映射、控件与 DS 组件映射。
- 无障碍对应 macOS AX 规则 R1–R10：
  - 所有可交互控件设置 UIA `AutomationId`，沿用 `{page}.{name}[.{qualifier}]`（lowerCamel）命名；
  - 动态列表行使用稳定业务 id；图标按钮有中文 `Name`；进度/开关/滑块暴露数值模式（Value/RangeValue）；
  - 波形自绘控件封装 UIA peer（label + value）；行内操作使用真实按钮；
  - 全键盘可达；快捷键从 ⌘ 映射为 Ctrl（Ctrl+1/2/3 切页、Ctrl+, 设置等，具体在 UX 文档定稿）；
  - Toast 固定 id；语义色对比度政策与豁免登记制度同步建立。
- 布局/样式改动必须实拍窗口截图并与原型同场景对比（对应 `TESTING.md §4.5`）。

## 5. 设计先行交付物（W0，必须评审）

1. `docs/STUDIO_WINDOWS_PLAN.md`：本文档（架构、范围、数据契约、测试与发布规划）。
2. `docs/ux-studio-windows.md`：Windows 信息架构与交互（与 `ux-design.md` 同源）；Windows 窗口/菜单/快捷键；文案替换规则（Finder→资源管理器、Mac→电脑/Windows 等）；Windows 特有异常状态。
3. `docs/prototype/studio-windows.html`：单文件 HTML 可点击原型，覆盖全部 P0 场景与浅色/深色；渲染 PNG 存入 `docs/images/` 并读图检查；同步写入 UX 文档。
4. `docs/DESIGN_SYSTEM.md` 增补 Windows 章节（令牌复用、组件映射、UIA 规则与豁免表）。
5. `docs/TESTING.md` 增补 Windows 测试门禁、自动化命令与 L4 实机清单。

## 6. 测试与验收

| 层级 | 范围 | 手段 |
|---|---|---|
| L1 单元 | Core（帧/CRC/重组/OggDemuxer/向量）、Sync、Audio、ViewModel | xUnit；复用现有 JSON 向量与音频夹具 |
| L2 组件 | BLE 会话状态机（Sim 传输）、下载重组、SyncEngine、转码/波形/播放器状态机、LibraryCatalog | Sim loopback + 故障注入矩阵（丢块/限速/中途断连/取消/CRC 失败/4003 等） |
| L3 端到端 | 启动→连接→列表→同步→校验→库→播放/seek/倍速/播完重播→导出；删除/重命名；异常路径 | UIA 自动化（FlaUI/Appium Windows Driver）；对应 macOS AX 场景；截图与原型同场景对比；Accessibility Insights 审计 |
| L4 实机 | 2.06 与 2.16 开发板（0.5.8 / build 618）真实 BLE 链路 | 扫描/连接/信息/列表/自动同步/CRC/取消/断连重连/休眠；长文件；库重开持久化；导出文件校验；记录日志与结果 |

验收对应 Issue #26：

| Issue 验收标准 | 验收证据 |
|---|---|
| Windows 用户可以完成安装并正常启动 | 干净 Windows 11 22H2+ 虚拟机（x64；ARM64 若纳入）安装→启动→深浅色/DPI→卸载；实机记录与截图写入 `TESTING.md` |
| 连接→同步→播放→导出基本闭环 | CI Sim 全流程（无硬件）+ 双板实机验收；导出 m4a/wav/ogg 可解码/时长/大小校验 |
| 核心流程有对应测试或实机验收记录 | xUnit/Sim/UIA 测试结果、实机日志、截图对比、发布说明；测试向量与 macOS/固件共用 |

补充专项测试：macOS 库样本兼容与未知字段保留；蓝牙关闭/无权限/无适配器；目录无权限/磁盘满/路径过长/Unicode 标题；损坏 Ogg 不崩溃且保留原件；长音频流式处理内存约束。

## 7. 实施阶段

> 估时为 1 名熟悉 Windows 桌面开发工程师的粗估，不含 P1 功能；以 W0/W1 结果校准。

| 阶段 | 内容 | 验收门 | 粗估 |
|---|---|---|---|
| W0 方案与原型 | 本文档定稿、Windows UX 文档、原型、设计系统 Windows 章节、范围与开放项确认 | 用户评审通过；原型截图检查 | 2–3 人日 |
| W1 技术 Spike | ① 音频：Ogg Opus 解码、AAC 48k m4a、seek、倍速不变调、波形/导出，用现有夹具对比；② BLE：双板实机扫描/连接/MTU/吞吐/notify/重连/权限；③ WinUI 3 打包、UIA 自动化、CI 可行性 | Spike 报告；WinUI 3/WPF 定稿；依赖评审 | 4–6 人日 |
| W2 协议核心 | `BuzzLink.NET` Core：常量/CRC/帧/重组/OggDemuxer/模型/向量；xUnit 回放全部现有向量 | L1 全绿；与 Swift/固件逐项一致 | 4–6 人日 |
| W3 Central + Sim + Sync + Library | WinRT BLE/Loopback Transport、Client 状态机、Sim + 故障注入、SyncEngine、LibraryStore/Catalog、RecordingMeta schema 3、库路径配置 | L1+L2 全绿；兼容夹具与未知字段保留测试 | 7–10 人日 |
| W4 音频服务 | 转码队列、波形金字塔/视口、播放器状态机、导出 m4a/wav/ogg | 音频测试与夹具对比；缓存兼容策略落地 | 4–6 人日 |
| W5 UI + ViewModel | 令牌/DS 组件、主窗/侧栏、设备页、录音库三栏、播放器/波形、导出菜单、删除确认、精简设置、Toast/空态/错误态、快捷键、UIA 标识、深浅色/DPI | 按原型逐场景通过；UIA 树自检与截图自检 | 8–12 人日 |
| W6 集成测试与实机验收 | UIA 主流程；Sim 全流程；双板实机；数据兼容；异常路径 | `TESTING.md` 记录；Issue 验收项逐条确认 | 4–6 人日 |
| W7 安装包与发布 | 安装器、图标/版本信息/许可、卸载；`windows-test.yml`；发布说明/文档；GitHub Release + ModelScope 镜像 + `/dl/` | 干净虚拟机安装/启动/全流程/卸载；发布记录 | 3–4 人日 |

建议节奏：W0 先交评审；W1 结束做 go/no-go（音频倍速、BLE 吞吐、UIA/打包任一不达标即调整或降级 WPF）；W2–W4 核心层先于 UI 用测试驱动完成。

## 8. 发布、签名与更新

- **产物命名**：`Beecord-Studio-<version>-windows-x64.exe`（如确定 ARM64 再增加 `-windows-arm64.exe`）；与现有固件/Studio 资产一同纳入 `SHA256SUMS.txt`，发布到 GitHub Release 与 ModelScope 镜像，并经 `beecord.beeuc.com/dl/` 提供跳转（是否纳入现有下载统计待确认）。
- **版本号**：建议与 Studio 共享产品版本序列，或独立版本序列；需确认后在发布文档固定（§10）。
- **代码签名**：建议采购 Authenticode OV/EV 证书并在 CI 签名，避免 SmartScreen 拦截影响“可安装”验收；若暂不签名，安装说明需明确未知发布者提示，并将其列为已知限制（不能写成免警告）。
- **自动更新**：首版不做应用内自动更新；后续如实现，须单独设计签名清单/验签/关键任务等待，不复用 Sparkle appcast。
- **发布说明**：新增 `docs/releases/<version>.md`，写明支持的固件版本、支持系统（Windows 11 22H2+；Win10 22H2 仅尽力兼容）、已知限制（无转写/用药/固件 OTA/自动更新等）与验收记录。

## 9. 风险与对策

| 风险 | 对策 |
|---|---|
| 音频链（Opus/AAC/倍速不变调/seek）不达标 | W1 先 spike；依赖先评审；用现有夹具与 macOS 结果对比；必要时调整时间伸缩方案并由用户决策 |
| Windows BLE 行为差异（MTU、吞吐、驱动/权限） | 双板实机实测；按协商 PDU 计算分片；覆盖蓝牙关闭/权限/重连异常；Sim/loopback 作为 CI 主通道 |
| 协议第三实现漂移 | 单一 JSON 向量与 `BUZZLINK.md`；协议变更先改文档与向量并双端回归 |
| macOS↔Windows 数据兼容/丢字段 | 冻结数据契约；未知字段保留；兼容夹具 round-trip；波形缓存格式文档化或隔离 |
| WinUI 3 工具链成熟度（无 XAML 设计器、打包、UIA 稳定性） | 锁定 WASDK 稳定版；自定义 DS 组件按原型/截图自检；FlaUI/UIA 场景化验证；保留 WPF 降级路径 |
| 未签名安装包 SmartScreen | 采购签名证书并在 CI 签名；或文档明确说明并在干净 VM 验收 |
| ARM64 支持未验证 | 首版先保证 x64；ARM64 经 W1/W6 实测后再决定是否发布 |
| 双平台长期维护成本 | 清晰分层与契约测试；P1 功能按优先级排期，保持状态如实记录 |

## 10. 待确认事项

1. **首版 P0 范围**是否按 §3.1 确认？设备文件批量删除、固件 OTA、录音库批量删除、用药提醒等是否全部放入 P1（其中固件 OTA 对 2.16 用户可能较重要，请确认优先级）？
2. **ARM64 产物**是否需要在首版发布（本机为 Windows ARM64；默认先发布 x64，ARM64 实测达标后再定）？
3. **代码签名证书**是否采购？首版是否接受“手动下载安装、无应用内自动更新”？
4. **版本号与发布节奏**：Windows 版跟随 Studio 版本序列还是独立版本序列？
5. **安装包形态**：MSI 还是单 EXE（Inno Setup），有无企业管理/静默安装要求？
6. **下载入口与统计**：Windows 安装包是否纳入现有 `/dl/` 下载统计与 ModelScope 镜像目录（命名规则随版本目录）？
7. **波形缓存格式**：是否接受 W4 冻结并文档化 `BWAVE001` 格式以与 macOS 共用，或允许 Windows 使用独立缓存名？

## 11. 参考文档

- 产品与交互：[`ux-design.md`](ux-design.md)、[`DESIGN_SYSTEM.md`](DESIGN_SYSTEM.md)、[`BRAND.md`](BRAND.md)
- 技术架构：[`studio-tech-design.md`](studio-tech-design.md)、[`BUZZLINK.md`](BUZZLINK.md)
- 开发规范：[`CODING_STANDARDS.md`](CODING_STANDARDS.md)
- 测试：[`TESTING.md`](TESTING.md)
- 发布与更新：[`APP_UPDATE_PLAN.md`](APP_UPDATE_PLAN.md)、[`RELEASE_MIRRORS.md`](RELEASE_MIRRORS.md)、[`MODEL_DOWNLOADS.md`](MODEL_DOWNLOADS.md)
- 上游议题：[Issue #26 — 支持 Windows 版本 Beecord Studio 客户端](https://github.com/scottli139/beecord/issues/26)
