# Beecord Studio 技术设计（macOS）

> 状态：**v1.21（2026-12-18，录音库多选与本地批量删除已实现）**：交互按 v1.33 原型落地；
> `LibraryCatalog.applyLocalRemovals` 批量移除并单次落盘，`applyLocalUpdate` 对已删目录防复活；
> `LibraryViewModel` 统一单条／批量删除管线（主线程外删除、逐条结果、失败保留与重试、在飞任务取消与恢复）；
> `LibraryView` 接入共享组件与独立 AX id。
> v1.19（2026-12-07，设备文件批量删除已实现）：FILE_DELETE、SyncEngine 串行删除与
> 断连对账、Studio 设备页交互及故障注入均已落地；测试规模与实机证据见 TESTING 和项目任务计划。
> v1.17（2026-12-03，实现一致性复核）：同步当前六个 SwiftPM 测试 target、32 个 Xcode 场景、
> 本地/云端转写实现与 AI 纪要占位状态；修正目录、波形缓存、窗口结构和测试口径。
> 主窗口恢复真实 AX 标题；三个透明几何锚点按精确 id 登记 Other 角色限制，不使用匿名容器宽泛豁免。
> v1.16（2026-12-03）：`DSProgressSlider` 改用原生 `Slider`，提供真实 `AXSlider` 与连续 `AXValue`；macOS 26 隐藏圆钮，旧系统保留原生外观。录音行增加显式状态标签，覆盖播放、转码与转写状态。
> v1.15（2026-12-03）：详情、品牌头与侧栏使用透明 AX 几何锚点承载容器 id 和真实外框，子控件保持独立标识；修复播放器 id 被 `library.detail` 吞并，以及顶栏／侧栏 AX frame 退化为内容尺寸的问题。
> v1.14（2026-12-03）：品牌头保持 52pt，纵向调整为 22＋28＋2pt；`DSSidebarIconView` 集中使用 20pt 功能图标与 22pt 折叠图标，点击区域仍分别为完整导航行与 28pt。Logo、间距、侧栏宽度和业务状态不变。
> v1.13（2026-12-03）：`SidebarView` 在原 52pt 品牌头内以 20＋28＋4pt 纵向分配放置红绿灯安全区与 Logo／折叠按钮行；`MainWindow` 不再绝对定位按钮。`DSSidebarIconButton` 复用 DS 状态样式，侧栏使用随 Asset Catalog 打包的 Phosphor Regular SVG，统一 18pt 和模板色。
> v1.12（2026-12-03）：局部波形增加“当前范围／总时长”反馈；`WaveformViewport` 统一绘制与 seek 时间映射，播放进度按同一居中规则校正视口。时间刻度按可见跨度与可用宽度选择间隔，短录音支持小数秒。
> v1.11（2026-12-02）：主窗在最外层忽略顶部安全区，折叠按钮和唯一一条 52pt 贯通横线共享坐标系；“录音库”与详情标题左对齐。DSMenuButton 使用 DSButton 触发器 + NSView 锚点 + 原生 NSMenu，菜单行为与 AX id 不变。详情正文上方改固定间距，避免两个 Spacer 平分剩余高度。自然播完回起点并保持 paused，可直接重播。
> v1.10（2026-12-02）：录音库采用 macOS 原生三栏、96pt 无卡片波形与正文优先布局；Source List 支持 216↔72 图标折叠且保留业务状态。
> v1.9（2026-12-02）：录音库采用 macOS 原生三栏与正文优先布局。
> v1.8（2026-12-02）：录音库改为左右独立列头、128pt 紧凑播放器与正文剩余高度卡片；自然播完回起点并保持 paused，可直接重播。
> v1.7（2026-12-01）：播放器改为固定 20ms 绝对时间柱、6 秒居中连续流动视口与同步总览播放头；加载期生成细节/总览峰值，播放中不再动态聚合。
> v1.6（2026-11-22，实施中）：接入 BuzzLink v0.3 录音逻辑身份与起录元数据；
> `meta.json` schema 3，recordingID 去重、旧来源键兼容、原始 UTC 偏移显示、provider 中立转写契约；
> 历史时间未知/内联手动编辑
> 经原型评审后落地（`RecordingTimeCard`，人工值不写回设备）。包测试 234 用例通过。
> v1.5（2026-10-18）：T7 已交付——协议控制台全量（`FrameTapTransport` 旁听装饰器、
> `FrameLogBuffer` 环形缓冲、`BuzzLinkClient.sendRaw`、ConsoleViewModel/ConsoleView 全量 UI）、
> 控制台流 UITest 4 用例（合计 17）。包测试 **215 用例**（2 个活体冒烟 skip）、UITest 17 用例全绿。
> §5.4 补 T7 落地注记（AsyncStream 单播坑→重建转发流、聚合折叠 ≥4、导出零 schema 变更、
> 弹层 AX 不可靠→内联面板——TESTING §4 已固化）。
> v1.4（2026-10-17）：T6 已交付——`BuzzLinkAudio` 新 target（Ogg demuxer 在
> Core、转码链/PlayerEngine/波形/导出在 Audio）、`LibraryCatalog` 对账 + manifest 缓存、
> 库页全量 UI（平铺录音行/重命名/自绘删除确认/详情播放器/Tab 占位）、存量补转幂等（实测闭环）、
> 库流 UITest 4 用例（合计 13）。包测试 199 用例（2 个活体冒烟 skip）、UITest 13 用例全绿。
> §5.1/§5.3 补 T6 落地注记（已知偏差：解码走 AVAudioConverter 逐包喂入、产物 48 kHz AAC、
> 临时产物 `tmp-<名>.m4a`、自绘确认对话框、波形 3pt 条 + 2pt 间隙自适应聚合）。
> v1.3（2026-10-16）：UI 对齐原型定稿——设备页空态布局、侧栏品牌头 + 连接状态脚标 +
> 脚标设置入口（交互与令牌见 ux-design / DESIGN_SYSTEM §2.1，布局自检流程见 TESTING §4.5）；
> 本文口径修正：包测试 164 用例（2 个活体冒烟 skip）、BLE 跨机实测 ≈39.8 KB/s（T5 闭环）、
> §5.3 对账/manifest 缓存归属 T6。下一步 T6/T7。
> v1.2（2026-10-16）：T5 已落地——BuzzLinkSync 包 target（LibraryStore/SyncEngine）、
> 设备页全量 UI + 设置（传输方式/安全书签）+ 设备流 UITest（UITestSimServer 进程内设备源，9 用例全绿）。
> v1.1（2026-10-15）：T0.5/T1/T2/T3/T4 已落地。
> v1.0（2026-10-14）评审通过：总体形态与 PlayerEngine 决策按本方案执行；
> AI 预设 Kimi 默认模型改为 `kimi-k3`，见 §5.5。
> 上游依据：[`ux-design.md`](ux-design.md)（交互定稿）、
> [`DESIGN_SYSTEM.md`](DESIGN_SYSTEM.md)（令牌 + AX 规则 R1-R8）、[`BUZZLINK.md`](BUZZLINK.md)（协议规范）、
> [`BRAND.md`](BRAND.md)（品牌资产）。实施约束：[`CODING_STANDARDS.md`](CODING_STANDARDS.md)、
> [`TESTING.md`](TESTING.md)。
> 已决工程参数：部署目标 **macOS 15**；原生 `.xcodeproj` 入库；仓内签名为 Manual + ad-hoc
> （CI 用 `CODE_SIGNING_ALLOWED=NO`；本地设备调试用命令行覆盖个人证书，签名信息不入库）；
> Bundle ID `com.beeuc.beecord.studio`；Swift 6.3 / SwiftUI。

## 1. 目标与范围

| 阶段 | 内容与当前状态 |
|---|---|
| **P0（已完成）** | 扫描/连接/设备信息、文件列表/勾选下载/自动同步、CRC 校验、录音库管理、播放器（局部波形/倍速）、协议控制台、AX 可测（UITests 主流程） |
| **转写（已实现）** | provider 中立契约、FireRedASR2-AED 本地转写与标点恢复、模型下载/校验/续传、OpenAI 兼容云端转写与逐次出域确认 |
| **后续（未交付）** | AI 纪要生成（T10）、英文 i18n；whisper.cpp 仅为候选，未接入 |
| 非目标 | Studio iOS/iPadOS 版、iCloud 同步、实时转写、多设备并发连接；BuzzLinkSim 另有 iOS/iPadOS target |

关键事实：音频链 spike（原 P0 风险 S1）**已提前完成并验证**，结论见 §5.1——最大技术不确定性已消除。

## 2. 工程形态

```
apps/mac/
├── BeecordStudio.xcodeproj          # 原生工程，入库
├── BeecordStudio/                   # App target（SwiftUI）
│   ├── App/                         # Window 场景、显式 HStack 分栏、侧栏与窗口生命周期
│   ├── Common/                      # DesignTokens / DSComponents / Toast / KeychainStore / 安全书签
│   ├── Features/{Device,Library,Console,Settings,Transcription}/
│   │                                #   设备同步、三栏录音库、播放器、控制台、设置与转写控制
│   └── Resources/                   # 品牌与 Phosphor 图标、原生 ASR 动态库及许可
├── BuzzLinkSim/                     # macOS + iOS/iPadOS 虚拟设备；BLE + loopback TCP
├── Packages/BuzzLink/               # 本地 SwiftPM
│   ├── Sources/BuzzLinkCore/        # 帧/CRC/向量/OggDemuxer/FrameLogBuffer（纯算法）
│   ├── Sources/BuzzLink/            # Central actor + BLE/loopback Transport + FrameTapTransport
│   ├── Sources/BuzzLinkSync/        # LibraryStore / SyncEngine / LibraryCatalog / RecordingMeta
│   ├── Sources/BuzzLinkAudio/       # 转码、PlayerEngine、波形金字塔与 WaveformViewport、导出
│   ├── Sources/BuzzLinkTranscription/ # Provider 契约、模型管理、文档存储、本地/云端转写
│   ├── Sources/BuzzLinkSimCore/     # SimEngine + 故障注入（纯逻辑）
│   ├── Sources/CArchive/            # 原生归档解压 C 接口
│   ├── Sources/BuzzLinkTestSupport/ # 测试支撑（不进 products）
│   └── Tests/                       # 六个 test target，共 286 项（2026-12-03）
└── BeecordStudioUITests/            # 25 个功能场景 + 7 个 Accessibility Audit，共 32 项
```

- P0 保持零三方 SwiftPM 依赖；本地转写已评审引入 sherpa-onnx 原生运行时与 CArchive，
  构建、许可与 CI 验证见 `tools/asr-bridge/`。模型按需下载，不作为仓库二进制提交。
- 并发模型：BLE 回调 → `AsyncStream`；UI 层 `@Observable`；下载/转写任务结构化并发。
- Sandbox 开启：`com.apple.security.device.bluetooth`、`com.apple.security.network.client`、
  `files.user-selected.read-write`（导出/模型目录选择）。Sim 同样开 Sandbox。
- 分发：GitHub 源码 + 用户自行构建；README 写清构建步骤（ad-hoc 签名即可本地运行，
  无需开发者账号；CI 亦按无证书构建）。

## 3. 总体架构

![架构图](images/studio-arch.png)

依赖规则：**UI 不直接触碰 CoreBluetooth**，设备交互只经 `BuzzLink`（Central 层，
唯一含 CoreBluetooth/Network 依赖的 SDK target）；`BuzzLinkCore` 仅依赖 Foundation（可在 Linux 跑单测）；
`BuzzLinkSim` 复用 `BuzzLinkCore` 帧层实现设备侧，与 Studio 互为对端——开发、联调、UITests 都不依赖硬件。

## 4. BuzzLink SDK

### 4.1 BuzzLinkCore（纯算法）

- 帧编解码：`BE EC` 魔数帧（type/session/channel/length/payload/crc16），含 notify 流粘包重组；
- CRC-16/CCITT-FALSE（查表法）；
- **OggDemuxer**（T6）：纯 Swift Ogg 页遍历/Opus 包提取（`pages`/`extractOpusPackets`），
  结构异常（版本错/seq 断裂/页跨度异常/截断）抛具名错误不 crash——转码链的输入侧；
- 测试向量 JSON 的 Codable 模型——**与协议控制台导出格式同一份 schema**（ux-design §3.5），
  控制台导出的会话可直接作为 `Tests/Fixtures` 回放。

### 4.2 BuzzLink（Central）

**T2 已交付**（2026-10-15）。实际形态：

- `BuzzLinkClient`（actor）：`connect/disconnect`、`ping`、`getDeviceInfo`、
  `listFiles(offset:limit:)`（分页）、`fileInfo(id:)`、整文件 `download(fileID:progress:)`
  （内置 BEGIN/CHUNK/END 全流程与重试；默认普通命令超时 5s、BEGIN 冷 CRC 超时 30s、块超时 10s、3 趟，均可注入）；
  状态流 `stateUpdates`：`idle → scanning → connecting → ready → downloading → verifying → ready`，
  断连收敛到 `disconnected`（自动重连策略在 SyncEngine 层决定）；
- `BuzzLinkTransport` 抽象：`LoopbackTransport`（NWConnection → 127.0.0.1:40404，同机主通道）
  + `BLETransport`（CBCentralManager 薄壳：扫描 → 连接 → 服务/特征发现 → MTU → ready，
  write-without-response + 背压；**跨机实测已闭环**：2026-10-16 Mac Central ↔ iPhone Sim
  ≈39.8 KB/s，实测中修复跨 actor 断言崩溃，见 TESTING.md §4）；
- **协议常量集中 `BuzzLinkConstants` 一处**，以 [`BUZZLINK.md`](BUZZLINK.md) 规范为准。

**T7 已补 `sendRaw`**（2026-10-18）：`sendRaw(_:awaitResponse:allocatedSession:) async throws
-> BuzzLinkFrame?`——任意构造帧的发送通道（session 由客户端分配并回调、awaitResponse 复用
pendingCommands/ResponseWaiter、超时沿用 commandTimeout、门控与高层命令同源）；协议控制台
预置命令与自定义 hex 共用。beginDownload/chunk 流/endVerify **细粒度命令 API 仍未做**
——T7 旁听链（FrameTapTransport）已覆盖"逐帧观察"需求，细粒度 API 留档按需再补；
`FILE_DELETE` 已于 2026-12-07 实现，其他写命令仍按需评估。

**T5 A 阶段已补合作式即时取消**（2026-10-16）：`downloadWithRetries`/chunk 循环头与
`runCommand` 返回后插 `Task.checkCancellation()`——取消即时中断在飞下载并走
`DL_ABORT` 清理（不再依赖 ≤10s 超时兜底）；SyncEngine 侧 `.cancelling` 态有界收敛
（默认 3s，超时兜底断开重连）。取消语义详见 BuzzLinkClient/SyncEngine 头注释。

**设备文件批量删除实现（v0.4，2026-12-07）**：

- Client 增加 `deleteFile(id:)`，复用控制通道、session 匹配与 5s 超时；不在 Client 内做批量循环。
- SyncEngine 新增 deleting 状态和串行队列，统一管理进度、确定错误停止与结果；断连自动重连只做
  INFO/TIME_SET/LIST 对账，不自动续删，剩余项必须重新选择与确认。
- 设备页复用现有文件表，勾选变为下载／删除共用选择；已校验行可选，下载与删除按钮分别计数。
- 安全副本判定沿用 recordingID／deviceID 来源键，并要求本地原始音频存在、非零且大小匹配；
  不只凭设备历史同步标记宣称 Mac 副本保留。
- 协议幂等、固件主提交顺序、测试矩阵和真实硬件验收以 BUZZLINK §8.6 与项目任务计划为准。
  Client、SyncEngine、Sim 与设备页代码均已实现；故障矩阵和实机证据见 TESTING 与项目任务计划。

### 4.3 可靠性策略（P0）

设备推流 + 块序号 + 整文件 CRC16 验收，失败整文件重下（T2 实现默认 3 趟，
含块/命令超时后的 DL_ABORT 重试）；块位图选择性重传留作协议演进点（P1+ 评估）。

### 4.4 测试

**当前测试矩阵（2026-12-03）共 286 项**：Core 65（帧/CRC/向量/OggDemuxer/FrameLogBuffer）+
SimCore 33（引擎 + 故障注入）+ Central 72（命令/下载/状态机/取消/sendRaw/FrameTapTransport）+
Sync 48（同步、恢复、进度、对时、录音身份、转写元数据与 LibraryCatalog）+
Audio 42（转码/导出/播放器/波形金字塔与 WaveformViewport）+ Transcription 26（Provider 契约、
本地/云端转写、模型下载校验与文档存储）。

默认运行有 3 项按环境跳过：BLE 活体冒烟需 `BLE_LIVE_SMOKE=1` 与对端设备，loopback 活体冒烟需
Sim 正在运行，2 小时波形基准需 `WAVEFORM_BENCHMARK_M4A`。其余测试不依赖蓝牙硬件。
CI 门禁 `mac-test`（GitHub Actions，macos-26 + Xcode 26.6）执行 SwiftPM 与 xcodebuild 两条命令；
`asr-bridge` 工作流另行验证原生转写桥和真实模型归档。测试总数是覆盖面快照，最新通过状态以
各次 Actions 结果为准，不把历史计数写成永久全绿承诺。

## 5. Studio app 服务层

### 5.1 PlayerEngine（关键决策）

**Spike 结论（2026-10-14 已实测，本机 macOS 26.5 SDK）**：

| 验证项 | 结果 |
|---|---|
| Ogg 页解封装（纯 Swift） | 可行（约 40 行） |
| CoreAudio **Opus 解码器**（16k/48kHz） | 存在；解码输出与 libopus 参考对齐 **93.4 dB SNR**，幅值一致 |
| CoreAudio Opus **编码器** | 不存在（不需要：设备端已编码，导出用 AAC/LPCM） |
| ffmpeg CAF muxer 写 opus | 不支持 |
| 手写 CAF-opus（AudioFileWritePackets） | 失败：第二包报 `'pty?'`（系统行为不稳定，放弃） |

**决策**：
1. **导入时一次转码** `ogg → m4a（AAC 48kbps）` 存库；播放、波形、导出、分享全部走 m4a
   （AVAudioFile / AVAssetReader，系统全场景兼容）；
2. 原 `.ogg` 保留在库目录，供"导出原始文件"；
3. 转码链：自研 Ogg demuxer → AudioConverter 流式解码 → AVAssetWriter（AAC）；
4. 播放：AVAudioEngine + AVAudioPlayerNode + AVAudioUnitTimePitch（1/1.5/2 倍速）；
   波形：AVAssetReader 分块取 min/max（长录音不整段驻留内存）；
5. 导出：`m4a`（直拷）、`wav`（解码 PCM 写入）、`ogg`（原件）。

弃用方案留档：CAF-opus 直读（系统支持不完整）；捆绑 ffmpeg（体积与签名复杂度高）。

**T6 落地注记**（2026-10-17，Phase A 实施偏差，均已实测）：

1. **解码载体**：demux 后用 **AVAudioConverter 逐包喂入**解码，非裸 AudioConverter——
   实测 AudioConverter 对 Opus 源静默空操作（noErr/0 输出、不调输入回调），哨兵 EOF
   还会被无限重试成 99% CPU；与 spike 结论同向的落法。
2. **产物规格**：统一 **48 kHz AAC**（系统 Opus 解码器原生输出 48k）；`meta.sampleRate`
   仍记源值 16k，时长误差 <50ms（round-trip 单测锁定）。
3. **临时产物名**：`tmp-<名>.m4a`（AVAssetWriter 校验扩展名，`.m4a.tmp` 被拒）→ 完成后
   同卷 move 覆盖正式名；崩溃残留 tmp-* 由 catalog 扫描时跳过、转码重跑覆盖。
4. **波形**：T6 初版使用 600 列 `waveform.json` + 3pt/2pt 动态聚合；2026-12-01 起改为
   `WaveformExtractor` 流式生成 10ms min/max 基线与多级金字塔（`waveform-pyramid-v1.bin`），
   加载期一次性生成固定 **20ms/柱** 细节数组和 720 列静态总览。主波形按绝对时间索引可见柱，
   播放、缩放和拖动只更新屏幕坐标，不再按视口或录音时长重新分桶。2026-12-03 起由
   `WaveformViewport` 统一可见范围、播放头与 seek 映射；局部视窗右上角显示当前范围／总时长，
   刻度按宽度和跨度自适应，播放及 ±15s 跳转使用同一居中跟随规则。滚轮监听 `NSView` 必须设置
   `allowsHitTesting(false)`：事件监听与鼠标命中解耦，否则原生承载层会拦截 Canvas 的点击和拖动。
5. **自然播完（2026-12-02）**：后端 seek 回 0 并保持 `paused`，显式 `stop()` 才进入 `idle`；
   再次播放不重新载入文件。Mock 状态机与真实 AVAudioEngine UITest 均覆盖“播完→不切换录音→重播”。
6. **播放进度延迟补偿（0.5.10）**：`AVAudioEngineBackend.currentPosition()` 以 `playerTime` 为基础减去实时读取的
   `playerNode.outputPresentationLatency`（涵盖下游 `AVAudioUnitTimePitch` 缓冲延迟与当前输出设备呈现延迟），
   `PlaybackPositionTracker` 只对实时 `playerTime` 分支扣减一次并做非负钳制；暂停快照直接返回、不二次扣减。
   修复此前进度比实际发声超前导致波形提前越过指示线的问题。

### 5.2 SyncEngine

**T5 已交付**（2026-10-16，`Packages/BuzzLink` 新 target `BuzzLinkSync`，纯 Foundation，
不依赖 SwiftUI/Observation；状态以 `AsyncStream<SyncSnapshot>` + `AsyncStream<SyncEvent>`
暴露，另提供 `snapshot` 只读当前值）。同步流程：

- 自动同步**默认开启**（ux 已决）：连接 ready → `getDeviceInfo()`（存储告警判定）→
  **自动对时 `setTime`（BuzzLink v0.2 TIME_SET，INFO 后、LIST 前；失败降级不阻断：
  旧设备超时仅 warning，设备拒绝发 `timeSetFailed` 事件）** →
  分页拉全设备列表 → 与库 diff → 队列化下载 → CRC 校验 → **入库（`audio.ogg` + `meta.json`）
  → 清理 `.partial`**；ogg→m4a 转码随 T6 已交付（入库即转 + 存量补转，见 §5.3）；
- 中断恢复：`.partial` 存在即未完成（启动 `purgeStalePartials()` 清理，P0 无断点续传，
  整文件重下）；新记录按 `meta.source.recordingID` 幂等，旧记录按完整设备 ID + fileID，
  并识别历史 deviceName 来源键，重复同步不产生副本；
- 状态机：`idle / connecting / ready / listing / syncing / cancelling / reconnecting / failed`；
  自动重连仅活动同步（listing/syncing/cancelling）异常断线触发（退避 `[1,2,4,8,10,10,10]`s，
  耗尽回 idle + 事件）；ready/failed 空闲会话被设备休眠关闭时回 idle + deviceSleeping，
  不自动重连；首连失败不自动重试；取消为合作式（client 即时取消 + DL_ABORT），有界收敛 3s；
  epoch 代数丢弃迟到结果；空闲保活 15s PING（仅 `.ready` 态，设备侧不据此延迟休眠）；
- 进度模型：`SyncProgress { completedFiles, totalFiles, currentFileID, fileFraction,
  overallFraction, bytesPerSecond, etaSeconds }`——字节加权整体进度（= UI `device.downloadProgress`
  的 AXValue），5s 滑动窗口速率，节流 100ms 发快照；
- LibraryStore：`<root>/Library/<recording-id>/{audio.ogg, meta.json}`，同卷原子 move +
  meta 原子写；新记录 `recording-id` = 逻辑 recordingID，旧记录使用设备文件 id 安全化
  （非法字符→`_`，截断 48，异源冲突加 `-2` 后缀）；
  自定义库根经 security-scoped bookmark 持久化（stale 回退默认容器 + toast）；
- 设备页 VM：`DeviceViewModel`（@MainActor @Observable）装配 transport 工厂
  （loopback/BLE，按设置）+ client + engine，消费双流驱动 UI；蓝牙权限面罩仅 BLE 模式。
  连接方式生效值由 `TransportModeDefault` 统一解析：已保存偏好优先；未保存时按构建配置
  取默认——Debug/UITest 缺省 loopback（不依赖蓝牙权限与实体设备），Release 缺省 BLE；
  UITest 经 `-transportDefault` 注入验证另一构建配置的默认语义。

### 5.3 录音库模型

**文件系统即数据库**（本地优先，Finder 可直接浏览）：

```
Application Support/Beecord/
├── Library/<recording-id>/
│   ├── audio.ogg            # 原始文件
│   ├── audio.m4a            # 播放用转码产物（T6；meta.audio.m4a 回填 "audio.m4a"）
│   ├── meta.json            # 标题/时长/大小/CRC/来源设备/转写·纪要状态/audio 产物字段
│   ├── waveform-pyramid-v1.bin # 10ms min/max 基线与多级缓存（随 m4a 重建）
│   ├── transcript.json      # 转写文档 schema 1，分段+时间戳+provenance
│   ├── History/             # 显式重新转写时保留的历史文档
│   ├── .transcription-checkpoint.json # 可恢复任务使用，按任务状态生成
│   └── summary.md           # 规划产物；AI 纪要生成尚未实现
├── Library/.catalog.json    # 目录 manifest（各目录 meta mtime，增量刷新用）
├── Library/.partial/        # 下载中
└── models/<provider>/<revision>/ # 按 provider／revision 管理的按需模型
```

`recording-id` 安全化规则与 §5.2 LibraryStore 一致（新记录使用逻辑 recordingID，旧记录使用
设备文件 id；非法字符→`_`、截断 48、异源冲突加 `-2`）。

**v0.3 / schema 2**：`meta.json` 新增可选 `source.recordingID/deviceID`、`recordedAtUtcOffsetMin`、
`recordedAtSource` 与 `recordingTimeQuality`。旧 schema 1 缺少这些字段可直接解码，历史目录不搬迁。
入库优先采用 FILE_INFO/LIST 的显式起录 UTC 毫秒和原始偏移，文件名解析只作旧格式兜底；
`importedAt` 仅表示入库时间。新录音按 `rid:<recordingID>` 去重，旧录音兼容键见 BUZZLINK §8.5。

**schema 3 / P1 转写契约**：新增可选 `transcription`，记录 provider、模型与 revision、运行时、
管线版本、输入指纹、`transcript.json` 相对路径和生成时间。schema 2 没有该字段仍可解码；
现有 `transcribe.status` 继续作为兼容状态字段。转写文档使用独立 schema 1，包含分段、可选词级
时间戳／置信度／说话人、来源和输入指纹；写入采用原子替换，显式覆盖时保留历史版本。

历史时间手动修正使用详情页独立 `RecordingTimeCard`：未知态明确显示“未知”并单独显示导入时间；
内联 DatePicker 保存到分钟，`applyManualRecordedAt` 将 `recordedAtSource=manual`、保存当前 UTC 偏移、
清除设备时间质量并升级 schema 3。标题和逻辑来源键不变，不写回设备；后续同步与转码回填不得覆盖
人工值。AX 与三态交互以 ux-design §3.3 v0.6 为准。

**T6 落地**（2026-10-17）：`LibraryCatalog`（actor）已随库页交付——启动全量扫描对账 +
`.catalog.json` manifest（记录各目录 meta.json 修改时间）增量刷新 + `changes`
AsyncStream 边沿事件（added/removed/updated）驱动 UI 局部更新；坏 meta 跳过 + `os.Logger`
记录（同 FileLibraryStore 策略）。refresh 时机：app 启动、`syncCompleted`、页面 onAppear、
删除/重命名/转码回填后本地即时更新（`applyLocalRemoval`/`applyLocalUpdate`，不再重扫磁盘）。
**存量补转**：扫描发现 `meta.audio.m4a` 为 nil 的录音自动派发转码任务（串行队列），
产物就绪后原子 move + meta 原子回写；m4a 存在且非空即跳过（二次启动不重复转，实测闭环）；
失败行内红标「转码失败」+【重试】（点击即触发单任务）。**删除确认**为自绘 NSAlert 语义
对话框（SwiftUI `.alert` 挂不了 AX id；红字"删除"/取消默认聚焦 prominence 完整复刻，
AX `common.confirmDialog`），确认后整目录移除（含波形缓存）+ catalog 即时移除 + toast。

**本地录音库多选与批量删除（v1.33 已实现，2026-12-18）**：交互与范围见
`docs/ux-design.md` §3.3“录音库多选与本地批量删除（v1.33，已实现）”，仅影响本地录音库，不改变设备文件远程删除与 BuzzLink 协议。

- `LibraryViewModel` 新增 `isSelectionMode`／`checkedIDs`／`isDeleting`／`deleteProgress`／`deleteResult`；
  删除中同步置位防重复提交，离页清空选择（删除进行中保留状态）；单条与批量共用 `beginDeletion`／`performDeletion`。
- 文件删除下移到 `Task.detached` 主线程外执行；开始删除即跨目标移除转码代次、排队项与转写代次，
  并取消活动转写；失败时保留条目、恢复转码状态（必要时重新入队）；`applyCatalogChange(.updated)` 忽略已取消 ID。
- `LibraryCatalog.applyLocalRemovals(ids:)` 一次更新快照与 manifest、仅落盘一次并逐条广播 removed；
  `applyLocalUpdate` 在目录已被删除时转为移除事件，防止迟到转码／转写回写复活已删录音。
- 批量全部成功退出多选并 toast 汇总；部分失败保留失败项勾选、内联 `DSResultBanner` 展示失败标题，
  【重试失败项】再次确认后仅重试失败项。UI 接入 `DSSelectableRow`、`DSInlineProgress`、`DSResultBanner`、`DSConfirmDialog`。
- UITest 支持 `-libraryDeleteFaultIDs <id,...>` 注入首次删除失败（重试成功），覆盖部分失败链路；
  新增 DeviceSyncUITests 4 个场景覆盖多选工具栏／取消／全选／清除／完成、保留未选详情、删除当前详情、部分失败与重试。

### 5.4 ConsoleStore（协议控制台）

**T7 已交付**（2026-10-18）：

- **旁听架构**：`FrameTapTransport` 装饰器包 transport 工厂（DeviceViewModel 装配点），
  TX/RX 两侧 `BuzzLinkFrameParser` 重组出帧事件流；**AsyncStream 单播坑**——透传流会让
  内部任务与 Client 竞争消费丢字节，改为**重建转发流**（本类做 base 唯一消费者）；
  双点 reset（`.disconnected` 监听 + `connect()` 新会话边界）；不进 actor，热路径仅
  copy + 增量 parser（39.8 KB/s 实测无感）。
- **缓冲/过滤/导出**：`FrameLogBuffer`（BuzzLinkCore，环形 5000 淘汰最旧、行 ID 单调、
  三过滤 AND、`exportVector()` 直接产 `buzzlink-vector/1`——**schema 零变更**，导出即可
  回放）；`ConsoleViewModel`（app 层 @MainActor @Observable）订阅事件流驱动；
  导出 NSSavePanel + `-consoleExportPath` 测试注入直写。
- **UI**：行点击展开完整帧 hex dump（offset+hex+ASCII）；**DL_CHUNK 连续 ≥4 聚合折叠**
  （"DL_CHUNK ×N（已折叠）"，点开明细防御 200 行）；工具行控件统一 small 级
  （DESIGN_SYSTEM §2 v1.4"工具行控件"）；自定义 hex 同 session RX 3s 高亮。
- **实测**：loopback 自动同步 2.6k 块 chunk 流聚合折叠 + 滚动流畅；12k+ 级留真 BLE 冒烟
  （TESTING §7 L4）。
- **弹层 AX 教训**：Menu 弹层内 Toggle 的 AX id 不透传（Button 可）、Popover 内容对 AX
  遍历不可见、`menuActionDismissBehavior` iOS-only——多选类控件用**内联展开面板**
  （TESTING §4 固化，与 DESIGN_SYSTEM R9 并列）。

### 5.5 AI 配置与 AIService（生成未实现）

当前已落地的是**配置层**：`AIProvider` 预设、`SettingsModel` 的 endpoint／模型／功能开关持久化，
以及 AI API key 的 Keychain 读写。预设默认值如下（用户可编辑，不代表已验证可用模型清单）：

| 预设 | baseURL | 默认模型 |
|---|---|---|
| Kimi | `https://api.moonshot.cn/v1` | `kimi-k3` |
| DeepSeek | `https://api.deepseek.com/v1` | `deepseek-chat` |
| Qwen | `https://dashscope.aliyuncs.com/compatible-mode/v1` | `qwen-plus` |
| 自定义 | 用户填写 | 用户填写 |

**尚未落地**：独立 AIService、`POST /chat/completions`、SSE 流式输出、纪要生成与导出；
设置页“测试连接”仍 disabled，详情页“生成纪要”仍为占位。后续实现须复用上述配置，
按 ux §1 明确数据出域，并与 §5.6 云端音频转写的独立凭据和确认流程区分，不能把配置层写成服务已交付。

### 5.6 TranscribeEngine（已实现）

provider 中立层：`TranscriptionProvider` 统一请求、能力、可用性、进度、分段、完成和失败事件；
`TranscriptionCoordinator` 以代际令牌过滤迟到结果，取消后不得再投递事件。

- 本地 Provider：FireRedASR2-AED INT8，经 sherpa-onnx 2.0.3 C API 与 Silero VAD 调用；ASR 后接
  CT-Transformer INT8 中英文标点恢复。Universal 2 运行时随 app 嵌入，模型按需下载，支持 Range 续传、
  HTTP 200 完整响应、镜像回退、SHA256 校验、暂停／继续、离线导入和安全解压。
- 云端 Provider：OpenAI 兼容 `/audio/transcriptions`，支持 multipart 上传、长音频切分、时间戳偏移和
  独立 Keychain 凭据；与 AI 纪要的 `/chat/completions` 配置分离。
- `TranscriptDocument` schema 1：`segments[{startMs,endMs,text}]`，可选 words／confidence／speaker；
  provenance 记录 provider、model、revision、runtime 和 pipeline 版本。
- 产物 `transcript.json` 原子写入；显式重新转写时把旧版本移入 `History/`。
- 本地失败不自动上传云端；云端上传必须由用户逐次确认，取消后不改变当前 Provider。
- 设置页与详情页状态由 `TranscriptionController`／`LibraryViewModel` 驱动；切换录音或删除录音时
  取消在飞任务，迟到结果不得覆盖新录音。
- **Markdown 导出（2026-12-14 已实现）**：`TranscriptMarkdownExporter` 在转写模块内提供纯渲染、
  默认文件名清理和 UTF-8 无 BOM 原子写入；App 将 `RecordingMeta` 映射为独立展示元数据，避免模块反向依赖。
  导出时经 `TranscriptStore` 重新读取当前录音文档并校验 `recordingID`，正文保留分段 `HH:MM:SS` 时间戳、
  原始录制 UTC 偏移与模型版本。详情顶栏导出菜单按持久化转写状态及当前任务状态启用；UITest 可用
  `-transcriptExportPath` 跳过系统保存面板直写目标路径，另有真实保存面板取消路径覆盖。

### 5.7 用药提醒（MedicationSync / MedicationStore / 页面）

> 状态：2.16 首发，BuzzLink v0.6；**已随 0.5.0 发布（2026-12-17）**。2.06 无该功能与入口。

- 能力门禁：`INFO.med.supported` 为真才发送 `MED_*`；字段缺失或为假时不发任何用药命令。
- `MedicationSync`（actor）：连接后 `MED_STATE` → 逐页 `MED_EVENTS_REQ` 拉取并持久化 → 显式 `MED_EVENTS_ACK`
  （拉空后也要 ACK；ACK 响应丢失时按已持久化游标补确认）→ 计划版本对账（冲突不自动覆盖）→
  `MED_EVENT_PUT` 写入本机待同步事件 → 再次拉空并 ACK。`storeEpoch` 变化视为设备记录重置，只提示、不覆盖本机历史。
- `MedicationStore`（actor）：按 `deviceID` 分桶保存计划、计划历史、事件、待推送与仅本机条目；
  `Application Support/Beecord/Medication/state.json` 原子替换写入。
- 页面：`Features/Medication/`（`MedicationView`／`MedicationEditorView`／`MedicationHistoryView`／
  `MedicationDialogs`／`MedicationComponents`／`MedicationViewModel`），侧栏入口 AX id `sidebar.navItem.medication`。
  状态横幅覆盖：设备不支持、未连接／离线待同步、同步中、版本冲突、同步失败、时间未确认、时间可疑、
  设备记录重置、存储不足丢记录、待同步。
- 隐私与合规：计划与事件只保存在本机与设备本地，不进入云端转写或 AI 纪要；协议控制台对 `MED_*` 帧脱敏，
  导出排除用药内容；页面固定显示医疗免责声明（不构成医疗建议）。
- 测试：`MedicationSyncTests`（含 busy／storage／时间不可信／ACK 丢失／合并唯一胜者等故障注入）、
  `SimMedicationTests`、`MedicationLiveTests`（真实 BLE，默认跳过）与 `MedicationUITests`。
- 数据流图：`docs/images/src/medication-flow.dot` → `docs/images/medication-flow.png`。

![Studio 用药提醒数据流](images/medication-flow.png)

## 6. AX 与可测试性（落地 DESIGN_SYSTEM §4）

- 每个视图提交前自检：可交互控件都有 `accessibilityIdentifier`？动态行用稳定业务 id？
  图标按钮有中文 label？进度/开关暴露 AXValue？（对应 R1-R4、R6）
- 波形等自定义绘制包 `accessibilityElement`（R5）；快捷键表按 R7；Toast 走 `common.toast`（R8）；
- **UITests target 当前为 48 个场景**：13 个骨架/设置、20 个设备/录音库、4 个控制台、
  7 个 Accessibility Audit 和 4 个 Studio 辅助固件更新。设备源使用进程内 `UITestSimServer`；
  覆盖同步入列、播放/跳转/倍速、自然播完直接重播、设备混合删除/4003/部分失败/断连重试、
  本地删除重下、历史时间、云端同意、转写 Markdown 导出、控制台收发与向量导出等。
  控制台用例前置开发者模式门控，发送断言等 `console.sendGateTip` 消失（同步或删除结束后解除）；
  P0 全主流程（启动→发现 Sim→连接→列表→下载→校验→库内播放→控制台收发）已覆盖。
  **T8 已完成（2026-10-18）**：Accessibility Audit 门禁化（`AccessibilityAuditUITests`
  7 场景 `performAccessibilityAudit(for: .all)`，handler 按豁免表判定——命中豁免抑制、
  未豁免即 fail；豁免表见代码与 DESIGN_SYSTEM §4 R10 豁免登记制度）。
  当时为 17 个功能场景 + 7 个审计；当前 31 + 7 的规模以 TESTING §2 为准，最新结果以 CI 为准。
- **BuzzLinkSim 支持故障注入**（丢块/限速/中途断连），异常路径同样可脚本化验证；
- Accessibility Inspector Audit 无 error 级问题纳入 P0 验收。

## 7. 任务拆解（P0）

| # | 任务 | 状态/预估 | 依赖 |
|---|---|---|---|
| T0 | 音频链 spike | 已完成（2026-10-14） | — |
| T0.5 | BUZZLINK.md 补全（帧字段/命令集/常量） | 已完成 | — |
| T1 | BuzzLinkCore + XCTest | 已完成 | T0.5 |
| T2 | BuzzLink Central（BuzzLinkClient + BLE/loopback Transport，含进程内 SimEngine 集成） | 已完成（2026-10-15） | T1 |
| T3 | BuzzLinkSim（SimEngine 纯逻辑 + 故障注入 + 内置合成样本；macOS/iOS 双平台 BLE 外设 + loopback TCP） | 已完成（2026-10-15） | T1 |
| T4 | App 骨架（侧栏/设置窗口/AX id 全套/深色） | 已完成（2026-10-15） | — |
| T5 | 设备页 + SyncEngine | 已完成（2026-10-16） | T2、T4 |
| T6 | 录音库 + 播放器 | 已完成（2026-10-17，实测 4.25d） | T4 |
| T7 | 协议控制台 + 向量导出 | 已完成（2026-10-18；预排 1d，实测含原型修订与四轮 CI 环境适配超估，如实上报） | T2、T4 |
| T8 | UITests 主流程 + Audit | 已完成（2026-10-18：17 用例 + Audit 7 场景门禁化） | T3、T5、T6 |

后续任务复核（2026-12-14）：T9 本地/云端转写已完成；T10 AI 纪要生成未实现；
T11 音频 m4a/wav/ogg 与转写 Markdown 导出已完成；T12 英文 i18n 未排期。

## 8. 风险与对策

| 风险 | 对策 |
|---|---|
| BLE 吞吐有限（Mac↔iPhone Sim ≈39.8 KB/s；开发板↔Mac 实测 42~54 KB/s） | 进度诚实展示 + 自动同步；MTU/连接间隔/2M PHY 已调优，后续传输优化另立项，不重复描述为尚未调整 |
| 本地模型体积与内存（FireRed AED INT8 + 标点恢复约 1.31GB；whisper small 约 461MB） | 设置页显式下载 + 进度 + 校验；不内置；按 provider 显示资源门槛 |
| 分发信任与安装门槛 | v0.1.0 起提供 Developer ID 签名、Hardened Runtime 与 Apple 公证的 DMG；后续发布继续经 `studio-release.yml` 验证 |
| Sandbox 下 CBPeripheralManager（Sim） | 已验证（T3）：macOS 沙盒外设广播可用；新发现：**同机 Central 无法发现本机 Peripheral**（实测），对策 = loopback TCP 同机通道 + Sim 双平台跨机（TESTING.md §4） |
| 超长录音内存占用 | 波形/导出分块流式，禁止整段 PCM 驻留 |

## 9. 开放问题

1. ~~BUZZLINK.md 规范补全排期~~（已解决：T0.5 完成，T1/T2/T3 均按其落地）；
2. ~~库目录自定义位置~~（已解决：T5 安全书签最小版 + T6 `LibraryCatalog` 跨启动对账/
   manifest 缓存已落地，见 §5.3）；
3. 英文界面排期（建议随 P1 一起，首版中文）；
4. **多设备卡片列表（名称/RSSI）**（T5 划出的 P0 边界）：`BLETransport` 现为"扫描到首个
   匹配即停扫连接"的一次性连接，无发现结果流；需增加发现流 + `connect(to:)`，
   跨机 BLE 实测后扩展（ux §3.1 P0 注）。
5. **损坏 OGG 的容错策略（2026-11-25 记录，暂缓处理）**：实机库观察到缺少 EOS 结束页
   （`missingEndOfStream`）与页捕获模式非 `OggS`（`badCapturePattern`）两类源文件错误。
   当前 demuxer 严格要求完整页结构、CRC、序号与 EOS，失败时保留原始文件并显示行内重试。
   后续先定位损坏发生在设备录制/封尾还是传输阶段，再以合成损坏样本评估容错解析；
   真实录音及其个人元数据不入库。
