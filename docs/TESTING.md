# Beecord 测试要求（Testing）

> 状态：**v1.0 定稿**（2026-10-14）。与 [`CODING_STANDARDS.md`](CODING_STANDARDS.md) 配套。
> 方针：**自动化测试为主，AI 手工测试为一线手段**；协议行为用测试向量锁死，UI 行为用 AX 树锁死。

## 1. 测试分层

| 层 | 范围 | 工具 | 依赖硬件 |
|---|---|---|---|
| **L1 单元** | Core/Central/Sync/Audio/Transcription、固件硬件无关模块 | `swift test`；`make -C firmware/test_host test` | 否 |
| **L2 组件** | BLE 会话状态机、下载重组、SyncEngine、转写与模型管理 | BuzzLinkSim（回环 + 故障注入）、合成音频与 Mock Provider | 否 |
| **L3 端到端** | 用户流程、异常路径、无障碍审计 | UITests（AX 驱动）+ AI 手工测试 | 否（Sim） |
| **L4 实机** | 固件 ↔ Studio 真实 BLE 链路、吞吐与稳定性 | 开发板 + 手动清单 | 是 |

L1-L3 全部不依赖硬件，任何贡献者本机可跑；L4 由维护者在开发板上执行（清单见 §7）。

> **macOS 双编译器注意**：macOS 上 `gcc` 是 Apple clang 的别名，`make CC=gcc` 实际还是
> clang——本地要跑真 gcc 用 `make CC=gcc-16 test`（Homebrew `gcc` 包）。CI（Linux）的
> gcc 是真 gcc，两类编译器的告警集不同（如 gcc 的 `-Wtype-limits`），以 CI 为准。

## 2. 变更范围门禁与标准命令

本地提交前**按变更范围选择检查，不要求每次全量运行三条自动化命令**。所有提交都必须通过
`git diff --check`；纯文档与展示素材不得虚构自动化测试记录。各类变更的本地门禁如下：

| 变更范围 | 提交前必须完成的检查 |
|---|---|
| 纯 Markdown 文档、发布说明（不含 README 产品文案与海报 `COPY`，不含协议向量） | 相对链接与引用检查、`git diff --check`；**不跑 Swift／Xcode／固件自动化测试** |
| README 产品文案或海报 `COPY` 文案 | `python3 tools/check_product_copy.py` + `python3 -m unittest discover -s tools -p 'test_product_copy.py' -v`（查内部代号、构件／测试词、产品小节版本与发版流水账、README 链接锚点及海报 `COPY` 字符串）；改海报文字另需重渲并过 `layoutCheck`＋读图检查；**不跑 Swift／Xcode／固件自动化测试** |
| 图片、截图、封面、HTML 排版源 | 受影响素材重新渲染并 ReadMediaFile 读图，检查乱码／裁切／布局与文件引用；**不跑产品自动化测试** |
| 固件 C、CMake、sdkconfig、组件依赖或分区配置 | `make -C firmware/test_host test` + 对应目标 `idf.py build`；涉及硬件行为时追加 L4 |
| SwiftPM 源码或其测试代码 | `swift test`；影响 Studio 集成时再加 Xcode 门禁 |
| Studio / BuzzLinkSim App、SwiftUI、Xcode UI 测试代码 | `swift test` + 完整 `xcodebuild test` |
| 协议向量、测试数据或测试工具 | 对应的协议回放与受影响测试套件；即使未改产品代码也不得跳过 |
| 原生 ASR 桥、CArchive、模型目录或模型存储 | `tools/asr-bridge/validate-release.sh` 及受影响测试 |
| App 更新发布工具、appcast 或固件清单校验 | `python3 -m unittest discover -s tools -p 'test_validate_appcast.py' -v` + `python3 -m unittest discover -s tools -p 'test_validate_firmware_manifest.py' -v`；appcast 验签用例需 `SPARKLE_SIGN_UPDATE` 指向 Sparkle 2.11.0 工具 |
| 多种类型同时变化 | 取上述门禁并集；不能只按文档或图片变更处理 |

标准自动化命令：

```bash
# Mac 端 L1：全部 SwiftPM 测试（独立于 Xcode 工程）
cd apps/mac/Packages/BuzzLink && swift test

# Mac 端 L2+L3：Studio/Sim 构建 + AX 驱动 UI 测试（Xcode 工程）
cd apps/mac && xcodebuild test -scheme BeecordStudio -destination 'platform=macOS' CODE_SIGNING_ALLOWED=NO

# 固件硬件无关宿主单测（L1）
cd firmware/test_host && make test
```

### 2.1 0.5.0 下载入口迁移早期本地验收（2026-12-17）

- Appcast 工具共 **17 项：14 项通过、3 项**真实签名用例因本机未完整取得 `SPARKLE_SIGN_UPDATE` 跳过；
  覆盖生产固定地址、staging 地址、错误 host／source／版本目录、HTTP、查询参数与 fragment 拒绝。
- 固件清单工具 **7 项**全部通过，覆盖签名工具三地址输出、双板固定文件名、地址顺序、merged BIN 拒绝、
  资产大小／摘要与签名长度。
- SwiftPM **404 项、12 项按环境跳过、0 失败**；新增自有首源成功、超时后第三地址回退与取消不继续回退用例。
- `ReleaseConfigurationTests` 已在 Xcode 单独执行 **1/1 通过**，直接断言生产 `SUFeedURL` 与四个固件清单／签名常量。
- 完整 Xcode 本轮运行 20 分钟后在固件更新 UI 场景处因本轮时限中断；已执行部分出现 **7 项**本机无障碍审计超时与
  **1 项**系统权限弹窗干扰，和既有本机环境记录一致，不记为全量通过。d83bf00 的 mac-test CI 则在任何步骤执行前
  被取消，没有测试断言失败日志；本次变更仍须取得提交后的完整绿色 CI。
- 通过公网 HEAD 复核微雪 0.5.0 DMG、`/dl/appcast.xml` 与 `/dl/firmware/stable.json` 均返回预期 302
  和固定 ModelScope `Location`。本轮只验路由，0.5.0 资产尚未上传，不记为完整下载通过。

### 2.2 0.5.0 正式发布与生产升级验收（2026-12-17）

- 发布标签 `v0.5.0` 对应提交 `93ff23e`。mac-test run `50052868710` 全部通过：SwiftPM **404 项、12 项环境跳过、0 失败**，完整 Xcode 为 `TEST SUCCEEDED`；固件宿主 run `50048450062`、双板构建 run `50027598362` 通过。
- 生产预检 run `50032639417` 和正式构建 run `50057980223` 均完成签名、Apple 公证、staple、Gatekeeper 与 appcast 校验。本机对实际下载的 App 和 DMG 再验通过，appcast 与 DMG 的 Ed25519、固件清单的 Ed25519 均独立验签通过。
- 镜像 run `50070730020` 已将 10 项资产直传 ModelScope；本机通过 `/dl/` 完整下载全部 10 项，大小和 SHA-256 与 GitHub Release 一致，`SHA256SUMS.txt` 的 9 项校验全部通过。固定版本元数据路由部署后，XML、Markdown、JSON、签名和校验文件均不再进入项目页 fallback。
- 真实生产 0.4.7 已完成到 0.5.0 的发布说明、下载、EdDSA 验签、安装与重启；新版 build 13 再次检查显示已是最新。升级前后 **167 个录音库文件**的大小与 SHA-256 全部一致，**4 项设置**不变，两个 Keychain 条目均存在。新版 `SUFeedURL` 为 `https://beecord.beeuc.com/dl/appcast.xml`，公开统计记录到一次 `sparkle` 来源文件 GET。
- 双板均从正式 0.4.1 经真实 BLE 升到 0.5.0 的 `ota_0`，设备验签和首启健康通过。2.16 用药计划与事件链、2.06 无 `med` 能力及双板短录下载校验结果见 [v0.5.0 发布说明](releases/v0.5.0.md)。

### 2.3 0.5.2 正式发布与双板升级验收（2026-12-18）

- 发布标签 `v0.5.2` 对应提交 `51086f6`，含 PR #31 录音库多选与本地批量删除、PR #32 修复 2.16 用药提醒熄屏后按钮无响应；Studio 为 0.5.2 / build 15，双板固件为 0.5.2 / build 614。
- 最终源码 mac-test run `50328316918`、生产预检 run `50328386293`（`verify-key` 重新批准后通过，`sign-notarize-check` 通过）、正式签名与公证构建 run `50333782257` 均通过；双板固件构建 run `50328316707` 全绿。本地固件宿主测试 553 checks、固件清单校验 7 项和双板 sim flows 通过。
- 镜像 run `50336659040` 在 runner 内完成 GitHub 资产下载、元数据／`SHA256SUMS.txt`／清单校验并直传 ModelScope `v0.5.2/`；本机 GitHub 直链下载按用户决定跳过，改从 `/dl/` 完整下载 10 项并逐项通过 `shasum -a 256 -c SHA256SUMS.txt`。镜像 DMG 通过 `codesign --verify --deep --strict`、`spctl`（Notarized Developer ID）与 DMG/App `stapler validate`；appcast 结构、版本 15、固定 URL 与 enclosure Ed25519 签名通过；固件清单通过结构和独立 Ed25519 验签。
- 双板真实 BLE OTA（0.5.1 → 0.5.2）通过：2.16 升到 `ota_0 / build 614 / idle`，存储用量与用药计划 v17 / 事件保留；2.06 升到 `ota_0 / build 614 / idle`，4 条既有录音和存储用量保留。
- 生产 Studio 已通过 Sparkle 菜单从 0.5.1 / build 14 实际发现 0.5.2 发布说明、下载、验签、安装并重启为 0.5.2 / build 15；再次检查显示“You're up to date!”。生产 `channels/appcast.xml` 与 `channels/stable.json*` 直连与 `/dl/` 同字节。

### 2.47 Beecord Studio 0.6.0 沙盒导出 WAV 失败修复、CI 沙盒门禁与发布验收（2026-12-29 北京时间）

- **现象与根因（沙盒复现与报错逐字一致）**：维护者在正式 Studio `0.5.13 / build 19`（已确认 Sparkle「检查更新…」正常）导出 WAV 到 Downloads 失败，提示文件不存在类英文错误，App 不再闪退。`0.5.13` 的 `AudioExporter.writeWAV` 在目标目录创建 `.audio-export-<UUID>.tmp` 旁路临时文件；`NSSavePanel` 在 `com.apple.security.files.user-selected.read-write` 下只授权目标文件本身，不授权所在目录，`createFile` 在目标目录被沙盒静默拒绝（返回 false 且未检查），随后的 `FileHandle(forWritingTo:)`（位于 `do` 块外）直接抛出 Cocoa `NSFileNoSuchFileError`（Code=4），`RecordingDetailView` 拼上「导出失败：」后正是 `导出失败：The file “.audio-export-….tmp” doesn’t exist.`（无「写入失败」字样）。附加发现：维护者 `~/Downloads` 软链到外置卷，跨卷 `replaceItemAt` 覆盖在沙盒中同样失败。
- **为何历史测试漏过**：CI `mac-test` 使用 `CODE_SIGNING_ALLOWED=NO`，产物为无 entitlements 的 linker-signed ad-hoc 包，App Sandbox 未开启；既有 UI 测试只验证菜单并取消 `NSSavePanel`；`AudioExporter` 单测进程不在沙盒内。
- **修复与测试实现**：`AudioExporter` 所有临时文件放入 `FileManager.default.temporaryDirectory` 下按 UUID 新建的独立子目录（`defer` 整目录清理），`createFile` 显式判返回值并检查句柄写入与关闭；`destination` 配对 `start/stopAccessingSecurityScopedResource`；新增 `commitTempFile`：目标不存在用 `moveItem`，已存在先试 `replaceItemAt`，跨卷等失败回退 `removeItem`+`moveItem`，WAV 与 `m4a`/`ogg` 直拷共用同一安全提交。单测 `AudioExporterTests` 扩至 7 项（新增目标目录只含最终文件＋容器临时目录无残留、`m4a` 缺源保留旧目标）。新增 `DeviceSyncUITests.testAudioExportViaSavePanel`（真实 `NSSavePanel`、剪贴板粘贴纯文件名、轮询候选目录定位 UUID 文件名并累积记录 toast，覆盖 WAV 新建/覆盖与 m4a 直拷字节比对）；`mac-test.yml` 新增独立并行 job `sandbox-export-test`（ad-hoc + entitlements 签名、显式校验 `app-sandbox` entitlement，20 分钟独立超时，失败上传 `SandboxExportResults.xcresult`）。
- **本地与真实沙盒实测**：`AudioExporterTests` 7/7 过；全量 `swift test` **418 tests、12 skipped、0 failures**；Studio 非 UI 单测 12/12 过。内核 `sandbox-exec`（目标目录禁写、仅字面放行目标文件）下未修复版 WAV 必抛 `.audio-export-…tmp doesn’t exist`，修复版同卷与跨卷（内置卷 → 外置卷）新建/覆盖与 m4a 拷贝全过、损坏源保留旧文件、临时目录零残留。真实 App Sandbox UI 红绿：未修复版失败并捕获 `导出失败：The file “.audio-export-929E597E-157B-42D1-9E4E-088A0387C378.tmp” doesn’t exist.`；修复版 `passed (98.376s)`、0 失败（WAV 新建/覆盖与 m4a 全过）。用户 `settings.*` 5 键经快照恢复核对一致，Library 4 条录音与用药数据未受影响。
- **CI 与发布验收**：`mac-test` run `52458132175`（前序 mac-test 过程如实保留：run 52443245474（bump 5cf2a03）中 sandbox-export-test 在 attempt 1/2 均 success，新增 testAudioExportViaSavePanel 在主 job 两轮也通过（60.29s／61.47s），但主 job attempt 1 出现既有 FirmwareUpdateUITests 4 条与 MedicationUITests.testConsoleRedaction... 1 条失败，attempt 2（rerun --failed）仍只剩 MedicationUITests.testConsoleRedaction... 失败；测试加固提交 a26bbeb 的 run 52453461335 主 job 仍有 FirmwareUpdateUITests.testFirmwareUpdateEndToEnd 与 MedicationUITests.testConsoleRedaction... 失败（sandbox-export-test 与导出测试仍全过，本机同顺序两条实测全过）；加入开关值与窗口/侧栏诊断的 50bb247 上最终 run 52458132175 两 job 全 success（MED_DEVMODE_DIAG 显示开关值 1、控制台入口正常出现）。studio-release 过程中 build-sign-notarize 首次 attempt 在 macos-26 排队 15 分钟 0 步骤被取消，看护自动 rerun --failed 并重新代批审批后一次通过。）中 `sandbox-export-test` 首跑即 `success`，`mac-test` job `success`；生产预检 `app-update-release-check` 最终 `success`（最终 run `52447827088`；前置有 3 次未执行任何步骤（0 steps）即取消的尝试：run 52443203381 在首次 dispatch 早于 main 推送、指向旧 HEAD 4cd7440 时主动取消；run 52443260241 排队超 10 分钟 0 步骤取消；run 52446164744 因本机初版看护脚本审批 POST 漏带 --input - 使环境审批请求体未发出而停留在 waiting、被初版脚本把 waiting 当排队超时误取消（属本地脚本缺陷，已修复并复核审批成功，非 CI 或产品失败）；随后正式预检 run 52447827088（head_sha 核对为 5cf2a03）verify-key 与 sign-notarize-check 两 job 均 success。tag 提交 50bb247 相对 5cf2a03 只改 2 个 UI 测试文件、Release 产品源码零差异（50bb247 自身也已通过 studio-release 的 Release 构建、签名与公证）。）。tag `v0.6.0`（对象 `a1baa485af370e656b7a051003c396c017954c94`，指向最终全绿提交 `50bb247518e3fb4530bd68475e2267920be1c5af`／`50bb247`）触发 `studio-release` run `52461862312` `success`，产出 Developer ID 签名、App/DMG 公证 staple 与签名 Appcast。本地复核 DMG/App 版本 `0.6.0 (20)`、Apple 验签与 CryptoKit feed/enclosure 验签全过，合并 **10 项资产**（含固件 `0.6.6` 原字节清单/签名，回退入口不变）后传 ModelScope `v0.6.0/` 并完成 draft 两侧零空窗逐字节核对。公开 Latest（Release ID `501973995`，`published_at=2026-12-29T06:53:36Z`）并切 `channels/appcast.xml`（SHA `8bd2ba9b499d4ae474747fca5c4d92c71745b1231774eee0bdb70cf1efe1fad9`）后线上 Appcast、enclosure DMG（SHA `9cb9017d4c764827330688c8b78fe5ad151d62f6df713718e9d3df120143b880`）与 GitHub 10 资产逐字节一致，固件 `stable.json*` 仍为 `0.6.6` 原字节。环境审批按既定发版授权代批。
- **本机更新核验**：本机 `/Applications/Beecord Studio.app` 更新前为正式 `0.5.13 / build 19`（PID `95298`）；在公开与切后核对后用已通过全部验签的官方 `0.6.0` DMG **安全原位更新**（`ditto` 暂存于 `/Applications` 同目录，先对暂存副本过 `codesign`／`stapler`／`spctl` 再原子 `rename` 交换，旧版备份在 `/tmp/BeecordStudio-0.5.13-backup.app`，更早 `0.5.10` 备份仍在 `/tmp/BeecordStudio-0.5.10-backup.app`），更新后复核版本 `0.6.0 (20)`、三项签名校验全 `rc=0` 并正常启动运行（PID `34744`）。升级前后基线对比：Library／Medication **29 个文件零丢失／零新增／零哈希变化**（`files_lost`／`files_added`／`files_changed` 均空），前后偏好键数均 16 且**所有 `settings.*` 键不变**（仅窗口位置键 `NSWindow Frame main` 随重开恢复），Keychain `apikey` 与 `transcription-apikey` 均存在（`core_ok=True`）。本轮本机更新采用官方验签 DMG 原位方式，**未执行 Sparkle 菜单 GUI 点击安装升级**（如实不记为已完成；线上 feed 签名与 enclosure 已全量验证，维护者此前也已在 `0.5.13` 实测「检查更新…」正常连通），现已可直接在 `0.6.0` 界面实测导出 WAV。测试过程中加入的开关值与窗口诊断打印保留在 `MedicationUITests` 断言上下文以便后续排障。

### 2.46 Beecord Studio 0.5.13 导出 WAV 闪退修复、测试与发布验收（2026-12-29 北京时间）

- **现象与根因（崩溃报告＋源码＋实测三重证据）**：维护者在正式 Studio `0.5.10 / build 18` 两次导出 WAV 到 Downloads 未见文件随后 App 闪退。`DiagnosticReports` 两份 `.ips`（`2026-12-28 21:37:34`，PID `76585`／`73068`）均为 `EXC_CRASH (SIGABRT)`：`objc_exception_throw` 在 `-[AVAssetReaderTrackOutput initWithTrack:outputSettings:]` 内部抛出，`writeWAV` → `AudioExporter.export` → `LibraryViewModel.exportAudio` 调用链完全一致，Objective-C 异常不被 Swift `try/catch` 捕获故直接 `abort()`，且异常在写文件前发生故 Downloads 无产物。实测该录音 `.m4a`（AAC 48000 Hz 单声道）的 `track.load(.nominalFrameRate)` = **`46.875`**（每秒 AAC 帧数，非采样率，`ASBD.mSampleRate` 才是 `48000.0`），代码 `Int(46.875)=46` 填入 `AVSampleRateKey`，超出系统要求范围（`8000...192000` Hz）故构造函数必抛 `NSInvalidArgumentException`。历史测试盲区：`AudioExporter` 无单测；既有 `DeviceSyncUITests` 导出用例只断言菜单项存在、点击 `m4a` 后在 `NSSavePanel` 点取消，从未实际运行 WAV 导出。
- **修复实现（`AudioExporter.swift`）**：从 `track.load(.formatDescriptions)` 首项的 `CMAudioFormatDescriptionGetStreamBasicDescription` 同时读取 `mSampleRate` 与 `mChannelsPerFrame`，预校验 `mSampleRate.isFinite` 且取整在 `8000...192000` Hz、声道在 `1...32`（不满足抛 `ExportError.decodeFailed`），`outputSettings` 显式 `AVLinearPCMBitDepthKey: 16`／`AVLinearPCMIsFloatKey: false`／`AVLinearPCMIsBigEndianKey: false`；改为先写同目录 `.audio-export-<UUID>.tmp` 临时文件（写 44 字节占位 RIFF 头、解码分块直接写句柄、校验 `reader.status != .failed` 后 `seek(0)` 回填正确 RIFF 头并仅 `close` 一次），成功后再替换 destination（原位置已有文件时删旧并 `moveItem`），`defer` 确保句柄未关才关、临时文件必清理。避免旧版整段 PCM `Data` 拼接再复制翻倍内存，也避免中途失败破坏已有目标文件。导出前源 `.m4a` 不存在仍按原逻辑抛 `sourceUnreadable`。
- **测试门禁（全部实跑）**：新增 `AudioExporterTests.swift` 5 项（仓内合成 `sample-05s.ogg` 经 `Transcoder` 生成 `.m4a` 后调 `AudioExporter.export`，独立解析 WAV 头逐项核对 RIFF/fmt/data、PCM=1、声道、采样率、位深 16、blockAlign、byteRate、文件长度、时长≈源时长与非零能量，并断言无临时文件残留；另覆盖覆盖已有目标、损坏源抛 Swift Error 且保留已有目标、缺失源 `sourceUnreadable` 且保留目标、`m4a`/`ogg` 直拷与未知格式 `writeFailed`）。**修复前红灯实测**：跑该套件时 `testWAVExportFromTranscodedAACProducesValidPCM` 使测试进程以 `signal code 6` 退出，异常原文 `Invalid value 46.00 for AVSampleRateKey; sample rate must be between 8.0 and 192.0 kHz inclusive`——与正式 App 崩溃同源。**修复后绿灯**：`AudioExporterTests` 5/5 通过；全量 `swift test` **416 tests、12 skipped（默认关闭的真实 BLE 测试）、0 failures**；本机 `xcodebuild test`（跳过 UITest）**12 tests、0 failures**；`xcodebuild build` `BUILD SUCCEEDED`；`check_product_copy.py`／`test_product_copy.py`（12 项）与 `test_validate_firmware_manifest.py`（7 项）全过。另用修复后逻辑直接处理维护者真实 `.m4a` 导出 WAV 经 `ffprobe` 验证为 `pcm_s16le`／48000 Hz／1 声道／16 bit／`79.471s`，已补导出到其 Downloads。
- **远端 CI、签名公证与发布验收**：
  - `mac-test` run `52311433650`（在 bump `136f213` 上）最终 **`success`**（前两次因 `macos-26` 排队恰好 15 分钟 0 步骤被取消，第三次分到 runner 后完整通过 SwiftPM／Sparkle 工具单测与全部 Xcode UITests）。生产预检 `app-update-release-check` run `52311696942` 最终 **`success`**（`verify-key` 与 `sign-notarize-check` 均过，确认 Sparkle 密钥与公钥匹配、签名与公证无误）。环境审批由维护者明确授权后用其 `gh` 账号通过 API 代批。
  - tag `v0.5.13`（对象 `5959ea02…`）指向 bump 提交 `136f213f684fac972223e156369bbbe2c93ace26`（Studio `0.5.13 / build 19`，跳号原因：`v0.5.11`／`v0.5.12` 已被固件占用）；`studio-release` run `52323865604` 经多次排队取消自动重掷后整体 **`success`**，产出 Developer ID 签名、App 与 DMG 公证 staple 通过的包与签名 `appcast.xml`，并自动创建 draft Release。
  - draft 本机复核：挂载 DMG 验证版本 `0.5.13 (19)`、App `codesign --deep --strict`、App/DMG `stapler validate`、`spctl`（`Notarized Developer ID`）全 `rc=0`，`validate_appcast.py` 结构校验通过，用 `SUPublicEDKey` 经 **CryptoKit** 独立验 feed 与 DMG 的 Ed25519 签名全过。合并 **10 项资产**（3 Studio＋固件 `0.6.6` 的 4 BIN／清单／签名＋覆盖其余 9 项的 `SHA256SUMS.txt`）并核对 GitHub draft 与 ModelScope `v0.5.13/` 两侧全量下载逐字节一致、清单 `validate_firmware_manifest`（`0.6.6/649`）通过；draft 期间线上 `appcast.xml` 仍为 `0.5.10` 原字节未变。
  - 公开 Latest（`published_at=2026-12-28T17:28:39Z`）并最后切 `channels/appcast.xml`（只传该 1 文件、无 `--sync`）：`channels/appcast.xml` 与 `/dl/appcast.xml` 逐字节等于签名 appcast（SHA `09d46dddee43a78ba4b62c08380b3586f305d49d5969a89ed7652d6b374ce132`），enclosure DMG 线上完整下载与本地一致（SHA `7760b8af0ef02fab546515fa50b62058b94b01c5e72546c0e4a7c4f9f8c95a50`），GitHub 10 项资产逐字节一致且匿名 `latest/download` 核对通过；固件 `stable.json*` 仍为 `0.6.6` 原字节，`releases/latest` 内附固件清单／签名亦与 `0.6.6` 原字节一致。
- **本机 Studio 更新与诚实边界**：因验收时本机屏幕锁屏（`CGSSessionScreenIsLocked=True`，AX 对所有进程无 `menu bar 1`），**未执行真实 Sparkle 菜单 GUI 点击升级**（不记为完成）。已将 `/Applications/Beecord Studio.app` 用通过全部验签的官方 `0.5.13` DMG 安全原位更新（旧版备份在本机 `/tmp`），`codesign` 与 `spctl` 复核通过并正常启动运行 `0.5.13 (19)`；升级前后对比 Library／Medication **29 个数据文件零丢失／零新增／零哈希变化**、**14 项偏好键值完全一致**、Keychain 两密钥条目均在。**待维护者解锁屏幕后一键复核两项**：① 在 Studio 菜单点「检查更新…」确认提示已是 `0.5.13` 最新版（直接验证 Sparkle feed 实连）；② 对任意录音执行一次「导出 wav」确认正常生成文件不闪退（底层函数已充分单测与真实音频验证）。详细发布记录见 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) v0.5.13。

### 2.45 2.16 电源页开关机时间标签跨天仍显示「今天」修复（纳入 0.6.6 / build 649，2026-12-28）

- **现象与根因**：维护者反馈电源页「最近开关机」显示的时间总是「今天」，但实际开机发生在昨天或前天。持久层 `diag_esp_record_boot` 写入的 `rtc_local_epoch_s`（本地日历 epoch，无时区偏移）与 `pwrw_format_boot_time_label` 的天数差比较（同日「今天 HH:MM」／前日「昨天 HH:MM」／其他「MM-DD HH:MM」）本身均正确；问题出在 `pwrw_bridge_esp.c` 把带相对日期词的 `time_label` 字符串在 `refresh_review_cache` 中一次性格式化后长期缓存，而刷新条件只有 `!s_review_ready`、boot 历史 `next_seq` 变化或开机 `<60s` 内每 5s 兜底重试（即 §2.39 当时为避免每秒持锁拷贝历史而设的策略，本节起由新判定取代）。设备连续运行跨天（如 2.16 短按电源仅熄屏未真正关机、跨午夜持续运行）且无新重启时，`next_seq` 不变且已过 60 s 窗口，缓存标签永久停留在开机当天格式化出的「今天 HH:MM」；当天多次重启时最后一次 `next_seq` 刷新也会把当天所有记录一并写成「今天」，跨天后全部错显为「今天」。同理，开机 60 s 后 RTC 才恢复有效或对时跨天跳变也不会再刷新标签。受影响面为电源主页 3 行最近开关机、复盘详情时间行及 `diag pwrw`／`pwrw` 串口快照输出（均读同一快照）；2.06 不编译 `BEECORD_PWRW_SRCS` 且无此页面，零影响。
- **修复实现**：
  - `main/sys/pwrw_model.{h,c}`：新增纯函数 `pwrw_review_cache_refresh_due(const pwrw_review_refresh_input_t *in)`（空参返回 `false`）。保留原有未就绪、`next_seq` 变化与开机 `<60s` 每 5 s 重试；新增两类触发：① `now_rtc_valid != cached_rtc_valid`（RTC 有效标志翻转）；② 当前 RTC 有效时，当前本地日期 `now_rtc_epoch_s / 86400` 与 `cached_rtc_epoch_s / 86400` 不同（跨午夜或 RTC／对时跨天跳变，含前拨后拨），或缓存 epoch 异常 `<0`。同日只调时分不跨天且 RTC 状态不变时不触发。
  - `main/sys/pwrw_bridge_esp.c`：新增静态缓存基准 `s_cache_rtc_valid`／`s_cache_rtc_epoch_s`，在 `refresh_review_cache` 开头与 `s_last_next_seq_seen`／`s_last_review_try_s` 一并记录；`pwrw_bridge_tick_1hz`（由 `power_poll_task` 1 Hz 调用，熄屏 LVGL 暂停时仍照常运行）改用 `pwrw_review_cache_refresh_due` 判定。不增加每秒 `diag_lock` 持锁历史拷贝（稳态下仅跨天／RTC 状态翻转／跨天对时时各触发一次完整缓存刷新）；刷新后 `s_pub.recent[i].time_label` 与 `s_pub.review_in.time_label` 在下一秒快照原子发布，电源页 100 ms 模型泵 `render_home`／`render_review` 经 `set_text` 的 `strcmp` 守卫自动更新可见文本，串口 CLI 读取同一快照同步受益。UI、flash 历史格式、NVS 键与字表均未改。
- **本地离线门禁（全部实跑）**：
  - `firmware/test_host` 默认 `clang` `make clean test`（及复跑 `make -j8 test`）：**49 套件、325,989 checks、0 failed**（较 0.6.5 的 325,971 净增 **18** 条断言；`test_pwrw_model` 由 150 增至 **168 checks**，新增 `test_review_cache_refresh_due_cross_day` 覆盖：NULL 防御、原三类触发条件与 60 s／5 s 边界、23:23→次日 00:00 仅差跨日界即触发、连续运行 26 h／50 h 不重启下标签经重算由「今天 22:10」→「昨天 22:10」→「12-25 22:10」、RTC 有效标志双向翻转触发、双端 RTC 无效不误触发、同日调时 +1 h 不触发与前拨跨天触发）。`fontcheck` **614 字**与贴纸 **12 项 / 45,048 B** 检查不变；Ogg 正反例与 `verify_pwrw_samples.py` 全过。
  - `gcc-16` 全量 `make CC=gcc-16 clean test`：**49 套件、325,989 checks、0 failed**、`-Wall -Wextra -Werror` 零告警；随后已恢复默认 `clang` `clean test`（49 套件 325,989 checks 0 failed）通过。`test_pwrw_model` 单独 ASan＋UBSan（`clang -fsanitize=address,undefined -O1`）运行 **168 checks、0 failed、0 报告**。
  - 桌面 sim `make -C firmware/sim -j8` 增量构建 `rc=0`（`pwrw_model.c` 在 `-Werror` 下重编通过），`make BOARD=desk -j8 flows` `rc=0` 全过、0 `FAIL`。
  - 2.16 目标 `idf.py build`：在独立新目录 `firmware/build/fix-pwrw-label-2.16`（IDF v5.5.6，`activate_idf_880a203.sh`）按生产配置（`BEECORD_OTA=ON` RSA-3072 签名、`BEECORD_UI_INJECT=OFF`、`BEECORD_DIAG_TEST_COMMANDS=OFF`）全量构建 `exit=0`；签名 `.bin` 大小 `0x321000` = **3,280,896 B**（与 0.6.5 正式包尺寸一致，分区余量 `0xdf000`／22%），`espsecure.py` 完成 1 个签名块写入；`pwrw_model.c` 与 `pwrw_bridge_esp.c` 编译告警 **0**。构建目录 `sdkconfig` SHA-256 `312c6e98…8fd4` 与正式配置一致；根 `firmware/sdkconfig`（`f7b904fd…4c`）、2.16 `dependencies…lock`（`f94b4ca1…`）与依赖锁构建前后未变；`git diff --check` 干净，全部代码改动新增行开源隔离敏感子串扫描 **0 命中**。
- **提交与 CI（代码提交 `74fa29e17bc189b23e1004e0b50eb7ba0f28f5fb` 已 push 到 `origin/main`）**：
  - 提交信息 `fix: refresh cached power boot time labels when day or RTC validity changes`（英文 conventional commit，`Signed-off-by` 与 author 一致 `zhongmou <zhongmou@beeuc.com>`，DCO 合规；提交信息与代码新增行开源隔离扫描 **0 命中**，全仓词边界扫描零私有词命中）；push 时 GitHub 提示 maintainer 直推 bypass 了 2 个 required status checks 预期规则，但 CI 仍照常触发并实跑。
  - `firmware-host-test`（run `52291891721`）**`success`**；`firmware-build`（run `52291891726`）**`success`**（4/4 子任务全 `success`：2.16 普通、2.16 signed A/B、2.06 普通、2.06 signed A/B）；`mac-test`（run `52291891813`）因本次 `apps/` 零改动按既定批准取消为 **`cancelled`**（如实不记通过）。
- **设备 L4 跨天缓存刷新验证（2.16，`board=2.16`，防复位 `NoResetSerial` 全程串口；全部实跑）**：
  - **测试前现场对根因的实证**：2.16 运行正式 `0.6.5/648`（`ota_0`），RTC 准确（`2026-12-28 20:09:23`、`OS=0`）。持久 boot history 显示上一次开机 `[482]` 发生在 **2026-12-26 16:41:23**（前天），随后设备一直运行到 **2026-12-28 20:07:36** 才因低电（`vbat≈3078 mV`）重新上电产生 `[483]`，**两天多间隔内无任何重启**。即在维护者于 12-27 或 12-28 白天查看电源页的时刻，`recent[0]` 持久时间戳是 12-26 16:41，而缓存标签停留在 12-26 当天格式化出的「今天 16:41」，与根因推断逐字吻合；12-28 20:07 这次上电触发 `nextSeq` 刷新后标签已临时恢复正常。
  - **安全刷写与零残留恢复方法**：不碰运行正式版的 `ota_0` 与旧 `ota_1` 分区（`ota_0` 字节零改动，天然恢复目标），仅把本地生产签名候选 `.bin`（SHA-256 `2d85a4c8…fac3e`，`0x321000` B）刷入 `factory`（`0x10000`）并擦 `otadata`（`0xC10000`）让 bootloader 启动 `factory`（不计入 OTA 自动回滚槽）；测试前后在 ROM 下载模式整片备份/回写 `nvs`（`0x9000`/`0x6000`）、`factory`、`otadata` 并逐一 `verify_flash`，**最后 `hard_reset` 一次只启动一次 app**。每次跨天测试前用串口 `rtc set` 把 RTC 拨到次日／后日 **凌晨 `03:30:10`**（远离全部用药时段 `due~due+60min` 窗口，避免用药提醒响铃或弹窗），测试结束**先拨回 Mac 实时时间**（误差 `<0.5s`）再回写分区恢复，保证恢复启动不产生假日期 boot 记录。整片 `nvs` 回滚使测试期产生的跨日 `missed` 用药事件、`rem` 变化、`pwr_ival` 计时变化及临时启动记录全部字节级消除。
  - **第一轮（候选在 uptime >68 s、已退出旧 60 s 窗口后测跨天与跨两日）**：`failures=[]`（20 项断言全 PASS，`run_20261228_201349/report.json`）。全程零新重启（`nextSeq` 恒 `485`），Day0 基线 `recent` 为 `今天 20:15 / 今天 20:07 / 12-26 16:41 / 12-26 13:19` 且与持久层日期独立计算期望值逐项相等；拨 RTC 到 `2026-12-29 03:30:10`（次日）后 **0.32 s** 首次轮询即观测到 `recent[0]` 变为 **`昨天 20:15`**、`recent[1]` 变为 **`昨天 20:07`**、`review` 的 `label` 同步为 **`昨天 20:15`**（证明 `s_review_in_base` 与 `s_recent_cache` 同步刷新）；再拨到后天 `03:30:10` 后 `recent[0]` 变为 **`12-28 20:15`**、`recent[1]` 变为 **`12-28 20:07`**（`MM-DD` 回退正确），`nextSeq` 仍不变。
  - **方法学修正记录（诚实记录）**：第二轮补拍首屏截图时，阶段 A 在正式 `0.6.5` 启动后 **uptime 44.1 s（仍处旧 `<60s` 每 5 s 兜底重试窗口内）** 拨 RTC，先读的串口快照为「今天 20:22」，但约 2～5 s 后旧版 5 s 兜底重试触发，随后抓屏画面已变为「昨天 20:22」。读图核对发现文本与像素不一致，定位为测试窗口未出 60 s 兜底期所致；该轮不作基线证据，随即以严格 `uptime >65 s` 窗口外的第三轮取代，并在第三轮用抓屏前后快照夹逼消除时间差歧义。
  - **第三轮严格 >60 s 窗口外同机 A/B 对照（最终采纳证据，两边均零重启 `nextSeq` 恒 `487`，`failures=[]`）**：
    - 两边目标 RTC 均拨到 **`2026-12-29 03:30:10`**（相对真实开机日均属「次日」，页面前置停留不重新跳页；抓屏用 `ui snapusb` 串口回传 691,254 B BMP 转 PNG，不写 TF 卡；复盘详情首屏「发生时间」字段即 `time_label`，与主页列表 `recent[0]` 同源同步）。
    - **A 组：正式 `0.6.5/648` 基线复现缺陷（按启动与 `rtc set` 日志 uptime 倒推拨时约 `80 s`，远出旧窗口）**：拨时后连续约 8 s 内 4 次轮询加抓屏前后 2 次读取共 **6 个时间点**的 `review label` 全部为 **`今天 20:28`**，抓屏后快照 `recent[0..3]` 全部显示「今天」（`今天 20:28` / `今天 20:26` / `今天 20:19` / `今天 20:07`——完美复现「多条记录全显示今天」）。抓屏 `A_065_gt60s_day1_label_frozen.png` 经 `ReadMediaFile` 读图确认：复盘详情页首屏「发生时间」像素显示 **`今天 20:28`**（这四条记录实际均发生在 `12-28`，相对 `12-29` 应为「昨天」），与串口快照完全一致，字体清晰无豆腐块。
    - **B 组：修复候选自动刷新（同法拨时 `uptime` 亦约 `81 s`，出旧窗口）**：同拨至 `2026-12-29 03:30:10` 后 **`0.63 s`** 首次轮询即变为 **`昨天 20:30`**，抓屏前后快照同为 **`昨天 20:30`**，`recent[0..3]` 全部变为 `昨天 20:30` / `昨天 20:26` / `昨天 20:19` / `昨天 20:07`；`nextSeq` 仍 `487` 零重启。抓屏 `B_cand_gt60s_day1_auto_yesterday.png` 读图确认「发生时间」像素显示 **`昨天 20:30`**，与快照一致，排版与字体正常。A 显示「今天」的同一帧机制在 B 中已自动改为「昨天」，闭环验证修复对串口快照与实际屏幕像素同时生效。
  - **三轮证据归档目录（本机 gitignored `build/` 下，未入 Git）**：`build/pwrw-rtc-crossday-l4/run_20261228_201349/`（第一轮 `report.json` 与 `shots/`）、`build/pwrw-rtc-crossday-l4-ab/`（第二轮中间记录，方法学偏差已如实说明）、`build/pwrw-rtc-crossday-l4-cleanab/cleanab_20261228_202814/`（最终采纳 A/B `report.json`、esptool 日志与两张 PNG／BMP）。
- **测后设备恢复终态（全部 PASS）**：三轮测试后 `factory`／`nvs`／`otadata` 均整片回写测前备份且 `verify_flash` 全部 `rc=0`，仅最后 `otadata` 验证后硬复位一次启动正式版。终态实测：2.16 在 **`ota_0` 运行正式 `0.6.5/648`**（`slot=ota_0`，`latest_boot [486] reset=11(USB)`），RTC 准确（与 Mac 误差 **`0.44 s`**），用药 **`planVersion=17 storeEpoch=1 maxSeq=20 buffered=8 today=0 unsaved=0 ackedSeq=12`**（`maxSeq` 较发布验收时的 `16` 变为 `20` 系测试前用户自然用药产生，本轮测前测后均为 `20` 未变），`settings` 与测前逐字一致，蓝牙保持 `off`，录音空闲 `state=0`，TF 卡根目录文件集合零丢失，UI 已切回桌面主页 `home` 并按原 `screen_off=60s` 自然熄屏。本节上述 L4 实测与恢复是在版本号仍为 `0.6.5/648` 的功能代码工作区完成的（`74fa29e` 的功能源码与该候选逐字节同源）；随后已 bump 至 `0.6.6 / build 649` 正式发版（维护者授权「可以发一版」）。

- **0.6.6 发布补充段（2026-12-28 全部实测完成）**：bump 提交 `1c267e108e2c4c9ad90d90e3acd5938b0515ee93`（`1c267e1`），附注 tag `v0.6.6`（对象 `7b141a8e9bea2f6944d3ae6940a49e40a732d7a9`）指向该 bump。bump 后本地宿主复跑 49 套件 325,989 checks 0 failed；远端 `firmware-build` run `52298075288` 4/4 `success`，`mac-test` run `52298075280` 按规则取消为 `cancelled`（不记通过）；tag 触发的 `studio-release` run `52299001641` 前置 `gate` 通过后 `build-sign-notarize` 自动 `skipped`（新门禁按设计跳过 Studio 构建，无审批无 bot Release）。双板全新目录生产签名构建（RSA 验签、`sdkconfig`／锁文件哈希不变、`nm` 隔离核对）与 7 项冻结资产打包（清单 SHA `5c04453e…e5fa`、`.sig` `a59ceb99…6344`）全过；draft Release（ID `500873287`）与 ModelScope `v0.6.6/` 上传后，在渠道仍为 `0.6.5` 时两侧全量下载验签通过。本地冻结包 BLE OTA：2.16 `ota_0→ota_1` 升至 `0.6.6/649` 端到端 538.252 s 全过并恢复原槽；2.06 `ota_1→ota_0` 升至 `0.6.6/649` 端到端 339.288 s 通过（OTA 后主机重开串口 REPL 超时走脚本 fallback `hard_reset` 并核对 `reset=3(SW)` 切槽记录与序号 +1），候选冒烟 `all_ok=True` 后恢复原槽。零空窗公开 Latest（`published_at=2026-12-28T13:14:28Z`）并切 `channels/stable.json*` 后，4 个公开清单 URL 逐字节一致，GitHub `latest` 经 API fallback 逐字节一致，Appcast 保持 `0.5.10` 未变。**双板真实线上生产 OTA 均通过并留在正式 `0.6.6/649`**：2.16 `ota_0→ota_1` **538.804 s**（`[490] reset=3(SW)`、线上 `gate=ota_busy` 命中、用药 `maxSeq=20` 等全保留，短录 `crc16=26121` 四方一致）；2.06 `ota_1→ota_0` **336.455 s**（`LIVE_ONLINE confirmed version=0.6.6 build=649 slot=ota_0`、包 SHA 与冻结包一致；Swift 重连与首启健康通过后主机 `open_noreset` 再遇 REPL 超时并 fallback `hard_reset` 核对 `[102] reset=3(SW)`→`[103]` 序号 +1，该 2.06 OTA 后串口 REPL 恢复现象已如实列为后续观察项，短录 `crc16=13095` 四方一致）。两板最终均在正式 `0.6.6/649`、蓝牙 `off`、主页读图正常无豆腐块。完整逐条记录见 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) 顶部 v0.6.6 执行记录。

### 2.44 2.16 底部 dock 点击不灵与触摸采样／页面渲染调度修复（纳入 0.6.5 / build 648，2026-12-26 北京时间）

- **版本与边界**：固件专用修复更新，设备版本 `0.6.5 / build 648`（2.16 触摸读取门控、`touch_hold` 预算与桌面渲染调度变化；2.06 仅版本号同步重建、共享字表零新增；Studio 保持 `0.5.10 / build 18`，Appcast、BuzzLink 帧格式与用药协议不变）。离线门禁、插桩候选物理触摸、本地冻结正式 `.bin` BLE OTA 与浸泡、正式候选物理 dock 点击与主观确认（用户原话「很好」）、CI／tag／零空窗发布及切渠道后生产线上 BLE OTA 均已完成，实测结果见本节末尾发布补充段与 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) v0.6.5 执行记录。2.16 左右横滑切一级页从未实现属既有设计，未在本轮改动。
- **左右滑切页口径核实**：维护者询问 2.16 左右滑动切页是否变不灵。核对源码与 [`ux-desktop-2.16.md`](ux-desktop-2.16.md) §2 第 6 条：2.16 设计为「五项主导航始终可见；横滑不是必要操作」，`desk_task.c`／`desk_shell.c` 从未实现一级页 tileview／左右横滑切页（有 tileview 横向翻页的是 2.06 手表端 `main/ui/ui_task.c`）。故属从未实现的新交互需求而非回归；本轮不擅自新增，仅修复 dock 点击可靠性并向维护者说明，后续若要新增需先补 UX／原型评审。
- **dock 点击不灵根因链（源码＋基线 `0.6.4/647` 实机数据双向核实）**：
  1. **适配层 IRQ 二值信号量门控吞采样／合并触点且不唤醒 LVGL worker**：`esp_lv_adapter 0.6.4` 在 `int_gpio_num != GPIO_NUM_NC` 时 `with_irq=true`，`lvgl_touch_read` 只有 `xSemaphoreTake(touch_sem, 0)` 成功才调 `custom_touch_read`，否则把缓存的 `last_state/last_point` 原样报给 LVGL。`touch_sem` 由 GPIO 下降沿 ISR 或 20 ms 补触发给出，多次中断被二值信号量合并，且 ISR 调的 `esp_lv_adapter_request_wake_from_isr` 只在 auto_sleep 下做标记、不唤醒 `lvgl_worker`。基线 `0.6.4` 维护者真实操作会话 `ui tstat`：`pEdge=73 rEdge=73`（73 次按压）窗口 `samples=828`（平均每次按压仅约 11 次 `custom_touch_read` 采样），`maxStep=233`（单次坐标跳 233 px）、`revF=8`（方向反转 8 次）、会话累计 `refrMaxUs=275,131 µs`、`dpMaxUs=105,338 µs`；且 3 s 纯空闲窗口各页 `samples=0`（不摸时几乎完全不读）。LVGL 9.6 `lv_indev.c` 规定松手时若 `indev->pointer.scroll_obj != NULL` 则不发 `LV_EVENT_CLICKED`（`desk_shell.c` 五个 dock 项均在 `LV_EVENT_CLICKED` 上调 `nav_clicked`），合并按压一旦经过／落到可滚动对象上即取消点击。
  2. **`touch_hold` 120 ms 预算把 ACK 未就绪当失败长拖尾**：CST9220 `data[6] != 0xAB`（`ESP_ERR_INVALID_RESPONSE`）表示无新报告，在松手报告写出前的窗口同样出现；120 ms 原位保持把松手拖慢并把紧随的快按并进上一次按压。20 ms `touch_hold_poll_timer_cb` 在按压期调 `esp_lv_adapter_touch_notify_interrupt` 只是再向同一个被门控的信号量补信号，不能根治合并且增加调度复杂度。
  3. **模型泵 100 ms 空闲重绘风暴挤占 LVGL worker**（所有触摸读取都在 LVGL worker 执行）：LVGL 9.6 `lv_label_set_text`（`set_text_internal`）无相同文本早退（每次 `lv_free`＋`lv_malloc`＋标脏＋layout dirty），样式 setter 同样无相等判断。基线 `0.6.4` 亮屏零触摸 3 s 窗口实测：`list` `refrN=32`（`refrAvgUs=7,438`）、`sync` `refrN=32`（`refrAvgUs=38,855`、`invPx=2,808,064`）、`settings` `refrN=32`（`refrAvgUs=28,583`、`invPx=3,015,552`）、`home` `refrN=35`（时钟跳字之外还重写存储／待同步颜色与页头 meta），而原本已有守卫的 `widgets`／`pwr` 仅 `refrN=3`。
  4. **每次切页全量重设 16 页主题＋浮层**：基线 `desk_shell_navigate` 每次调 `desk_shell_refresh_theme()`（全部 16 页 `apply_theme`＋`desk_rec`＋`desk_overlay`＋OTA 浮层＋toast 样式重设＋`lv_obj_invalidate(s_screen)`）。实测单次切页后首 0.6 s 窗口 `refrN=4～14`、`refrMaxUs=121,471～155,677 µs`、`invPx=4,188,880～7,787,084`（如 `home->widgets` `refrN=4 / refrMaxUs=155,677 / invPx=7,787,084`，`home->pwr` `refrMaxUs=130,226 / dpMaxUs=104,972`）；100 ms 级 LVGL 忙窗内完全不读触摸，快按（按下与松开落在同一忙窗内）直接消失或抓到半截。
- **修复实现（生产源码已剥离全部临时 `BEECORD_TOUCH_TRACE` 插桩，正式构建 `BEECORD_UI_INJECT=OFF`）**：
  - `boards/esp32_s3_touch_amoled_2_16/board/touch.c`：`board_touch_new` 配置 `.int_gpio_num = GPIO_NUM_NC`（`BOARD_TOUCH_INT_GPIO` 经全仓检索仅用于 `board.c` 静态断言与宏定义，不承担任何唤醒源）。适配层据此进入 `with_irq=false`，不创建 `touch_sem`，`lvgl_touch_read` 每个 indev tick 无条件调用 `custom_touch_read`；indev `read_timer` 周期保持 16 ms。
  - `touch_hold.h`：`TOUCH_HOLD_FAIL_BUDGET_MS` 由 `120u` 改为 `32u`（`touch_hold.c` 状态机逻辑不变，仍在 `raw_ok && n==0` 时立即释放、超预算单次干净超时释放、uint32 回绕安全）；`desk_task.c` 删除 `s_touch_poll_timer` 与 `touch_hold_poll_timer_cb` 及其创建，不再调 `esp_lv_adapter_touch_notify_interrupt`。
  - `desk_shell.c`：`desk_shell_create` 在 `nav_create` 后先调一次 `desk_shell_refresh_theme()` 再 `desk_shell_navigate(DESK_PAGE_HOME)`（启动一次性设好 `s_screen`／`s_container` 的 `D_BG` 与各页初始主题样式，例如 `s_foot_outer` 字体只在 `desk_widgets_apply_theme` 设置）；`desk_shell_navigate` 改为 `desk_theme_sync_page()`＋`nav_update()`＋`page_apply_theme_for(page)`＋`render_secondary_now`（`page_apply_theme_for` 把各 `DESK_PAGE_*` 映射到对应单页 `apply_theme`，四个 PWR 页统一调 `desk_pwr_apply_theme()`；换肤 `desk_theme_set` 仍走全量 `desk_shell_refresh_theme`）。`nav_update` 增加 `s_nav_style_sig[5]`（初值 `0xFF`，`sig = on_flag | (theme << 1)`，`theme = desk_theme_effective()` 为 0/1/2，六态无碰撞）缓存导航项 `bg_color`/`bg_opa` 与标签字体颜色，图标沿用既有 `on_flag`/`theme` 缓存。`desk_page_head_set_meta` 加 `strcmp` 守卫。
  - `desk_list.c`（`s_title_sub` `strcmp` 守卫）、`desk_home.c`（`s_storage_value`/`s_pending_value` 文字颜色 `lv_color_eq` 守卫）、`desk_settings.c`（`set_label_text_if` 覆盖全部取值 label）、`desk_sync.c`（`set_label_text_if`/`set_text_color_if`/`set_bg_color_if`/`set_hidden_if`、`LV_STATE_DISABLED` 先比 `lv_obj_has_state` 再改、`s_transfer_bar` 先比 `lv_bar_get_value` 再 `lv_bar_set_value`）。
  - `firmware/sim/sim_main.c`：`theme_cycles` 压测在量 `objects_before` 基线前先推进 4×50 ms 虚拟时间跑 `lv_timer_handler`（让场景设置提交的用药等快照经 100 ms `model_timer` 泵先同步进含隐藏页在内的视图），再执行原有 100 轮换肤严格断言 `objects_after == objects_before` 与图标池溢出为 0 检查——断言本身未放宽或删除。
- **离线门禁（剥离全部 trace 脚手架后的最终源码实测）**：
  - `make -C firmware/test_host clean` 后 `make -j8 test`：**49 套件、325,971 checks、0 failed**（`test_touch_hold` 33 项断言，全部用符号 `B = TOUCH_HOLD_FAIL_BUDGET_MS` 表达并检查 `1 <= B <= 50`，覆盖失败保持边界 `==B` 保持、`B+1` 释放、松手 ACK 未就绪短桥接后 `n=0` 立即释放、快速第二下独立成新按下沿、持续失败超时单次释放且不假重按、跨 `UINT32_MAX` 回绕 `fail_since` 恰好 `B ms` 保持与 `B+1 ms` 释放、NULL 保护）；`fontcheck` 通过 **614 字**（字库 C 文件零 diff）。
  - `gcc-16` `-std=c11 -Wall -Wextra -Werror` 单编 `touch_hold.c` 通过（临时对象输出到 `/tmp` 后已删）；xtensa 交叉 gcc 取 `firmware/build/release-0.6.4-2.16/compile_commands.json` 生产宏与 include 参数（去除 `-o/-c`，加 `-fsyntax-only`，无 trace 宏）对 `touch.c`、`touch_hold.c`、`desk_task.c`、`desk_shell.c`、`desk_home.c`、`desk_list.c`、`desk_sync.c`、`desk_settings.c` 共 **8/8** 个文件预检 `rc=0`。
  - 桌面 sim `make BOARD=desk -j8 flows` 全过（5 处 `--theme-cycles 100` 全部 `objects=X/X` 相等：`939/939` 四处、`wcard-med-done` 为 `959/959` 一处，图标池溢出 0），手表 sim `BOARD=watch flows` **10/10** 全过；ASan `clean` 后 `SANITIZE=1` 桌面 flows **exec=213、cmp=1、fails=0**（0 AddressSanitizer 报告），随后恢复普通桌面 sim 构建并复跑桌面／手表 flows 均 `rc=0`。
  - `check_product_copy.py`（rc=0）与 `test_product_copy.py`（12 项）、`test_validate_firmware_manifest.py`（7 项）全过；`git diff --check` 通过；全部改动新增行开源隔离敏感子串大小写不敏感扫描 **0 命中**；`firmware/CMakeLists.txt` 零 diff；生产 `main/` 中 `BEECORD_TOUCH_TRACE`／`ttrace`／`ui_trace_` 残留 **0**。
- **插桩候选（仅本地验证固件，非发布二进制）实测**：
  - 逐页亮屏 3 s 空闲窗口对比基线（`samples` 为窗口内 `custom_touch_read` 调用数，`refrN` 为窗口重绘帧数）：

    | 页面 | 基线 `0.6.4` `samples` / `refrN` / `invPx` | 候选 `samples` / `refrN` / `invPx` |
    |---|---|---|
    | 桌面 `home` | 0 / 35 / 674,632 | 160 / 3 / 108,360 |
    | 录音 `list` | 0 / 32 / 181,760 | 155 / 0 / 0 |
    | 同步 `sync` | 0 / 32 / 2,808,064 | 159 / 0 / 0 |
    | 设置 `settings` | 0 / 32 / 3,015,552 | 158 / 0 / 0 |
    | 小组件 `widgets` | 0 / 3 / 58,632 | 158 / 0 / 0 |
    | 电源 `pwr` | 0 / 3 / 49,080 | 158 / 3 / 49,080 |

    注：插桩候选串口按命令窗口读计数时每次读取本身也在 LVGL 任务上下文执行；另做**窗口内零串口命令**的 45 s 独立观察（`list` 页，`trace_cand1_phys`）：`samples=2274`（约 50.5 Hz 连续读取）、`lvTicks=2272` 与 `customCalls=2272` 1:1 相等、`called_dt_ms_avg=20.03 ms`、最大单次间隔 `maxTickDtMs=51 ms`、`refrN=0`、`invPx=0`、`pEdge=0 rEdge=0 revF=0 maxStep=0`。
  - 合成事件链与电源页回归（`BEECORD_UI_INJECT` 插桩固件）：5 个 dock 项网格命中测试 `ui hgrid` 各 `ok=81 total=81 bad=0`（5×81 全过）；100 次 `itap`（40～130 ms 按压，注入独立 `ui_inj` indev）零脚本失败，dock 五按钮对象 `ttraceNav` 的 `p` 为 `19,19,25,19,18`（合计 **100**）、`c` 同为 `19,19,25,19,18`（合计 **100**）、`pl` 全 **0**，即 **100/100 `CLICKED`、0 `PRESS_LOST`**（真实 `s_indev` 的 `ttraceEv` 为 0 证明未走真实 IRQ 路径、数据来自注入事件链，单独如实区分）；电源页 4 段 `idrag` 保持 `page=10`、`acts=0`（`scrollY` 分别为 198、0、198、37）。
  - 维护者真实手指触摸候选 #1（`physwin_cand1_physwin`／`trace_cand1_physwin_full`）：窗口内共 **11 次**真实按压（设备 `t_ms` 509,203～537,143，全部落在保存的 4096 行 ring 内）：`ttraceEv` 为 `p=11 r=11 c=11 sc=11 lp=0 relScrollObj=0`（**11/11 `CLICKED`**），`ttraceNav` 五个 dock 项 `p` = `3,1,2,1,2`（合计 9）、`c` = `3,1,2,1,2`（合计 9）、`pl` 全 0（**dock 9/9 点击成功、0 `PRESS_LOST`**，另 2 次非 dock 点击也全部 `CLICKED`）；`tstat` 窗口 `pEdge=11 rEdge=11 holdF=0 holdTO=0 revF=0 maxStep=0 touchInit=1`；每下 `5～7` 个样本、持续 78～120 ms，按压期间最大采样间隔 `maxPrTickDtMs=23 ms`；`ttraceSum` 累计 `lvTicks=7699 customCalls=7699`（1:1）。离线对 `rows.json` 独立按 `rr==0 && n>0` 切原始按下段恰得 **11 段**（`rr` 分布 `{0x108: 2370, 0: 1726}`）；用 Python 精确复刻 `touch_hold` 预算 `[0,16,32,64,120] ms` 五档回放全部得到 `pEdges=11 rEdges=11 timeoutRel=0 holdFrames=0`（证明 32 ms 预算与实际原始干净分段一致且有裕度）。
- **候选 #1 期间一次「背景局部发黑、时间看不见」根因（已根治并实机确认，如实记录）**：
  - 维护者在插桩候选 #1 首次运行期间反馈「背景有一部分是黑的，时间也看不见了」。当时抓回的 `ui snap` BMP（`cur.bmp`／`awake.bmp`）像素分析：卡片（白）／橙色录音键／白色 dock 正常，而 `s_screen` 底色区域全为 `(0,0,0)`、时钟字为 `(16,16,16)`（即暖瓷 `D_TEXT=0x101014` 经 RGB565 量化的值，蓝通道 20 量化为 16），日期色 `(90,93,99)` 对应暖瓷 `D_TEXT2=0x5D5D64` 的 RGB565 量化——说明主题仍是暖瓷，但 `s_screen` 自身底色画成了纯黑。
  - 根因由源码与精确到秒的编辑／刷机时间线双向锁定：`s_scr_main` 在 `ui_init` 先经 `ui_theme_apply_screen` 设为纯黑 `UI_COLOR_BG=0x000000`（`opa=255`），暖瓷底色 `D_BG` 只在 `desk_shell_refresh_theme()` 里写到 `s_screen`（各页文字颜色则由各页 `*_create` 自设暖瓷色）。首版插桩候选刷机（10:26）所用的 `desk_shell_navigate` 只做了 `desk_theme_sync_page(); nav_update(); render_secondary_now(...)`，而 `desk_shell_create` 启动全量刷新直到事后排查时才补上（10:33 落盘）——因此首版候选从启动起 `s_screen` 从未被写入 `D_BG`，一直保持纯黑底配暖瓷深色字，面板与快照一致。补上 `desk_shell_create` 的启动全量 `desk_shell_refresh_theme()` 并保留切页单页 `page_apply_theme_for` 后，后续多次刷机 `tbg` 检查 `lv_screen_active()` 恒为 `bg=F7F7F8 opa=255`（`s_container` `bg_opa=0`），40 余步切页／`itap`／`idrag`／6 轮换肤／10 次熄亮屏诱发与主页抓屏采样（背景 G=247）均未再出现黑底；维护者按 PWR 点亮后确认当前显示「正常」。正式候选上继续核对主页 PNG 底色与时钟清晰度。
- **未实现的新交互说明**：2.16 左右横滑切一级页从未实现（见上），本轮按范围纪律未顺手加入；如需新增，按仓库规则先补 `docs/ux-desktop-2.16.md` 与 `docs/prototype/desktop-2.16.html` 原型评审再实现。

- **本地冻结正式包实测、物理 dock 确认与发布核验补充（0.6.5 / build 648 已正式发布为 Latest）**：
  - 干净生产构建与符号隔离：全新独立目录 `firmware/build/release-0.6.5-2.16`（IDF v5.5.6）与 `release-0.6.5-2.06`（IDF v5.4.4、`env -i` 干净环境）严格串行构建，`BEECORD_OTA=ON`、`BEECORD_UI_INJECT=OFF`、`BEECORD_DIAG_TEST_COMMANDS=OFF`，`CONFIG_PM_ENABLE` 未开启；双板 `espsecure verify_signature --version 2` 均输出 `Signature block 0 verification successful using the supplied key (RSA)`，`sdkconfig` SHA-256（2.16 `312c6e98…8fd4`、2.06 `7a37c342…9447`）及 `sdkconfig.defaults`／两份依赖锁哈希构建前后不变。xtensa `nm` 实测：2.16 ELF `touch_hold_step`=1、`touch_hold_init`=1、`touch_try_init_once`=1、`touch_hold_is_pressed`=0（原唯一外部调用点为已删除的 20 ms 补触发定时器，删后静态回收，状态保持逻辑由 `touch_hold_step` 承担），`ui_cmd_bmpchunk|cmd_ui_inject|idrag`=0、`ttrace|ui_trace_`=0、`reset_for_test`=0；2.06 ELF `touch_hold_step`／`touch_hold_is_pressed`／`touch_try_init_once`／`pwrw_`／`desk_pwr`／`metronome`／注入与 trace 符号全部 **0**。冻结产物 `.bin` 与上传目录逐字节 SHA-256 一致：2.16 OTA `3,280,896 B`（`c669fa7bcd908a7110832bb04d156fd25ef1a954cb9b1b15991a77298b09b95f`），2.06 OTA `2,035,712 B`（`9164408307193a7b3086176fc51d7ecfdd5243fc3aceb53210f4c80cb6d5dcd7`）；合并包均 `12,656,640 B`（2.06 `ba74bf83f49cf9d87efd93f065e0c8f219a5b031e3f5f2e29cd8fce2f61a6e31`、2.16 `822b9218d63c27b1fe7ef947972cff9f1200c3d134bb18bfc39c172ac3e7308c`）；`firmware-manifest.json` `8a4410032684586b6b229a17961f7409a2792f77713d177a8a8d0f713a0377af`、`.sig` `b6c9834a0987926d1a3c5540c4b4fb5183af3ac33d01566a1bbe0bd1d676aec5`、`SHA256SUMS.txt` `9316b7564d9886063e72e123cf0a06919f32f53a119965268273e313667a1304`。
  - CI 与 tag：`firmware-build` run `51895898272`（4/4 任务含双 signed A/B 全 `success`）与 `firmware-host-test` run `51895898266` 在 `a3f957f` 均 `success`；`apps/` 零文件改动（`0` 文件），`mac-test` run `51895898249` 按既定批准取消（`cancelled`，不记为通过）。附注 tag `v0.6.5`（对象 `ab8686e90faa5f20967a8d9cee0b72997fe375fc`，deref `a3f957f11a469555749d1b14623dd511417942b8`）推送后 `studio-release` run `51896520387` 在 **6.97 s** 内找到并取消，最终 `completed`／`cancelled`、`steps_total=0`，无 bot 自动建 Release。
  - 零空窗 Release 与生产渠道：Release `v0.6.5`（ID `498037400`，标题 `Beecord 固件 0.6.5（build 648）`）在 draft 阶段传齐精确 7 项资产并核对 API `size`／`digest`，经本机 `ms-hub upload`（`--no-cache`、无 `--sync`）上传 ModelScope `v0.6.5/`（7 文件提交、0 删除）。在 Release 仍 draft、`channels/stable.json` 仍为 `0.6.4`（SHA `d9ed574eef874465a01fa7e5d67e304afad53b6c6e5b4903777a82fb423ec1a8`）时，ModelScope 直连与自有 `/dl/` 两侧匿名全量下载 7 项均逐字节一致、`SHA256SUMS.txt`／清单 CLI／CryptoKit 验签全过、302 指向全对。随后在本地候选验收全过后公开为非 draft／非 prerelease **Latest**（`published_at=2026-12-26T05:09:41Z`）并只切 ModelScope `channels/stable.json`／`.sig`：切后 4 个公开 `stable.json*` URL 逐字节等于已签名清单（`8a4410032684586b6b229a17961f7409a2792f77713d177a8a8d0f713a0377af`／`b6c9834a0987926d1a3c5540c4b4fb5183af3ac33d01566a1bbe0bd1d676aec5`）；GitHub `latest/download` 清单与签名匿名 curl 下载逐字节等于已签名清单；两侧 Appcast 保持 `0.5.10`（SHA `6b5b1de7…e589`）未变。
- **切渠道前本地冻结包 BLE OTA、物理 dock 点击确认、浸泡与冒烟（最终上传同一 `.bin`，测后回官方前版供线上 OTA）**：
  - 2.16 官方 `0.6.4/647`（`ota_1`）→ 本地冻结候选 `0.6.5/648`：OTA `passed`（用例 532.224 s、脚本端到端 **538.039 s**），启动 `[477] reset=3(SW) pmicOn=0x01 pmicOff=0x01 slot=ota_0 fw=0.6.5/648 board=2.16`，`review` `review: ready=1 kind=sw_reset seq=477 ack=416 unread=0`；OTA 传输期 `gate=ota_busy` 导出拒启探针命中（`st=0(idle)`／`manifest=0`），只读串口探针成功 4 次；设置、SD（`104→104` 完全一致）、用药 `planVersion=17`（`maxSeq=16`）与 coredump 均保留。候选版冒烟 `all_ok=True`（主页 PNG 已读图浅底、时钟清晰、无豆腐块，短录 `REC_20261226_123859_4997.OGG` `crc16=1509` 四方一致、ogg_check: 10 页全部校验通过（serial=0x4997fc5b，seq 0..9，CRC32=直连型 0x04C11DB7））；电源页渲染与置顶复位检查通过。
    - **候选浸泡与首轮点击窗口的测试脚本问题（如实记录，原始报告不改写）**：冒烟后先跑的首轮点击窗口脚本只在开头发了一次 `screen on`、未做防熄屏保持，约 63 s 后自动熄屏（`tstat_final` `scrOff=1`、`s_indev` 被熄屏管理器禁用、`samples` 冻结在 `3,143`、`pEdge=0`）——该窗口 `pEdge=0` 属测试脚本未保持亮屏所致，原始报告 `user_tap_ok=false` 保留不篡改。维护者实际在窗口刚结束后开始点屏，紧接着的候选浸泡（**603.22 s**、44 次采样）期间已录到 `pEdge=11 rEdge=11`、`revF=0`、`holdF=0`、`holdTO=0`；浸泡本身全过（`Backtrace`／`Guru Meditation`／`task_wdt`／`assert failed`／`Stack smashing` 全 0、`no_reboot=true`、全程同一启动 `[477]`、`ble off`、电源页 `scrollY=0` 与 `touchInit=1`），随后脚本正常恢复官方 `0.6.4/647`（`[478] reset=11(USB) pmicOn=0x01 pmicOff=0x01 slot=ota_1 fw=0.6.4/647 board=2.16`、用药 `planVersion=17` 保留）。
    - **正式候选物理 dock 点击复测窗口（同一 `0.6.5/648` 正式二进制、无 `UI_INJECT`／无 trace）**：本地 OTA 写入 `ota_0` 的冻结正式二进制原封保留，仅用 `otadata` 切槽工具在 10 s 内切回 `ota_0`（启动记录 `[479] reset=11(USB) ... slot=ota_0 fw=0.6.5/648 board=2.16`，`reset=11(USB)` 为切槽工具硬复位而非崩溃）。窗口前 15 s 准备后 `ui tstat reset` 清零，窗口内每 5 s 发 `screen on` 保持常亮，全部轮询 `scrOff=0`（`all_polls_scrOff_0=True`）。维护者真实手指连续点击约 153 s（`elapsed_s=152.89 s`）：**`pEdge=92`、`rEdge=92`（92 次按下、92 次干净释放，1:1 无合并滞留）**，`holdF=0`、`holdTO=0`（零保持帧、零超时释放）、`samples=6423`（`rawOk=3594`）、`touchInit=1`，`maxStep=178`／`revF=6`（快速连续点动与中途进入电源页 `10` 滑动期间的手指位移增量，非跨触点合并跳变）；观测到 `page` 覆盖 `[0, 1, 2, 4, 5, 10]`，即五个 dock 目标页 `0 桌面 / 1 录音 / 2 小组件 / 4 同步 / 5 设置` 全部被真实点击切换到达。窗口结束 `ble` 仍为 `off`。**维护者主观确认（2026-12-26 12:59）**：dock 手感回复「很好」（前次亦回复「没问题了」），背景与时间显示确认正常。复测后已用切槽工具切回 `ota_1` 官方 `0.6.4/647`（`[480] reset=11(USB) ... slot=ota_1 fw=0.6.4/647 board=2.16`）供生产线上 OTA。
  - 2.06 官方 `0.6.4/647`（`ota_0`）→ 本地冻结候选 `0.6.5/648`：OTA `passed`（用例 327.098 s、脚本端到端 **333.136 s**），启动 `[94] reset=3(SW) pmicOn=0x04 pmicOff=0x20 slot=ota_1 fw=0.6.5/648 board=2.06`；设置与 SD（`31→31` 完全一致）保留，冒烟 `all_ok=True`（主页 PNG 已读图无豆腐块，短录 `REC_20261226_130625_4929.OGG` `crc16=55340` 四方一致、ogg_check: 11 页全部校验通过（serial=0x4929d08c，seq 0..10，CRC32=直连型 0x04C11DB7））。候选版浸泡 **140.43 s**（6 次采样，异常关键字全 0、零重启），之后恢复官方 `0.6.4/647`（`[95] reset=11(USB) pmicOn=0x04 pmicOff=0x20 slot=ota_0 fw=0.6.4/647 board=2.06`）。
- **切渠道后真实生产线上 BLE OTA 与冒烟（`testRealBLEOnlineFirmwareUpdate`，生产双源 `productionLoader`＋公钥验签＋`confirm()`）**：
  - 2.16 官方 `0.6.4/647`（`ota_1`，`BCD-A0B6`）→ 线上正式 `0.6.5/648`（`ota_0`）：端到端 **549.89 s**（用例 542.719 s），`LIVE_ONLINE confirmed version=0.6.5 build=648 slot=ota_0`，线上包 SHA-256 与正式冻结包 `c669fa7bcd908a7110832bb04d156fd25ef1a954cb9b1b15991a77298b09b95f` 完全一致；串口 `diag` 最新启动记录 `[481] reset=3(SW) pmicOn=0x01 pmicOff=0x01 slot=ota_0 fw=0.6.5/648 board=2.16`（`reset=3(SW)` 切槽）；`review` `review: ready=1 kind=sw_reset seq=481 ack=416 unread=0`；线上 OTA 传输期 `gate=ota_busy` 门禁探针再次命中；`settings`、SD（`108→108` 一致）与用药 `planVersion=17`（`maxSeq=16`）保留。冒烟 `all_ok=True`（主页 PNG 已读图浅底时钟清晰无豆腐块，短录 `REC_20261226_131933_87CD.OGG` `crc16=24841` 四方一致）。
  - 2.06 官方 `0.6.4/647`（`ota_0`，`BCD-343A`）→ 线上正式 `0.6.5/648`（`ota_1`）：端到端 **345.178 s**（用例 339.161 s），`LIVE_ONLINE confirmed version=0.6.5 build=648 slot=ota_1`，线上包 SHA-256 与正式冻结包 `9164408307193a7b3086176fc51d7ecfdd5243fc3aceb53210f4c80cb6d5dcd7` 完全一致；串口 `diag` 最新启动记录 `[96] reset=3(SW) pmicOn=0x04 pmicOff=0x20 slot=ota_1 fw=0.6.5/648 board=2.06`（`reset=3(SW)` 切槽）；`settings` 与 SD（`33→33` 一致）保留。冒烟 `all_ok=True`（主页 PNG 已读图无豆腐块，短录 `REC_20261226_132624_38B7.OGG` `crc16=7717` 四方一致）。
  - **最终状态**：两板均停留在正式发布的 **`0.6.5/648`**（2.16 `ota_0`、2.06 `ota_1`）、蓝牙均为 `off`、串口会话全部释放；TF 卡按维护者决定保留全部既有与测试文件不清理。既有历史 coredump 前后 `post_ota_coredump_unchanged` 核对一致（非本次引入）。
- **微雪项目页与边界声明**：按维护者明确授权（「你完成测试后还是提交、推送、发固件更新，更新微雪页（如果还在审核就撤回更新后再提交）」），先撤回 `0.6.4` 在审稿为 `draft`（撤回后 `pending=0/draft=1`），再提交 **`0.6.5`（build 648）** 并显式携带 `--video-url https://www.bilibili.com/video/BV1oYSgzPEyo` 与 `--max-firmwares-per-model 10`（裁剪最旧历史绑定以满足平台每型号 10 个上限）：平台自动检查 `check_report.status=passed` 后进入 `pending`（后台 `pending=1/draft=0`）；正文与主稿 `body.md` 逐字一致、版本段 `0.6.5（build 648）` 与 `v0.6.5` 链接正确、10 张可见图无缺失、双型号默认固件为 `0.6.5` 合并包且 `hashes` 匹配、`video_url` 在在审稿为新 BV，独立复核 **20/20 项全 True**；`account-after-submit.png`、`preview-top-pending.png` 与 `preview-detail-pending.png` 均已读图。审核期间公开页仍展示已发布的 `0.6.1（build 644）`（公开正文、`published_at=2026-12-25T09:15:55.073115+08:00`、封面与公开 `video_url` `BV1dJU8zDE9P` 均未变）；文档定稿时实时复核审稿状态：`pending`（当前为 **`pending`（已提交审核，待官方审核）**）。证据归档于私有仓 `docs/beecord/waveshare-upload-19/`（历史 `14`～`18` 归档未回改）；`tools/waveshare` 32 项单测与 `check_waveshare_copy.py --firmware-version 0.6.5 --firmware-build 648` 均通过。2.16 左右横滑切一级页属从未实现的交互（非回归），未在本版加入。
### 2.43 2.16 电源页滚动不跟手与触控读取保持链修复（纳入 0.6.4 / build 647，2026-12-26 北京时间）

- **版本与边界**：本版为固件专用修复更新，设备版本 `0.6.4 / build 647`（仅 2.16 触控与滚动／渲染行为变化；2.06 仅版本号同步重建、共享字表零新增；Studio 保持 `0.5.10 / build 18`，Appcast、BuzzLink 帧格式与用药协议不变）。离线门禁、实机受控 A/B／压力、本地候选正式 `.bin` BLE OTA 与浸泡、CI／tag／零空窗发布及切渠道后生产线上 BLE OTA 均已完成并全部通过，实测结果见本节末尾发布补充段与 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) v0.6.4 执行记录。本次发布由维护者授权在其休息期间闭环完成（「我去睡觉，你完成后提交 push 发布固件更新，提交微雪」）；**物理手指主观手感已于 2026-12-26 上午由维护者在正式版实机复核确认满意（反馈「现在手感非常好」）**。
- **根因链（源码＋实机双向核实）**：
  1. **滚动命中结构缺陷（电源页特有主因）**：`lv_indev_search_obj` 只命中 `clickable` 对象（`lv_obj_hit_test` 首行检查 `lv_obj_is_clickable`）；`body_scroll_make` 用 `clear_obj` 建滚动体并设 `clickable=false`，卡片与标签同样 `clickable=false`，而外层 `page_obj_create` 的 `page` 保留 `lv_obj` 默认 `clickable=1`、`press_lock=1` 且 `scrollable=false`。手指按在卡片/文本上时 `act_obj` 直接落在外层 `page`，按住期间因 `press_lock` 不重搜命中对象，`lv_indev_find_scroll_obj` 沿 `page -> s_container -> screen` 父链向上找，永远走不到子级 `body`。实机 `ui hgrid` 在 legacy 基线上实测：`hero_center(240,140)`、`health_center(240,290)`、`volt_hint_area(240,315)` 三者命中指针完全相同（均为外层 `page` 指针），而 `btn_test`／`btn_exp`／`hint`／返回键各自命中自己的按钮指针。
  2. **适配层忽略 `read_data` 返回值喂旧缓存**：2.16 使用 `esp_lv_adapter 0.6.4`（`dependencies.esp32_s3_touch_amoled_2_16.lock`），其 `lvgl_touch_read` 调 `esp_lcd_touch_read_data(handle)` **不接收返回值**，随后调 `esp_lcd_touch_get_data`；而 `esp_lcd_touch 1.2.1` 的 `esp_lcd_touch_get_data` 无论是否取到新点均返回 `ESP_OK`，点数为 `tp->data.points`。CST9217 驱动 2.0.0 在 `data[6] != 0xAB` 时提前返回 `ESP_ERR_INVALID_RESPONSE`（该分支 `ESP_LOGE` 被注释掉、日志完全静默，不更新 `tp->data.points`），I²C 失败分支同样不更新缓存点数。结果无新报告读取（含正常无触点状态）被当成旧点数／旧坐标的新样本喂给 LVGL：旧坐标重复产生反向 `vect`（抵消 `scroll_sum` 达 10px 阈值并污染 `vect_hist` 抛掷估计）、旧 `points=0` 在 `scroll_obj` 未锁定时触发假 `RELEASED`（LVGL `indev_proc_release` 在 `scroll_obj==NULL` 且 `pointer.pressed` 未清时直接发 `LV_EVENT_CLICKED`）、松手读失败且无后续 IRQ 时令适配层 `last_state` 卡在 `PRESSED` 直到下次触摸再跳变。
  3. **indev 采样节拍被空闲重绘挤压**：适配层 ISR `esp_lv_adapter_request_wake_from_isr` 在未开 auto_sleep 时不唤醒 LVGL worker；indev `read_timer` 默认周期为 `LV_DEF_REFR_PERIOD=33ms`，且 `desk_pwr_render` 每 100 ms 无脏检查调用 `badge_apply`／`ctl_apply`／`lbl_style`／`lv_label_set_long_mode`（LVGL 9.6 的 `lv_label_set_long_mode` 与 `lv_obj_set_local_style_prop` 均无相等值早退，`long_mode` 必调 `lv_obj_invalidate`＋`lv_obj_mark_layout_as_dirty`，`DRAW_AREA_FLAGS` 属性先 `lv_obj_invalidate`），`desk_shell_render` 还对隐藏页每 100 ms 无条件 `lv_label_set_text`。实机 legacy 基线电源页空闲 8 s（屏幕点亮、无触摸）即重绘 **81 帧**（每 100 ms 一次），单帧 `RENDER_START→RENDER_READY` 均值 **54,445 µs**，模型泵 `desk_pwr_render` 均值 **9,123 µs**（最大 10,378 µs），累计标脏 **104,722,080 px**；4 s `tprobe`（每 5 ms 补发一次适配层公开 `touch_sem` 通知）LVGL 仅完成 **44 次**触摸读取（约 **11 Hz**），其中 **44 次全部 `ackErr` 且 `staleInj=44`**（把旧缓存当新样本交给 LVGL）。
- **修复实现（仅 2.16，生产源码已清理全部 A/B 临时宏）**：
  - `touch_hold.c/.h`（纯 C 无 LVGL／IDF 依赖，编入 2.16 `main`，2.06 不编译）：`touch_hold_step` 只在 `raw_ok` 时采纳新坐标／点数；按压中 `raw_ok=false` 在 `TOUCH_HOLD_FAIL_BUDGET_MS=120ms` 内输出原坐标 `count=1`，超时仅一次 `count=0` 释放（`uint32` 差值回绕安全）；未按压时失败恒保持释放，绝不制造假按下沿。
  - `desk_task.c` 经公开 `esp_lv_adapter_set_touch_callbacks` 注册 `custom_touch_read`：`read_data` 非 `ESP_OK` 不调 `get_data`，按保持状态机填 `*count` 与首点坐标后返回 `ESP_OK`（遵循适配层 `ESP_OK` 才按 `count` 更新、`非 ESP_OK` 强制 release 的官方契约）；`indev` `read_timer` 周期设 16 ms；20 ms `touch_hold_poll_timer_cb` 仅在 `touch_hold_is_pressed` 时调公开 `esp_lv_adapter_touch_notify_interrupt(s_indev)` 兜底松手读取。触控 I²C `touch_io.c` 保持 **100 ms 单次 `i2c_master_transmit/receive`、零内层重试**（仅原子被动计数，总线时序与正式 `0.6.3` 完全一致）。
  - 触控开机初始化 `touch_try_init_once`（`board_display_lock` 下运行、内部 `esp_lv_adapter_lock` 为递归锁安全）：开机同步最多 3 次（间隔 `pdMS_TO_TICKS(100)` = 10 tick），失败清理 `tp`／`tp_io`（`esp_lcd_touch_del`／`esp_lcd_panel_io_del` 释放 I²C 设备与 IO 内存，不泄漏）；仍失败时 LVGL 定时器每 2 s 最多重试 30 次，成功即删定时器并经 `screen_pwr_set_indev`（持锁写 `s_indev` 并按 `!s_off` 设 `lv_indev_enable`）同步熄屏触控启用态。
  - `desk_pwr.c` 滚动体 `lv_obj_set_clickable(b, true)`；`lbl_apply_f`／`badge_apply_f`／`ctl_apply_f` 与 `set_mt`／`set_pad_h`／`set_pad_v`／`set_min_h`／`bar_set_pct` 加变更或目标缓存判断，`retheme_common` 用 `force=true` 保证换肤全量重刷，`FR_CALLOUT` 失败态标题也统一走 `lbl_style` 缓存；`desk_shell_render` 只渲染 `s_current` 对应的二级页，`desk_shell_navigate` 立即 `render_secondary_now` 刷新一次。
  - 只读串口诊断 `ui tstat [reset]` 与 `ui tprobe [ms]` 保留在正式版（窗口统计在 LVGL 锁内先清零再取快照返回，无并发撕裂；新增 `ui` 帮助文本全部纯 ASCII，**`fontcheck` 仍 614 字、零新增字形**）。`idrag`／`bmpchunk` 注入与抓屏测试命令仅在 `BEECORD_UI_INJECT` 下编译，正式版 `OFF`。
- **离线门禁（清理脚手架后的最终源码实测）**：
  - `make -C firmware/test_host test`：**49 套件、325,961 checks、0 failed**（新增 `test_touch_hold` 23 项断言覆盖初次失败无假按下、按压中失败保持原位不重复松手、预算边界 `==120ms` 保持与 `120+1ms` 释放、恢复后无多余释放／重按沿、超时后再触新发干净新按下沿、有效 `n=0` 立即释放、uint32 tick 回绕 111 ms 保持／131 ms 释放、空指针保护）；`fontcheck` 通过 **614 字**；字库 C 文件零 diff；`ogg_check` 与反向坏页拒绝通过。
  - gcc-16 严格 `-std=c11 -Wall -Wextra -Werror` 单独编译 `touch_hold.c` 通过；xtensa 交叉 gcc 以 `build.ninja` 真实 `FLAGS/DEFINES/INCLUDES` 对 `prod_release_no_inject`（`UI_INJECT` 未定义、`TOUCH_LEGACY` 未定义）与 `inject_on` 两组宏分别 `-fsyntax-only` 预检 `desk_task.c`／`desk_pwr.c`／`desk_shell.c`／`desk_console.c`／`touch_io.c` 全部通过。
  - `python3 tools/check_product_copy.py`（README 无内部代号、71 链接锚点、海报 `COPY`）与 `test_product_copy.py`（12 项）、`test_validate_firmware_manifest.py`（7 项）全部通过；`git diff --check` 通过；新增行开源隔离敏感子串（按开源分界文档 §5 清单大小写不敏感全量扫描）零命中。
  - 桌面 sim `make -C firmware/sim BOARD=desk -j8 flows` 全过（新增两条回归 flow：`w2-pwr-body-hit-self` 断言 hero 与健康卡中心 `lv_indev_search_obj` 命中滚动体自身且 `w2-home-fold-ok` 首屏折叠不变；`w2-pwr-body-scroll-kept` 断言多次模型泵渲染后滚动偏移保持不跳动），手表 sim `BOARD=watch flows` **10/10** 全过。ASan（`clean` 后 `all SANITIZE=1`，Python `shell=False` 直传 `DYLD_LIBRARY_PATH` 与 `ASAN_OPTIONS`）桌面 **213/213** 条 flows 子进程 rc=0、`EXPECT FAIL` 0、AddressSanitizer 报告 0，静态 BMP `cmp` 一致 1 项；ASan 后已恢复普通桌面 sim 构建并复跑 flows 通过。
- **实机严格 A/B（同一 ESP32-S3-Touch-AMOLED-2.16，USB 下载模式失败安全写入 `ota_1`，先把 `otadata` 指到官方 `ota_0` 再写候选最后切 `ota_1`，启动均核验 `slot=ota_1`、用药 `planVersion=17`／`maxSeq=16` 保留、`ble state off`、`rec=0`）**：
  - 本地插桩候选均带 `BEECORD_UI_INJECT=ON` 与只读计数；legacy 基线（`BEECORD_TOUCH_LEGACY_AB=ON`）复刻适配层默认读、`touch_io` 100 ms 单次与旧 `desk_pwr` 无脏检查／旧 `desk_shell` 全页渲染／`body` 不可点；fix 候选（`OFF`）为最终修复路径。对照报告 JSON 保存在本机 `build/touch-ab/ab_measure_legacy_base3.json` 与 `ab_measure_fix3.json`。
  - **命中与 12 段卡片起笔往返滑动**（固定轨迹 `(240,330)↔(240,160)` 170 px 手指位移、20 步×20 ms、释放后 0.6 s 惯性沉降）：
    - legacy：`hero_center`／`health_center` 命中 `0x3c37975c`（外层 `page`，非 `bodyPtr=0x3c37b5b0`）；12 段 `dScroll` **全部为 0**（`min=0/max=0`、上下方向均值均 0）——实机复现「按在卡片上滑不动」。`d_acts=0`。
    - fix：`hero_center`／`health_center` 命中 `0x3c37b5d8`（**等于 `bodyPtr`**），而 `btn_test`／`hint_row` 仍命中各自按钮指针；12 段 `dScroll` 全部非零且上下严格对称（向下内容均值 **+199.33 px**、向上均值 **−199.33 px**，`dScroll_abs` 均值 **199.33 px**、`min=198/max=206`），`d_acts` 合计 **0**（零误触按钮／`ACT_SCROLL_BOTTOM`），`page` 恒为电源页枚举 10。`tprobe` 与滑动窗口串口无 `Backtrace`／TWDT 崩溃行。
  - **8 s 空闲电源页（屏幕亮、零触摸）与 4 s `tprobe` 触摸读取频率**：
    - 空闲：legacy `refrN=81`、`invPx=104,722,080`、`invN=11,752`、`dpAvgUs=9,123`（`dpMaxUs=10,378`）、`refrAvgUs=54,445`；fix `refrN=7`、`invPx=114,520`（**−99.89%**）、`invN=21`、`dpAvgUs=1,168`（**−87.2%**，`dpMaxUs=2,001`）、`refrAvgUs=6,067`（**−88.9%**）。
    - `tprobe 4s`：legacy `samples=44`（约 11 Hz）、`ackErr=44`、`staleInj=44`；fix `touchInit=1`、`samples=201`（约 **50 Hz**，提升 **4.57 倍**）、`ackErr=201`（无手指时 CST9220 `0xD000` 无新报告的 ACK 非 `0xAB` 属正常握手响应）而 **`staleInj` 语义为 0（保持态输出受控、未采用旧缓存坐标）**，`pEdge=0/rEdge=0`（零假按下／释放沿），`holdF=0/holdTO=0`（未按压不触发按压保持）。
  - **64 段多区域混合压力（`stress_fix3.json`）**：在 hero 卡、健康卡、`待机体检` 按钮列（x=120 起笔穿过按钮）、`下滑查看 ›` hint 行（`ACT_SCROLL_BOTTOM` 所在行）4 个起笔区正反向往返共 **64 段**滑动（163.29 s 压测循环）：64/64 完成，`d_acts` 全部 0（`acts` 全程累计为 0），`page` 全程保持 10，`scrollY` 有界；串口窗口内 `Backtrace`／`Guru Meditation`／`task_wdt`／`assert failed`／`Stack smashing` 计数全 **0**，最新启动号保持 `[465]` 零自发重启，`med` `planVersion=17/storeEpoch=1/maxSeq=16` 不变、`ble state off` 不变。
  - **截图读图**：两候选均经 `ui snap`（写 SD BMP）＋测试宏 `bmpchunk` 分块拉取得到精确 691,254 字节 BMP（绕开 `ui snapusb` 57 B 行 `fflush` 12k 行约 20 s 0-tick `vTaskDelay` 饿死 `IDLE0` 触发非 panic TWDT 把 `Backtrace` 插进 base64 流的方法学问题——已用 `diag` 确认当时启动号未变、非设备重启），转 PNG 后 ReadMediaFile 读图确认电源页主视觉、按钮、健康卡、hint 与底部导航版式／文字与基线完全一致、无豆腐块无裁切。
- **A/B 期间发现并拦下的自身改动回退（如实记录，未带入发布）**：曾尝试把 `touch_io` 单次 I²C 超时从 100 ms 缩到 25 ms（HZ=100 下 2 tick）并加内层重试。结果 fix 连续两次开机（`[462]`、`[464]`）`touchInit=0`（`CST9217 Enter command mode failed`），而 legacy 100 ms 两次开机均 `touchInit=1`；设备对 `0x5A` 的地址探针 `i2c_master_probe` 仍返回 `ESP_OK`，但 `0xD101` 命令模式写连续失败。推断 CST9220 内部处理／时钟拉伸或总线锁等待超过 2 tick 触发超时，超时本身导致后续设备句柄事务退化。遂在发布前彻底撤销 `touch_io` 超时缩短与内层重试（恢复官方 100 ms 单次时序），回退后 fix 开机一次通过 `touchInit=1` 且全部 A/B 通过。另实机观测到一次 `0.6.3` 式单次开机初始化失败后整段 `touch not init`（boot `[462]`），由此促成上述开机＋后台有界重试机制。
- **整屏滚动帧耗时边界（`BEECORD_SCROLL_PERF_DIAG` 本地测试宏 `FLUSH_*` 事件实测）**：fix 实际整页滚动时单帧 `RENDER_START→RENDER_READY` 均值 **82,532 µs**（峰值均值 93,659 µs），其中按帧摊薄 `FLUSH` 回调 CPU 约 **6,458 µs**、`FLUSH_WAIT` DMA 等待约 **12,549 µs**、其余软件绘制估算约 **63,526 µs**（软件绘制占约 77%）。因此双缓冲最多重叠约 12 ms DMA 等待，收益有限且会多占内部 RAM（内部 free 当前约 86 KB、最小曾约 35 KB），不采用此前已失败的 PSRAM 双缓冲路径，也不改显示缓冲行数或删减卡片视觉样式；流畅度改善主要来自滚动命中恢复、消除空闲 10Hz 重绘与触摸采样从约 11 Hz 提升到约 50 Hz。物理手指主观「跟手」体验已于 2026-12-26 经维护者实机复核确认（反馈「现在手感非常好」）。

- **发布、构建隔离与镜像核验补充（0.6.4 / build 647 已正式发布为 Latest）**：
  - 干净生产构建与符号隔离：全新独立目录 `firmware/build/release-0.6.4-2.16`（IDF v5.5.6）与 `release-0.6.4-2.06`（IDF v5.4.4、`env -i` 干净环境）严格串行构建，`BEECORD_OTA=ON`、`BEECORD_UI_INJECT=OFF`、`BEECORD_DIAG_TEST_COMMANDS=OFF`，`CONFIG_PM_ENABLE` 未开启；双板 `espsecure verify_signature --version 2` 均输出 `Signature block 0 verification successful using the supplied key (RSA)`，`sdkconfig` SHA-256（2.16 `312c6e98…8fd4`、2.06 `7a37c342…9447`）及 `sdkconfig.defaults`／两份依赖锁哈希构建前后不变。xtensa `nm` 实测：2.16 ELF `touch_hold_step`=1、`touch_hold_is_pressed`=1、`touch_try_init_once`=1，`ui_cmd_bmpchunk|cmd_ui_inject|idrag`=0、`reset_for_test`=0；2.06 ELF `touch_hold_step`／`touch_hold_is_pressed`／`touch_try_init_once`／`pwrw_`／`desk_pwr`／`metronome`／注入符号全部 **0**。冻结产物 `.bin` 与上传目录逐字节 SHA-256 一致：2.16 OTA `3,280,896 B`（`74a99cfb390c1f43a20c35ffa3a53be58cd5d2259e685b3d933dd212b55c6a4d`），2.06 OTA `2,035,712 B`（`9b14c804e8f547a39b04b19b05703cc33dbfa2d44427f7334e0f8b14db62195c`）；合并包均 `12,656,640 B`（2.06 `7b6e07fcdf5140efc775442faf0c557e3edafe670b0c8596843fad0a420b1e14`、2.16 `0253d5923d685e108b797d3b72bacee2886881cf896dcbe4cdbc439a375ba5f3`）；`firmware-manifest.json` `d9ed574eef874465a01fa7e5d67e304afad53b6c6e5b4903777a82fb423ec1a8`、`.sig` `8115343210444c52ba193502753dc9782e8f182df014dba39b854fe419722d14`、`SHA256SUMS.txt` `7567b04a93c75508220cdb56f6cbd1d717668238f021eafa416d7b8f4780f3d9`。
  - CI 与 tag：`firmware-build` run `51835550766`（4/4 任务含双 signed A/B 全 `success`）与 `firmware-host-test` run `51835550743` 在 `5651918` 均 `success`；`apps/` 零文件改动（`0` 文件），`mac-test` run `51835550863` 按既定批准取消（`cancelled`，不记为通过）。附注 tag `v0.6.4`（对象 `a253d878b1df3125d76547a711df05666f4306d0`，deref `5651918af8d74872a323a92a5860a4690d44b41a`）推送后 `studio-release` run `51836355950` 在 **7.03 s** 内找到并取消，最终 `completed`／`cancelled`、`steps_total=0`，无 bot 自动建 Release。
  - 零空窗 Release 与生产渠道：Release `v0.6.4`（ID `497650686`，标题 `Beecord 固件 0.6.4（build 647）`）在 draft 阶段传齐精确 7 项资产并核对 API `size`／`digest`，经本机 `ms-hub upload`（`--no-cache`、无 `--sync`）上传 ModelScope `v0.6.4/`（7 文件提交、0 删除）。在 Release 仍 draft、`channels/stable.json` 仍为 `0.6.3`（SHA `71cecb98b54791fdebfbf9a03b23f69e14f856ed64f27b4cd92b64fb5adbeef4`）时，ModelScope 直连与自有 `/dl/` 两侧匿名全量下载 7 项均逐字节一致、`SHA256SUMS.txt`／清单 CLI／CryptoKit 验签全过、302 指向全对。随后公开为非 draft／非 prerelease **Latest**（`published_at=2026-12-25T19:55:35Z`）并只切 ModelScope `channels/stable.json`／`.sig`：切后 4 个公开 `stable.json*` URL 逐字节等于已签名清单（`d9ed574eef874465a01fa7e5d67e304afad53b6c6e5b4903777a82fb423ec1a8`／`8115343210444c52ba193502753dc9782e8f182df014dba39b854fe419722d14`）；GitHub `latest/download` 本机匿名 curl 因 CDN 超时未完整取回（gh_cdn_err 已存证），已用 `gh api` 认证按资产下载逐字节核对一致（API fallback 通过，随后线上 OTA 的 productionLoader 双源加载实测兜底）；两侧 Appcast 保持 `0.5.10`（SHA `6b5b1de7…e589`）未变。
- **切渠道前本地冻结包 BLE OTA、冒烟与浸泡（最终上传同一 `.bin`，测后回官方前版供线上 OTA）**：
  - 2.16 官方 `0.6.3/646`（`ota_0`）→ 本地冻结候选 `0.6.4/647`：OTA `passed`（用例 533.470 s、脚本端到端 **538.041 s**），启动 `[468] reset=3(SW) pmicOn=0x01 pmicOff=0x01 slot=ota_1 fw=0.6.4/647 board=2.16`，`review` `review: ready=1 kind=sw_reset seq=468 ack=416 unread=0`；OTA 传输期 `gate=ota_busy` 导出拒启探针命中（`st=0(idle)`／`manifest=0`），只读串口探针成功 4 次；设置、SD（`97→97` 完全一致）、用药 `planVersion=17`（`maxSeq=16`）与 coredump 均保留。候选版冒烟 `all_ok=True`（主页 PNG 已读图无豆腐块，短录 `REC_20261226_033455_96A2.OGG` `crc16=56246` 四方一致、ogg_check: 10 页全部校验通过（serial=0x96a21127，seq 0..9，CRC32=直连型 0x04C11DB7））；W2 电源页渲染与置顶复位检查通过。随后候选版浸泡 **613.87 s**（33 次采样，`Backtrace`／`Guru Meditation`／`task_wdt`／`assert failed`／`Stack smashing` 全 0、零重启、`ble off`、电源页 `touchInit=1`／`mode=fix`），之后恢复官方 `0.6.3/646`（[469] reset=11(USB) pmicOn=0x01 pmicOff=0x01 slot=ota_0 fw=0.6.3/646 board=2.16）。
  - 2.06 官方 `0.6.3/646`（`ota_1`）→ 本地冻结候选 `0.6.4/647`：OTA `passed`（用例 347.586 s、脚本端到端 **353.306 s**），启动 `[90] reset=3(SW) pmicOn=0x04 pmicOff=0x20 slot=ota_0 fw=0.6.4/647 board=2.06`；设置与 SD（`27→27` 完全一致）保留，冒烟 `all_ok=True`（主页 PNG 已读图无豆腐块，短录 `REC_20261226_035223_09A6.OGG` `crc16=3213` 四方一致、ogg_check: 11 页全部校验通过（serial=0x09a68877，seq 0..10，CRC32=直连型 0x04C11DB7））。候选版浸泡 **130.42 s**（5 次采样，异常关键字全 0、零重启），之后恢复官方 `0.6.3/646`（[91] reset=11(USB) pmicOn=0x04 pmicOff=0x20 slot=ota_1 fw=0.6.3/646 board=2.06）。
- **切渠道后真实生产线上 BLE OTA 与冒烟（`testRealBLEOnlineFirmwareUpdate`，生产双源 `productionLoader`＋公钥验签＋`confirm()`）**：
  - 2.16 官方 `0.6.3/646`（`ota_0`，`BCD-A0B6`）→ 线上正式 `0.6.4/647`（`ota_1`）：端到端 **527.951 s**（用例 524.007 s），`LIVE_ONLINE confirmed version=0.6.4 build=647 slot=ota_1`，线上包 SHA-256 与正式冻结包 `74a99cfb390c1f43a20c35ffa3a53be58cd5d2259e685b3d933dd212b55c6a4d` 完全一致；串口 `diag` 最新启动记录 `[470] reset=3(SW) pmicOn=0x01 pmicOff=0x01 slot=ota_1 fw=0.6.4/647 board=2.16`（`reset=3(SW)` 切槽）；`review` `review: ready=1 kind=sw_reset seq=470 ack=416 unread=0`；线上 OTA 传输期 `gate=ota_busy` 门禁探针再次命中；`settings`、SD（`99→99` 一致）与用药 `planVersion=17`（`maxSeq=16`）保留。冒烟 `all_ok=True`（主页 PNG 读图正常无豆腐块，短录 `REC_20261226_040523_6DFA.OGG` `crc16=21756` 四方一致）。
  - 2.06 官方 `0.6.3/646`（`ota_1`，`BCD-343A`）→ 线上正式 `0.6.4/647`（`ota_0`）：端到端 **335.241 s**（用例 331.806 s），`LIVE_ONLINE confirmed version=0.6.4 build=647 slot=ota_0`，线上包 SHA-256 与正式冻结包 `9b14c804e8f547a39b04b19b05703cc33dbfa2d44427f7334e0f8b14db62195c` 完全一致；串口 `diag` 最新启动记录 `[92] reset=3(SW) pmicOn=0x04 pmicOff=0x20 slot=ota_0 fw=0.6.4/647 board=2.06`（`reset=3(SW)` 切槽）；`settings` 与 SD（`29→29` 一致）保留。冒烟 `all_ok=True`（主页 PNG 读图正常无豆腐块，短录 `REC_20261226_041159_2846.OGG` `crc16=12687` 四方一致）。
  - **最终状态**：两板均停留在正式发布的 **`0.6.4/647`**（2.16 `ota_1`、2.06 `ota_0`）、蓝牙均为 `off`、串口会话全部释放；TF 卡按维护者决定保留全部既有与测试文件不清理。既有较早的 `task=orient` 历史 coredump 前后 `post_ota_coredump_unchanged` 核对一致（非本次引入）。
- **微雪项目页与边界声明**：按维护者明确授权（含休息期间闭环发布与撤回在审稿授权），先撤回 `0.6.3` 在审稿为 `draft`（撤回后 `pending=0/draft=1`），再用新增 `--video-url` 参数提交 **`0.6.4`（build 647）** 并显式指定新 B 站演示视频 `https://www.bilibili.com/video/BV1oYSgzPEyo`：平台自动检查 `check_report.status=passed` 后进入 **`pending`（待官方审核）**，后台 `pending=1/draft=0`；正文与主稿 `body.md` 逐字一致、版本段 `0.6.4（build 647）` 与 `v0.6.4` 链接正确、10 张可见图无缺失、双型号默认固件为 `0.6.4` 合并包且 `hashes` 匹配、`video_url` 在在审稿已更新，独立复核 **20/20 项全 True**；`account-after-submit.png`、`preview-top-pending.png`（内嵌 B 站播放器已渲染新视频标题与封面）与 `preview-detail-pending.png` 均已读图。审核期间公开页仍展示已发布的 `0.6.1（build 644）`，公开 `video_url`（旧 `BV1dJU8zDE9P`）、`published_at` 与封面均未变。证据归档于私有仓 `docs/beecord/waveshare-upload-18/`；`tools/waveshare` 32 项单测与 `check_waveshare_copy.py --firmware-version 0.6.4 --firmware-build 647` 均通过。**物理手指主观「跟手」手感已于 2026-12-26 经维护者实机复核确认满意（反馈「现在手感非常好」），主观手感项关闭**；整屏滚动单帧约 82.5 ms 的软件绘制下限与共享 I²C 底层间歇异常未关闭项亦如实保留。
- **用户主观复核（已完成）**：2026-12-26 上午维护者在正式发布的 `0.6.4/647`（2.16 `ota_1`）上完成电源页实机滑动复核，反馈「**现在手感非常好**」；电源页物理手指主观滑动手感体验项按维护者确认关闭（同 §2.37 节拍器主观复核关闭口径）。
### 2.42 供电健康方案 1 分级修订与用药快照 seqlock 死锁根治（纳入 0.6.3 / build 646，2026-12-25）

- **范围与版本边界**：两项改动分别由维护者拍板（健康方案 1）与明确授权修复（用药快照死锁根治），统一纳入 **`0.6.3 / build 646`** 固件专用更新（仅 2.16 行为调整；2.06 仅版本号同步重建；Beecord Studio 保持 `0.5.10 / build 18`，Appcast 与 BuzzLink 协议不变）。已发布的 `0.6.2` 二进制仍含旧 seqlock 死锁隐患与旧健康锁存规则。离线门禁、本地候选 BLE OTA、实机 L4、生产线上 BLE OTA 与微雪撤回重提均已实测完成，实测结果见本节末尾补充段及 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) v0.6.3 执行记录。
- **A. 方案 1 供电健康分级修订（`pwrw_health_eval` 与 `desk_pwr.c`）**：
  - **实机背景数据（22:24 只读诊断）**：2.16 运行正式 `0.6.2/645` 时电源页显示琥珀横幅 `供电保护异常 · 当前读数可能不准，建议导出诊断`、健康 `需检查`（`health=2`）；但实时 `vbat=4154 mV`、`pctKnown=1`、`sampleOk=1`、`readOk=3667 / readErrs=1 / consecErr=0`、`rails=0/0/0`（`rail_fix_fail=0`），触发源仅为 `guard i2c=3/2/1` 即 `i2c_first_err=3 / i2c_recover_ok=2 / i2c_resync_fail=1`。`am i2c` 失败时间线显示：开机后 `70.542s` 首读失败 `0x107`（`ESP_ERR_TIMEOUT`）、`70.572s` 芯片 ID 探活再失败 `0x107`（`resyncFail` 记为 1）；`75.337s` 首读失败 `0x107` 但 20ms 后探活重读自愈；`3687.652s` 首读失败 `0x103`（`ESP_ERR_INVALID_STATE`）当场重试自愈。原规则对 `i2c_resync_fail>0` 单次开机锁存 `FAIL` 直到重启，造成底层早已恢复却整段开机挂强告警。
  - **修订后真值表**：`!pct_known` → `UNKNOWN`（`待确认`）不变；`FAIL`（`需检查`＋顶部琥珀横幅）仅在 `rail_fix_fail > 0`、`consec_sample_errs >= 3`、或 `i2c_resync_fail > 0 且 consec_sample_errs > 0`（重同步失败后最近一次采样仍失败）；`RECOVERED`（`已自愈`、琥珀徽标、**无顶部横幅**）为无 `FAIL` 且满足 `rail_drift_events > 0`、`adc_repair_count > 0` 或 `i2c_resync_fail > 0 且 consec_sample_errs == 0`（重同步失败后随下一次采样成功自动转入，不锁存）；其余 `OK`。这样 `consec_sample_errs`（仅在 `sample_once()` 返回 `ESP_OK` 时清零）同时精确表达「当前采样已恢复／仍在失败」，无需改结构体布局。
  - **UI 文案分支**：`RECOVERED` 下保留原轨漂移文案（`电压轨曾漂移 N 次，已自动恢复`＋原第二行）与 ADC 分支（`电源配置已自动恢复`）；新增无轨漂移且 `i2c_resync_fail > 0` 分支：第一行 `总线曾波动已恢复 · 当前采样正常`、第二行 `此前发生 N 次总线异常，均已自动恢复`。`fontcheck` 仍 **614** 字通过，**字表零新增字形、字库二进制零改动**。
  - **sim 与原型覆盖**：`pwrw_sim_bridge_sync_derived()` 改为通过真实 `pwrw_health_eval` 派生 `s_snap.health`（与目标桥同模型）；`pwr-health-fail` 场景改注入 `rail_fix_fail=1`（对应 UX「守护修复失败」语义）、`pwr-health-recovered` 保持轨漂移输入，新增场景 `pwr-health-bus-recovered` 注入与实机一致的 `i2c_first_err=3 / recover_ok=2 / resync_fail=1 / consec_sample_errs=0` 及 USB 满充输入；新增两个 LVGL 对象级 token `w2-health-i2c-recovered`（徽标 `已自愈`/`tone=2`、行文案逐字匹配、顶部横幅隐藏）与 `w2-health-fail-banner`（徽标 `需检查`/`tone=3`、横幅可见且文案匹配），新增 **4 条** `flows` 命令（暖瓷/石墨/classic 新场景＋暖瓷 `pwr-health-fail` 强告警断言）。原型 HTML 新增同名场景预设与 `busRecovered` 文案分支，重渲 `prototype-desktop-pwr-health-bus-recovered-{porcelain,graphite}.png`；sim 三主题（暖瓷/石墨/classic）与新原型双主题截图**均已读图检查**（无顶部横幅、`已自愈` 徽标、两行文案单行无截断、按钮与提示条完整落在折叠线之上）。
- **B. 23:01 实机界面死锁定位（精确到文件与行号）**：
  - **现象与只读证据**：维护者使用 2.16 时反馈「死机了？」并确认现象为「画面卡住/触控无反应」。被动 `ls /dev/cu.usbmodem*`（未打开串口）确认两串口节点自 `21:31`／`22:24` 后未重枚举（无整机掉电或 USB 重枚举复位）；随后获维护者明确授权用 `NoResetSerial` 零复位只读诊断：先发换行无 `beecord>` 提示符返回，但设备主动日志持续打印 `task_wdt: Task watchdog got triggered`，明细为 **`- IDLE0 (CPU 0)` 未喂狗、`Tasks currently running: CPU 0: lvgl`**，日志时间戳约 `6152499～6162499 ms`（uptime 连续约 102 分钟，设备未重启，看门狗配置为打印不 panic）。卡死起点按时间戳推算约 `23:01:2x`（与维护者反馈时刻吻合）。REPL 无响应的原因随后证实：`ESP_CONSOLE_REPL_CONFIG_DEFAULT` 默认 `.task_priority = 2`，与 `med` 任务（`MED_TASK_PRIO = 2`）同优先级，被同核更高优先级 `lvgl`（`UI_TASK_PRIO = 3`）自旋一并饿死。
  - **调用栈符号化**：用与设备运行正式包 `.bin` SHA-256 `54aebf2970a8f43ba485099879323d1db4dfb4075efcdd0062c8a6031cb01d31` **逐字节一致**的本地构建 ELF 跑 `xtensa-esp32s3-elf-addr2line`：`task_wdt_timeout_handling`／`task_wdt_isr`（中断帧）→ `device_model_med_snapshot`（`firmware/main/ui/device_model.c:99`）← `model_timer`（`firmware/main/ui/desktop/desk_model.c:72`）← `lv_timer_exec`（`lv_timer.c:355`）← `lv_timer_handler`（`lv_timer.c:102`）← `lvgl_worker`（`esp_lv_adapter.c:1665`）← `vPortTaskWrapper`；两次采样的 PC（`0x42019AA2` 与 `0x42019A9D`）均落在 `device_model.c:99` 同一循环内。
  - **根因机理**：`device_model_med_publish`／`device_model_med_snapshot` 是 `5f8ab29`（2026-12-16 W1 用药后端）引入的 **seqlock**（正式 `0.6.1`、`0.6.2` 均含，非本次 W2 代码引入）：写方先 `atomic_fetch_add` 把序号加成**奇数**，再做 **1980 B（`sizeof(med_snapshot_t)=1980`，PSRAM `EXT_RAM_BSS_ATTR`）`memcpy`**，最后再加 1 变回偶数；读方在序号奇数时执行 `for(;;) continue;` **无让出纯自旋**。`med_service` 的 `s_mutex` 虽串行化了 `publish_locked()` 调用者（`med` 任务 prio 2 与 BLE `buzz_cmds` 任务 prio 4 均可触发发布），但读方 seqlock 自旋**不获取任何互斥锁**，因此 FreeRTOS 互斥锁的**优先级继承（PI）完全不触发**。当低优先级写者 `med`（prio 2）在两次原子加号之间被 CPU 0 更高优先级任务/tick 抢占停在奇数序号时，轮到 `lvgl`（prio 3）运行即陷入死自旋；此后唯一能把序号写回偶数的 `med`（prio 2）在 CPU 0 上永远抢不到 CPU，同核 `IDLE0`（prio 0）与 REPL（prio 2）一并饿死——表现为界面定格、触控无反应、REPL 无提示符、看门狗 ISR 持续打印而系统不重启。对比主通道 `s_sequence` seqlock 未炸的原因：其写者只有 `buzz_cmds`（`BUZZ_CMDS_TASK_PRIO = 4`）**高于**读者 UI（`3`），写者总能抢占完成第二次加号，满足 seqlock「写者优先级 ≥ 读者」前提（`ui_task.c:58` 注释亦明确 `REC_TASK_PRIO 5 > BUZZ_CMDS_TASK_PRIO 4 > UI 3`）。由于写者持锁期是 PSRAM 拷贝（可能 cache miss），**不能**用「关中断自旋临界区包住整块 PSRAM `memcpy`」来修。
- **死锁根治方案（`device_model.c`／`device_model.h`，最终实施版）**：改为**单 PSRAM 缓冲＋写方内核互斥锁满等待＋读方非阻塞试取锁**：
  - 单缓冲 `s_med_snapshot`（PSRAM `0x7bc` = 1980 B 不变）；互斥对象在目标端为 FreeRTOS mutex（`xSemaphoreCreateMutex()`，**自带优先级继承**），宿主端为 `pthread_mutex_t`（`PTHREAD_MUTEX_INITIALIZER`）。
  - 写方（`med` 与 BLE 等所有写者）经写锁串行化，仅持锁做 `memcpy`＋`generation + 1` 纯内存写（几十微秒级，不关中断、不跨调度点自旋）；写者之间竞争内核 mutex 时 **FreeRTOS PI 正常生效**（高优先级 BLE 写者等待低优先级 `med` 写者时提升后者优先级使其迅速完成释放）。
  - 读方用**非阻塞试取锁**（目标 `xSemaphoreTake(s_med_mutex, 0)`、宿主 `pthread_mutex_trylock`）：获取成功则在锁内 `memcpy` 到 `*out` 后释放（读写全程互斥，**数据绝不撕裂、无数据竞争**）；锁被写者占用时**立即返回且不修改 `*out`**（`desk_model.c` 传入的是持久静态 `s_med_snapshot` 缓冲，UI 100 ms 泵自然沿用上一拍完整快照，下拍再取新值），**零自旋、零阻塞等待写者**，也不依赖 PI 救写者。因此即使写者中途被抢占任意久，读方也绝不卡死，写者自身也不受读方阻塞。
  - 内存开销：读方零临时栈数组；`nm -S` 实测目标 ELF 中 `s_med_sequence`（4 B）被 `s_med_mutex`（4 B 句柄）等量替换，静态 `.bss` **净 0 增量**；PSRAM 仍为同一块单缓冲 `s_med_snapshot`（`0x7bc`）**净 0 增量**（仅运行时多 1 个 FreeRTOS mutex 堆对象）。主通道 `s_sequence` seqlock 保持不动（写者 `buzz_cmds` prio 4 > 读者 UI prio 3 前提仍满足，避免无关回归面）。
- **宿主与并发压力验证（本机实跑全过）**：
  - 全量 `test_host`：`clang`、`gcc-16`、恢复 `clang` 三轮 `make clean test` 均退出码 **0**，每轮均为 **48 个测试程序、合计 325,938 checks、0 failed**（较 `0.6.2` 发布时的 325,917 净增 **21** 条新断言），`fontcheck` **614** 字通过。
  - 新增 `test_med_snapshot_concurrent_no_tear_no_deadlock`（在 `test_device_model` 内，`Makefile` 该目标加 `-pthread`）：2 个写线程各发布 **6,000** 份互不相同的确定性字节模式快照（`store_epoch`/`max_seq` 存 stamp，其余字节按 LCG 模式生成并逐字节重算比对、排除模块维护的 `generation`），4 个读线程各并发读 **40,000** 次（共 **160,000** 次读、**12,000** 次写），每次读后立即校验 `out` 为完整合法模式（若 trylock 未获取保留旧 `out` 也须为上一份合法完整快照），并统计实际读到新 stamp 的次数 `total_updates > 0`；主线程用 `pthread_cond_timedwait` **10 s 看门狗**等待全部线程完成，超时立即 `_exit(1)` 确保 CI 绝不挂死；全部 join 后再顺序发布固定 stamp 快照并立即读回，逐字比对确认最新快照。实测普通 clang 连续 **5 轮全 PASS（64 checks, 0 failed，单轮约 0.28 s）**；`test_device_model` 与 `test_pwrw_model`（含新增健康真值表用例：恢复态序列、重同步失败当拍仍失败保持 `FAIL`、采样恢复归 0 转 `RECOVERED`、与 `rail_fix_fail`/`consec_sample_errs>=3` 优先级、`pct_known=false` 优先 `UNKNOWN`）单独 **ASan+UBSan** 均 0 报告退出码 0（`test_device_model` ASan 连跑 3 轮全过）；**TSan（`-fsanitize=thread`）跑 `test_device_model` 结果 `64 checks, 0 failed`、0 数据竞争报告**。
- **sim 与原型验证**：desk `make flows` Makefile 中 **211 条 `ui_sim` flow 命令全部执行（`[sim] scene=` 计数 211）、0 `FAIL`**（`expectations PASS` 汇总行 193 条、`expect-at` token `PASS` 共 283 个，含全部新增健康 token 断言）；watch `BOARD=watch make flows` **10/10**（10 条 `expectations PASS`、0 `FAIL`）。sim 原有链接参数已含 `-lpthread`，`device_model.c` 宿主 `pthread` 分支在 sim 下编译链接与 UI 全量 flows 验证通过。原型重渲脚本核验 `pwr-health-bus-recovered`（暖瓷/石墨）、`pwr-health-recovered`、`pwr-health-fail` 的 `layoutCheck` 全 `problems=0`（无 JS 错误、无横向溢出、无折叠线跨骑、动作按钮完整可见）；既有 `pwr-health-recovered`／`pwr-health-fail` 重渲 PNG 与已提交原型图**逐像素完全相等（MAE = 0.0）**，确认旧场景原型零变化；新场景 sim 与原型整屏 MAE 为**暖瓷 8.504、石墨 9.608**（在 Phase 2 既有 MAE 参考区间 `5.23～17.20` 内）。
- **双板目标本地编译验证（纯编译、独立新目录严格串行、零烧录零连设备）**：
  - 2.16 使用 `. activate_idf_880a203.sh`（IDF v5.5.6）在全新独立目录 `firmware/build/fix-livelock-2.16` 构建，`BEECORD_OTA=ON` 生产 RSA-3072 签名、`UI_INJECT=OFF`、`DIAG_TEST_COMMANDS=OFF`；随后 2.06 使用 `env -i` 干净环境 IDF v5.4.x 在独立目录 `firmware/build/fix-livelock-2.06` 串行构建。两板构建退出码均 0。
  - 2.16 `.bin` 大小 `0x321000` = **3,280,896 B**（`Total image size` `3,258,736 B`），`espsecure verify_signature --version 2` 输出 `Signature block 0 verification successful using the supplied key (RSA)`；目标 `nm` `pwrw_` = **83**、`reset_for_test` = **0**、`device_model_med_` = **3**。2.06 `.bin` 大小 **2,035,712 B**（与发布包相同填充尺寸），2.06 七项隔离符号（`pwrw_`、`desk_pwr`、`wicon_st_power_40`、`ui_font_num36`、`metronome`、`power_axp_pslog_request_stop_quiet`、`med_service_diag_copy_rem_prompts`）`nm` **全部计数 0**。
  - 2.16 构建 `sdkconfig` SHA-256 `312c6e9888779e8e95b2db467dde3d589cf2edd1fc4c1cbef3616bc19c008fd4`、2.06 `7a37c3426436024796c3cc78268cc0cff15e9486101a2caaf1b4660e1f349447` 均与正式配置一致；根 `sdkconfig`、`sdkconfig.defaults` 与两份依赖锁 `shasum -a 256 -c` 构建前后 **OK 未变**。复核 `build/release-v0.6.2-upload/` 7 项冻结资产 SHA 与 `release-0.6.2-2.16` `.bin` SHA（`54aebf29…01d31`）**全部未变**，证明本地编译未触碰发布产物。
  - 产品文案门禁 `tools/check_product_copy.py` 与 `test_product_copy.py` 12 项单测通过；全部 diff `+` 行与未跟踪文本文件的禁词／私有路径扫描 **0 命中**，`git diff --check` 干净。
- **未注入与待补测边界（诚实记录）**：`i2c_resync_fail` 无运行时注入 CLI，实机「重同步失败后自动转已自愈」若有自然发生则按实机计数与截图核对，否则由宿主真值表与 sim 模型场景覆盖并在结果段如实注明；正式构建 `BEECORD_DIAG_TEST_COMMANDS=OFF` 无测试注入桩。实机未做硬件 I²C 物理断线注入（`resyncFail` 恢复降级由宿主真值表与 sim 模型场景覆盖；若实机自然出现则如实记录计数）；微雪撤回 `0.6.2` 与重提 `0.6.3` 记录见下方补充段。
- **本地候选 BLE OTA（最终冻结生产 `.bin`）与 `ota_busy` 门禁实机探针**：7 项冻结包中 2.16 OTA `.bin` SHA-256 `53226de99bc108a582f26466be0c1a54c335d2b603f04841bc8c094454767ef5`、2.06 `3ff54db6d6f09b5b1cab1717a806557cbac8a5490d25930efbddb05737de4889`（本地 OTA 案例 `firmware.bin` 与上传 `.bin` 逐字节一致）。
  - **2.16**：官方 `0.6.2/645`（`ota_1`）→ 候选 `0.6.3/646`（`ota_0`）：测试 `passed`（用例 534.821 s、脚本端到端 **539.93 s**），启动记录 `[454] reset=3(SW) pmicOn=0x01 pmicOff=0x01 slot=ota_0 fw=0.6.3/646 board=2.16`，`review` `review: ready=1 kind=sw_reset seq=454 ack=416 unread=0`；**OTA 传输期实机 `diag exportsd redact` 探针命中 `gate=ota_busy` 拒启且 `export st=0(idle)`／`manifest=0`／`biz ota=1`**（补齐此前未物理注入的 `gate=ota_busy` 门禁项）；设置、SD 根文件（`89→89` 完全一致）、用药 `planVersion=17` 各字段与 coredump 均保留。测后 L4 完成并回写预读 `otadata` 恢复官方 `0.6.2/645` 原槽供线上 OTA。
  - **2.06**：官方 `0.6.2/645`（`ota_0`）→ 候选 `0.6.3/646`：本地 OTA 测试通过（端到端 **343.036 s**，`failures=[]`），升级后跑在候选 `0.6.3/646` 上的独立冒烟 `all_ok=True`（主页抓屏 `smoke_local_063_206/2.06_home.png` 读图中文无豆腐块，短录 `REC_20261226_000345_4D70.OGG` `crc16=62208` 四方一致），随后回写预读 `otadata` 恢复官方 `0.6.2/645` `ota_0` 供线上 OTA。
- **2.16 死锁修复与健康界面 10 分钟高负载实机 L4（在候选 `0.6.3/646` 上实跑，`l4_063_216_report.json` `all_ok=true`）**：
  - **高负载混合活性压测**：连续 **600.36 s**（约 10.0 分钟）在单个串口客户端上以混合序列执行 UI 页面切换（`ui page med/pwr/home/widgets/settings` 触发显示锁与真实渲染、`med` 页路径与每秒 1 次原生 `med_service_tick` 写快照发布并发，LVGL 每 100 ms 泵持续非阻塞读快照）＋只读命令（`reclvl`／`pwr`／`med status`／`diag pwrw`）＋周期 `screen on` 保亮：累计执行 **967 条**命令，**超时/异常失败 0 次**（`max_dt = 1.189 s`），异步串口输出中 `task_wdt:`／`Guru Meditation`／`Backtrace:`／`assert failed` 关键字命中 **全部为 0**。REPL（优先级 2）全程可响应不再被饿死，界面持续切页重绘。
  - **一致性与零重启**：压测前后启动序号精确不变（零自发重启）、用药 `planVersion=17` 等计数器与测前完全一致、设置逐字一致、测前 SD 根文件零丢失、`review` 保持 `unread=0`；压测后 `pwr` 主页与 `widgets` 四卡页两张实时抓屏字节不同（证明 LVGL 实时重绘无定格）且已读图：其中压测结束当场 `diag pwrw` 实测 `supply` 为 `supply: mode=usb_full(2) vbusPresent=1 intervalS=616 restored=0 startRtc=1798242171 health=1 lowPct=0 vlow=0 lowTrack=0`（`guard` `guard: rails=0/0/0 adcRep=0/0 i2c=2/1/1`）：自然发生 `resyncFail=1` 但采样正常时新模型直接判 `health=1`（`已自愈`）；随后在重启进入同一 `ota_0` 候选槽补拍的电源主页截图（`candidate_pwr_home.png`）中该次会话 `resyncFail=0`，页面显示绿色 `正常` 徽标与「总线瞬时波动 1 次均已自愈」且无顶部横幅，四卡页（`candidate_widgets.png`）四卡与用药打卡状态显示正常、中文字体无豆腐块（两张均已读图）。
  - **USB 下体检门禁与独立冒烟**：USB 在位 `pwrw test start 5` 返回 `gate=vbus` 拒启且 `can_ev` 不变（未写 CSV）；候选版独立冒烟 `all_ok=True`（短录 `REC_20261225_235559_FAE4.OGG` `crc16=26029` 四方一致、主页 PNG 读图正常）。测试后已恢复官方 `0.6.2/645` `[457] reset=11(USB) pmicOn=0x01 pmicOff=0x01 slot=ota_1 fw=0.6.2/645 board=2.16` 原槽供线上 OTA。
- **生产线上 BLE OTA 与最终设备状态（`testRealBLEOnlineFirmwareUpdate`，生产双源＋公钥验签＋`confirm()` 首启健康确认）**：
  - 2.16 官方 `0.6.2/645` → 线上正式 `0.6.3/646`（`ota_0`）：端到端 **541.983 s**（用例 536.387 s），线上下载包 SHA-256 与冻结包 `53226de9…` 一致，`LIVE_ONLINE confirmed version=0.6.3 build=646 slot=ota_0`，串口 `diag` 最新启动记录 `[458] reset=3(SW) pmicOn=0x01 pmicOff=0x01 slot=ota_0 fw=0.6.3/646 board=2.16`（`reset=3(SW)` 切槽）；`review` `review: ready=1 kind=sw_reset seq=458 ack=416 unread=0`；`settings`、SD（`91→91` 一致）与用药 `planVersion` 保留。升级后冒烟 `all_ok=True`（主页读图正常，短录 `REC_20261226_002542_7F4B.OGG` `crc16=48333` 四方一致）。
  - 2.06 官方 `0.6.2/645` → 线上正式 `0.6.3/646`：端到端 **344.072 s**（用例 335.577 s），线上包 SHA-256 一致，`LIVE_ONLINE confirmed version=0.6.3 build=646 slot=ota_1`，串口 `diag` 最新启动记录 `[88] reset=3(SW) pmicOn=0x04 pmicOff=0x20 slot=ota_1 fw=0.6.3/646 board=2.06`（`reset=3(SW)` 切槽）；`settings` 与 SD（`25→25` 一致）保留。升级后冒烟 `all_ok=True`（主页读图正常，短录 `REC_20261226_003226_4856.OGG` `crc16=32571` 四方一致）。
  - **线上正式版 `已自愈` 实机读图补证**：2.16 运行线上 `0.6.3/646` 时 `diag pwrw` 实测 `health=1`（该时段共享总线波动较频繁，`guard` 实测 `i2c=43/4/39`，即 `i2c_first_err=43 / recover_ok=4 / resync_fail=39` 而 `consecErr=0` 采样正常），随即抓屏 `online_063_pwr_health.png`（已读图）：健康徽标为琥珀 `已自愈`，两行文案 `总线曾波动已恢复 · 当前采样正常` 与 `此前发生 39 次总线异常，均已自动恢复` 单行完整，顶部**无** `供电保护异常` 横幅——旧版同条件会锁存 `需检查` 强横幅，新版按预期恢复提示。该读数同时佐证底层共享 I²C 间歇异常在实机仍活跃（硬件预览未关闭问题），本版解决的是界面死锁与恢复后误挂强告警，不声称总线物理问题已根治。
  - **最终状态**：两块板均停留在正式发布的 **`0.6.3/646`**，蓝牙均为 `off`，串口会话全部释放；TF 卡按维护者决定保留全部既有与测试文件不清理。微雪状态：微雪按授权撤回原 `0.6.2` 在审稿并重提 `0.6.3（build 646）`（平台自动检查 `passed` 后 `pending` 待人工审核，后台 `pending=1 / draft=0`，封面与图库未动、双板默认固件为 `0.6.3` 合并包）；审核期公开页仍为已发布的 `0.6.1`（正文逐字节未变）。证据见私有仓 `docs/beecord/waveshare-upload-17/`。

### 2.41 W2 电源与诊断 Phase 3 待机体检后台、sidecar/OLS、双向互斥与实机 L4 矩阵（跟踪 issue #35，2026-12-25）

- **范围与状态边界**：按 [`WIDGET_W2_POWER_DIAG_PLAN.md`](WIDGET_W2_POWER_DIAG_PLAN.md) Phase 3 与 UX §4.10 实现，跟踪 issue [#35](https://github.com/scottli139/beecord/issues/35)。本版固件计划为 **0.6.2 / build 645**（`fw_version.h` 单点版本），Beecord Studio 保持 **0.5.10 / build 18**、Appcast 与 BuzzLink 协议／帧格式不变，`apps/` 目录零改动；2.06 不编译 `BEECORD_HAS_PWR_WIDGET`、无电源卡与导出／体检入口。详细实现口径另见 [`FIRMWARE.md`](FIRMWARE.md) 的 W2 节与 [`releases/v0.6.2.md`](releases/v0.6.2.md)。本节区分「前半段灰度候选（`fw_version.h` 当时为 `0.6.1/644`，含 Phase 3 代码与守卫修复前版本）」与「最终 `0.6.2/645` 版本候选」如实记录，不用旧候选结果冒充未跑项目。
- **Phase 3 交付与修复要点（相对 Phase 2）**：
  - **纯逻辑与解析（`sys/pwrw_test.{c,h}`）**：补 `pwrw_test_sidecar_to_report`、`pwrw_test_report_canonicalize`（斜率量化到 `slope_mv_per_min_milli` 半格舍入，刚出报告与 sidecar 回看斜率逐位一致）、严格扁平单对象 19 键 sidecar 解析器（19 冒号 18 逗号，拒绝反斜杠、嵌套、重复键、越界与不一致，失败 `memset` 清零 `*out`）、`PL_W2T_XXXX.CSV`（15 字符）／`.json`（16 字符）严格文件名匹配与消除 `-0.00` 的斜率文本格式化。
  - **后台状态机（`sys/pwrw_test_esp.{c,h}`，仅 2.16）**：`power_poll_task` 单写者 1 Hz 推进 `IDLE/RUNNING/STOPPING/FINALIZING/REPORT`（由 `pwrw_bridge_tick_1hz` 末尾传入 `s_review_in_base.seq` 调用）。UI／REPL `pwrw_test_esp_request_start` 只做 RAM 快速预检并置原子请求标志立即返回；含 FAT 剩余空间 `esp_vfs_fat_info` ≥4 MB 实测硬门禁与 `pslog_start_ex(..., suppress_med=false)` 在 tick 内执行，**先发布 active stage 再开 `pslog`** 锁死导出互斥窗口，且绝不读写用药 suppress 标志、不申请保亮、不改用户 `screen_off` 设置、不额外读 RTC I²C（运行监测只用 1 Hz 电源缓存快照、`screen_pwr_is_off()` 与新增的 `med_service_diag_copy_rem_prompts` 短锁纯内存 `prompt_count` 快照——跳过 `refresh_time_locked`）。
  - **中断、取消与收尾**：`pwrw_test_abort_check` 覆盖提醒计数上升沿（`med`）、VBUS 连续 2 次确认（`usb`）、录音忙（`rec`）、低电确认／阈值（`low`）、固件忙（`fw`）、节拍器运行（`metro`）与 SD I/O 错误（`sd_io`）。停止走新增的 `power_axp_pslog_request_stop_quiet()`（纯原子请求无 `printf`），等 `pslog_running==false`（`fclose` 已完成）后把流式 CSV OLS 分析、sidecar `.tmp`→`rename`→回读 `memcmp`（失败删正式 `.json`）与取消删 CSV 统一经新接口 **`pwrw_diag_worker_post(fn, arg)`** 投递到常驻 `diag_worker`（队列项扩 `kind/redact_names/fn/arg`、队列长度 1→4；通用 job 只更新 `workerStackHwmBytes` 不动导出状态，worker 只回填单实例 job 缓冲并以 release 置 `done`，由下一拍 tick acquire 收 `done` 迁移状态机）。取消只有删 CSV 成功才 `cancel_event_seq++`，2.5 s 未关文件超时回 IDLE 保留 CSV 不强删不并发读。`pwrw_test_esp_reset_for_test` 包在 `#ifndef ESP_PLATFORM`，目标 ELF `nm` 计数为 **0**。
  - **报告扫描与孤儿 CSV**：从最大序号降序扫 `.json` 候选，取首个「CSV 存在且非空＋JSON 19 键合法＋内嵌 `csvFile` 序号一致」为 `last`，并给出 `last_incomplete`（最大 CSV 序号大于最新有效报告或无有效报告时置位）；`SD_IO` 不强写 sidecar（CSV 保留、RAM 显示报告）。说明页在 `last_incomplete` 时以提示条显示「上次测试未完成（可能中途断电），原始 CSV 已保留在存储卡」且不阻断开始按钮；「上次体检报告」行从后端缓存驱动（无有效报告隐藏）。
  - **双向互斥与统一 UI**：导出 gate 的 `in->pslog_running` 改为 `power_axp_pslog_running() || pwrw_test_esp_is_active()`，导出确认页在体检运行时显示「待机体检记录中，结束体检后可导出」（否则仍显示串口曲线文案）。`desk_pwr.c` 删除目标端 Phase 2 toast 占位与本地 mock 推进，目标与 sim 统一调用 `pwrw_test_esp_*` 接口（sim 适配在 `sim/pwrw_test_sim.{c,h}`），报告用 canonical `pwrw_test_report_t`（`has_slope`/`vbat_ref` 无效显示 `--`，`DONE` 标题 `待机体检报告` 对应 `EARLY` 标题／徽标 `参考结果` 或 `样本不足`，`ABORTED` 对应 `测试提前结束` 与 `med/usb/rec/low/fw/metro/sd_io` 完整横幅文案），收尾中显示「正在生成体检报告，请稍候／收尾分析与写卡中」并禁用取消与提前结束按钮；主页 `t1` `margin_top` 由 12 调为 18 消除 classic 主题折叠线下微露。卡 1 优先级仍 `体检运行 → 未读复盘 → 常规`，`ci.test_running` 取 `pwrw_test_esp_is_active()`、`ci.test_remain_s` 取后端 `remain_s`。
  - **串口调试入口**：`pwrw test start <5|10|20>|finish|cancel|status`（打印 `PWRW_TEST_START gate=<key> code=N` 与 `PWRW_TEST stage=... status=... reason=... can_ev=... rep_ev=...` 等键值）、`pwrw restart`（`fflush`＋50 ms 延时＋`esp_restart()`）、`ui page pwr|pwr-review|pwr-test|pwr-export`、`ui set` 上限扩到 7（`k_debug_map[7] = ROW_DIAG_EXPORT`）。字表在 Phase 2 的 137 字上再补 Phase 3 的 **3 字（`创`、`投`、`递`）**；`check_font_charset.py` 扫描含 `sys/pwrw_test_esp.c`（其 5 条中文错误字面量共 57 个非 ASCII 字核对全部在 `charset.txt`）。
  - **独立复核工具**：新增 `tools/check_pwrw_test_csv.py`（纯标准库），不依赖 C 在线矩量代码，用独立「按合格子段分组求均值再中心化」固定效应 OLS 重算斜率与时长积分，断言与 sidecar `slopeMvPerMinMilli` 误差 `<0.01 mV/min`、`elapsedS/effectiveScreenOffS/screenOnS/removedSegmentsCount/hasSlope` 逐项一致并核对徽标推导规则。已与真实 C 分析器在 660 行含亮屏阶跃／USB 毛刺／错误行合成 CSV 上交叉自检通过（Python `-1.108554` vs sidecar `-1.109` mV/min，差 `0.000446` 在半格 0.0005 内），自检产物在 gitignored `build/pwrw-check-selftest/`。
  - **Phase 3 灰度中发现的复盘详情守卫缺口与修复（UI 层最小改动）**：Round 3 v2 在 `pwrw restart`（`SW` 软重启）后用调试命令 `ui page pwr-review` 抓屏发现 `09b` 显示两张**文字全空的卡片**（只剩分隔线与「知道了／导出诊断」按钮）。定位：`pwrw_review_classify` 对当前软件重启给出 `PWRW_REVIEW_SW_RESET`（正常关机后上电给出 `PWRW_REVIEW_NORMAL`），而 `pwrw_review_build_view` 按锁定设计只实现 `LOSS/LOWVOLT/PANIC/USB` 四个详情类、对这两类返回 `-1`（宿主测试 `test_pwrw_review` 亦锁定 `-1` 契约），`render_review` 早退留下初始空串。**真实用户三个入口本已全部隔离**：W2 卡点击目标只在 `has_unread_review` 时指向复盘页（`has_unread_review` 仅这三类为真），主页琥珀横幅只绑定未读复盘，最近开关机行点击要求 `s_row_click`（`detail_available` 且类属 4 个详情类），故普通用户路径不可达；仅调试入口 `desk_pwr_open_review_current` 未设防。修复只在 `desk_pwr.c` 改两处：`desk_pwr_open_review_current` 在 `build_view` 返回非零时弹 toast「本次无异常复盘详情」并留在原页不导航；`render_review` 对 `build_view != 0` 填非空兜底标题／说明／正常徽标与时间字段（不残留空白或上一次复盘旧文案）。`charset.txt` 零新字，`fontcheck` 仍 **614** 字通过；修复后普通 desk sim `make flows` **207/207** 通过（0 `EXPECT FAIL`）、宿主 `make test` **48 套件 325,917 checks 0 failed** 复跑通过。注：ASan 的 sim 207 flows 是在此守卫补丁前代码跑的（该补丁只改 UI 展示分支、不改模型或内存写路径，如实区分版本记录，不把补丁前 ASan 写成补丁后重跑）。
- **离线门禁实测（macOS 本机实跑）**：
  - **固件宿主测试（`firmware/test_host`）**：默认 `clang`、`gcc-16`、恢复默认 `clang` 三轮 `make clean test` 退出码均 **0**，均为 **48 个测试程序、合计 325,917 checks、0 failed**（含新增第 48 个 `test_pwrw_test_esp`）；`fontcheck` **614** 个非 ASCII 字通过（贴纸 `12 项 RGB565A8 / 45,048 B` 检查通过）；Ogg 正反例与 `verify_pwrw_samples.py` 交叉对拍通过。守卫补丁与 `fw_version.h` 切到 `0.6.2/645` 前代码复跑 clang 48 套件同样 325,917 checks 0 failed（`fw_version.h` 版本号不影响宿主纯逻辑编译结果）。
  - **重点套件断言数**：`test_pwrw_test` **1,667 checks / 0 failed**（含 sidecar round-trip／畸形拒绝／文件名匹配扩展）；`test_pwrw_test_esp` **163 checks / 0 failed**（覆盖两阶段启动门禁与幂等、完整跑完 OLS 与 sidecar 校验、亮屏／低电／样本不足／提前结束、取消超时保留 CSV、提醒／USB／录音／低电中止优先级、`SD_IO` 不伪造 sidecar、上次报告扫描与孤儿提示、启动失败零字节清理与 `worker_post` 重试）；`test_pwrw_log_ring` **60,096 checks / 0 failed**；`test_pwrw_export` **102 / 0**（含导出 gate 真值表与文件名白名单）。`test_pwrw_test`（1,667）与 `test_pwrw_test_esp`（163）另以 `clang -fsanitize=address,undefined`（`detect_leaks=0`）单独构建运行均 **0 ASan／UBSan 报告、退出码 0**。
  - **固件 sim（LVGL 9.6 真页面）**：desk `make flows` **207/207 退出码 0、0 `EXPECT FAIL`**（含 Phase 2 四卡／导出／体检场景与 classic 主题折叠线适配；守卫补丁后已复跑确认同为 207 通过）；watch `BOARD=watch flows` **10/10 通过**；ASan 构建 sim `207/207` flows 通过、**0 ASan 报告、0 `EXPECT FAIL`**（在此后已恢复普通 sim 并复跑通过；64 场景 ASan 渲染是在此前 196-flow 版本跑的 64/64 0 ASan，如实分开记录）。
  - **双板目标构建（严格串行、各自独立子 shell 环境）**：
    - 2.16（IDF v5.5.6）`idf.py` 构建退出码 0、零编译告警增量（生产签名链路与 `BEECORD_OTA` 开启），`0.6.2/645` 生产参数候选目录 `build/cand-0.6.2-2.16`（`BEECORD_OTA=ON`、生产 RSA-3072 密钥、`BEECORD_UI_INJECT=OFF`、`BEECORD_DIAG_TEST_COMMANDS=OFF`）经 `espsecure verify_signature --version 2` 输出 `Signature block 0 verification successful`，unsigned `.bin` **3,276,800 B**、含签名 `.bin` **`0x321000` = 3,280,896 B**（4 MB 槽余量 `0xdf000` = `913,408 B`／22%，`idf.py size` `Total image size` **3,258,160 B**，SHA-256 `163e786615f7eeaf32932f59d02e1d7ef124a0a4b42666f5f95fae6e41d28d2e`，`sdkconfig` SHA-256 `312c6e98…8fd4` 与正式配置一致）；目标 ELF `nm` 计数 `pwrw_` **83**、`pwrw_test_esp` **6**、`reset_for_test` **0**。
    - 2.06（IDF v5.4.4）构建退出码 0，含签名 `.bin` **`0x1f1000` = 2,035,712 B**（含共享 `cjk*` 补字后字表，4 MB 槽余量约 51%，`idf.py size` `Total image size` 约 1,991,292 B），目标 ELF `nm` 对 `pwrw_`、`desk_pwr`、`wicon_st_power_40`、`ui_font_num36`、`metronome`、`power_axp_pslog_request_stop_quiet`、`med_service_diag_copy_rem_prompts` **全部计数 0**（守卫修复不影响 2.06，重编后二进制与此前逐字节一致）。
    - 三处 `sdkconfig` SHA（根 `f7b904fd…04c`、2.16 `312c6e98…8fd4`、2.06 `7a37c342…9447`）构建前后不变，两份 `dependencies.*.lock` `git diff` 为空，`sdkconfig.defaults` 未改；`git diff --check` 两仓均干净；全部未提交 `+` 行、19 个未跟踪新文件及未 push 提交 diff／提交信息按既定禁词与私有路径清单扫描 **0 命中**。
  - **产品文案与发布素材门禁**：README 更新四卡电源与导出能力描述（换用新渲染并读图确认的 `docs/images/pwr-widgets-porcelain.png`，标注为模拟器渲染）后，`python3 tools/check_product_copy.py` 通过（无内部代号／发版流水账、71 个链接与锚点有效、海报 COPY 干净）及 `test_product_copy.py` **12 项单测 OK**；新增 `docs/releases/v0.6.2.md` 与 `CHANGELOG.md` 条目经禁词扫描 0 命中，相关 Markdown 相对链接文件存在性检查通过。本地 OTA／发布准备脚本（`sign_firmware_manifest.swift` 参数、`flasher_args.json` 四段 `0xFF` 填充合并配方、`validate_firmware_manifest.py` 与 CryptoKit 独立 Ed25519 验签脚本）已对官方 `0.6.1` 产物实测复现验证：合并配方对官方 2.06／2.16 `*-merged.bin` 组包 SHA-256 与官方 `SHA256SUMS.txt` **逐字节一致**（`d6bc003e…4eaa3b`／`72aa9d40…75416`），CryptoKit 脚本对官方 `0.6.1` 清单验签通过。2.06 实机冒烟按维护者选择安排在本地候选／线上 BLE OTA 阶段执行（已在下方本地／线上 OTA 与冒烟补充段记录实测结果）。
- **2.16 实机灰度安全规程与零复位串口工具方法学（重要实测发现）**：
  - **分区与恢复纪律**：所有候选灰度均先从 `0x8000` 实读分区表并核对 `factory=(0x10000, 0x400000)`、`otadata=(0xC10000, 0x2000)`，候选只写 `factory` 并 `verify_flash`，再擦 `otadata`（`hard_reset`）启动 `factory`；不碰 `ota_0/ota_1` 应用区、不格式化 TF、不删卡上任何文件。恢复回写**本次预读备份**的分区镜像并逐区 `verify_flash`，最后核对回官方 `ota_0 fw=0.6.1/644`、`planVersion=17`、`storeEpoch=1`、录音 `state:0`、BLE 原状态、`coredump`（过滤 `I (` 日志 uptime 前缀行后比较）不变、测前既有根目录文件大小逐一不变，新增文件只记录清单列给维护者。USB 在位批与用药提醒批恢复四镜像（`factory`、`nvs`（`0x9000` 大小 `0x6000`）、`phy_init`（`0xF000` 大小 `0x1000`）、`otadata`），其中 `nvs` 整片回滚使临时计划、`rem promptCount`、事件与 ack／区间键等 NVS 状态全部逐字节还原。脚本均后台无超时运行，保证 `try…finally` 不被宿主超时强杀。
  - **传统 `serial.Serial` 开串口每次会触发一次 `ESP_RST_USB`（`reset=11(USB)`）复位的实测**：用 `PY216` 做对照实验，同一台官方 `0.6.1` 设备连续三次打开／关闭／重开普通 pyserial 封装 `open_serial` 与自研 `NoResetSerial`（基于 `os.open` + `termios` raw、**不发任何 `TIOCMBIS/TIOCMBIC` DTR/RTS ioctl、清除 `HUPCL`** 避免关闭掉 DTR），结果：`NoResetSerial` 三次开关重开后 `last_boot` 始终 **`410`**、`diag history` `nextSeq` 始终 **`411`**（零新增复位），紧接着传统 `open_serial` 一次即把 `last_boot` 推到 **`411`**。这解释了以往日志里大量 `reset=11(USB)` 记录来源：既有 esptool 硬复位，也有每次 `open_serial` 的 DTR/RTS 切换复位；在 PMIC I²C 初始化窗口用 DTR 复位芯片还可能打断总线事务，曾观察到一次 `guard: i2c=4/2/1`、`health=2`（随后传统 `open_serial` 复位重启后恢复，后续用 `NoResetSerial` 干净启动实测 `i2c=0/0/0`、`health=0`、官方 `I2C_DIAG firstErr=0 recoverOk=0 resyncFail=0`）。另注意 esptool `read_flash` 用 `after="no_reset"` 结束后芯片停在 **ROM 下载模式**不跑应用，零复位串口不会把它拉出下载模式，必须先做一次 `after="hard_reset"` 的干净 EN 复位启动应用再开 `NoResetSerial`（本节后半段脚本已在 `read_parttable` 后统一执行该硬复位）。
  - **Python 报告辅助函数分组小修正**：本地脚本 `parse_review_line` 的 `label` 字段曾误取正则第 10 组（`coredump` 数字）而非第 11 组（时间标签文本），仅影响报告 JSON 里这个未参与任何断言的辅助字段；固件串口输出的 `label=` 本身正确，相关断言全部使用 `kind/seq/ack/unread/expected_off/ready` 与独立正则解析的 `recent` 字段，结论不受影响；本地辅助函数已改为 `group(11)`。
- **已通过的 2.16 实机项目（按批次如实记录）**：
  - **批次 P3-A1/A2（前半段灰度第 1、2 轮 USB 自动项，证据在 `build/pwrw-l4-p3/`）**：两轮候选均为含 Phase 3 代码的目标构建（启动行 `slot=factory`，`pwrw test status` 可用而官方 `0.6.1` 无该子命令可区分候选）。两轮均在脚本的后续步骤因脚本自身笔误中止并**由 `finally` 完整恢复官方 `ota_0` `0.6.1/644`**（第 2 轮 `restore.all_ok=true`：既有根目录文件 `lost={}`、`planVersion=17`、`storeEpoch=1`、录音 `state:0`、BLE 状态不变、coredump 去 `I (` 前缀后一致；预读 `factory` SHA 与官方预读一致 `dd78685f…`）。第 2 轮中止前已完成 **17 项串口检查 PASS**：
    - 候选启动 `slot=factory`、用药 `planVersion/storeEpoch` 保留、测前既有卡文件零变化、录音空闲、BLE 保持、`pwrw test status` `stage=idle running=0` 就绪。
    - **干净全量导出 #1**（`DIAG_20261225_134201`）：`gate=ok` 启动，`st=3 (done)`、`done=8/8`、`data=7/7`、`manifest=1`、`redact=1`、`stalled=0`、`dur_ms=1730 ms`、`diag_worker` 栈高水位余量 **`4972 B`**；8 个文件经串口 `diag exportread` 拉回 Mac 后通过 `validate_bundle.validate` 独立校验（`manifestStatus=ok`、`filesExpectedData=7 / filesSucceededData=7`、`coreStatus=present`、`coreSizeBytes=23752`、`coreTask=orient`、`coreCrashSha=6c0f9bbba` 与 `runAppSha=a8edd1b69` 正确分离并带版本不匹配 warning、`logRingExportedBytes=6465`、`logRingDroppedTotal=0`、`workerStackHwmBytesInFile=5100`、`planVersion=17`）。
    - **取消导出**：`st=6 (cancelled)`、`manifest=0`、`dur_ms=263 ms`，对应目录 `DIAG_20261225_134227` 在卡上无 `manifest.json`（负向拉取确认文件不存在）。
    - **录音抢占导出与录音回归**：导出启动后立即 `rec start ogg` → 录音立即起录、导出 **`st=7 (aborted_rec)`、`manifest=0`、`dur_ms=261 ms`**，卡上目录 `DIAG_20261225_134229` 无 `manifest.json`；录音期间 `diag exportsd` 返回 **`gate=rec_busy`**；`rec stop` 后录音回 `state: 0`。新录音 `REC_20261225_134229_5096.OGG`（SD 上 **57,171 B**）经串口拉回后，手工用正确脚本路径执行 `python3 tools/ogg_check.py`（脚本原先把路径误写成 `firmware/tools/ogg_check.py` 导致第 2 轮在此处报文件不存在中止，属脚本路径笔误非固件失败）实测输出 **`17 页全部校验通过`**、退出码 0。
    - **实机截图读图确认（均已用 ReadMediaFile 逐一查看）**：
      - `01_widgets_4cards_top.png`：页头 `小组件 4 项`，第 1 卡 W1 真实计划 `下一项 23:00 睡前 · 2 项`，第 2 卡机械风节拍器，第 3 卡电源状态在折叠线上方露出完整标题与蓝色 `USB` pill，底部导航高亮「小组件」，无豆腐块。
      - `02_pwr_home.png`：USB 满充 `100%`、`USB 供电 · 电池已满`、副文案满充停充解释、`待机体检`（在 VBUS 下为可解释门禁态）与 `导出诊断` 按钮、绿色 `正常` 健康卡与说明均在折叠线上，下方无露字。
      - `03_pwr_review.png`：复盘说明页真实采样电压 `4.15 V（100%）`、USB 输入 `正常（约 4.98 V）`，按钮在折叠线上。
      - `04_pwr_test_intro_vbus_gate.png`：体检说明页顶部琥珀 VBUS 门禁横幅＋实色灰底可读禁用「开始测试」按钮，规则三条项目符号完整可读。
      - `05_export_confirm_from_settings.png`（第 2 轮重拍后重新读图确认）：设置入口进确认页，`< 设置` 返回头、底部导航高亮「设置」、默认「隐藏用药计划中的药品名称」为 `开（推荐）`、导出路径预览与「开始导出」按钮在折叠线上，无豆腐块。
      - `06_export_confirm_from_pwr.png`（第 2 轮重拍后重新读图确认）：电源入口进确认页，`< 电源` 返回头、底部导航高亮「小组件」，内容与设置入口页一致。
      - `08_export_done.png`（已读图）：标题 `诊断导出完成`＋绿色 `全部成功` badge，`TF 卡 / DIAG_20261225_134201/`、`8 个文件回读一致 · 38.7 KB`、`已包含 core_dump.elf`、`本次启动完整保留（无截断）`、两行拷贝指引「先关机再取卡（或用读卡器），切勿开机直接拔卡；…manifest.json 最后生成，存在即完整收尾。」与 `再导一份／完成` 按钮全部在折叠线上，`< 设置` 与高亮「设置」正确。
      - `07_export_running_or_progress.png` 两轮曾拍到确认页而非运行页：定位为脚本时序与页面状态机共同结果——`ui set 7` 是异步投递到 UI 队列、进入导出页时 `desk_shell_navigate` 同步执行全量主题刷新（`desk_pwr_apply_theme` 渲染全部子页），脚本只等约 0.5～0.8 s 即启动仅 1.73 s 的导出，若 `render_export` 未在 `QUEUED/RUNNING` 窗口内采到 `run_b`（此时 `s_exp_started_by_ui` 仍为 false），状态机按「不补跳非本会话启动的旧 DONE」设计停在确认页（且抓帧时 `gate` 已回到 `ok` 无横幅）。改用同步 `ui page pwr-export` 充分静置后轮询 `st∈(1,2)` 再抓帧，在 Round 3 v2 第 1 次尝试即拍到真实运行页（见下）。
  - **批次 P3-R3（Round 3 USB 剩余自动项，脚本 `build/pwrw-l4-p3-r3/run_p3_grey_r3_v2.py`，报告 `grey_r3v2_report.json`）**：前两次脚本尝试（一次 `exportDir` 在未导出过时 `name=""` 空串而正则误用 `[^"]+` 失败；一次 `read_flash after=no_reset` 停在 ROM 下载模式零复位串口等不到 prompt）均在无用户数据影响或完整恢复下退出；第三次完整跑完 **36 项检查全部 PASS（`grey_ok=True`、`checks_passed=36`）**，随后 `finally` 恢复官方 `ota_0` `0.6.1/644` 且 **`restore.all_ok=true`**（启动行 `[419] reset=11(USB) slot=ota_0 fw=0.6.1/644`、`planVersion=17/storeEpoch=1` 不变、`settings` 逐字不变、`I2C_DIAG` 后测全 `[0,0,0]`、录音空闲、coredump 过滤 `I (` 行后一致、BLE 保持、既有根目录文件 `lost={}`；新增根目录项仅为本轮两个已完成导出目录 `DIAG_20261225_140844` 与 `DIAG_20261225_140902`；G2 串口曲线复用了前几轮自建测试文件 `PL_p3r3b.CSV`，未触碰用户文件）。分项结果：
    - **干净启动与门禁初态**：`NoResetSerial` 在官方 `ota_0` 连续开关重开零新增 boot（`noserial_open_close_on_official_zero_new_boot`）；候选启动 `slot=factory`、`pwrw test` 空闲、`med` 计划与 `storeEpoch` 保留、录音空闲、BLE 保持、`medmute=0`；干净启动实测 `supply mode=usb_full(2)`、`vbusPresent=1`、`health=0 (OK)`、`guard: rails=0/0/0`（`drift=0/fixFail=0`）、`i2c=0/0/0`（`i2c_resync_fail=0`）。
    - **G1 VBUS 拒启体检**：`pwrw test start 5` 返回 `gate=vbus`（`vbus=1` 即使满充停充也拒），`pwrw test status` 保持 `stage=idle running=0`，卡上无新增 `PL_W2T_` 文件。
    - **G2 串口 `pwr slog` 与导出互斥及优先级**：启动 `pwr slog p3r3b 60` 后轮询确认 `biz: ... pslog=1`；期间 `diag exportsd` 返回 `gate=pslog_running` 被拒且 `export st` 未进入 queued/running、`exportDir` 目录名未变；同时 `pwrw test start 5` 返回 `gate=vbus`（符合 `pwrw_test_gate_check` G1 VBUS 优先于 G3 `slog` 的真值表顺序，`gate=slog` 本身由宿主真值表测试覆盖）；串口 pslog 运行期间按既有预期 `medmute=1`（串口 `pwr slog` 主动抑制用药音的设计），`pwr slog stop` 后轮询 `pslog=0` 且 **`medmute` 恢复为 `0`**、`pwrw test status` 仍 `idle`。
    - **G3 导出运行中实拍与完成**：`ui page pwr-export` 同步导航＋静置后启动导出，第 **1 次尝试即在 0.231 s** 观测到 `st∈(1,2)`，`0.25 s` 后抓帧得到 `07b_export_running_a1.png`（已读图：`正在导出诊断数据`、蓝色 `3/8 文件` pill、大字 `37%`、蓝色进度条、`正在写入运行日志与状态快照`、`后台任务写入中：可离开本页或熄屏，不会中断`、`取消导出` 按钮均在折叠线上、`< 电源` 与高亮「小组件」正确）；该次导出随后 `st=3 done 8/8 manifest=1`、`dur_ms=2103 ms`、`hwmb=4972`（目录 `DIAG_20261225_140844`）。
    - **G4 导出中熄屏→后台完成→保持熄屏**：`diag exportsd`（`gate=ok`）后立即 `screen off`（`off=1`），后台完成 `st=3 done 8/8 manifest=1`、`dur_ms=2082 ms`、`hwmb=4972`（目录 `DIAG_20261225_140902`），完成瞬间与完成 **2 秒后** `screen mode` 查询均为 **`off=1`**（保持熄屏未被后台完成唤醒，测试查询本身不亮屏）。
    - **G5 `ack` NVS 持久化 + `pwrw restart`（SW）复盘真值**：`diag pwrw ack` 后 RAM `ack == seq`（随后重启回读 `ack=416`，重启前 `seq=416`）非零；`pwrw restart` 后 `NoResetSerial` 重开串口，`diag` 最新启动 `[417] reset=3(SW) slot=factory`，启动序号 `416→417` 精确 **+1**（无串口打开带来的隐藏额外复位）、`review` `ready=1 kind=sw_reset seq=417 ack=416 unread=0 expectedOff=0`（`seq>ack` 仍未读为 0）、`recent[0]` `rst=3 type="软件重启" detail=0`（符合软件重启只进列表不亮琥珀卡设计）；NVS `ack` 跨重启保留（`rev_sw.ack == rev_b.ack`），`planVersion=17/storeEpoch=1` 保留，测前既有根目录文件与 `settings` 文本逐一不变。`09_pwr_home_after_sw_no_unread.png`（已读图）：主页无琥珀复盘横幅，显示 `100% / USB 供电 · 电池已满 / 已接 USB 5 秒`，健康卡绿色 **`正常`** 且如实列出 **`总线瞬时波动 2 次均已自愈 · 更新于 0 秒前`**（`i2c recoverOk` 自愈但健康卡保持绿色 `正常` 并列出次数，直接证实 PLAN §10 项 3 前半句在实机表现）；`09b`（修复前抓到的空白详情卡）即上文触发守卫修复的证据图。
    - **G6 USB 串口打开复位复盘与详情页（PLAN 项 2「USB 串口打开复位→不弹琥珀复盘卡但列表可点进 USB 说明页」）**：关闭 `NoResetSerial` 后故意调用一次传统 `open_serial` 制造 USB 打开复位，实测启动序号由 `417` 精确 **+1 到 `418`**（证明传统开串口确实触发 1 次复位），`review` 为 `kind=usb seq=418 ack=416 unread=0 expectedOff=0`（不弹未读琥珀卡），`recent[0]` `rst=11 type="USB 复位" detail=1`（`detail_available=1` 列表可点详情）；随后再关闭并用 `NoResetSerial` 重开，`review seq` **仍为 `418`**（同一轮内直接对照证明 `NoResetSerial` 零新增 boot）。`10_usb_review_detail.png`（已读图）：标题 `上次由 USB 主机侧触发重启`、蓝色 `USB 复位` badge、说明「该复位类型由电脑串口工具连接、调试器或固件刷写触发，与电池掉电无关。复位时电池与 USB 电压均正常。」、四行 KV（发生时间、复位类型 `USB 接口复位（非掉电）`、当时电池电压 `4.15 V（100%）`、当时 USB 输入 `正常（约 4.98 V）`）与注释 `注：此类复位常见于串口工具或刷写，与电池电量无关`，按钮与导航完整无豆腐块；`10b_pwr_home_after_usb_reset.png` 主页无琥珀卡、健康卡同为绿色 `正常` 与 `总线瞬时波动 2 次均已自愈`。
  - **批次 P3-B0（官方 `0.6.1/644` 纯电池基线曲线采集，零刷机，证据在 `build/pwrw-l4-battery/base061_20261225_142232/` 与 `baseline_061_stats.json`）**：在官方 `ota_0` 先 `screen off`（确认 `off=1`）后启动串口 `pwr slog base061 1200`（单次时长上限 1200 s），随后用户拔 USB 纯电池静置约 20 分钟再插回，用 `NoResetSerial` 拉回 `PL_base061.CSV` 并复核：
    - 全程 **`diag history nextSeq` 测前测后完全一致（零重启）**，`pwr slog` 自然跑满结束后自动恢复 `medmute=0`，CSV 有效数据行 **1,201 行**（文件大小校验通过）。
    - 因串口 `pwr slog` 在 USB 仍插着时已启动、约 158 s 后才拔出 USB，CSV 前 **158 行**为连续 VBUS 前缀（`t_ms` 2～156,998），随后从第 159 行（`t_ms=157,998`、`up_ms=724,975`）起 **VBUS 位连续为 0 且 `scr_off=1` 达 1,043/1,043 行（100% 熄屏纯电池）**，VBUS 位翻转发生在相邻 1 s 采样间隔（间隔 `1,000 ms`）内，且全部 VBUS 行构成单一连续前缀（拔线后无 VBUS 回跳），顺带实证了串口 `pwr slog` 跨 USB 拔插持续 1 Hz 记录不中断与 VBUS 1 Hz 检测粒度。脚本当时以「全部行无 VBUS」作硬断言而对前 158 行 USB 前缀报错退出（脚本断言过严非固件问题，未写任何 flash），随后补充离线切分与零复位串口恢复后核验全部通过：设备仍在 `ota_0`（启动序号 `[419]` 与基线前一致）、`settings` 与基线前（14:13 快照）逐字一致、`planVersion=17`、BLE `off`、录音空闲、既有 SD 文件零变化（见同目录 `baseline_post_verify.json`）。
    - 纯电池段曲线统计（从首个非 VBUS 行起按电池经过时间平移 `t_ms`、剔除前 60 s 电池 settle 后取最长连续纯熄屏有效段）：**983 个样本点、跨度 982.0 s**，平均 `VBAT = 4114.88 mV`、平均 `VSYS = 4121.31 mV`（`VSYS−VBAT` 平均差约 `+6.43 mV`），OLS 斜率 **`VBAT = -1.8450 mV/min`、`VSYS = -1.8359 mV/min`**；该区间有效 `VBAT` 范围为 **`4097～4133 mV`**（对应较高电量区间）。因前段约 158 s 在 USB 上，基线可用纯电池段约 `1042 s`（约 17.4 min），后续与候选对比按**纯熄屏有效段与同 `VBAT` 电量区间斜率／`VSYS−VBAT` 差值**口径对照（结果见下方长稳待填项）。
  - **宿主真值表＋仿真补充证据（针对满电设备不便或高风险物理注入项）**：
    - 健康哨兵 `rail_fix_fail` 与 `resyncFail` → `需检查`：固件没有运行时 `rail_fix_fail`／`resyncFail` 故障注入 CLI（`BEECORD_DIAG_TEST_COMMANDS` 下仅有 coredump 擦除与 boot history 清理／填充命令，不向正式版编译且也不提供电源故障注入桩），故不在用户设备上强造电源轨／总线故障。`test_pwrw_model` `test_health_four_grades_and_noise_immunity` 明确断言 `rail_fix_fail=1` 与 `i2c_resync_fail=1` 均映射为 `PWRW_HEALTH_FAIL`，`desk_pwr.c` 该分支渲染 `需检查` badge（`tone=3`）与「电压轨修复或总线重同步失败，读数可能不准」；补渲并读图确认 sim `pwr-health-fail`（暖瓷）场景：顶部琥珀提示条 `供电保护异常 · 当前读数可能不准，建议导出诊断`、健康卡 `需检查` 徽标与对应说明、按钮均在折叠线上无豆腐块。正常机 `i2c recoverOk` 自愈保持绿色 `正常` 已在上方 `09`／`10b` 实机实拍证实。
    - `loss`（`POWERON` 且未消费预期人为关机标记）复盘分类、断电前电压对齐与「常规最多滞后约 30 秒」说明：2.16 关机由 AXP2101 硬件长按约 6 s 断电实现，固件在 4.5 s 已写入 `pwroff_exp`，且固件没有绕过该标记的软件 PMIC 下电命令；对运行中的开发板带电拔插电池 JST 存在硬断电与接触浪涌风险，未在维护者设备上强做。该分类与真值表（`POWERON + !expected_manual_poweroff` → `loss`、事故槽 VBAT 偏低／无有效样本降级 `lowvolt` 提示与 `--`、时间错位 >24 h 不配旧快照等）由 `test_pwrw_review` 与 `test_pwrw_model` 宿主真值表覆盖；补渲并读图确认 sim `pwr-review-loss`（暖瓷）详情页：`上次发生了意外断电`＋琥珀 `非预期断电` badge、`断电前电池电压 4.14 V`、`断电前表显电量 93%`、`断电前持续运行 7 小时 42 分`、注释 `注：电压为断电前最后落盘值（常规最多滞后约 30 秒）`、按钮与导航完整。OTA 软件切槽重启不误报将由下文本地候选与线上 BLE OTA 实测核对（`reset=3(SW)`、`kind=sw_reset`、`unread=0`）。
    - 其余破坏性／难物理注入门禁（物理拔 TF 卡无卡门禁、存储空间不足 4 MB、本地格式化进行中门禁——格式化会抹掉用户卡上录音故严禁为测试格式化用户卡）：`gate` 真值表与优先级由 `test_pwrw_export` `test_export_gate_truth_table`（102 checks 套件内）与 `pwrw_test_gate_check` 宿主测试覆盖，sim 有 `pwr-export-nocard`、`pwr-test-*` 对应阻断场景；实机已覆盖 `rec_busy`、`pslog_running`、`export_running`（导出中重复启动）与 VBUS（体检 `vbus`），`ota_busy` 拟在 BLE OTA 实测传输期顺带串口触发 `diag exportsd` 验证（结果见下方 OTA／待填区）。

  - **批次 P3-U（`0.6.2/645` 候选 USB 在位物理综合批，脚本 `build/pwrw-l4-usb-extra/run_final_usb_l4.py`，报告 `build/pwrw-l4-usb-extra/final_usb_20261225_160252/final_usb_report.json`）**：候选刷入 `factory` 启动（`slot=factory fw=0.6.2/645`，签名 `.bin` 3,280,896 B，SHA-256 `163e786615f7eeaf32932f59d02e1d7ef124a0a4b42666f5f95fae6e41d28d2e`），全程 `NoResetSerial` 串口、不拔 USB；最终一轮 **35 项检查全部 PASS（`grey_ok=True`）**。`finally` 先静默节拍器并轮询确认录音停稳（`rec_idle_stable=True`），再回写预读 `factory/nvs/phy_init/otadata` 四镜像并 `verify_flash`，**`restore.all_ok=true`**：恢复官方 `ota_0` `0.6.1/644`，`planVersion=17/storeEpoch=1/maxSeq` 与 `settings` 逐字不变、coredump 去时间戳后一致、BLE 状态保持、既有根目录文件 `lost={}`（新增项仅为各轮测试导出目录与测试短录 OGG/JSON，全部保留未删，清单在报告 `restore.added`）。分项结果：
    - **U1 干净全量导出与 U2 运行中重复启动门禁**：U1 `st=3 done 8/8 manifest=1 dur_ms=2294 hwmb=4960`（`DIAG_20261225_160511`），拉回 8 个文件过 `validate_bundle.validate`（`manifestStatus=ok`、`planVersion=17`、药名脱敏 2 项核对通过、`coreSizeBytes=23752` 且 `coreCrashSha=6c0f9bbba` 与当前运行 `runAppSha=40d37734f` 分离并带旧版本遗留告警、`workerStackHwmBytesInFile=5088`、`logRingExportedBytes=6046`、`logRingDroppedTotal=0`、`vbusPresent=true supplyMode=usb_full(2) health=ok`）。U2 在首次导出运行中再次 `diag exportsd` 返回 `gate=export_running`（CLI 错误码 `0x1`）拒启，首次导出仍 `done 8/8 manifest=1 dur_ms=2001` 完成。
    - **U3 `ack`+SW 重启复盘真值与复盘详情守卫修复实机复验**：`diag pwrw ack` 后 RAM `ack==seq`；`pwrw restart` 启动序号 `425→426` 精确 **+1**（`[426] reset=3(SW)`，`NoResetSerial` 重开零额外复位），`review` `ready=1 kind=sw_reset seq=426 ack=425 unread=0 expectedOff=0`，`recent[0]` `rst=3 type="软件重启" detail=0`。随后停在 `pwr` 主页调试执行 `ui page pwr-review`：串口返回含 `I (15718) ui_toast: show: '本次无异常复盘详情' err=0 screen_off=0` 与 `page pwr-review`，`u3_sw_review_guard_home.png`（已读图）确认页面停留在「电源与诊断」主页（`100% USB 供电 · 电池已满`、供电健康绿色 `正常`、按钮与导航完整），**未进入 `pwr-review` 详情页、不再出现空白卡片**（toast 在抓帧前已自动消退，日志与页面状态双重闭环）。该批 `ui_toast` 日志亦反向证实 `desk_pwr.c` 守卫分支按设计命中。
    - **U4 实体录音键开录抢占导出**：第 1 次尝试即抢占成功，导出中止为 `st=7`（`ABORTED_REC`）`manifest=0`、中止目录在 TF 卡上无 `manifest.json`（`exportread` 拉取失败符合预期）；录音随后进入 `state=1` 并可干净停回 `idle`。新录音 `REC_20261225_160644_0905.OGG`（33,379 B）四方核验全过：`ogg_check.py` `11 页全部校验通过`、ffmpeg 解码 `5.873 s`、设备 `fileinfo` 报 `size=33379 crc16=41453 durationMs=5880` 且与 Python `binascii.crc_hqx(..., 0xFFFF)` 计算值 `41453` 完全一致。`u4_export_aborted_rec_banner.png`（已读图）确认停录回门禁 `ok` 后导出确认页顶部琥珀横幅 **`已开始录音：导出已让路中止，未生成 manifest`** 清晰完整，药名隐藏默认 `开（推荐）`，按钮与说明无截断。随后再发 `diag exportsd` `gate=ok` 并 `done 8/8 manifest=1` 重导成功。
    - **U5 节拍器×录音双向互斥（在 `DESK_PAGE_METRONOME` 详情页实测）**：录音 `state=1` 时 `metro start` 返回 `result=1`、节拍器保持 `state=0` 且 **`open_calls` 相对录前零增量**，录音不受干扰仍为 `state=1`；停录空闲后 `metro start` 返回 `result=0 state=1` 正常启动；节拍器运行中执行 `rec start ogg` 后节拍器自动停为 `state=0`、录音进入 `state=1`。两段互斥录音均过四方核验：`REC_20261225_160744_7601.OGG`（28,312 B，10 页 CRC 全过，解码 `4.973 s`，`crc16=57710` 一致）与 `REC_20261225_160756_7CA1.OGG`（11,271 B，5 页 CRC 全过，解码 `1.974 s`，`crc16=39988` 一致）。
    - **U6 长按 PWR 5 s 松手取消关机**：`Glass` 提示音按住 PWR、5.0 s 后 `Hero` 提示音松手，再留 4 s 覆盖警告层自消退窗口：启动序号 `428→428` **零变化**（未触发 6 s 硬件断电），`screen mode` `off=0` 保持亮屏。`u6_after_pwr_warn_cancel.png`（已读图）主页时钟 `16:08:33`、存储 `100% 可用`、最新录音条目 `00:01` 与五项底部导航均正常渲染。
    - **实机方法学补充（两条均为测试脚本时序/前置页问题，固件行为符合设计）**：其一，实体录音键按下后固件先置 `s_start_guard`（导出与体检抢占据此即刻响应），随后经停节拍器、开麦与写 OGG 头/初始 `.json` 才置 `s_state=RECORDING`（实测窗口约 1.5～3 s），脚本若在导出刚 `st=7` 时立即断言 `state=1` 会误读 `state=0`，须以轮询等待 `state=1`（超时 ≥25 s）再验证；同理 `finally` 恢复刷写前必须先停节拍器并等录音停稳，禁止在录音写入中直接硬复位。其二，节拍器按设计仅允许在节拍器详情页运行（`desk_shell_current() != DESK_PAGE_METRONOME` 触发 `METRONOME_STOP_LEAVE_PAGE`，`reason=6`），在非节拍器页调试 `metro start` 虽返回 `result=0` 但会在约 40 ms 内被页面守卫正常停止，测试 U5 必须先 `ui page metronome` 再启动。前两轮脚本失败均在 `finally` 完整恢复官方 `0.6.1/644` 且 `restore.all_ok=true`（恢复后启动序号连续，用户设置与用药计划未受影响）。
  - **批次 P3-B1（`b1` 5 分钟纯电池熄屏自然完成＋中途亮屏剔除，脚本 `run_battery_l4.py --steps b1`，报告 `build/pwrw-l4-battery/run_20261225_161126/battery_report.json`）**：候选 `0.6.2/645` `factory` 启动，刷机前四镜像预读备份齐全；**15 项检查全部 PASS（`grey_ok=True`）**，`finally` 恢复官方 `ota_0` `0.6.1/644` 且 **`restore.all_ok=true`**（`planVersion=17` 等用药与设置、coredump、BLE 与既有 SD 文件全保留；仅新增 `PL_W2T_0001.CSV` 与 `.json`）。
    - 全程零重启：`boot_seq_unchanged_zero_reboot`（bracket 与 `review_seq` 均 `429→429`），`bootSeq=429` 与启动时一致；RAM 终态 `stage=report status=0 reason=0`；sidecar `status="done" reason="duration" requestedDurationS=300 elapsedS=301`，`fwVersion="0.6.2" fwBuild=645`。
    - CSV **301 行全部为纯电池（VBUS 位全 0）**；中途按 PWR 亮屏约 22 s 被如实记录（`screenOnS=57` 含起录后首段熄屏前亮屏，`mid_lit_rows_after_120s=28` 行 `scr_off=0`），`effectiveScreenOffS=244`（4 分 4 秒，比例 `ratioPct=81`），最后亮屏样本 `t_ms=240,997` 至末行 `t_ms=299,997` 的纯熄屏尾段 **`59,000 ms`**（≥30 s 断言通过）。
    - 斜率与独立复核一致：sidecar `slopeMvPerMinMilli=-1890`（`-1.89 mV/min`），`check_pwrw_test_csv` 按 CSV 独立 OLS 计算 `-1.889788 mV/min`（两段拟合 `fitSegments=2`），**差值 `0.00021 mV/min`（<0.01）**；`vbatRefStartMv=4132`、`vbatRefEndMv=4123`、`pctStart=100→pctEnd=99`，徽标 `ref_valid`。
    - 完成后与插回 USB 后保持熄屏：`off_after_b1=1`（插回 USB 静置后 `screen mode` 仍 `off=1`），`pm status` 实测 **`lvglPaused=1`、`lvglLp: ... paused=1`**（`pauseCnt=288 resumeCnt=287`），`micOpen=0`、`recIdle=1`，`micLp: ... wasIdleClosed=1 idleClose=2/0err`（空闲关麦在纯电池与恢复过程中正常执行、0 失败），录音保持空闲。
    - `b1_report_screen.png`（已读图）：标题 `体检报告`、蓝色 `参考有效` 徽标、大字 **`-1.89 mV/min`**、`有效熄屏平均电压变化率`、KV `稳态电压变化 4.132 → 4.123 V（-9 mV）`、`表显电量 100% → 99%（-1%）`、`有效熄屏时长 4 分 4 秒（剔除 57 秒亮屏）`、`记录文件 PL_W2T_0001.CSV`、`再测一次／完成` 按钮与注释 `注：电压斜率不是电流 mA · 相近电量区间对比 · CSV 已存 TF 卡` 全部完整无截断、无豆腐块。
  - **批次 P3-EC（`early` 提前结束保留与 `cancel` 取消删除，脚本 `run_battery_l4.py --steps early,cancel`，报告 `build/pwrw-l4-battery/run_20261225_162225/battery_report.json`）**：**15 项检查全部 PASS（`grey_ok=True`）**，恢复官方 `ota_0` `0.6.1/644` **`restore.all_ok=true`**（新增仅提前结束保留的 `PL_W2T_0002.CSV` 与 `.json`）。
    - **`early`**：两轮操作间启动序号不变（`431→431`）；sidecar `status="early" reason="user_early" requestedDurationS=300 elapsedS=84`（在预期窗口内），`effectiveScreenOffS=49`、`screenOnS=35`、`removedSegmentsCount=1`、`vbatRefStartMv=-1/vbatRefEndMv=-1`、`slopeMvPerMinMilli=null`（斜率置空不硬算），独立 CSV 复核 `badgeDerivedCode=3 badgeName=insufficient`（`fitSegments=0`、`ratioPct=58`）；RAM 同步为 `stage=report status=1 reason=1 running=0 has_slope=0 csv="PL_W2T_0002.CSV"`，`bootSeq=431` 匹配；CSV/JSON 文件保留在 TF 卡并通过解析。
    - `early_report_screen.png`（已读图）：报告页琥珀色 `样本不足` 徽标、斜率大字 `--`、说明 **`有效熄屏不足 3 分钟，不计算斜率`**、`稳态电压变化 --`、`表显电量 100% → 100%（0%）`、`有效熄屏时长 49 秒（剔除 35 秒亮屏）`、`记录文件 PL_W2T_0002.CSV` 与按钮/注释完整清晰。
    - **`cancel`**：启动序号不变（`431→431`）；取消后 RAM 回 **`stage=idle running=0`**，`can_ev` 由 **`0` 精确 +1 到 `1`**，`rep_ev` 保持 `1` **不变**（未生成报告事件），`status=-1 reason=-1 csv=-`；TF 卡上 `PL_W2T_\d{4}.CSV` 与 `.json` 文件名集合与取消前**完全相等**（本次测试创建的临时 CSV 已删除，此前的 `0001`/`0002` 均原样保留）。
    - `cancel_back_to_intro.png`（已读图）：回到待机体检说明页，VBUS 门禁琥珀横幅 `当前仍插着 USB：请拔掉 USB 线后再开始纯电池测试`、三条规则、`5/10/20 分钟` 时长选项与禁用态 `开始测试` 正常，`上次体检报告` 行未被取消测试更新。
  - **批次 P3-B24（`b2` 插 USB 自停与 `b4` 实体录音键开录抢占，脚本 `run_battery_l4.py --steps b2,b4`，报告 `build/pwrw-l4-battery/run_20261225_163228/battery_report.json`）**：候选 `0.6.2/645` `factory`，**20 项检查全部 PASS（`grey_ok=True`）**，`finally` 恢复官方 `ota_0` `0.6.1/644` **`restore.all_ok=true`**（新增仅测试 CSV/JSON 两对 `PL_W2T_0003`/`0004` 与 `b4` 录音 `REC_20261225_163713_891B.OGG/.json`，既有文件零变化）。
    - **`b2`（体检运行中插回 USB）**：全程零重启（`433→433`）；sidecar `status="aborted" reason="usb" requestedDurationS=300 elapsedS=41`（远早于 300 s 自停），`bootSeq=433` 匹配；RAM 同步 `stage=report status=2 reason=3`（`aborted/usb`）；CSV 共 41 行，其中电池行 40 行、VBUS 行 1 行，VBUS 位从 0 翻到 1 的相邻采样间隔 **`vbus_detect_gap_ms=1000 ms`**（在 1～2 s 采样粒度内检出插线并自停）；独立 OLS 工具解析通过，`badgeName=insufficient`。
    - **`b4`（体检运行中按实体录音键开录抢占）**：全程零重启（`433→433`），停录后 `reclvl` 回 `state: 0`；sidecar `status="aborted" reason="rec" elapsedS=37`（录音起录占用即触发体检自停，不等到 300 s），`bootSeq=433`；RAM `stage=report status=2 reason=4`（`aborted/rec`）。新生成的 `REC_20261225_163713_891B.OGG`（91,073 B）四方核验全过：`ogg_check.py` **`26 页全部校验通过`**、ffmpeg 解码 **`16.113 s`**、设备 `fileinfo` 报 `size=91073 crc16=24901 durationMs=16120` 且与 Python `crc_hqx(..., 0xFFFF)` 计算 **`24901`** 完全一致（时长差 `7 ms` 在容差内）。
  - **批次 P3-MED（`med` 用药提醒不静默实测：BLE 临时时段＋测后整片 `nvs`/`phy_init` 回滚，脚本 `run_battery_l4.py --steps med`，有效证据轮报告 `build/pwrw-l4-battery/run_20261225_170609/battery_report.json`）**：候选 `0.6.2/645` `factory` 启动，`ble on` 后用 `buzzlink_cli.py med plan-get/plan-set` 在原计划（仅 `23:00 睡前` 一条时段）后追加临时时段 `17:13 测试时段`（`slotId=2e0099e3f9a540beb1840f280de53493`，`planVersion` 17→18），`plan-get` 复核临时时段与原时段均在，`ble off` 并确认 `state: off` 且 `running: no` 后才拔 USB（确保纯电池下提醒完全不依赖蓝牙）。测后 `finally` 回写预读 `factory/nvs/phy_init/otadata` 四镜像并 `verify_flash` 全部通过（**整片 `nvs` 与测前镜像逐字节相等**），恢复官方 `ota_0` `0.6.1/644` 且 **`restore.all_ok=true`**：`med_ok=true`（`planVersion=17`、`storeEpoch=1`、`maxSeq=14` 全部回到测前）、`settings` 逐字一致、coredump 一致、BLE 保持、既有 SD 文件 `lost_or_changed={}`（仅新增测试 CSV `PL_W2T_0007.CSV` 与 `.json`）。
    - **提醒触发与体检自停（全部实测通过）**：电池上体检以 `status="aborted" reason="med"` 自停，sidecar 记录 `requestedDurationS=300`、`elapsedS=176`（与 `17:13:00` 整点提醒精确对应）、`effectiveScreenOffS=146`、`screenOnS=30`、`bootSeq` 与测试启动 boot 一致，CSV 共 **176 数据行**，独立 `check_pwrw_test_csv` 复核通过。插回 USB 后 `NoResetSerial` **首次连接即成功**（`first_try_ok=True`、`fallback_hard_reset=False`），**全程零重启**（bracket 与 `review_seq` 均 `439→439`）。`pwr medmute` 直读 **`medmute=0 (RAM only)`**（体检与提醒期间从未置用药静音）；RAM `pwrw test status` 直读 **`stage=report status=2 reason=2`**（`aborted/med`），`csv="PL_W2T_0007.CSV"`。
    - **提醒 `promptCount` 递增与 `rem[]` 列表移除语义（源码核实）**：`pwrw_test` 的 `med_prompted` 由 `med_service_diag_copy_rem_prompts` 前后快照的 `prompt_count` 递增判定（`pwrw_test_esp.c:878-885`），且 UI 体检固定 `suppress_med=false`——sidecar `reason=med` 本身就以提醒真实触发为前置；同时测后 `med status` 的 `today` 由测前 `0` 变为 `1`、`maxSeq` 由 `14` 增到 `15`，确认新增了一次当日用药事件。脚本按旧假设在用户点完浮层「跳过」后再查 `med status` 里该临时时段的 `rem` 行，未匹配到而返回退出码 1：经核 `med_service.c:605-608,630-631`，`rem[]` 只保留 `collect_unfinal_locked > 0` 且 `!rem.finished` 的未完成时段，**点「跳过」使全部项终态化后该 slot 被按设计从 `rem[]` 簿记移除**（所以测后只剩原 `23:00` 时段 `promptCount=0`），属于测试脚本查询时点假设错误而非固件漏报；上述实质判定项（零重启、`medmute=0`、sidecar `aborted/med`、时长/熄屏/亮屏秒数、RAM `status=2 reason=2`、截图）均已用报告中先落盘的原始采集值逐项复核为 PASS。
    - **UI 报告页横幅实拍**：`med_report_banner.png`（已读图）顶部琥珀横幅 **`因用药提醒自动结束 · 提醒已正常响铃`** 清晰完整，下方报告卡 `测试提前结束`、米色 `样本不足` 徽标、`--` 斜率与 `有效熄屏不足 3 分钟，不计算斜率` 说明、`稳态电压变化 4.150 → 4.148 V（-2 mV）`、`表显电量 100% → 100%（0%）`、`有效熄屏时长 2 分 26 秒（剔除 30 秒亮屏）`、`记录文件 PL_W2T_0007.CSV`、按钮与底部注释全部无截断、无豆腐块。
    - **过程记录（前两轮脚本尝试，均完整恢复官方系统且 `restore.all_ok=true`，不计为失败项或 PASS 证据）**：第 1 轮临时时段设在 `16:47`，sidecar `PL_W2T_0005.json` 同样实测到 `aborted/med`、`elapsedS=146`（本地起测 `16:44:34` 到整点 `16:47:00` 精确 146 s）、`effectiveScreenOffS=115`、CSV 146 行纯电池且 `t_ms=29,998` 起连续 `scr_off=1`，用户确认插线时**三选浮层仍在屏幕上**；但该轮插回 USB 后 `NoResetSerial` 60 s 未读到 `beecord>` 提示符，脚本在读取 live 字段前进入 `finally` 完整恢复（恢复前 `quiesce` 也不通、esptool ROM 恢复一次成功）。随后在官方 `0.6.1` 上做 30 s 拔插裸字节抓包对照，串口 1 ms 即返回提示符、连续运行未重启（抓包原始记录存 `build/usb-replug-diag.json`）；测试框架据此增加「先收数据后断言、重连失败先抓 6 s 裸字节诊断、最后才 esptool `hard_reset` 拉回候选并显式记录 `fallback_hard_reset`」的回退梯子，第 3 轮重连即一次正常零复位通过。第 2 轮因测试脚本新增提示语误调了未在该模块定义的 `speak` 名称（`NameError`，编译期 `py_compile` 不查未定义名）在提醒前中止，期间测试已被随后插 USB 以 `aborted/usb` 正常自停（`PL_W2T_0006`）且恢复完整；修正为 `bc.speak` 并做模块导入与属性检查后才有第 3 轮。提醒铃声与自动亮屏的用户现场听感记录见下方「未做物理注入与主观项汇总」（浮层存在已获用户现场确认，提醒触发与 `medmute=0` 已有上述客观数据闭环）。
  - **批次 P3-B3（`b3` 正常长按关机再开机不误报＋电池区间 NVS 恢复，脚本 `run_battery_l4.py --steps b3`，报告 `build/pwrw-l4-battery/run_20261225_171701/battery_report.json`）**：候选 `0.6.2/645` `factory` 启动，脚本先等候选 uptime ≥72 s（解除 KV 60 s 写限频）后引导用户拔 USB、长按 PWR 硬件断电、再单击 PWR 电池上电、最后插回 USB。**13 项检查全部 PASS（`grey_ok=True`）**，`finally` 四镜像恢复官方 `ota_0` `0.6.1/644` 且 **`restore.all_ok=true`**（`planVersion=17` 等用药与设置、coredump、BLE 与既有 SD 文件全保留，仅新增导出目录 `DIAG_20261225_172147`）。
    - **正常关机→上电真值**：电池上电启动行为 `[442] reset=1(POWERON) pmicOn=0x01 pmicOff=0x01 slot=factory fw=0.6.2/645`，`pmicOff=0x01` 且 `reset=1(POWERON)`；启动序号精确只新增 1 次（bracket `441→442`、`review.seq` `441→442`，`NoResetSerial` 重连无额外复位）；`review` 为 **`ready=1 kind=normal seq=442 ack=416 unread=0 expected_off=1`**（正常手动关机标记已消费，`unread=0` 不误报复盘）；`recent[0]` 为 `seq=442 rst=1 type="手动关机后上电" detail=0`。
    - **导出包日志核对**：插回 USB 后 `diag exportsd` 完成 `done 8/8 manifest=1`，拉取 `runtime_logs.txt` 实测包含 **`expected manual PWR off flag, keep prior incident snapshot`**（消费预期关机标记且保留原事故快照槽）与 **`bridge init: nvs=1 restored=1 ack=416`**（电池上电后电源桥接区间从 NVS 成功恢复）。
    - **复盘入口守卫与无 `loss` 卡实拍**：`b3_pwr_home_no_loss_card.png` 与 `b3_review_guard_toast.png`（均已读图）确认 `ui page pwr` 与随后调试 `ui page pwr-review` 都停留在「电源与诊断」主页、**没有未读琥珀复盘横幅卡、没有进入复盘详情页**（守卫生效）。
    - **重要实机附带发现——健康哨兵在电池上电 PMIC 瞬时异常时真实进入 `需检查`（`FAIL`）分支（非脚本失败，如实记录）**：上述两张截图同时拍到健康卡红色 **`需检查`** 徽标与说明 `电压轨修复或总线重同步失败，读数可能不准`，以及顶部琥珀条 `供电保护异常 · 当前读数可能不准，建议导出诊断`。核对同轮导出的 `runtime_logs.txt`（`build/pwrw-l4-battery/run_20261225_171701/pulled/b3_runtime_logs.txt`）：电池上电 `up=9.38 s` 出现 **`W (9381) power: PMIC boot config partial: ESP_ERR_INVALID_STATE mask=0x03`**，紧随的首帧 `up=9 s` `PWR_DIAG` 记录到 `vbat=4131 vsys=4135 vbus=16373`（`flags=0x168B valid=0x39`，VBUS 字段瞬态异常值），随后 `up=39 s` 插线后恢复 `vbat=4209 vsys=4444 vbus=4976`。该 PMIC/I²C 间歇异常**并非 Phase 3 引入**：同日下午在官方 `0.6.1/644` 零刷机读取的 `diag power` 历史槽中已多次记录 `pmic err=259 mask=0x1/0x3`、`reg20..27=FFFFFFFFFFFFFFFF`（`0xFF` 为 I²C 失败填充值），即项目已记录的共享 I²C/PMIC 间歇未关闭问题。此现象一方面解释了电池上电后健康档位为何显示 `需检查`（健康分类按 `rail_fix_fail`/`resyncFail` 真值表判 `FAIL` 属如实反映底层状态，但复盘分类不受其干扰仍准确判为 `normal`），另一方面为 `rail_fix_fail`/`FAIL` 分支提供了**无注入桩条件下的真实设备视觉实证**（此前仅有宿主真值表与 sim `pwr-health-fail` 图）。后续 ≥30 min 长稳批次另设 `drift/fixFail/resyncFail` 与 `readErrs` 前后计数核查（结果见下一节），并在未注入/限制汇总中说明该已知硬件 I²C 背景噪声。
  - **批次 P3-LR（≥32 分钟纯电池长稳＋20 分钟体检与官方 `0.6.1` 基线对照，脚本 `build/pwrw-l4-battery/run_longrun_l4.py`，报告 `build/pwrw-l4-battery/longrun_20261225_172404/longrun_report.json`）**：候选 `0.6.2/645` `factory` 启动，先完成一次测前导出包校验（`DIAG_20261225_172624`，`validate_bundle` 通过），随后用户拔 USB 纯电池运行（计时起点 `t_gone` 17:27:07）至插回提示（`t_gone+1960 s` 17:59:47），**纯电池持续 `1960.0 s`（32 分 40 s）**：期间启动一次 **20 分钟**体检并熄屏，完成后再做 **3 次按 PWR 亮屏查看→按 PWR 熄屏**窗口（约 `t_gone+1272 s`、`+1385 s`、`+1505 s`，每次亮屏 20～22 s 后熄屏），最后插回 USB。**16 项检查全部 PASS（`grey_ok=True`）**，`finally` 四镜像恢复官方 `ota_0` `0.6.1/644` 且 **`restore.all_ok=true`**（`planVersion=17`、`maxSeq` 与 `settings` 不变、coredump 去 uptime 前缀后一致、BLE 保持、既有 SD 文件 `lost={}`；新增仅为测前/测后两个完整导出目录 `DIAG_20261225_172624`/`DIAG_20261225_175954` 与 20 分钟体检 `PL_W2T_0008.CSV`/`.json`）。
    - **零重启、零 panic、零 TWDT 与计数器全干净**：全程设备自发重启为 0（`n` 与 `review.seq` 均为 `443→443`，插回后 `NoResetSerial` 首次重连成功、`fallback_hard_reset=False`）；`bootSeq=443` 与体检起始 boot 一致；`diag coredump` 与长稳前逐行（去 uptime）一致；测后导出包 `validate_bundle` 通过，`runtime_logs.txt` 未检出 `Guru Meditation`／`Cache disabled`／`Task watchdog`／`task_wdt`／`assert failed`／`Stack overflow`（不区分大小写）。电源样本计数 `sg_pre→sg_post`：`readOk` `5→1939`，**`readErrs` `0→0`（增量 `0`）**，`consecErr=0`；**`rail_drift_events`（DCDC `drift`）`0→0` 保持 0、`rail_fix_ok=0`、`rail_fix_fail`（`fixFail`）`0→0` 保持 0**，`pwr detail` `I2C_DIAG` 为 `firstErr=1 recoverOk=1 resyncFail=0`（全窗口仅 1 次总线瞬时错误已自动恢复成功，`resyncFail=0`——PLAN 项 8 的 `drift=0` 与零恢复失败口径全部满足，健康档位保持正常）。PSRAM 日志环开启（`en=1 cap=65536`）：`used` `6,046→38,254 B`，**`dropped=0`、`isrSkip=0`**（32 KB 新增日志完整入环未截断、未丢弃）。
    - **20 分钟体检 CSV 与独立 OLS 复核**：`PL_W2T_0008.CSV`（52,001 B）共 **1,201 数据行**（1 Hz 全程 1,200 s 无丢点），sidecar `status="done" reason="duration" requestedDurationS=1200 elapsedS=1201 effectiveScreenOffS=1171 screenOnS=30 removedSegmentsCount=0`，`pctStart=100→pctEnd=99`、`vbatRefStartMv=4148 vbatRefEndMv=4119`、`slopeMvPerMinMilli=-1600`；独立 Python OLS 拟合 `-1.600257 mV/min`（`fitSegments=1` 单一连续有效段），**与 sidecar 量化斜率差 `0.000257 mV/min`（<0.01）**，徽标 `ref_valid`（`ratioPct=98`）。注：三次亮屏查看窗口排在 20 分钟体检自然结束之后（第一次亮屏在 `t_gone+1272 s`，晚于体检约 `t_gone+1230 s` 收尾点），故 20 分钟 CSV 本身保持单段完整拟合，三次亮屏/熄屏则专门验证了测试结束后长稳段的 UI/LVGL 暂停恢复与空闲关麦重开循环。
    - **栈水位、内存与锁往返延迟（无锁车队）**：长稳后导出包 `system_snapshot.json` 实测任务栈最小剩余（HWM）**`power` = `2,800 B`、`lvgl` = `8,324 B`、`diagWorkerStackHwmBytes` = `4,916 B`**（阈值 `≥1024/≥1024/≥1500` 全过，余量充足）。内部 RAM `free` `85,520→84,440 B`（含两轮完整导出与报告缓存后的静态常驻差 `-1,080 B`）、`minFree` `77,472→77,172 B`、`largestBlock` 恒为 `36,864 B`；PSRAM `free` `7,719,660→7,716,884 B`（差 `-2,776 B`）、`largestBlock` 恒为 `7,602,176 B`（大块连续内存零碎片化、无泄漏增长趋势）。15 次连续串口命令往返（`pwrw test status`／`diag pwrw`／`pm summary` 轮询，走 `runf` 含固定 20 ms 前延与 150 ms 静默收尾窗口的传输地板）：**最小 `191.6 ms`、平均 `201.3 ms`、最大 `243.0 ms`**（全部远小于 `1,500 ms` 门禁，最大与最小差仅 `51.4 ms`，无锁等待尖峰／锁车队）。
    - **熄屏 LVGL 暂停与空闲关麦状态**：插回 USB 后 `screen mode` 仍为 `off=1`（插线未自动亮屏）；`pm status` 实测 `scrOff=1 lvglPaused=1 micOpen=0 recIdle=1 ble=0 fwBusy=0 ovly=0 beepBusy=0`，`lvglLp` 为 `allow=1 paused=1 pauseCnt=1812 resumeCnt=1811 skipCnt=0`（`pauseCnt` 由测前 `0` 增至 `1,812`、单调递增且每次亮屏均正常 `resume` 后再 `pause`），`pm` `state=LP_PREP pmCompiled=0`（正式版 `PM_ENABLE` 未编译，与基线一致）；`micLp` 为 `hold=0 wasIdleClosed=1 idleClose=4/0err idleReopen=3 roundFailTot=0 consecRoundFail=0`（4 次空闲关麦 0 失败、3 次对应亮屏窗口的重开与再关闭 0 失败），`audio` 录音统计 `open=4/0f close=4` 全 0 失败。
    - **与官方 `0.6.1/644` 纯电池基线对照（同 VBAT 区间斜率与 `VSYS−VBAT` 差值口径）**：
      - 基线段（官方 `PL_base061.CSV` 剔除 USB 前缀后的全部纯电池熄屏行）：**1,043 点、跨度 `1,042.0 s`**，平均 `VBAT=4116.03 mV`、平均 `VSYS=4122.72 mV`（`VSYS−VBAT=+6.69 mV`），OLS 斜率 `VBAT=-1.9203 mV/min`、`VSYS=-2.0002 mV/min`。候选长稳纯熄屏段（`t_ms≥60,000` 后最长连续段）：**1,140 点、跨度 `1,139.0 s`**（跨度 ≥800 s 断言通过），平均 `VBAT=4132.66 mV`、平均 `VSYS=4139.58 mV`（`VSYS−VBAT=+6.92 mV`），OLS 斜率 `VBAT=-1.6003 mV/min`、`VSYS=-1.5942 mV/min`。两者 **`VSYS−VBAT` 供电偏移差仅 `+0.23 mV`**（候选与基线几乎一致，无额外电源轨负载压差抬升）；候选平均 `VBAT` 比基线高约 `+16.63 mV`（起始电量区间略高），候选段斜率绝对值反而更缓（`1.60` vs `1.92 mV/min`），无功耗抬升迹象。
      - **同 `VBAT` 重叠区间对照**：取两条曲线纯熄屏有效行 `VBAT` 值域交集 **`4114～4149 mV`**（基线落入点数 581、候选落入点数 1,140），分别在该固定 `VBAT` 区间内做 OLS：基线斜率 `VBAT=-2.2198 mV/min`、`VSYS=-2.2636 mV/min`；候选斜率 **`VBAT=-1.6003 mV/min`、`VSYS=-1.5942 mV/min`**。候选在同电压区间内的放电斜率幅值低于基线（未出现斜率变陡或电压异常抬升；电池平台期 mV/min 斜率对静置弛豫时间与 SOC 位置敏感，绝对差约 `0.6 mV/min` 属正常弛豫／SOC 差异范围，且 `VSYS−VBAT` 差值几乎不变佐证无新增硬件供电负载）。
    - **PLAN 项 8「日志环开/关 CPU 占用与空闲任务运行时间对比」口径诚实说明**：本固件正式配置未编译 `CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS`（实测 `sdkconfig` 为 `# CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS is not set`，任务 `ulRunTimeCounter` 恒 0），且 PSRAM 日志环由 Kconfig `BEECORD_LOG_RING_SIZE=65536` 编译期定容、固件无运行时开关日志环的 CLI；同时 `pmCompiled=0`（未编译轻睡/DFS 调频）。因此本轮**不伪造 CPU 空闲百分比或任务运行时间百分比**，改用以下可测指标综合佐证无退化：PSRAM 日志环全程开启（`logEn=1`）的实测日志速率（`runtime_logs.txt` 421 行带 uptime 时间戳日志／`33.73 min` uptime 跨度 ≈ **`12.48 行/min`**，`logUsed` 仅 `38.3 KB/64 KB`、`dropped=0`、`isrSkip=0`）、熄屏稳态零采样错误（`readErrs` 增量 0、`consecErr=0`）、纯熄屏段 VBAT/VSYS 斜率与 `VSYS−VBAT` 差值同基线一致（`0.23 mV` 偏移差）、LVGL 暂停恢复计数单调无卡死（`pauseCnt`/`resumeCnt` 成对推进、`skipCnt=0`）、空闲关麦循环零失败（`roundFailTot=0`）以及命令往返延迟集中在 `191.6～243.0 ms` 窄带无尖峰。
  - **本地候选与线上 BLE OTA、2.06 冒烟与 OTA 复盘不误报（均已在最终冻结发布包上实测通过）**：发版前本地生产签名包候选 BLE OTA 与切公开渠道后的双板真实生产线上 BLE OTA 均使用 `ca6d354` 干净生产构建冻结的同一组 `.bin`（2.16 OTA SHA-256 `54aebf2970a8f43ba485099879323d1db4dfb4075efcdd0062c8a6031cb01d31`、2.06 OTA SHA-256 `65b6926853c3c3d130d8e5f382ccce37bc95ca98c77f510675b7f7e0bac4a6b9`）。完整发布证据见 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) v0.6.2 节。其中 W2 导出 `gate=ota_busy` 门禁由 `test_pwrw_export` 真值表（`in.ota_busy=true` 分支）与 sim 对应阻断场景覆盖：本地与线上 OTA 均从官方 `0.6.1/644` 发起，传输期间设备运行的是 `0.6.1`（该版尚无 W2 `diag exportsd`／`diag pwrw` 命令），传输期实机探针采用 `NoResetSerial` 只读 `reclvl` 验证串口控制台在 BLE OTA 传输中保持响应且不受干扰。
    - **切渠道前本地候选 BLE OTA（最终冻结 `.bin`，`testRealBLEFirmwareUpdate`）**：
      - 2.16 官方 `0.6.1/644`（`ota_0`）→ 最终候选 `0.6.2/645`（`ota_1`）：测试 `passed`，脚本端到端计时 **566.592 s**（swift 用例 559.540 s）；启动记录 `[449] reset=3(SW) pmicOn=0x01 pmicOff=0x01 slot=ota_1 fw=0.6.2/645 board=2.16`（`reset=3(SW)` 切槽），复盘 `review` 实测 `review: ready=1 kind=sw_reset seq=449 ack=416 unread=0`（软件切槽不误报异常复盘、无未读卡）；传输期 4 次只读 `reclvl` 探针全 OK；`settings`、SD 文件（`87→87` 名称与大小完全一致）、coredump 与用药 `planVersion=17`（`storeEpoch=1 maxSeq=14 ackedSeq=12 buffered=8` 等全字段）均保留；随后回写预读 `otadata`（`verify_flash` 通过）恢复官方 `0.6.1/644` `ota_0`（`[450]`）供线上 OTA。
      - 2.06 官方 `0.6.1/644`（`ota_1`）→ 最终候选 `0.6.2/645`（`ota_0`）：测试 `passed`（用例 **344.654 s**、脚本端到端 **350.072 s**），BLE 升级后重连、版本与槽位断言通过，`diag` 记录 `[80] reset=3(SW) slot=ota_0 fw=0.6.2/645 board=2.06`。如实记录：OTA 后首次串口重开 60 s 未等到 `beecord>` 提示符，脚本中止于串口重连步骤；测试框架随即回写预读 `otadata`（`write_flash`＋`verify_flash` 通过）回到官方 `ota_1` `0.6.1/644`（`[81]`）。随后用标准 CRC `otadata`（`seq=15`，`verify_flash` 通过）选中并启动该次 OTA 已装入的同一 `ota_0` 槽（`[82] slot=ota_0 fw=0.6.2/645`，分区内容未再改动）跑完整冒烟：`all_ok=True`，主页抓屏 `2.06_home.png` 已读图确认中文（时钟、`12月25日 周五`、三卡标签与底部「按功能键开始录音」）清晰完整无豆腐块，短录 `REC_20261225_210142_BA14.OGG`（`30,915 B`）`ogg_check` 11 页 CRC 全过、`fileinfo`/`crc_hqx`/解码四方 `crc16=9500`、`durationMs=5440`（`ffprobe 5.44 s`）一致，冒烟期零重启（`82→82`），设置与既有 SD 文件不变；冒烟后写回原 `otadata` 恢复官方 `ota_1` `0.6.1/644`（`[83]`），蓝牙 `off`。
    - **切公开渠道后双板真实生产线上 BLE OTA（`testRealBLEOnlineFirmwareUpdate`，生产 `stable.json`／GitHub latest 双源加载＋生产公钥验签）**：
      - 2.16 官方 `0.6.1/644`（`ota_0`，`BCD-A0B6`）→ 线上 `0.6.2/645`（`ota_1`）：测试端到端 **537.632 s**（swift 用例 531.538 s）；线上下载包 SHA-256 `54aebf29…1d31` 与正式冻结包一致；`LIVE_ONLINE confirmed version=0.6.2 build=645 slot=ota_1`；串口 `diag` 最新启动记录 `[451] reset=3(SW) pmicOn=0x01 pmicOff=0x01 slot=ota_1 fw=0.6.2/645 board=2.16`（`reset=3(SW)`，OTA 软重启直达新槽）；`review` 实测 `review: ready=1 kind=sw_reset seq=451 ack=416 unread=0`（`unread=0`，不误报异常复盘）；传输期 4 次只读探针 OK；`settings`、SD 文件（`87→87` 完全一致）、用药 `planVersion=17` 各字段、coredump 均保留。随后线上版冒烟 `all_ok=True`：主页抓屏 `smoke_online_2.16/2.16_home.png` 已读图中文字体无豆腐块，短录 `REC_20261225_212029_1DBE.OGG` `crc16=20841` 四方一致（`168,724 B`，时长一致）。
      - 2.06 官方 `0.6.1/644`（`ota_1`，`BCD-343A`）→ 线上 `0.6.2/645`（`ota_0`）：测试端到端 **341.66 s**（swift 用例 333.107 s）；线上下载包 SHA-256 `65b69268…a6b9` 与正式冻结包一致；`LIVE_ONLINE confirmed version=0.6.2 build=645 slot=ota_0`；串口 `diag` 最新启动记录 `[84] reset=3(SW) pmicOn=0x04 pmicOff=0x20 slot=ota_0 fw=0.6.2/645 board=2.06`（`reset=3(SW)`，OTA 软重启直达新槽）；`settings` 与 SD 文件（`21→21` 完全一致）、coredump 均保留。随后线上版冒烟 `all_ok=True`：主页抓屏 `smoke_online_2.06/2.06_home.png` 已读图中文字体无豆腐块，短录 `REC_20261225_212737_F635.OGG` `crc16=44982` 四方一致（`30,915 B`，时长一致）。
      - **最终设备状态**：两块板均停留在正式发布的 **`0.6.2/645`**（2.16 `ota_1`、2.06 `ota_0`，`ota.state=idle`），蓝牙均为 `off`，串口会话已全部释放；卡上测试新增文件全部保留未删（见 `APP_UPDATE_RELEASE.md` v0.6.2 节清单说明）。
  - **CI、生产签名构建与发布渠道核验（全部实测通过）**：
    - 最终发布提交 `ca6d354c3a2b3e3de089bbca040ca3459d854322`（`main`）上 `firmware-build` run `51772522873`（4/4 任务 `success`）与 `firmware-host-test` run `51772522797`（`success`）通过；`apps/` 相对推送前远端 `main`（`6794e86`）**0 文件改动**，`mac-test` run `51772522782` 按固件专用发布既定批准主动取消（`conclusion=cancelled`，跳过不记为通过）。附注 tag `v0.6.2`（tag 对象 `44664e196fb18a796c16823025785e3b6ae4a41f`）指向 `ca6d354`，推送触发的 `studio-release` run `51789655041` 立即取消（`completed`/`cancelled`、`steps_total=0`，无 bot 自动建 Release）。（过程说明：首次推送 `f594a7b` 时 `firmware-build` 4/4 过但 `firmware-host-test` run `51771599909` 在 Ubuntu Linux gcc 严格 `-std=c11` 下因 `pwrw_test_esp.c` 的 `fileno` 隐式声明编译失败；补 `#ifndef _POSIX_C_SOURCE` 宏守卫后本机 clang／gcc-16／clang 三轮 clean test 48 套件 325,917 checks 全过，提交 `ca6d354` 后 CI 通过。）
    - 干净生产构建在全新目录 `firmware/build/release-0.6.2-2.16`（IDF v5.5.6）与 `release-0.6.2-2.06`（IDF v5.4.x，`env -i` 干净环境）严格串行执行，`espsecure verify_signature --version 2` 双板均 `Signature block 0 verification successful using the supplied key (RSA)`；2.06 OTA `2,035,712 B`（SHA-256 `65b6926853c3c3d130d8e5f382ccce37bc95ca98c77f510675b7f7e0bac4a6b9`），2.16 OTA `3,280,896 B`（SHA-256 `54aebf2970a8f43ba485099879323d1db4dfb4075efcdd0062c8a6031cb01d31`），两个 USB 合并包均 `12,656,640 B`（2.06 `d8b5be33691fcff53c02fac4f86bb69f6e0ec6201bbf042b2f8f8772c03fafcb`、2.16 `95cb31139a9db50f66dae9041cfac8fbca85eee7abfa7e75310f7b1cc0efe889`）；`firmware-manifest.json`（SHA-256 `560035be311dd7b8af9ec083d6e4d23e2cdaad4bae60443b49696c12ae390705`）含两条非空 `releaseNotes`，`.sig` SHA-256 `ef8e41236b7acf31449cc7f3455943b126cb05c0b35e441dfb16964d43a6d86d`，`SHA256SUMS.txt` SHA-256 `344522646eb6de39bcd5932c987c53f41e41168f485ff880a4127c689007aa19`；清单经 `validate_firmware_manifest.py` 与 CryptoKit 独立 Ed25519 验签通过。
    - draft Release（ID `497334048`，标题 `Beecord 固件 0.6.2（build 645）`）7 项资产经 API 核对 `size` 与 `digest` 全一致；用本机已登录 `ms-hub upload`（`--no-cache`、不带 `--sync`）直传 ModelScope `v0.6.2/`（`committed 7 file(s)`、失败 0、删除 0）。在 **Release 仍为 draft 且线上 `channels/stable.json` 仍为 `0.6.1`**（SHA-256 `e0242821…0cbd22` 字节比对未变）时，从 ModelScope 直连与自有 `/dl/s/studio/ms/v0.6.2/` 两侧匿名完整下载全部 7 项：逐字节等于本地、`SHA256SUMS.txt` 全 OK、清单 CLI 与 CryptoKit 验签全过、7 个 302 `Location` 全指向 ModelScope `v0.6.2/`。全部通过后才公开 Release 为 Latest（`published_at=2026-12-25T13:09:22Z`）并只切 ModelScope `channels/stable.json`／`.sig`（2 文件提交、不带 `--sync`）：切后 ModelScope 直连与 `/dl/firmware/stable.json*` **4 个公开 URL** 与 GitHub `releases/latest/download/` 的清单／签名均逐字节等于已签名清单（`560035be…0705`／`ef8e4123…d86d`），两侧 Appcast 保持 `0.5.10` 原字节（SHA-256 `6b5b1de7…e589`）未变。完整细节见 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) v0.6.2 节。
  - **PLAN §10 Phase 3 八项验收清单逐项覆盖与未注入项诚实汇总**（所有实机物理 L4 均已在 commit/push 前完成；OTA 切槽复盘与 2.06 冒烟已在上方补充段实测完成，其余未做物理注入子项及覆盖口径见下表）：

    | PLAN 项 | 实机已测覆盖（证据见本节上文对应批次） | 未做物理注入／部分覆盖的子项与原因（由何覆盖） |
    |---|---|---|
    | 1 三态与计时 | `u1`/候选快照与导出文件中 `supplyMode=usb_full(2)`、`vbusPresent=true`、健康与三态标签；`b1` 拔 USB 后全程 VBUS 位为 0、`b2` 插回 USB 后 CSV VBUS 位 1,000 ms 内翻转且 `battery_interval` 区间切换与 NVS `restored=1`；`b3` 电池上电 `bridge init: nvs=1 restored=1` 且区间跨重启恢复。 | 「拔掉 USB 1～2 s 内卡面文字变电池供电」以 `b2` 1 Hz 采样 1,000 ms 翻转与宿主/仿真计时模型覆盖（未逐帧抓拍拔线后第 1 秒卡面文字）；电池区间跨硬断电恢复经 `b3` `bridge init` 与宿主模型测试覆盖。 |
    | 2 复盘准确性 | `b3` 长按正常关机→单击上电：`kind=normal expectedOff=1 unread=0`、`recent[0]` `手动关机后上电`、无复盘卡实拍；U3/G5 `pwrw restart`（`reset=3(SW)`）：`kind=sw_reset unread=0`、`detail=0`；G6 传统开串口（`reset=11(USB)`）：`kind=usb unread=0` 列表可点、`detail=1`，`10_usb_review_detail.png` 详情页读图；守卫修复后 `sw_reset` 调试跳详情被拦并 toast（U3/B3 实拍）。 | **`loss`（带电拔电池硬断电）未在维护者设备强做物理注入**：AXP2101 长按 4.5 s 已写 `pwroff_exp`，无软件绕过下电命令，带电拔电池 JST 有接触浪涌风险；`loss` 分类真值表、事故槽对齐与滞后说明由 `test_pwrw_review`/`test_pwrw_model` 覆盖，`pwr-review-loss.png` 读图核对。OTA 切槽 `sw_reset` 复盘已实测通过：本地候选 OTA 后 `review: ready=1 kind=sw_reset seq=449 ack=416 unread=0`；线上 OTA 后 `review: ready=1 kind=sw_reset seq=451 ack=416 unread=0`（`unread=0`）。 |
    | 3 健康哨兵 | G5/G6/U3 实机多次 `i2c recoverOk` 瞬时自愈后健康卡绿色 `正常` 并列自愈次数；干净启动 `rails=0/0/0`、`i2c=0/0/0`；长稳 32.7 分钟 `drift=0 fixFail=0 resyncFail=0`、仅 `firstErr=1 recoverOk=1` 自愈 1 次。 | 固件正式版与 `BEECORD_DIAG_TEST_COMMANDS` **均无 `rail_fix_fail`/`resyncFail` 运行时注入 CLI**（测试命令仅有 coredump 擦除与启动历史清理/填充），未强行注入硬件电源轨故障：真值表由 `test_pwrw_model` 覆盖、sim `pwr-health-fail.png` 读图；另 `b3` 电池上电遇既有 PMIC I²C 间歇异常（`PMIC boot config partial: ESP_ERR_INVALID_STATE mask=0x03`）时，实机健康卡真实进入红色 **`需检查`** 并显示 `供电保护异常` 琥珀条（两张截图已读图），提供了真实硬件事件触发的 `FAIL` 视觉证据（且当时复盘仍正确判 `normal` 未误判 `loss`）。 |
    | 4 体检不静默提醒 | `med` 实机 BLE 临时时段（`ble off` 纯电池下提醒）：`status=aborted reason=med` 准时在整点自停（第 1 轮 `elapsedS=146` 熄屏 115 s；有效第 3 轮 `elapsedS=176` 熄屏 146 s），`promptCount` 递增由 `reason=med` 触发机制＋`today` 0→1、`maxSeq` 14→15 证实，`medmute=0` 直读，RAM `status=2 reason=2` 与 sidecar 一致，全程零重启；用户点「跳过」后 `rem[]` 移除语义经源码核实；`med_report_banner.png` 横幅 `因用药提醒自动结束 · 提醒已正常响铃` 读图。NVS 整片回滚 `verify_flash` 字节一致、`planVersion=17 maxSeq=14` 全还原。 | **提醒铃声的实际听感与用户现场主观评分未单独取得**（第 1 轮用户当时未看设备但插线时确认三选浮层仍在屏幕；第 3 轮用户配合完成并在浮层操作，浮层显示与自停有客观数据闭环，用户未单独反馈是否听到扬声器铃声——固件横幅文案为 `reason=med` 对应固定文案，如实区分，不代写「主观满意」）；`<20%` 低电禁启／`<15%` 低电自停的物理放电触发见项 5。 |
    | 5 体检互斥矩阵 | VBUS 拒启（`gate=vbus`，含满充 USB 下拒启）；串口 `pwr slog` 与 `pwrw_test` 运行期 `pslog_running` 互斥；运行中手动 PWR 亮屏→再熄屏继续→自然 `done/duration` 且保持熄屏 `off=1`（`b1`）；插 USB 自停 `aborted/usb`（`b2`）；实体录音键开录抢占 `aborted/rec` 且录音正常起停与 OGG 四方核验（`b4`）；提前结束 CSV 保留 `early/user_early`（`early`）与取消删除 CSV 集合不变、`can_ev+1`（`cancel`）；多组 CSV 斜率与 Python 独立 OLS 差均 <0.01（`0.00021`/`0.000257` 等）。 | **电量 `<20%`（或电量未知）拒启与运行中 `<15%` 低电自停未做物理放电至低电注入**（当前电池约 99～100%，为测试把电池放到 <20% 需数小时持续放电且影响后续测试）：由 `pwrw_test_gate_check`／`pwrw_test_abort_check` 宿主真值表与 sim `pwr-test-*` 阻断场景覆盖。 |
    | 6 导出与录音抢占 | 干净导出 8/8 `manifest=1` 与 8 文件独立校验；导出中重复 `diag exportsd` 拒 `gate=export_running`；实体录音键开录抢占 `st=7`、目录无 `manifest.json`、OGG CRC/解码/时长四方过、UI 琥珀让路横幅实拍、停录后重导成功；导出中熄屏→后台完成→保持熄屏（G4）；串口 `pwr slog` 拒导出 `gate=pslog_running`（G2）；体检与导出双向互斥（`pslog_running`/`pwrw_test_esp_is_active` 互斥口径，宿主/sim 与本批运行态验证）；节拍器×录音互斥回归（U5 及 PLAN 项 7）。 | `gate=no_sd`（拔卡）、`gate=low_space`（卡剩余 <4 MB，格式化会毁用户录音）、`gate=ota_busy`（从 `0.6.1` 发起 OTA 时发送端无 W2 命令，从 `0.6.2` 发更高版本 OTA 未排入本轮）未做破坏性或版本越界物理注入：`test_pwrw_export` 门禁真值表（含 `ota_busy`）与 sim `pwr-export-nocard` 等场景覆盖。 |
    | 7 低电保护链路与既有功能回归 | 长按 PWR 约 5 s 警告层弹起、松手取消不关机且保持亮屏（U6 实拍 `off=0`、boot 不变）；节拍器与录音双向互斥（`result=1` 拒启且 `open_calls` 零增量、开录自动停节拍器、详情页正常启动）与两段 OGG 核验（U5）；`metro` 默认参数保持；sim `flows` **207/207** 与手表 **10/10** 全过（含既有卡槽顺序更新后的汉诺塔/节拍器定位回归）；`check_font_charset.py` 614 字与贴纸 12 项 `45,048 B` 通过。 | **`<15%` 橙条/提示条与 `<10%` 自动保存停录未做物理放电至低电触发**（理由同项 5，不在用户电池上强放至 10%）：由宿主低电模型真值表与 sim 低电场景覆盖，长稳与多轮测试中低电阈值配置 `lowThresholds` 读回未变。 |
    | 8 长稳与功耗无退化 | **32 分 40 s（1,960 s）纯电池**长稳：零自发重启、coredump 不变、`runtime_logs` 零 TWDT/panic/assert；`readErrs` 增量 0、`consecErr=0`、`drift=0`、`fixFail=0`、`resyncFail=0`（仅 `recoverOk=1` 自愈）；`power`/`lvgl`/`diag_worker` HWM `2,800/8,324/4,916 B` 健康；LVGL `pauseCnt` 单调 `0→1,812` 与 `lvglPaused=1`、空闲关麦 4 关 3 开 0 失败；命令往返 `min/avg/max = 191.6/201.3/243.0 ms` 无锁车队；PSRAM 日志环 `dropped=0 isrSkip=0`；与 `0.6.1` 基线在 `VSYS−VBAT`（差 `+0.23 mV`）及 `4114～4149 mV` 同 VBAT 重叠区间斜率对照无抬升。 | 「日志环开/关 CPU 占用与空闲任务运行时间」因未编译 `GENERATE_RUN_TIME_STATS`（无 `ulRunTimeCounter`）且日志环无运行时开关而无直接 CPU% 口径，已用日志速率、HWM、延迟窄带与功耗斜率组合佐证（见上节口径说明，不伪造 CPU 百分比）。2.06 字体与短录冒烟已在最终包本地与线上 OTA 后均实测通过：线上版短录 `REC_20261225_212737_F635.OGG` `crc16=44982` 四方一致，主页抓屏读图中文字体无豆腐块（见上方补充段）。 |

### 2.40 W2 电源与诊断 Phase 2 电源贴纸卡、四个二级页、双入口导出 UI 与 sim/双主题对比（本地提交未 push，2026-12-25）

- **状态与边界**：按 [`WIDGET_W2_POWER_DIAG_PLAN.md`](WIDGET_W2_POWER_DIAG_PLAN.md) Phase 2 与 UX §4.10 实现，跟踪 issue [#35](https://github.com/scottli139/beecord/issues/35)。代码与文档已按维护者授权**本地提交（未 push）**，提交哈希见 git 历史（Phase 1 为 `c5d15dc`，均未 push）。**未发版、未刷 2.16 实机**：已发布正式 `0.6.1/644` 生产小组件仍为三卡「吃药打卡 → 节拍器 → 汉诺塔」；本地工作区在 `BEECORD_HAS_PWR_WIDGET` 下生产小组件变为四卡 **W1 吃药打卡 → 节拍器 → W2 电源状态 → 汉诺塔**，设置页在「对时状态」与「关于」之间新增「诊断与导出」行（右侧 `日志与故障数据 ›`）。
  - **目标端体检诚实边界**：体检页说明/门禁/运行/报告视图模型完整接入真实 `pwrw_test_gate_check`、`pwrw_test_badge_for` 与 `pwrw_fmt_test_min_cn`；目标端点「开始测试」先过真实门禁，通过后仅 toast `待机体检记录将在下一阶段开放` 并留在说明页（`pwr_slog` 后台测量与 CSV/sidecar 落盘属 Phase 3），**目标端不伪造测量运行或体检报告**；sim 端提供非冻结模拟推进用于交互 flows 验证。
  - **导出页接真实 Phase 1 后端**：走真实 `pwrw_export_request_start/cancel`、`pwrw_export_notify_recording_start`（后端内部钩子）、`pwrw_export_check_gate_now`、`pwrw_export_is_running`、`pwrw_export_esp_get_status`。Phase 1 的 `pwrw_export_status_t` 末尾补 `progress_pct`、`total_bytes`、`failed_file`、`fail_reason` 四个展示字段（`pwrw_export_esp.c` 汇总计算，`pwrw_bridge` 整体结构拷贝无需改接口；2.06 不编译该文件）。UI 实现取消防回跳、运行→终态一次性映射（`DONE→done`、`PARTIAL→partial`、`CANCELLED→confirm` 不报错条、`ABORTED_REC/ERROR→confirm` 加原因条/toast，绝不把未完成目录显示成成功）。
- **交付与宏/资源隔离**：
  - 新增 `ui/desktop/desk_pwr.c/.h`：电源主页、复盘详情、待机体检、诊断导出 4 个二级页的全部 LVGL 子对象在创建期一次预建（`s_lbls[208]` 等静态池），运行期只做文本/颜色/hidden 更新，不调用 `lv_obj_clean`、不建删对象；电源卡模型由真实 `pwrw_card_build` 计算，`s_card_target` 随优先级指向主页/复盘/体检，卡签名 `desk_pwr_card_sig()` 合入 `desk_widgets` 的 `s_hash`（`apply_theme` 与 `render` 两处）；`desk_widgets` 在非 mock 生产分支把 `build_power_card` 插在节拍器之后、汉诺塔之前（`s_sim_mock_tools>0` 的 mock 列表机制测试不插 W2），卡列表 `n=4` 固定后 `apply_list_layout` 提前返回，往返详情页列表滚动位置自然保持。
  - `desk_shell`：新增 `DESK_PAGE_{PWR,PWR_REVIEW,PWR_TEST,PWR_EXPORT}` 枚举（无条件枚举常量，页面指针创建、换肤、render、导航高亮代码全部 `#ifdef BEECORD_HAS_PWR_WIDGET`）；`PWR_EXPORT` 高亮按 `desk_pwr_export_from_settings()` 分流 `settings`／`widgets`，其余 3 页高亮 `widgets`；`s_pages[page]` NULL 守卫保证 2.06 不创建对应页。`desk_settings` 新增 `ROW_DIAG_EXPORT`（追加在 `ROW_AUTO_ROTATE` 之后保持既有行枚举值与 `k_debug_map` 0..6 下标不变，视觉插在 `ROW_TIME_STATUS` 与 `ROW_ABOUT` 之间）。
  - `st-power` 贴纸：`gen_widget_icons.py` 与 `check_widget_icons.py` 资产列表末尾追加 `st_power_40`（40×40），`widget_icons.c/.h` 纯追加（`+312/-0` 行，既有 11 个图标像素零改动）；`check_widget_icons.py` 通过：**12 项 RGB565A8、合计 45,048 B**，SVG 同源/尺寸/SHA-256 一致。
  - 字表与字体：`check_font_charset.py` 扫描源扩展加入 `sys/pwrw_{model,review,test,bridge_esp}.c`（卡面/列表标签/复盘视图/时长单位文案自动防漏字）；`charset.txt` 补入差集 **137 个非 ASCII 字**（含 `°`、标点与汉字），`fontcheck` 实测通过（UI 非 ASCII 字数 **469 → 611**）。新增 `ui_font_num36`（Montserrat Light 36px，符号 `0123456789 :%.-mV/in` 含空格、`%`、`.`、`mV/min`，比例字形不跑 tabularize），仅供 2.16 `desk_pwr.c` 引用。`gen.sh` 的 `conv` 改为在 `firmware/` 子 shell 内以相对路径 `tools/font_gen/vendor/...` 和 `main/ui/fonts/...` 调用 `lv_font_conv`，避免 `Opts` 注释写入本机绝对路径。全量重生成后仅 `ui_font_cjk10..18b` 10 个共享字库有字形新增 diff；`brand25/med13/med16/num56/num64` 验证字形数据零差异后从 `HEAD` 还原，保持最小 diff。
  - CMake 与 sim 隔离：`desk_pwr.c` 与 `ui_font_num36.c` 只加入 2.16 `BEECORD_PWRW_SRCS`（2.06 该列表为空，`BEECORD_HAS_PWR_WIDGET` 宏也只在 2.16 定义）。桌面 sim `FW_SRCS` 链入 `desk_pwr.c`、`ui_font_num36.c` 与 `sys/pwrw_{model,review,test,export}.c`，`SIM_SRCS` 加 `pwrw_bridge_sim.c`（同名实现生产 `pwrw_bridge_*`/`pwrw_export_*` 接口供 `desk_pwr.c` 原样链接；派生字段用真实 `pwrw_supply_classify`/`pwrw_review_classify` 计算；模拟 NVS `ack_seq`、模拟重启恢复、可配置终态的 1.5s 模拟导出推进；`get_snapshot` 内按真实 `pwrw_review_is_unread` 动态判定未读）。watch 分支源列表与 `FORM_CFLAGS` 零改动。32 个 `pwr-` 原型同名场景注册进 `sim_scene.c`（`run_ms=1200`，装配前经 `sim_scene_apply` 复位桥与 UI 状态；5 个列表卡场景注入默认用药计划使 W1 卡与原型一致），全部由真实页面与 `pwrw_*` 模型驱动。
- **宿主测试门禁（全部实跑）**：
  - 默认 `clang`：`cd firmware/test_host && make clean test` 退出码 **0**，**47 个测试程序全部通过**；`fontcheck` 通过（非 ASCII **611 字**）、`widget_icon_check` 通过（**12 项 / 45,048 B**），Ogg 正反例与 `verify_pwrw_samples.py` 交叉校验全过。
  - 真 `gcc-16`（`gcc-16`）：`make CC=/opt/homebrew/bin/gcc-16 clean test` 退出码 **0**（47 套件全过）；随后恢复默认 clang `make clean test` 退出码 **0**（含 `fontcheck` 611 字与图标检查通过）。
- **仿真 flows 与 ASan（最终代码实跑）**：
  - 桌面 sim `make flows`：**193/193 通过**（exit 0；既有 **155** 条全过＋新增 **38** 条 W2 流程）。既有生产卡场景 `--expect-widget-cards` 由 3 更新为 **4**（`wcard-med-due`、`wcard-med-done`、`widgets-med` 汉诺塔入口、`widgets-metronome` 三主题列表）；`wlist-sim-3cards` 两条 mock 机制场景仍断言 **3** 不变；`card-hanoi`/`card-metronome` 原本按动态槽位查找，`--expect-wlist-peek 48/56` 因卡高仍 126px、间距仍 8px 不变而原值通过。`hitgrid-cards` 在 4 卡下列表卡命中网格检查通过。
  - 新增 38 条 W2 `--ptr`／`--act` flows 覆盖（全部走真实触摸事件路径点击，符号 op 在触发时解析实时坐标，折线下行/按钮先 `lv_obj_scroll_to_view_recursive` 滚入视口再点）：四卡槽位（W1=0、节拍器=1、W2=2、汉诺塔=3）、第 3 卡 peek 与往返详情列表滚位保持（`w2-list-scroll-kept`）、进主页异步补采请求计数（`w2-refresh-req`）、三态/低电切换实时刷新贴纸卡 `pill`/`big`/`desc`、未读复盘卡→复盘详情→「知道了」清未读＋模拟 NVS 写计数与 `ack==seq`→模拟重启不再弹→注入新复盘再提醒、主页 **7 态 × 暖瓷/石墨双主题折叠线严格几何硬断言**（Hero/双按钮/健康卡/提示条全在折叠线上方且 `t1.y1 > body.y2` 严格无露字）、点下滑提示再点 USB 行进 USB 复盘详情、优先级 1 体检压过未读复盘卡并点进体检 running、双入口导出返回来源与导航高亮正确、脱敏开关切换、实时模拟导出到 `done` 回电源、`partial` 展示与「重新导出」回确认、取消导出防回跳、无卡/录音中禁用、体检 5/10/20 时长切换与上次报告回看闭环、「再测一次→上次报告行→回看报告」闭环、提前结束出报告、体检/复盘/导出各代表页按钮折叠线 fit 断言。
  - 手表 sim：`make -C firmware/sim BOARD=watch all -j8` 与 `make BOARD=watch flows` 均 exit 0，**10/10 通过**。
  - ASan（`make -C firmware/sim BOARD=desk clean` 后 `all SANITIZE=1 -j8`）：Python `shlex.split`＋`shell=False` 直接 exec 并传 `DYLD_LIBRARY_PATH=/opt/homebrew/lib`、`ASAN_OPTIONS=detect_leaks=0:halt_on_error=1`（macOS SIP 会剥离从 Apple 签名 `make` 继承的 `DYLD_*`，故不经 shell 继承直传子进程），全部 **193/193** 条 desk flows 子进程 rc=0、`EXPECT FAIL` **0**、AddressSanitizer 报告 **0**；另跑 32 个 `pwr-` 场景 × 暖瓷/石墨 **64/64** 张渲染 **0 ASan、0 失败**；`fx-settle-final.bmp` 与 `hanoi-won-static.bmp` 逐字节一致。随后 `clean` 并恢复正常 sim 构建，复跑 `make flows` **193/193 通过**（期间为修目标 GCC 截断告警微调 4 处缓冲/精度后又重编 sim 并复跑全量 flows exit 0）。
- **双主题 sim 截图与原型逐张对比（32 场景 × 2 主题 = 64 组全部读图）**：
  - 方法：无头 `--scene <name> --theme porcelain|graphite --frames-ms 1200 --shot ...` 渲染 64 张 BMP 并经 `sips` 转 PNG，与 `docs/images/prototype-desktop-<scene>-<theme>.png`（960×960 LANCZOS 重采样到 480×480）逐组算像素 MAE 并拼「上排暖瓷 proto|sim、下排石墨 proto|sim」对照图；全部 **32 张对照图（覆盖 64 组）均已用 ReadMediaFile 逐张读图检查**，首轮读图发现的问题修复后又对受影响页复检读图通过。对比产物在本地 gitignored `build/w2-sim-p2-compare/`。
  - 最终 MAE（0–255 全通道均值）：64 组中位 **11.17**（暖瓷中位 **10.30**、石墨中位 **11.76**），最小 **5.23**（`pwr-widgets/porcelain`），最大 **17.20**（`pwr-export-done/graphite`）；5 个小组件卡列表场景 MAE **5.23～5.56**，与 W5 同列表对比基线（中位 6.03）同级。
  - 首轮读图实际抓出并已修复的缺陷（不仅靠 MAE 数字）：① `num36` 初版字符集漏空格导致斜率显示 `-1.10□mV/min` 豆腐块（补空格后无豆腐块）；② 斜率大字与下方说明行间距过近/相碰（加 `min_height` 与 `margin_top` 后分开）；③ `pwr-widgets` 初版未注入默认用药计划与 shell 93% 电量，W1 卡显示「还没有用药计划」、页头 68%（修后与原型一致，MAE 5.23）；④ 石墨卡 `border=0` 使主页上方内容比暖瓷短 4px，导致折叠线下标题顶部几像素露出（主页尺寸补偿＋`t1.y1 > body.y2` 严格断言后双主题 7 态全净）；⑤ 复盘 `desc` 在石墨下因宽度多 2px 使逗号落行首（固定 `desc` 宽 392px 后 4 类复盘均正常两行、无行首逗号）；⑥ `export done` 拷贝指引与 `partial` 说明两行间距过挤、`export running` 两行被 `line_min_h` 强撑 26px 过高（按 CSS 行高 18 精确设置后行距干净、卡片高度贴合原型）。
  - **已确认并接受的差异（非缺陷，如实记录）**：
    1. 禁用按钮按 UX §G 采用实色 `card2`＋`text2` 字（像素实测石墨底 `(49,48,49)`、文字抗锯齿主峰 `(189,186,198)` 对应 `text2`），不用原型 PNG 残留 `opacity:.42` 的半透明琥珀底；
    2. 主页「待机体检」禁用条件遵循 PLAN §5 锁定规则（未充电 `pct<20%` **或 `pct_known=false`** 或录音中禁用）：原型 `pwr-unknown` PNG 的 mock `lowTestBlock` 漏了 `pct_known=false` 禁用而画成琥珀可用，实现按已拍板 PLAN 禁用并以 `w2-home-test-dis` 断言；`pwr-unknown` 进入体检说明页后另有 G6 门禁阻断；
    3. `pwr-usb-full` 原型 mock 把模式切为 USB 满充但忘了改 mock `durationText`（Hero 副行仍写 `已接 USB 2 小时 15 分`），实现按真实区间计时语义显示 `已接 USB 12 分钟`（与该场景设定的 720s USB 区间一致）；卡 `desc` 充电时长走共享纯函数 `pwrw_fmt_supply_dur_cn` 输出 `USB 充电 12 分 · 4.14 V`（原型 mock 文案为 `12 分钟`），由 Phase 0 宿主测试锁定不改；
    4. `export done` 运行日志覆盖行显示真实规则文案 `本次启动完整保留（无截断）`（`dropped_bytes==0`）而非原型写死的 `本次启动 00:12:00 起（无截断）`，文案长度差异使下方拷贝指引换行位置不同（两组 `done` MAE 偏高主因）；斜率大字用 `num36`（36px Montserrat Light）替代原型 28px 斜率字；
    5. 其余为共享外壳/字体固有差异：`cjk` 字体 `line_height` 与 CSS `line-height` 差已按 `min_height` 补偿后仍有字形抗锯齿与基线差、卡边框 1px 主题差（暖瓷 1／石墨 0）、`pwr-home-scrolled` 滚到底后首行露出位置因下方内容总高几像素差异略有不同（所有文字完整、无横向截断、按钮全部在折叠线上方）。
- **双板目标构建与核量（严格串行，各自独立子 shell 环境）**：
  - 2.16（项目 `activate_idf_880a203.sh` 环境，`build/release-0.6.1-2.16`）：首次构建暴露 GCC `-Werror=format-truncation` **4 处**（clang 未报：`dh[20]` 日期缓冲、`hero_sub`/`health line2` 文案拼接、`vals[2]` 时长拼接），通过增大栈缓冲（`dh[32]`、`line[128]`）与加显式精度 `%.20s` 修复，不截断真实短文案；修复后 `idf.py -B build/release-0.6.1-2.16 build` 退出码 **0**（`-Wall -Werror` 通过并生成 RSA 签名包）。unsigned `.bin` **3,276,800 B**（`0x320000`），含签名 `.bin` **`0x321000` = 3,280,896 B**（比 Phase 1 签名包 `0x2f1000` 多 `0x30000` = 196,608 B），4MB 应用槽余量 **`0xdf000` = 913,408 B（22% 空闲）**。`nm` 核对：`pwrw_` 前缀符号 **56**、`desk_pwr` **9**、`wicon_st_power_40` **1**、`ui_font_num36` **1**。`idf.py size`：`Total image size` **3,236,248 B**、`Flash Code` **1,305,802 B**、DIRAM **198,138 B**（57.98%，余 **143,622 B**）。
  - 2.06（`~/esp/esp-idf/export.sh` 环境，`build/release-0.6.1-2.06`）：严格在 2.16 完成后构建，`idf.py build` 退出码 **0**。`nm` 精确核对 **`pwrw_`、`desk_pwr`、`wicon_st_power_40`、`ui_font_num36`、`metronome` 计数全为 0**（2.06 不含 W2 业务/UI/贴纸/`num36` 代码，也不改任何业务/UI C 文件，唯一二进制差异来自共享 `ui_font_cjk*` 补字）。10 个共享 `cjk*` 字库的 `glyph_bitmap` 字节合计 **473,548 → 602,384 B（净增 +128,836 B 点阵数据，另有字形描述符与 cmap 少量增长）**；2.06 unsigned `.bin`（64KB 对齐 padded）**1,900,544 → 2,031,616 B（+131,072 B／+128 KiB）**，含签名 `.bin` **1,904,640 → 2,035,712 B**（`0x1f1000`），4MB 槽余量 **`0x20f000`（2,154,496 B，51% 空闲）**；`idf.py size` 非对齐 `Total image size` **1,988,828 B**、`Flash Data` **856,052 B**、`Flash Code` **1,075,030 B**、DIRAM **154,475 B**（45.2%，余 **187,285 B**）。
  - 配置与隔离扫描：三处 `sdkconfig` SHA-256（根 `f7b904fd3bf90310fad0ef8d98a174378cf4cc11798f3aeefe504b314d03804c`、2.16 `312c6e9888779e8e95b2db467dde3d589cf2edd1fc4c1cbef3616bc19c008fd4`、2.06 `7a37c3426436024796c3cc78268cc0cff15e9486101a2caaf1b4660e1f349447`）构建前后完全不变；两份 `dependencies.*.lock` `git diff` 为空；`beecord` 与外层仓 `git diff --check` 均通过；`beecord` 全部 `git diff` 新增 `+` 行与新增未跟踪文件按既定禁词子串清单（含易误伤的英文连续子串）与私有仓绝对路径/仓名扫描 **0 命中**（新写代码与文案亦避开含相同连续字母的常见英文词）。
- **未完成项（如实列出，不冒充完成）**：
  - **2.06 开机字体显示与短录冒烟未做**：PLAN Phase 2 要求补做 2.06 开机字体显示与短录冒烟，但当前 USB 仅连接 2.16（`ls /dev/cu.usbmodem*` 仅见 `/dev/cu.usbmodem11101`），**2.06 未接 USB**。2.06 已完成目标构建、镜像尺寸与 `nm` 零符号隔离验证；实机开机字体显示（共享 `cjk*` 补字后既有界面无豆腐块/错位）与短录冒烟**待 2.06 接入 USB 后补跑**。
  - 2.16 Phase 2 实机验证与 Phase 3 范围未做：未把 W2 候选固件刷到 2.16 实机（2.16 保持原正式 `0.6.1/644` 未动；TF 卡仍保留 Phase 1 §2.39 已报告的测试副产物，本轮未写卡未擦 NVS）；`pwr_slog` 待机体检测量落盘后端与 CSV/sidecar 真实斜率、跨重启 USB 区间恢复物理拔插、2.16 实机四卡与 L4 中断/功耗矩阵均留待 Phase 3／后续授权实机验证；本轮无 push、无 CI 运行、无发版动作。

### 2.39 W2 电源与诊断 Phase 1 后台桥、PSRAM 日志环与全量导出（串口灰度通过，未进生产，2026-12-25）

- **状态与范围边界**：按 [`WIDGET_W2_POWER_DIAG_PLAN.md`](WIDGET_W2_POWER_DIAG_PLAN.md) Phase 1 实现后台快照桥、PSRAM 日志环、全量诊断导出 TF 卡后端与串口灰度入口，**未改生产小组件页、UI 布局、贴纸图标与字表**（生产小组件仍为三卡「吃药打卡 → 节拍器 → 汉诺塔」）。代码与记录已按维护者授权**本地提交（未 push）**（跟踪 issue [#35](https://github.com/scottli139/beecord/issues/35)，提交哈希见 git 历史）。
  - 宏隔离：`BEECORD_HAS_PWR_WIDGET=1` 只加在 `main/CMakeLists.txt` 的 2.16 板型分支，2.16 才编译 `pwrw_*` 源文件（含 Phase 0 纯逻辑文件 `pwrw_{model,review,test,export}.c` 与新增 `pwrw_log_ring.c`、`pwrw_log_ring_esp.c`、`pwrw_bridge_esp.c`、`pwrw_export_esp.c`）并注册 `pwrw` 命令；2.06 分支源列表与宏均不变，共享文件中对 `pwrw_*` 符号、`pwrw_log_ring_esp` 钩子、`pwrw_bridge_tick_1hz`、导出抢占/门禁钩子的引用全部包在 `#ifdef BEECORD_HAS_PWR_WIDGET` 内。
- **交付内容与接口（实际落地）**：
  - `power_axp.{h,c}`：新增 `power_axp_status_snapshot_t` 与 `power_axp_get_status_snapshot`（短临界区拷贝，不触发 I²C/SD；含 1Hz 基础 `vbat_mv/raw_pct/ui_pct/smoothed_pct/charging/vbus_present/sample_ok` 与龄期、`read_ok/read_errs/consec_sample_errs`、`low_pct/vlow/low_track`、轨守护 `drift/fixOk/fixFail`、ADC 修复计数、I²C 三计数与 30s 完整 `diag_power_sample_t` 缓存＋`diagAgeMs/diagSeq`）；`power_axp_request_diag_sample_refresh`（原子置标志＋任务通知唤醒电源任务；缓存龄期 `<10s` **直接忽略**不重复读 I²C，`>=10s` 立即补采；当拍周期采样已刷新缓存则消费请求）。`power_axp_pslog_start_ex(name, duration_s, suppress_med)`（原 `start` 委托 `start_ex(..., true)`，`suppress_med=false` 时不读不写用药抑制标志；启动文本 `med_suppress=1(RAM)` 原样保留），写路径增加 `fprintf/fflush/fsync/ferror` 错误即停（`STOP_IO_ERROR`），`fclose` 与状态恢复完成后才清 `s_pslog_running`；无 `printf` getter `power_axp_pslog_running/lines_written/generation/stop_reason/get_name`。上述缓存与补采代码全部 `#ifdef BEECORD_HAS_PWR_WIDGET` 隔离，2.06 的 1Hz 采样/ADC 修复/诊断落盘路径与原版逐语句一致。
  - 纯逻辑：`sys/pwrw_log_ring.{h,c}`（固定容量环形字节核心，恒等式 `next_seq == used + dropped_bytes`，支持 `len>=cap` 回绕、冻结区间分块拷贝与并发覆盖缺口计数守恒、IDF 风格行首 uptime 解析）；`pwrw_model` 增 `pwrw_format_boot_time_label`（同日「今天 HH:MM」/前日「昨天 HH:MM」/其他「MM-DD HH:MM」/无效「启动 #seq」，自带纯整数 civil 日历换算）与 `pwrw_supply_kv_encode/decode`（20B：`PI` magic＋ver1＋flags＋累计秒＋起点 epoch＋保留字节＋CRC16-CCITT-FALSE）；`pwrw_export` 增 `pwrw_export_gate_check/pwrw_export_gate_name` 与 `PWRW_EXPORT_MIN_FREE_BYTES`（4MB）。全部进 `test_host`。
  - ESP 日志环：`sys/pwrw_log_ring_esp.{h,c}`（64KB `MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT` 一次分配、失败仅降级不影响启动；在 `diag_esp_init` 最前面调 `pwrw_log_ring_esp_init_early` 安装 `esp_log_set_vprintf` 包装钩子并保存旧指针；先 `va_copy` 后调原 `vprintf` 保证串口输出零变化；`xPortInterruptedFromISRContext()` 判 ISR 只原子加 `isrSkip` 计数；`vsnprintf` 到 192B 栈行缓冲、截断处保证换行；`portENTER_CRITICAL` 内只做纯环字节拷贝；导出前冻结 `[begin_seq, end_seq)` 并按 4KB 短锁分块拷出，遇并发覆盖缺口输出 `# [ring-gap ...]` 标记行）。说明：PLAN §7.3 提到的 Kconfig 配置项首版未新增，用编译宏 `BEECORD_LOG_RING_SIZE`（默认 `65536`，设为 0 关闭）控制，避免扩大配置面。
  - 短锁快照与只读小 getter：`diag_esp` 增 `diag_esp_expected_poweroff_consumed`（在 `record_boot` 消费 `pwroff_exp` 时保存）、`diag_esp_copy_boot_history`（锁内仅拷最近 N 条最旧在前）、`diag_esp_copy_power_slot`／`diag_esp_copy_all_power_slots`（单次短锁拷全部 5 槽）与 `diag_esp_get_store_stats`，全部持 `diag_lock` 内只 `memcpy` 立即解锁；`med_service` 增 `med_service_diag_copy_snapshot`（`svc_lock` 内纯内存拷贝 `plan/meta/rem/events`，不碰 NVS）；另增只读小 getter `buzz_cmds_storage_formatting`、`screen_pwr_copy_lvgl_lp_trace`、`lpm_service_get_diag`、`buzz_audio_copy_mic_events`、`buzz_recorder_pipe_counters`、`metronome_app_is_running_atomic`（读原子镜像不取互斥锁）。
  - `pwrw_bridge_esp.{c,h}`：挂在 `power_poll_task` 尾部 1Hz 执行；发布结构名定为 `pwrw_bridge_snapshot_t`（`EXT_RAM_BSS_ATTR` PSRAM 静态暂存＋短临界区整体拷入 `s_pub`），含电源缓存、三态 `supply_mode`、区间时长/恢复标志、健康档、`review_in/review_res/has_unread_review`、最近 4 条启动摘要（`time_label`/`type_label`）、业务忙标志、`export` 状态与日志环快照。NVS `bee_diag` 仅用两个小键：`pwr_rev_ack`（u32，「知道了」确认水位）与 `pwr_ival`（20B 区间 blob，仅 VBUS 沿变化且距上次写 ≥60s 才写，写失败限频 60s 重试）；全部 NVS 写都在内部 SRAM 栈的 `power_poll_task` 上下文执行。复盘与最近列表只在历史 `next_seq` 变化（或开机前 60s 内每 5s 兜底重试）时刷新，避免每秒重复持锁拷贝；`pwrw_bridge_request_ack_review` 在短临界区立即清已发布 RAM 未读标志，再由电源任务后台写 NVS（写失败不影响本次 RAM 清除）。
  - `pwrw_export_esp.{c,h}` 与常驻 `diag_worker`：一次性创建常驻休眠任务（`xTaskCreateWithCaps` 栈 8192B 强制 `MALLOC_CAP_INTERNAL`、prio 1、队列长度 1，平时 `xQueueReceive(portMAX_DELAY)` 零 CPU 等待），投递用原子状态 CAS（仅 IDLE/终态可迁入 `QUEUED`）＋非阻塞 `xQueueSend(..., 0)`；取消只置原子 `s_cancel_req`（排队项由 worker 出队即收尾释放槽位，不留陈旧队列 token）；`stalled`（>60s 无进展）在 `get_status` 动态计算只提示、绝不 `vTaskDelete` 强杀写卡任务。写卡与格式化全在锁外、单任务 96KB PSRAM 临时块内完成（任务结束 `free`），所有数据文件先流式算 CRC32、`fflush+fsync+fclose` 后重开 `rb` 全量回读核对字节数与 CRC32 一致才计 `ok=true`；单文件失败记 `error_code` 继续后续文件，全部走完后才写 `manifest.json`（先在内存生成成功再 `fopen`，若 `manifest.json` 自身写/回读失败则删除本次新建的坏 manifest 并置 `ERROR`，绝不冒充完成）；取消或录音抢占不写 `manifest.json`、不删已写部分文件。导出全程不触发新 I²C 电源采样（读后台缓存并附龄期），不复制 `.OGG` 音频内容（只列根目录文件名/大小/是否目录/同名 `.json` sidecar 有无，≤512 条）。
  - **core dump 导出修正为纯 ELF 切片**（同步更正 PLAN §7.2）：实测核实 IDF flash ELF 分区起始为 24B `core_dump_header_t`（首 u32 `tot_len`、次 u32 `ver`），尾部含对齐 padding 与 CRC32；直接照搬旧 `console_cmd.c` 从偏移 0 裸读会把头部与尾部校验写进文件（首 4 字节是 `tot_len` 而非 `0x7FELF`）。后端按 `ver & 0xFFFF` 映射头长/校验长，切 `[hdr_size, tot_len - cksum_size)` 并先过 `esp_core_dump_image_check()`、预读核对 `\x7FELF` 后写出；空白分区首 u32 `0xFFFFFFFF/0` 判为正常 `absent`，有数据但 CRC 错/读失败标 `coreDump.status="error"`（计入 `partial`）而不写损坏 ELF。旧 `diag coredump base64` 行为未改。
  - 业务互斥接线（均 `#ifdef BEECORD_HAS_PWR_WIDGET`）：`buzz_recorder_start` 入口调用 `pwrw_export_notify_recording_start`（开录路径绝不等待导出退出）；`buzz_cmds.c` 的 OTA `fw_business_idle` 在导出排队/运行中返回 false，本地格式化 `handle_local_format` 在导出进行中按 busy 拒绝并提示 `DEVICE_NOTICE_BUSY`。
  - 串口灰度入口（2.16 专属）：`diag pwrw [ack]`、`pwrw [status|ack|refresh]`、`diag exportsd [redact|full|cancel]`（默认脱敏，走同一 `pwrw_export_request_start` 后台接口）、`diag exportread <DIAG_dir> <file>`（复用 `pwrw_export_is_allowed_bundle_file` 严格白名单拒绝路径穿越与非白名单文件，导出运行中拒读，base64 分块格式同 `get`）。
- **宿主门禁（macOS，全部实跑）**：
  - 默认 `clang`：`cd firmware/test_host && make clean test` 退出码 **0**，**47 个测试程序全部 0 failed**（Phase 0 的 46 个＋新增 `test_pwrw_log_ring`）；`fontcheck` 通过（UI 非 ASCII **469 字**不变）、`widget_icon_check` 通过（**11 项 / 40,248 B** 不变），Ogg 正反例对拍与 `verify_pwrw_samples.py` 交叉校验全过。
  - 相关套件断言数：`test_pwrw_log_ring` **60,096 checks, 0 failed**（固定种子随机块回绕不变式与逐字节内容核对、冻结区间并发覆盖 `copied+missing` 守恒、NUL/0 容量降级、行首时间戳正反例）；`test_pwrw_model` **140／0**（增时间标签跨午夜边界与小缓冲、KV 往返与 CRC/长度拒绝）；`test_pwrw_export` **102／0**（增门禁优先级与阈值边界）；`test_med_service` **300／0**（增快照拷贝字段一致性）；`test_pwrw_review` **136／0**。
  - 真 `gcc-16`（`gcc-16`）：`make CC=/opt/homebrew/bin/gcc-16 clean test` 退出码 **0**，**47 套件全过、`-Wall -Wextra -Werror` 零警告**；随后已恢复默认 clang `clean test`（及复跑 `make test`）通过。
  - ASan＋UBSan：`clang -fsanitize=address,undefined -O1 -g` 单独编译运行 `test_pwrw_log_ring`、`test_pwrw_model`、`test_pwrw_export`、`test_pwrw_review`、`test_med_service` 共 5 个程序全部通过，**0 ASan／UBSan 报告**。
- **双板目标构建门禁（严格串行、各自独立子 shell 环境）**：
  - 2.16（IDF v5.5.6，`build/release-0.6.1-2.16`）增量 `idf.py -B build/release-0.6.1-2.16 build` 退出码 **0**，生成 RSA 签名应用包（`BEECORD_OTA` 签名链路与正式版一致），unsigned `.bin` **3,080,192 B**，含签名扇区 `.bin` **`0x2f1000` = 3,084,288 B**（4MB 槽余量 `0x10f000`／26%，比正式 `0.6.1` 签名包多约 61KB padded）；`nm` 核对 `pwrw_` 符号 **48 个**；本次新增/修改的 C 文件 **0 编译告警**（构建日志中仅有原有的 `lpm_service` 非 PM 编译分支静态变量、LVGL 头与 `desk_widgets` 既有告警）。
  - 2.06（IDF v5.4.4，`build/release-0.6.1-2.06`）同法构建退出码 **0**，unsigned `.bin` **1,900,544 B**、含签名 `.bin` **`0x1d1000` = 1,904,640 B**（与正式 `0.6.1` 签名包尺寸完全相同），`nm` 核对 **`pwrw_` 符号计数 = 0、`metronome` 符号计数 = 0**。
  - 配置与仓库洁净：`firmware/sdkconfig`（SHA `f7b904fd…04c`）、2.16 构建目录 `sdkconfig`（`312c6e98…8fd4`）、2.06 构建目录 `sdkconfig`（`7a37c342…9447`）构建前后 SHA-256 完全不变；`dependencies.esp32_s3_touch_amoled_{2_06,2_16}.lock` `git diff` 为空；`git diff --check` 干净；全部新增 `+` 行与未跟踪新文件按禁词子串清单扫描 **0 命中**、无私有路径引用。
- **2.16 实机串口灰度与恢复原固件（实测全过）**：
  - **安全备份与刷写路径**：只写 `factory`（`0x10000`，大小 `0x400000`）与擦 `otadata`（`0xC10000`，`0x2000`）启动测试槽，不碰 `ota_0/ota_1`、不擦 NVS、不格式化 TF 卡（偏移先从设备实读分区表 `0x8000` 二进制解析核对，非盲写）。写前用 esptool 实读备份 `factory`（4MB，SHA-256 `dd78685f…329` 与历史实读备份逐字节一致）、`otadata`、`nvs`、`coredump`、分区表到 `firmware/build/pwrw-l4-2.16/backup/` 并记录哈希。测试脚本用 Python `try…finally` 兜底恢复原 `factory` 与 `otadata`（`write_flash`＋`verify_flash` 后 `hard_reset`）。
  - **过程诚实记录**：第 1 轮跑测时测试脚本对 `pwrw refresh` 只等 1.8s，而当时补采实现是「延迟到冷却结束再采」（需等缓存满 10s），脚本提前断言失败退出；`finally` 立即把设备完整恢复到正式 `ota_0`（恢复检查 `all_ok=true`）。随后对照 PLAN §4.2「`<10s` 直接忽略」的字面口径把补采简化为冷却忽略制并重建，第 2 轮全部通过。此外第 2 轮脚本对两个「预期无 `manifest.json`」目录做负向拉取时未提前遇到结束标记即停，各空等 60s 串口超时（固件本身返回 `bundle file not found` 正常，与设备行为无关），导致录音抢占测试的那段录音被多录了约 60s 才由脚本 `rec stop`——录音完整正常落盘，所有功能结论不受影响。
  - **测试期电源与桥状态快照**（USB 在位、电量 100% 未充电，测试镜像 `slot=factory fw=0.6.1/644`）：`vbus=1(vld=1)`、`supply mode=usb_full(2)`、`vbusPresent=1`、`health=0 (ok)`、`readErrs=0`、`consecErr=0`、轨守护/ADC 修复/I²C 计数全 0；`review ready=1 kind=usb seq=398 ack=0 unread=0 expectedOff=0 coredump=1 label=今天 11:35`（USB 主机侧复位按设计 `kind=usb` 不亮琥珀卡）；`recent[0..3]` 时间标签与类型标签正确；`logRing en=1 cap=65536 used≈6035 dropped=0 isrSkip=0`；`biz` 标志与实际录音/BLE/导出状态一致。
  - **逐项灰度用例结果**：
    1. 异步补采与冷却：缓存龄期约 3s（<10s 冷却）时 `pwrw refresh` 后 `diagSeq` 保持 `1` 不变（确认冷却忽略）；龄期超过 11.5s 后请求，1.5s 内 `diagSeq 1→2` 且 `diagAgeMs` 降到 `1032ms`（冷却外立即唤醒执行）。
    2. 复盘确认：`diag pwrw ack` 后 `seq=398 ack=398 unread=0`，后台写 NVS 无失败日志。
    3. `pslog` 兼容、参数化恢复与导出互斥：`pwr slog grey_p1 10` 输出原样 `slog started file=/sdcard/PL_grey_p1.CSV period=1s duration=10 s med_suppress=1(RAM)`；记录中 `diag exportsd` 返回 `gate=pslog_running` 被拒；期间 `medmute=1`、提前 `pwr slog stop` 后恢复 `medmute=0` 且 `diag pwrw` 显示 `pslog=0`、已写行数 >0、`stop=2`（`REQUESTED`）。
    4. 导入门禁与幂等：干净导出运行中立即第二次 `diag exportsd` 返回 `gate=export_running`；录音中 `diag exportsd` 返回 `gate=rec_busy`；白名单负向测试 `diag exportread ../evil manifest.json` 与 `diag exportread DIAG_nonexistent REC_test.OGG` 均被 `Usage` 拒绝且不输出数据。
    5. **干净全量导出 #1**（目录 `DIAG_20261225_113538`，默认 `redact=1`）：固件端 `duration_ms` = **`1333 ms`**，状态 `st=3 (done)`，UI 口径 **`8/8`**、数据口径 `7/7`、`manifest_written=1`、`stalled=0`；`diag_worker` 任务结束时栈高水位余量 **`5064 B`**（任务内 `system_snapshot.json` 自报 `5192 B`，8KB 栈峰值仅用约 3KB，远高于 1.5KB 建议线）。8 个文件（含 `manifest.json`）经串口 `diag exportread` 逐字节拉回 Mac 后独立 Python 校验：全部 `.json`/`.jsonl` 经 `json.loads` 通过；7 个数据文件实际大小与 `zlib.crc32` 与 `manifest.files[]` 逐一相等；`filesExpected/filesSucceeded/countScope/optionalFiles/coreDump/warnings` 自洽；药品共 2 项 `name`/`dose` 全为 `"<redacted>"` 且 `planVersion=17`；`powerWindow` 数与 `powerSample` 分槽计数精确相等；`boot_history` 最新行 `slot="factory"`；`runtime_logs.txt` 同时含启动早期日志 `PSRAM log ring enabled` 和测试中途触发的 `ESP_LOGI`（`"power history flushed"`，该次 `diag flush` 串口原始输出亦完整一致，证明包装钩子转发无损），`droppedBytesTotal=0`。文件大小：`boot_history.jsonl` 7,526 B、`power_windows.jsonl` 14,196 B、`runtime_logs.txt` 6,376 B、`system_snapshot.json` 4,111 B、`module_counters.json` 4,314 B、`medical_events.json` 3,000 B、`core_dump.elf` 23,752 B、`manifest.json` 1,770 B。
    6. **主动取消导出**：启动后立即 `cancel` → 终态 `st=6 (cancelled)`（导出耗时约 0.3s 内收尾），对应目录 `DIAG_20261225_113542` 在卡上**无 `manifest.json`**（受限拉取返回文件不存在）。
    7. **录音优先抢占**：导出启动后立即 `rec start ogg` → 录音立即进入 `state=1`（正常起录未等待导出退出），导出在 **`255 ms`** 内转为 `st=7 (aborted_rec)` 且目录 `DIAG_20261225_113643` **无 `manifest.json`**；录音期间 `diag exportsd` 被 `gate=rec_busy` 拒绝；随后 `rec stop` 正常保存并回 `state=0`。
    8. **并发 NVS 写＋补采＋导出压测**：干净导出运行期间循环并发执行 `diag flush`（NVS 电源窗口落盘＋日志输出）与 `pwrw refresh`（多次全部成功、无 `diag` 锁超时），压测导出目录 `DIAG_20261225_113752` 在 **`1350 ms`** 内完成 `8/8` 全成功，拉回后独立校验同样全过；测试前后 `diag` 历史 `nextSeq` **`399→399` 完全不变（全程零非预期重启）**，`runtime_logs.txt` 无 `Guru Meditation`、无 `Cache disabled but cached memory region accessed`、无 TWDT 重启迹象，`droppedBytesTotal=0`。
  - **`core_dump.elf` 二进制与 gdb 符号/结构解析实测**：导出的是 flash 中原有的真实历史转储（`task=orient` 栈溢出，`image_check` CRC 正确），导出文件 **`23,752 B`**（精确等于 `23780 - 24头 - 4尾CRC`），文件头 `\x7FELF`、`coreDump.status="present"`、`coreDump.task="orient"`、`pc` 字段值 `1077434737`（即 `0x40385971`），`panicReason` 文本完整，`crashAppElfSha256="6c0f9bbba"` 与 `runningAppElfSha256="90c0623bb"` 正确分离并自动产出「崩溃 ELF 与当前运行 ELF sha256 不同」的 `warnings` 提示。Mac 离线验证：
    - `xtensa-esp32s3-elf-readelf`：解析为 `ELF32`、`Type: CORE`、`Machine: Tensilica Xtensa`，共 **28 个程序头（26 个 `PT_LOAD` + 2 个 `PT_NOTE`）**，notes 完整含 12 个 `NT_PRSTATUS`、`ESP_CORE_DUMP_INFO`（内含 ASCII `6c0f9bbba`）、`ESP_EXTRA_INFO` 与 `ESP_PANIC_DETAILS`。
    - IDF 官方 `ESPCoreDumpElfFile` Python 解析器：直接打开成功，`load_segments` 计数 **26**、`note_segments` 计数 **2**（与 `readelf` 程序头结构一致）。
    - `xtensa-esp32s3-elf-gdb 17.1`：`core-file` 加载成功识别为 `elf32-xtensa-le`，列出 **13 个线程**并各自给出合理 PC（异常线程 1 为 `0x40385974`，其余任务落在 ROM/应用代码段），`sp=0x3fcd1a10` 与 PC 寄存器可读，`x/12wx 0x3fcd1a10` 能读回真实 Xtensa 窗口调用栈帧数据（含合法栈指针与高位返回地址）。
    - **如实边界说明**：产生这份旧转储的 `6c0f9bbba` 历史应用构建 ELF 已不在本机现有 `build/` 目录中（按全目录内容与文件名检索未找到），故 gdb 中函数符号显示 `??` 而非 C 源码函数名——**导出 core ELF 本身的段、线程 note、寄存器与栈内存完整性已证实无误**，PLAN 所要求的「匹配 `crashAppElfSha256` 的同版本 ELF 源码行级回溯」需待拿到对应旧 ELF 或在 Phase 2/3 用带受控崩溃注入的测试构建产生新匹配转储后补验（本次保持 `BEECORD_DIAG_TEST_COMMANDS=OFF` 发布配置不变，未做崩溃注入）。另注 `manifest.coreDump.pc` 取自 `summary.exc_pc`（原始异常 PC `0x40385971`），与 gdb 帧显示 `pc` 相差 3 为 Xtensa 异常返回地址低位调整惯例，非数据错误。
  - **恢复后核验（全部通过，`restore.all_ok=true`）**：回写预读 `factory` 与 `otadata` 均 `write_flash rc=0`、`verify_flash rc=0` 并 `hard_reset`；串口复核最新启动 `slot=ota_0 fw=0.6.1/644 board=2.16`（`reset=11(USB)` 为刷写/串口工具预期复位），`med status` `planVersion=17`、`storeEpoch=1` 不变，`reclvl` `state=0` 未在录音，`ble` 状态 `off`（`on-demand`、未连接）不变，`diag coredump` 仍为 `size=23780`（原历史转储分毫未动）；刷前 26 个根目录既有文件全部存在且大小逐一相同（`preexisting_files_missing_or_changed={}`）；关闭串口后 `lsof /dev/cu.usbmodem11101` 无占用，无残留 `esptool`/`run_grey` 后台进程。
  - **TF 卡测试副产物（刻意未删、未动任何既有文件，可在电脑读卡器或 Studio 中按需清理）**：
    - 完整有效导出包目录 **2 个**：`/sdcard/DIAG_20261225_113538/`、`/sdcard/DIAG_20261225_113752/`（均有 `manifest.json` 和 8 个文件）。
    - 中止/取消未完成目录 **2 个**（均无 `manifest.json`，按设计不自动清理）：`/sdcard/DIAG_20261225_113542/`、`/sdcard/DIAG_20261225_113643/`。
    - 短测电源曲线 CSV：`/sdcard/PL_grey_p1.CSV`（**175 B**）。
    - 录音抢占测试产生的录音与 sidecar：`/sdcard/REC_20261225_113643_8F20.OGG`（**358,906 B**，约 62s 环境录音）与 `REC_20261225_113643_8F20.json`（**202 B**）。
  - **证据位置（gitignored，本地持久保留）**：`firmware/build/pwrw-l4-2.16/` 下 `grey_report.json`、`grey_run.log`、`pre_state.txt`、`post_restore_state.txt`、`post_restore_radio_power.txt`、`backup/`（5 份分区原始备份＋`SHA256SUMS.txt`）、`test_p1.bin/test_p1.elf` 及 SHA 记录、`pulled/export1/` 与 `pulled/export_d/`（两次全量拉回文件）、`gdb_core_check.txt`、`esp_coredump_loader_check.txt`、`run_grey.py`、`validate_bundle.py`；双板构建日志 `firmware/build/pwrw-p1-build-{2.16,2.06}.log`。
- **未执行（留待后续 Phase 或需物理配合项）**：`pwrw_test` 待机体检后台状态机与 CSV 收尾分析（属 Phase 3）；Phase 2 的 W2 UI、`st-power` 贴纸、字表补字（已定位 55 个未收录 CJK 并写入 PLAN Phase 2）、sim 同名场景与 `--ptr` flows；同 `crashAppElfSha256` 匹配 ELF 的源码行级 gdb 回溯；纯电池区间跨重启恢复的实机拔插 USB 物理验证（纯逻辑恢复与 KV CRC 已由宿主测试覆盖，Phase 2 实机联调时插拔 USB 一并验证）；OTA 跨版本升级验证（Phase 1 验证用 USB factory 槽灰度，未发版不推 OTA）；远端 CI（未 push 未触发）；Swift/Xcode 测试（`apps/` 零改动，按纯固件变更范围未跑）。

### 2.38 W2 电源与诊断 Phase 0 纯逻辑与宿主测试（跟踪 issue #35，未进生产，2026-12-25）

- **范围与边界**：按 [`WIDGET_W2_POWER_DIAG_PLAN.md`](WIDGET_W2_POWER_DIAG_PLAN.md) Phase 0 实现四个硬件无关纯逻辑模块 `main/sys/pwrw_{model,review,test,export}.{c,h}`（仅 C 标准库，零 `esp_*` 头、零 `malloc`、输出写入调用方定长缓冲）与对应宿主测试 `test_pwrw_{review,model,test,export}.c`，新增 `test_host/verify_pwrw_samples.py` 交叉验证脚本并接入 `test_host/Makefile`。**新源文件未加入 `firmware/main/CMakeLists.txt` 显式源列表**，生产固件与仿真器 UI 零改动、零行为变化；代码与本记录已由维护者授权本地提交（未 push）。
- **新增断言规模**：`test_pwrw_review` **136 checks／0 failed**，`test_pwrw_model` **117／0**，`test_pwrw_test` **117／0**，`test_pwrw_export` **88／0**，合计 **458 checks**；`verify_pwrw_samples.py` 另用 Python 独立断言验证：① 两份样本 JSON 经 `json.loads` 解析与字段值正确；② C 输出 CRC32 向量与 Python `zlib.crc32` 逐字节一致（含已知标准向量 `123456789` → `0xCBF43926`）；③ 用独立「分组求均值」路径实现的 Python 分段固定效应 OLS 对同一批 CSV 整数输入复核，与 C 在线矩量法输出的斜率误差 **<1e-9**，有效熄屏秒数与占比完全一致。
- **覆盖要点**：三态供电（含 USB 满充停充与暂缓未充电、空载 ADC 值不显示、充电时 VBAT 无效降级 `--`）；五槽卡 7 级优先级（体检中 > 未读复盘 > 未知 > 低电 > 充电 > USB 已接 > 电池）与原型精确文案、`pill` ≤7 字节；复盘真值表（`SW` 软件重启与 `USB` 复位不亮琥珀卡、三类真提醒亮卡）、`<3600mV` 归 `lowvolt`、`[3600,3700)` 偏低提示梯度、事故槽与本次上电时间差 `86400s` 边界及 RTC 无效/时间倒挂降级、已读 `seq` 回绕去重；供电区间计时沿归零、跨重启同类型恢复与 uptime 回绕；健康四档（普通瞬时错误未达连续 3 次不误报、漂移/ADC 修复归已自愈、修复失败/重同步失败归需检查）。体检 G1～G6 门禁与优先级、低电 `pct<20%` 禁测与测中 `<15%` 自停边界、提醒 `prompt_count` 变化检测、CSV `st1/st2/reg34` 十六进制解析与截断/超范围/超长行容错、无舍入整数序列（`-30 mV/min`）恢复真值误差 `<1e-9`、亮屏/VBUS/`err` 剔除与独立短子段丢弃计数、区间积分时长归属（有效熄屏＋亮屏＋其他严格守恒）；sidecar 与 manifest 缓冲不足安全返回、文件名白名单与路径穿越拒绝、药名剂量脱敏、CRC32 回读语义对应的计数口径、`runningAppElfSha256` 与 `crashAppElfSha256` 分离及差异 warning。
- **宿主门禁（macOS）**：
  - 默认 clang：`cd firmware/test_host && make clean test` 退出码 **0**，全部 **46 个测试程序 0 failed**（原 42＋新 4），`libopus` 链接执行（`test_pipe.ogg` 6 页校验通过），`fontcheck` 通过（UI 非 ASCII **469 字**未变，证明零 UI 字符串改动）、`widget_icon_check` 通过（**11 项 / 40,248 B** 未变），Ogg 正反例对拍与 Python 交叉校验全过。
  - 真 `gcc-16`（Homebrew `gcc-16`，非 macOS `gcc` clang 别名）：`make CC=/opt/homebrew/bin/gcc-16 clean test` 退出码 **0**，**46 套件全部 0 failed、`-Wall -Wextra -Werror` 零警告**。随后已 `make clean test` 恢复默认 clang 构建。
  - 额外内存安全验证：4 个新增测试程序用 `clang -std=c11 -fsanitize=address,undefined` 单独编译运行全过，**0 ASan／UBSan 报告**（覆盖超长行、极小缓冲与空指针防御分支）。
- **双板目标构建门禁（严格串行、各自独立环境）**：2.16 用 `. beecord/build/hardware-probe-2.16/toolchains/idf-tools/activate_idf_880a203.sh` 在既有 `firmware/build/release-0.6.1-2.16` 目录执行增量 `idf.py -B <dir> build`（rc=0）；2.06 用 `. ~/esp/esp-idf/export.sh` 在既有 `firmware/build/release-0.6.1-2.06` 目录增量构建（rc=0）。两板 **`beecord-amoled-*.elf` 构建前后 SHA-256 完全一致**（2.16 `1260ba60e9244d5fa5aa6fd3a9dba3f02750f13fa51b0fc829da93f1c51dc934`，2.06 `fe729da5cb496f0c47e1692a89e4236f0a1c59d073346ab019afca2788957c68`），`nm` 两 ELF 的 `pwrw_` 符号计数均为 **0**；签名 `.bin` 因构建末尾 `espsecure.py` 重签随机盐重新生成，已核对签名前 `unsigned.bin` 与签名 `.bin` 载荷前缀逐字节一致（差异仅追加的签名扇区）。`firmware/sdkconfig` SHA-256 与 `dependencies.lock` 均未变化。
- **未执行（不在 Phase 0 范围）**：`apps/`、Swift 包与 BuzzLink 协议零改动故未跑 SwiftPM／Xcode 套件；`sim` 同名场景／flows 属 Phase 2、实机 L4 属 Phase 3 未执行；未 push 故远端 CI 未触发。

### 2.37 固件 0.6.1（2.16 机械风节拍器 W5）实现、L4 实机与发布验收（2026-12-25）

- **发布结论**：`0.6.1 / build 644` 双板固件专用更新已正式公开发布（tag `v0.6.1` 指向 `85a762a`，功能提交 `9d79008`），GitHub Release 已公开为 Latest（精确 7 项固件资产），ModelScope `v0.6.1/` 与生产 `channels/stable.json`／`.sig` 已上线且 4 个公开 URL 逐字节一致；Beecord Studio 保持 `0.5.10 / build 18`，Appcast 未改。切渠道前双板本地候选 BLE OTA 与切渠道后**双板真实生产线上 BLE OTA** 全部通过，既有录音／SD 文件、设置与用药计划跨升级保留。完整发布记录见 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) 与 [`RELEASE_MIRRORS.md`](RELEASE_MIRRORS.md)。
- **用户主观复核（已完成）**：2026-12-25 用户在正式 `0.6.1` 上完成节拍器实机主观复核，反馈「**主观验证满意**」；节拍器实听音色与音量听感、摆杆律动主观手感等主观体验项按用户确认关闭（上段列出的未逐项自动化物理注入口径保留为测试边界说明，不冒充自动化断言）。
- **范围与隔离边界**：W5 机械风节拍器仅 2.16；2.06 仅同步版本号 `0.6.1 / build 644` 重建，最终 2.06 生产 ELF 中 `metronome` 符号 `nm` 计数为 **0**（2.16 为 `63`），无节拍器代码、UI 或设置项。Beecord Studio 保持 `0.5.10 / build 18`，Appcast、BuzzLink 协议版本与帧格式均不变，`apps/` 相对推送前 `origin/main`（`2f7e6fe`）零改动。编号沿用 `W5`（不占 W2/W3），生产小组件顺序为「吃药打卡 → 节拍器 → 汉诺塔」3 卡纵向滚动（页头 `3 项`，第 3 卡露出下沿提示可滚动），W2/W3 不进生产。
- **本地门禁汇总（均已实跑通过）**：
  - 宿主测试 `make -C firmware/test_host test`：macOS `clang` 与 `gcc-16`（`clean test`）均全绿。新增 `test_metronome_model` **203,755 checks, 0 failed**（BPM 40/208 边界及按钮 disabled、`-10/-1/+1/+10` 步进、铃档 pending 在下一未排拍边界生效并同步偏移拍序号使敲铃与视觉 `beatIndex=0` 同拍切换、无铃保留拍号但全部普通哒、音量 `中→高→低→中` 循环映射 `60/85/35` 等）；`test_metronome_service` **213 checks, 0 failed**（`test_screen_off_start_block`、`test_nvs_coalesce_and_reboot_load`、`test_store_failure_keeps_ram_and_retries`、`test_recording_hard_mutex`、`test_global_beep_switch_independent_5b`、`test_interrupt_reasons_no_resume_and_vol`、`test_audio_error_retry_and_stale_generation`、`test_live_meter_and_bell_pattern`）。全量宿主回归（含 `test_e2e` `553 checks, 0 failed`、`ogg_check` 正例 19/6 页与反例坏页拒绝、`fontcheck` 469 字、贴纸图标检查）全部通过。
  - 本机仿真 `firmware/sim`：桌面 `make flows` **155/155** 场景 `expectations PASS`（exit 0），手表 `make BOARD=watch flows` **10/10** 场景 `expectations PASS`（exit 0），提交前复跑结果一致。ASan 构建（`SANITIZE=1`）下通过 Python 直 exec（`shell=False` 避免 `/bin/sh` SIP 剥离 `DYLD_LIBRARY_PATH`，`DYLD_LIBRARY_PATH=/opt/homebrew/lib`、`ASAN_OPTIONS=detect_leaks=0`）运行 155 条 flows：**155/155 PASS、0 条 AddressSanitizer 报告**；随后 `make clean all` 恢复普通 sim 并复跑 155 PASS。新增 `act 102`（直接调用 `metronome_app_start` 绕过 UI 点击守卫）与 `metro-start-blocked-screen-off.bmp` 场景断言熄屏直启返回阻断、保持 `stopped`、`opened 0`、`reason screen`、`hold off`。
  - 视觉对比：sim 与 HTML 原型同场景三主题（暖瓷／石墨／经典）对比图渲染至本地 `build/metro-compare/` 并读图检查，像素 MAE 中位 `6.03`、最大 `11.65`（字形抗锯齿与圆角边缘差异为主，无布局错位/截断）。
  - SwiftPM 与工具链：`apps/mac/Packages/BuzzLink` 下 `swift test` **Executed 411 tests, with 12 tests skipped and 0 failures**（日志 `build/swift-test-061.log`）。`tools/check_product_copy.py` 通过，`test_product_copy.py` 12/12 OK，`test_validate_firmware_manifest.py`（7 项）与 `test_validate_appcast.py`（17 项，3 项环境跳过）共 24 项 OK。
  - 开源隔离与文档检查：所有新增 `+` 行、新文件与提交信息按开源隔离禁词清单全部规则（含品牌子串与中文专有字样）严格扫描 **0 命中**；改动 Markdown 相对链接（剥查询串与锚点）399 条检查 0 失效；`git diff --check` 干净。
- **生产签名构建与 7 项资产（最终冻结二进制）**：
  - 双板在全新独立目录 `firmware/build/release-0.6.1-2.16`（ESP-IDF v5.5.6）与 `firmware/build/release-0.6.1-2.06`（ESP-IDF v5.4.4）**严格串行**干净构建，`BEECORD_OTA=ON` 生产 RSA-3072 密钥签名；`CMakeCache.txt` 确认双板 `BEECORD_OTA=ON`、`BEECORD_UI_INJECT=OFF`、`BEECORD_DIAG_TEST_COMMANDS=OFF`，2.16 `sdkconfig` `# CONFIG_PM_ENABLE is not set`（`CONFIG_FREERTOS_HZ=100`）。`espsecure verify_signature --version 2 --keyfile firmware-public.pem` 两个 OTA 包均输出 `Signature block 0 is valid (RSA)` 与 `Signature block 0 verification successful`。
  - 双板 `sdkconfig` SHA-256 与既有基线完全一致（2.16 `312c6e98…8fd4`、2.06 `7a37c342…9447`），双板 `dependencies.*.lock` 与各级 `sdkconfig.defaults` 哈希构建前后不变、`git diff` 为空。
  - OTA 应用包：2.06 `beecord-0.6.1-esp32-s3-touch-amoled-2.06.bin` **`1,904,640 B`**（`0x1d1000`，槽余量 `0x22f000`／55%），SHA-256 `5a16740d24d0af6d394c732ca2c83ce58c2900b6cafe20b29013d5ec5cf02505`；2.16 `beecord-0.6.1-esp32-s3-touch-amoled-2.16.bin` **`3,018,752 B`**（`0x2e1000`，槽余量 `0x11f000`／28%），SHA-256 `e167a7e543e5516721316f39012181c887f0e16925e0cd41d0718d01cd04ce30`。
  - USB 合并镜像：按各构建目录 `flasher_args.json` 四段（bootloader／分区表／签名应用／初始 otadata）填 `0xFF` 组包，大小均 `12,656,640 B`，断言 `0x10000` 处应用段与 OTA 包逐字节一致（该配方此前已对官方 `0.5.12` 双板 `-merged.bin` 验证逐字节复现一致）。SHA-256：2.06 merged `d6bc003ee63f88bed2f78696f817d7ec26ecc061ce294c174b0146fd384eaa3b`、2.16 merged `72aa9d4064c6aa36f99d81429f311bd144107ffc7043c4c4173dbf9309a75416`。
  - 生产清单：`firmware-manifest.json`（`version=0.6.1`、`build=644`、`minimumAppBuild=5`、每板自有 `/dl/s/studio/ms/v0.6.1/`、ModelScope、GitHub 三地址顺序）SHA-256 `e024282135fa1421fa07c2a7653761899b537fcbf84ab054a372c1b78d0cbd22`，`.sig` SHA-256 `b7c3d373ceef1316a7da36dd56553428a752049117d74d29cc1819eaafe4a519`；`validate_firmware_manifest.py` 通过，CryptoKit `Curve25519.Signing.PublicKey.isValidSignature` 独立验签为 `true`，`manifest-public-key.txt` 与生产公钥逐字节一致。`SHA256SUMS.txt`（SHA-256 `22bada688ada016f6d670e11f22edb2315e37cd3b670f8117f66dbae24c8cfd4`）6/6 `OK`；上传目录 `build/release-v0.6.1-upload/` 仅含 7 项发布文件（不含本地公钥 txt）。
- **L4 实机自动验收（2.16 `/dev/cu.usbmodem11201`，脚本与原始报告 `build/verify-metronome-20261224/run_l4.py` / `l4_report.json`）**：
  - **被测二进制对应关系（如实说明）**：L4 跑的是同一份最终源码在 `build/metro-ota-2.16` 目录编译出的 `0.6.1/644` 包（经串口写入 `ota_1` 直启，未走 BLE OTA），SHA-256 `3eda8ca7…293fe6`；最终干净发布构建在 `build/release-0.6.1-2.16` 目录，两者大小完全相同（`3,018,752 B`），逐字节差异源于二进制内嵌构建目录名字符串各 28 处（`metro-ota-2.16` vs `release-0.6.1-2.16`）及构建元数据——已用 `find -newer` 核实 L4 构建后无任何非生成固件源码改动。最终发布包本身另经下方「本地候选 BLE OTA」与「生产线上 BLE OTA」在实机写入并做启停／互斥／NVS 冒烟验证。
  - **结果总览**：23 项自动检查中 **22 项直接 PASS**；唯一未直接 PASS 的第 11 项是宿主频谱脚本附加绝对 RMS 阈值假阳性（`nb_click_frames=0` 窄带判据本身为 0 串音），经固件真实合成公式标定的幅度无关窄带判据离线复核**严格 PASS**（详见下），原 FAIL 记录保留未删改。
  - **参数、预热与打断矩阵（全部 PASS 且不自动恢复）**：BPM 范围 `min=40 max=208`，6 拍档 `bar=6/accent=1`，无铃档 `accent=0/bar=6`；预热与全程 `create_calls` 单例（总 `create_calls=1`，200 次启停与定速长稳 `create_delta` 均为 0）；5B 独立发声：提示音总开关关闭时仍可启停发声、运行中来回切总开关不中断、静音提示音不抢占（`start/muted_beep/toggle_on/toggle_off` 全为 1）；实际发声的系统提示音抢占成功且收敛不叠音、不自动恢复（`state=0, reason=7 (BEEP_PREEMPT), later=0`）；换肤覆盖层打断即停 `reason=4 (OVERLAY)` 切回原主题不恢复（`graphite=0/4 back=0`）；离开详情页立即停（`leave=0`）再进页不恢复（`reenter=0`）；手动／调试熄屏即停并完成关闭确认（`off=0/5`），唤醒留在本页不自动恢复（`wake=0/5`）；参数页离页与停止合并写一次 NVS，写失败保留 RAM 脏标记重试不弹 toast（由宿主 service 测试与 NVS 回读覆盖）。
  - **熄屏态 `metro start` 硬阻断（问题 A，PASS）**：熄屏态串口 `metro start` 返回 `blk_res=3`（`METRONOME_START_BLOCKED_SCREEN`），扬声器 `open_calls` 增量 **0**，停止原因 `reason=5`（`SCREEN_OFF`），唤醒后仍 `0/5`（不启动、不恢复）；服务入口 `start_block_reason` 拦截且 `esp_cbs_stop_check` 在每次 PCM 写入前复查 `screen_pwr_is_off()`，不触发 `stream_start`、不写 NVS。参数停止原因规则允许 `SCREEN_OFF` 覆盖已停止态 `NONE/USER` 但不覆盖 `RECORDING`（由 model 单测覆盖）。
  - **录音硬互斥与两段 OGG 完整性／串音（硬互斥与文件指标全 PASS）**：两段均先在节拍器运行中发起录音（`metro_was_running_before_rec=True`），开录即停（`reason=2`）且录音全程停止、录音中 25/25 次 `metro start` 全拒（`result=1`）、录音期扬声器 `open_calls` 增量 **0**、停录后绝不自动恢复。UI 详情页与列表卡描述内联阻断显示实测通过（`rec_busy=1, metro_state=0`，共 7 张截图 BMP 均 `691,254 B` 并校验解码通过）。两段 OGG：
    - 串口 `rec start`（`REC_20261224_233707_875C.OGG`）：`77,830 B`、688 帧、`dur_ms=13760`、`read_errs=0`、`encode_errs=0`，`ogg_check.py` 23 页 CRC 全过，ffmpeg 解码 `13.754s`，与记录时长差 **`0.0065s`**。
    - UI `rec toggle`（`REC_20261224_233728_A11A.OGG`）：`76,962 B`、681 帧、`dur_ms=13620`、`read_errs=0`、`encode_errs=0`，`ogg_check.py` 23 页 CRC 全过，ffmpeg 解码 `13.614s`，时长差 **`0.0065s`**。
    - 零串音频谱复核：宿主原脚本除窄带比值外还要求 `max_rms < max(120, median_rms*10)`；`serial_rec_start` 段 `median_rms=9.73`（极静底噪）使阈值取到下限 `120`，段内一次环境宽带瞬态 `max_rms=995.74 / max_peak=2478` 触发该附属阈值 FAIL，但该段窄带指标 `nb_click_frames=0`、`max_nb_ratio=1.621` 本就无节拍特征（正向对照检测器在自测脉冲上得 `max_nb_ratio=160.0`、`nb_click_frames=9`，检测器灵敏有效）。按 `metronome_seq.c` 真实 tick／bell 合成式标定幅度无关窄带功率占比 `max_f Goertzel(frame,f)/sum(frame²)`：单 tick 在任意相位下 320 样本窗下界为 **`53.14`**、单 bell 为 **`141.93`**，与播放音量无关；取阈值 `nb_ratio > 10`（较单拍下界留 >5× 余量）离线重算两段 PCM（分别跳过起始 1.5s／3.5s 避开启停瞬态）：两段 `frames_nb_gt10=0`、`frames_nb_gt20=0`，`max_nb_ratio` 分别 **`1.621`** 与 **`0.828`**（比单拍最低峰值低 33 倍以上），严格判定**零节拍串音**（证据 `ogg-spectral-v2.json`，原 `l4_report.json` 原样保留）。
  - **启停压力、切页泄漏与定速拍准（全 PASS）**：
    - 200 次启停用 `89.8s` 墙钟：`create_delta=0`、`open_calls` 增量 200、`open_fail` 与 `play_err` 增量 0，内部 RAM 空闲 `96,580 → 96,656 B`（无泄漏），`min_hwm_bytes=1292`，结束 `state=0` 且屏幕保持亮屏。
    - 25 次运行中切页离开：`state=0, hold=0` 即停并释放保亮，内部 RAM 空闲 `96,592 B`（对比基线 `96,656 B` 无持续下降）。
    - 连续流背压定速／拍准／保亮（每会话 `open_calls` 仅 +1、`create` 增量 0、零 open/play 错误、全程保亮）：
      - 120 BPM 4 拍（65s，13 采样）：OLS 速率 **`15986.96 Hz`**，最大拍游标残差 **`0.48` 拍**；
      - 137 BPM 4 拍（65s，13 采样）：OLS **`16002.93 Hz`**，残差 **`0.4413` 拍**；
      - 40 BPM 2 拍（35s，7 采样）：OLS **`15992.63 Hz`**，残差 **`0.4867` 拍**；
      - 208 BPM 6 拍（35s，7 采样）：OLS **`16005.63 Hz`**，残差 **`0.4667` 拍**。
  - **10 分钟长稳（PASS）**：`137 BPM` 连续运行墙钟 `600.8s`，40 次轮询全部 `running` 且屏幕常亮，`OLS 采样速率 15998.238 Hz`（偏差约 `-1.76 Hz`），写入样本 `9,603,680`、排拍 `1371` 拍，会话 `open_calls` 仅 +1（40 次轮询间最大增量跨度 `0`）、`create` 增量 `0`、开流与播放错误增量 `0`，最大拍残差 `0.5091` 拍（半拍内量化界），最小栈水位 `1292 B`，停止后 `state=0`。
  - **系统健康（PASS）**：开测与收尾 `diag nextSeq` 均为 **`373 → 373`**（零意外重启），全程 `total_twdt=0`（含 7 次 `ui snapusb` 窗口与非截图窗口 `non_snap_twdt=0`），会话串口日志 `ESP-ROM` 计数 `0`、`Guru Meditation` 计数 `0`；收尾 `metro status` 为 `state=0/hold=0/screen_off=0/audio_err=0`、`open_fail=0`、`play_err=0`，全局 `beep=on` 已恢复原设置，`screen_off` 保持原 `30s`。
- **L4 期间实机暴露并已修复关闭的三个固件缺陷（根因与修复证据）**：
  1. **问题 A（熄屏态 `metro start` 会开扬声器）**：初版仅做亮屏 hold 而未在熄屏态拦截启动入口。修复为 service 增加 `start_block_reason` 钩子（`screen_pwr_is_off()` → `SCREEN_OFF`）并在入口返回 `METRONOME_START_BLOCKED_SCREEN(3)`、模型设置停止原因 `SCREEN_OFF`（`stop_reason` 映射值 5）且不写 NVS，同时在 `esp_cbs_stop_check` 每次 PCM 写前复查熄屏状态；L4 第 08 项实测 `blk_res=3 open_delta=0 reason=5 after_wake=0/5` 通过。
  2. **`beep_play_get_diag()` 在 `s_spk_mux` 上 `portMAX_DELAY` 等锁造成互斥锁车队全卡死**：初版连续流跑起来后 `console_repl`（`metro start` 后立即打印状态）与 `lpm_service` 后台轮询（`power` 任务）都在 `beep_play_get_diag()` 里无限等 `s_spk_mux`，导致 REPL 无回显、`PWR_DIAG` 周期日志停打，外观像整机死机。用 OpenOCD/JTAG 在卡死现场抓栈确认 `console_repl` 栈顶阻塞在 `beep_play_get_diag` 等 `s_spk_mux`（现场保存在 `build/jtag-deadlock/`）。修复：扬声器统计计数全部改为 `atomic_uint`，`beep_play_get_diag()` **完全不取任何锁**（`atomic_load_explicit(..., memory_order_relaxed)` 加句柄非空快照）；流内去掉逐片临时 `printf`，仅在单次 `i2s_channel_write` 耗时 `>=200ms` 打告警与流会话结束打一行汇总日志。修复后 L4 全程 200 次启停、四档定速与 10 分钟长稳再无 REPL/power 卡死、零 TWDT。另为实机换肤验证新增纯 ASCII 调试命令 `ui theme 1|2`（走异步消息泵切主题、不写 NVS，仅调试路径）。
  3. **2.16 `lvgl_worker` 零 tick 自旋饿死 `IDLE0`**：2.16 `CONFIG_FREERTOS_HZ=100` 下 `pdMS_TO_TICKS(1)` 截断为 `0` tick，`esp_lv_adapter` 0.6.4 `lvgl_worker` 在 `lv_timer_handler()` 返回 `<10ms` 时用 `task_min_delay_ms=1` 换算出 `0` tick 调 `ulTaskNotifyTake(pdTRUE, 0)`（不阻塞），连续标签布局／绘制时 `lvgl` 在 CPU0 自旋饿死 `IDLE0`（到熄屏 LVGL 暂停才缓解）。修复：在 `boards/esp32_s3_touch_amoled_2_16/board/display.c` 初始化时把 `task_min_delay_ms` 钳到至少 1 个 RTOS tick（`(1000 + configTICK_RATE_HZ - 1) / configTICK_RATE_HZ`）。2.06 使用 `esp_lvgl_port` 不受影响未改。修复后 L4 全程 `total_twdt=0`、`nextSeq` 不变。

- **切公开渠道前本地候选 BLE OTA（`testRealBLEFirmwareUpdate`，生产 RSA 签名包＋生产 Ed25519 本地双板清单，每次仅目标板开广播）**：
  - **2.06（已完成，PASS）**：官方 `0.5.11/642`（`ota_0`）→ 候选 `0.6.1/644`（`ota_1`），测试 `passed (314.707 seconds)`、0 失败；`confirm()` 首启健康通过、`fwBuild=644`、`activeSlot=ota_1`、`state=idle`。串口核对升级记录 `[64] reset=3(SW) slot=ota_1 fw=0.6.1/644 board=2.06`（无 panic／WDT），`settings` 逐项不变（`rec_quality=0, mic_gain=33.0 dB, beep=on, brightness=100, screen_off=10s`），SD 卡 **11 个文件名称与字节数完全一致**（`ls` 逐字节比对一致）。验证后已将官方 `0.5.11/642` 备份写回 `ota_0` 并写回 `otadata` 恢复到官方前版（`[67] slot=ota_0 fw=0.5.11/642`）、关闭蓝牙，供后续线上 OTA 从真实前版升级。

  - **2.16（已完成，PASS）**：官方 `0.5.12/643`（`ota_1`）→ 候选 `0.6.1/644`（`ota_0`），测试 `passed (490.681 seconds)`、0 失败；`confirm()` 通过、`fwBuild=644`、`activeSlot=ota_0`、`state=idle`。`diag` 新增 OTA 记录 `[379] reset=3(SW) slot=ota_0 fw=0.6.1/644 board=2.16`（无 panic／WDT），`settings`（含 `screen_off=30s`）逐字一致，SD **24 个文件名称与大小完全一致**（`ls` 逐字相等），用药 `med status` 全字段一致（`planVersion=17, storeEpoch=1, maxSeq=14, ackedSeq=12, oldestSeq=7, dropped=2` 等）。在该 OTA 升上来的**最终正式二进制**上做冒烟（弥补 L4 目录路径字符串导致的二进制哈希差异）：`metro page` 进详情页后 `metro start` 持续运行 5s 正常（`state=1, hold=1`，5s 后 `bells=2 clicks=10 written=81920`，`open_calls=1`、`open_fail=0`、`play_err=0`）；运行中 `rec start ogg` 开录后节拍器立即停为 `state=0, reason=2 (RECORDING)`，`rec_busy=1`，录音中 `metro start` 返回 `result=1`（拒绝启动）且 `open_calls` 保持 `1` 零增长，停录后保持 `state=0` 不自动恢复；非默认参数 `bpm=137, bar=6` 经停止合并写 NVS 后跨两次重启读回保持（恢复默认 `120/4` 再重启读回亦正确）。测后写回预读 `otadata`（`seq=8` → `ota_1`）恢复官方 `0.5.12/643`（`ota_1`）供线上 OTA，蓝牙关闭。
- **CI、零空窗发布与渠道切换核验（均已实测通过）**：
  - CI：两个提交 `9d79008`（功能＋测试＋文档）与 `85a762a`（版本 `0.6.1/644`＋CHANGELOG＋发布说明）一次推送到 `main`，远端 `main` 经 API 核对为 `85a762afcedb9a8d160dc452fd9e0f2638815eef`。`firmware-build` run `51623718404`（4 个任务含双板普通与 signed A/B 全 `success`）与 `firmware-host-test` run `51623718532` 均在 `85a762a` 上 `completed success`；`apps/` 零改动，`mac-test` run `51623718401` 按既定批准主动取消（`completed / cancelled`，**跳过，不记为通过**）。tag `v0.6.1`（附注 tag 对象 `2b70b305…`，指向 `85a762a`）推送触发的 `studio-release` run `51625346331` 在 `waiting` 阶段即取消（`conclusion=cancelled`，job `steps=[]`），未生成 App／DMG／Appcast／草稿 Release。
  - 零空窗顺序：先建 draft Release `v0.6.1`（ID `496357418`）上传精确 7 项固件资产（API 按 release ID 核对 `size`／`sha256 digest` 7/7 一致）→ 用本机已登录 `zhongmou` 的 `ms-hub upload`（`--no-cache`、不带 `--sync`）直传 ModelScope `v0.6.1/`（`Committed 7, Failed 0, Deleted 0`）→ 在 Release 仍为 draft、线上 `stable.json` 仍为 `0.5.12`（逐字节比对备份确认）时，从 ModelScope 直连与 `/dl/s/studio/ms/v0.6.1/` **匿名完整下载全部 7 项**，两侧均逐字节等于本地、`shasum -a 256 -c` 全 OK、`validate_firmware_manifest.py` 通过、CryptoKit `isValidSignature=true`，且 `/dl/` 7 个 URL 302 `Location` 全部指向 ModelScope `v0.6.1/` → 公开为 Latest（`releases/latest` 核对 tag `v0.6.1`、非 draft／非 prerelease、7 资产；`releases/latest/download/firmware-manifest.json` 与 `.sig` 下载逐字节一致）→ 切换 ModelScope `channels/stable.json`／`.sig`（`Committed 2, Deleted 0`）后 ModelScope 直连与 `/dl/firmware/stable.json`／`.sig` **4 个公开 URL 均逐字节等于已签名清单**（注意 `/dl/` 不支持附加 `?cb=` 查询参数，带查询参数会返回 400，须用干净 URL 核验），两侧 `appcast.xml` 保持 `0.5.10` 原字节（SHA-256 `6b5b1de7…e589`）不变。
- **真实生产线上 BLE OTA（`testRealBLEOnlineFirmwareUpdate`，切公开渠道后实测）**：
  - **2.16（已完成，PASS）**：起点官方 `0.5.12/643`（`ota_1`，`BCD-A0B6`），测试期间另一板 2.06 确认 `ble off`。测试结果 `passed (482.008 seconds)`、0 失败：日志 `LIVE_ONLINE device=BCD-A0B6 board=esp32_s3_touch_amoled_2_16 from=643 to=644`、`LIVE_ONLINE package verified sha256=e167a7e543e5516721316f39012181c887f0e16925e0cd41d0718d01cd04ce30`（与本地正式 OTA 包 SHA-256 完全一致）、`LIVE_ONLINE transfer and device signature verification complete`、`LIVE_ONLINE confirmed version=0.6.1 build=644 slot=ota_0`。串口复核最新启动记录 `[388] reset=3(SW) slot=ota_0 fw=0.6.1/644 board=2.16`（无 panic／WDT），`settings` 与升级前逐字一致、SD 26 个文件（含测前冒烟新增的 1 组录音＋元数据）名称与大小完全一致、用药 `planVersion=17` 等字段全不变，`metro status` 默认 `bpm=120 bar=4` 正常读取，蓝牙已关闭。
  - **2.06（已完成，PASS）**：起点官方 `0.5.11/642`（`ota_0`，`BCD-343A`），测试期间 2.16 已完成线上 OTA 并确认 `ble off`（无广播干扰）。测试结果 `passed (312.120 seconds)`、0 失败：日志 `LIVE_ONLINE device=BCD-343A board=esp32_s3_touch_amoled_2_06 from=642 to=644`、`LIVE_ONLINE package verified sha256=5a16740d24d0af6d394c732ca2c83ce58c2900b6cafe20b29013d5ec5cf02505`（与本地正式 2.06 OTA 包 SHA-256 完全一致）、`LIVE_ONLINE transfer and device signature verification complete`、`LIVE_ONLINE confirmed version=0.6.1 build=644 slot=ota_1`。串口复核启动记录 `[70] reset=3(SW) slot=ota_1 fw=0.6.1/644 board=2.06`（无 panic／WDT），`settings` 与升级前逐字一致（含 `screen_off=10s`），原有 **11 个 SD 文件名称与大小全部保留**。线上升级后在正式 `0.6.1` 上做 6s 冒烟录音：生成 `REC_20261225_004928_7778.OGG`（`fileinfo` `size=35534 crc16=40808 durationMs=6260`），`get` 拉回字节数一致，`tools/ogg_check.py` **12 页 CRC 全部通过**，`ffprobe` 解码时长 **`6.260000s`**（与 `durationMs` 完全一致）；`ui snapusb` 主页抓屏 BMP `618,518 B`（`build/verify-ota-061/206_online_home.png`）读图核对 `桌面` 时钟、日期、`存储`／`待同步`／`最近录音` 卡片与底部提示中文无缺字、布局正常（字库重建后 2.06 显示正常）。
  - **双板最终停留状态**：两板均停留在正式发布的 **`0.6.1/644`**（2.16 在 `ota_0`、2.06 在 `ota_1`），`ota.state=idle`，节拍器参数默认 `120 BPM / 4 拍`、未在运行，两板蓝牙均 `off`，串口会话已释放。
- **微雪项目页（已重新提交审核，待官方审核，非已公开）**：先将仍在待审的 `0.5.12` 通过真实浏览器「撤回审核 → 撤回并编辑」撤回（`pending=0`、`draft=1`），上传新封面（`cover_id=ce1b9de8-3246-4eef-a2f4-6b67d92b0e95`：深色实物三机渲染，手表红波形精确透视与 2.16 首页录音中主视觉）并更新面向用户正文（含「机械风节拍器（仅 2.16）」产品小节与动图／实机图，无内部代号与发版流水账，版本段为 `0.6.1（build 644）`、Studio 保持 `0.5.10`）。用 `publish_waveshare.py save-draft --submit-review` 上传双板 `0.6.1` 合并镜像并强校验通过后提审：自动检查 `checking` 通过后状态 `pending`、`status_counts` `pending=1 / draft=0`。真实浏览器截图读图核实：「我的项目」`待审核 1` 且卡片封面为新封面（`account-after-submit.png`），预览页顶部 `项目预览 · 待审核`、右侧默认固件 `Beecord 0.6.1（ESP32-S3-Touch-AMOLED-2.06）`（`preview-cover-pending.png`）；公开页 `https://hub.waveshare.net/projects/WS-YV59FHSD` 仍展示 `0.5.11（build 642）`、不含 `0.6.1（build 644）`。远端 README 经 GitHub API 核实已含中英文节拍器产品描述与 `docs/images/metronome-demo-sim.gif`（GIF 文件远端大小 `85,203 B`）。

### 2.36 固件 0.5.12（2.16 自动方向与自动旋转开关）发布与双阶段 BLE OTA 验收（2026-12-24）

- **范围与发布结论**：`0.5.12 / build 643` 固件专用更新已正式公开发布（tag `v0.5.12` 附注标签指向提交 `d9cc7d3709315f8003607e35b479bb0ad2c64b67`，前置功能提交 `aae60b07f50eac1037cc91f9a94beb2e9021b95d`），Beecord Studio 保持 `0.5.10 / build 18`、Appcast 未改、BuzzLink 帧格式不变。GitHub `v0.5.12` 已为 Latest（精确 7 项固件资产），ModelScope `v0.5.12/` 与生产 `channels/stable.json`/`.sig` 已上线；4 个公开 `stable.json*` URL、ModelScope 直连／`/dl/` 双侧 7 项资产及 GitHub `latest/download` 清单均核对与本地签名包一致。完整发布命令、哈希和执行记录见 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) v0.5.12 记录与 [`RELEASE_MIRRORS.md`](RELEASE_MIRRORS.md)。
- **本地与 CI 门禁汇总**：宿主 `test_host` 在 clang 与 `gcc-16` 均 0 失败通过（`fontcheck` 457 字通过），sim `desk`／`watch` flows 通过，本地 SwiftPM `swift test` **411 项通过／12 项环境跳过／0 失败**，清单工具 7/7 与 appcast 工具 17 项通过（3 项跳过）。CI `firmware-build` run `51526265379` 在 `d9cc7d3` 通过；`firmware-host-test` run `51525488754` 在代码逻辑相同的前置提交 `aae60b0` 通过（`d9cc7d3` 仅改 `fw_version.h` 未命中 paths 过滤）。`mac-test` 按用户明确批准跳过：run `51526265299` attempt 1 为 runner 排队 15 分钟超时取消（`steps=[]`），attempt 2 主动取消，最终 `cancelled`（**跳过，不记为通过**）。tag 触发的 `studio-release` run `51531099039` 已取消（`cancelled`、`steps=[]`），未产生 App 资产或 Appcast 改动。
- **生产签名与包核验**：双板全新独立目录串行构建，`BEECORD_OTA=ON` 生产 RSA-3072 签名，`espsecure verify_signature --version 2` 双板 `Signature block 0` 公钥验签通过；`BEECORD_UI_INJECT=OFF`、`BEECORD_DIAG_TEST_COMMANDS=OFF`、`CONFIG_PM_ENABLE` 关闭；`sdkconfig` 与依赖锁哈希不变。合并镜像配方先对官方 `0.5.11` 逐字节复现一致，再用作 `0.5.12` 组包（大小均 `12,656,640 B`、应用段等于 OTA 包）。清单经 `validate_firmware_manifest.py` 与 CryptoKit 独立 Ed25519 验签通过，`SHA256SUMS.txt` 全 OK。
- **本地候选 BLE OTA（切公开渠道前，`testRealBLEFirmwareUpdate`）**：
  - 环境检查：CoreBluetooth 只读扫描确认周围仅目标 2.16（`BCD-A0B6`）广播（无 `BCD-343A` 广播），用预编译测试二进制 `--skip-build` 在窗口内执行。
  - 结果：2.16 从 `0.5.11/642`（`ota_0`）升至 `0.5.12/643`（`ota_1`）耗时 **485.136s**，测试 `passed`（0 失败）：首启 `confirm()` 通过、`fwBuild=643`、`activeSlot=ota_1`、`state=idle`。
  - 数据与设置核对：升级前将「自动旋转」改为非默认 `0`（关），升级后读回仍为 `auto_cfg=0`、`mode=0`（NVS 新键跨 OTA 保留）；升级前后 `ls` 按字节切片解析对比 **10 个文件名与大小完全一致**，`storageTotal`/`free` 不变，`settings`（质量／增益／提示音／亮度／熄屏 30s）与用药 `planVersion=17, maxSeq=12, ackedSeq=12, oldestSeq=5, dropped=2` 等字段完全一致；`diag` 最新记录为 `reset=3(SW)`（`[345]`），无新增 panic。测试后恢复默认开。
- **真实生产线上 BLE OTA（切公开渠道后，`testRealBLEOnlineFirmwareUpdate`）**：
  - 起点准备：将官方 `0.5.11` OTA 包（SHA-256 `6b8ab995…` 核对一致）写回 `ota_0` 并写回预读 `otadata`（SHA-256 `4dd571d9…` 核对一致，原 `otadata` 另备份），从官方 `0.5.11/642`（`ota_0`）启动，扫描确认仅 `BCD-A0B6` 广播。
  - 结果：通过生产双源清单与真实 HTTPS 包源升级到线上 `0.5.12/643`（`ota_1`）耗时 **485.914s**，测试 `passed`（0 失败）：日志 `LIVE_ONLINE package verified sha256=401a5268c582565deb47f150aa6da0f5ba5303f60203d4e84986a14917826357`（与本地正式包一致）、设备签名验证完成、`LIVE_ONLINE confirmed version=0.5.12 build=643 slot=ota_1`。
  - 升级后核对：最新启动记录 `[348] reset=3(SW) pmicOn=0x01 pmicOff=0x00 slot=ota_1 fw=0.5.12/643 board=2.16`（无 panic／WDT／欠压），存储 `total=63833325568`／`free=63832326144` 与升级前一致，`settings` 与用药 `v17` 字段不变，`auto_cfg=1` 默认开启保留、IMU 在线；蓝牙已关闭，串口守护已退出，2.16 在 USB 总线上稳定在线。
- **镜像工作流差异与未验证项（如实记录）**：
  - `modelscope-mirror.yml` run `51531261519` 因 Environment 审批未完成（`waiting`）已取消（`cancelled`，未上传任何文件）；`v0.5.12/` 7 项与 `channels/` 2 项均改用本机已登录的 `ms-hub upload`（无 `--sync`）上传，并已在 draft／切渠道前完成 ModelScope 与 `/dl/` 双侧匿名全量下载逐字节、SHA256、清单与独立签名复核，以及切渠道后 4 个公开 URL 与 GitHub `latest/download` 同字节复核。
  - **2.06 本轮未执行本地候选 OTA 或线上 OTA**：2.06 仅为同步版本号重建、不含自动方向功能，当前仍运行官方 `0.5.11/642`（未刷机）；生产 `stable.json` 已含 2.06 的 `0.5.12/643` 条目，2.06 用户后续通过 Studio 升级时的表现未在本轮实机验证。
  - `mac-test` 为 `cancelled` 跳过项，不能写成通过；微雪项目页本轮未修改（`0.5.11` 仍在待审核，公开页仍为 `0.5.9`）。共享 I²C／PMIC／RTC 长期稳定性、仪器功耗 A/B 与 10Hz IMU 采样的长期电池功耗影响仍未关闭。

### 2.35 2.16 设置页“自动旋转”开关（默认开、NVS 持久化）实现与实机验收（2026-12-24，未提交／未发布）

- **关系与范围**：在 §2.34 初版重力自动方向（当时为 RAM 态 `auto` 无开关）之上，按用户要求新增设置页「自动旋转」开关且缺省为开。遵循「UI 原型先行」：先改 `prototype/desktop-2.16.html`（`S.settings.autoRotate` 默认 `true`、新增行与点击切换、`?scene=settings-auto-rotate-off` 评审场景）与 `ux-desktop-2.16.md` §4.5，用无头 Chrome 以 2× 渲染 960×960 开／关原型图（`images/prototype-desktop-settings-auto-rotate-{on,off}.png`）并读图检查无截断、无重叠，用户回复「确认」后才写固件代码。历史 `prototype-desktop-settings*.png` 三张 P0 基线图未重拍。全部改动仍未 commit／push，云端 CI 未触发。

- **实现要点**：
  - **存储与默认值**：`settings.h` 新增 `SETTINGS_AUTO_ROTATE`（枚举加在 `SETTINGS_ID_COUNT` 前末尾，既有键枚举值不变），`settings.c` 默认 `1`（开）、`u8_value_valid` 仅放行 `0/1`；`settings_esp.c` NVS `bee_cfg` 下新增独立短键 `"autorot"`（`nvs_get_u8/set_u8`），老版本无此键 `load` 返回负值自动保持默认 `1`，无需 NVS 迁移，不碰任何既有键。
  - **切换通路**：`buzz_cmds.h` 本地枚举追加 `BUZZ_LOCAL_SETTING_AUTO_ROTATE`（仅本地 UI 使用，非协议字段），`buzz_cmds_cycle_setting` 范围上限同步放宽；`handle_local_setting` 在 `buzz` 服务任务内翻转 `settings_set_u8(SETTINGS_AUTO_ROTATE, next)` 并调 `orient_service_set_auto_enabled(next != 0u)`（`#ifdef BOARD_AUTO_ROTATION` 保护），随后复用公共尾部 `refresh_model(false)` 与写失败 `DEVICE_NOTICE_SETTING_SAVE_FAILED` 通知。**不在 LVGL 任务内写 Flash**，不改 `device_snapshot_t` 与 BuzzLink 帧格式。
  - **策略与持久化联动**：`orient_service_set_auto_enabled(true)` 设 `ORIENT_MODE_AUTO`（清候选计数，由后台约 0.4s 采样确认方向）；`false` 设 `ORIENT_MODE_FORCE_0` 并立即 `apply_direction_display(false)` 固定默认正立 `MADCTL 0xA0`（写显示前释放策略锁、自取 LVGL 锁 200ms，无锁顺序嵌套）。`orient_service_start` 启动时读 `settings_get_u8(SETTINGS_AUTO_ROTATE)`，`0` 则初始置 `FORCE_0` 并应用初始方向。`orient` 状态行追加 `auto_cfg` 字段，保留原前缀与字段顺序。`orient auto|0|180` 保持临时调试覆盖不写 NVS。
  - **设置行 UI 与调试下标兼容**：`ROW_AUTO_ROTATE` 追加在枚举末尾使原 `0..7` 行枚举值不变；`desk_settings_create` 在视觉顺序上把「自动旋转」创建在「熄屏时间」之后（flex 列表排第 3 行），不支持 `board_display_rotation_supported()` 时 `lv_obj_set_hidden(..., true)` 隐藏不占位；`desk_settings_render` 直接读内存 `settings_get_u8` 渲染 `开 ›`／`关 ›`。`desk_settings_debug_click` 改为显式映射表 `{APPEARANCE, SCREEN_OFF, QUALITY, BEEP, BLE_MODE, FORMAT, AUTO_ROTATE}`——`ui set 0..5` 含义 100% 不变，`ui set 6` 专指新开关；`desk_console.c` 同步 `ui set` 范围与提示（提示里的 `auto-rotate` 用英文避免引入额外汉字）。2.06 不编译 `desk_settings.c`（走 `scr_shell.c`），设置页完全不变。
  - **字库补字**：首轮 `fontcheck` 检出 `desk_console.c` 缺 `支`、`旋` 两字；将串口帮助文本改用 `auto-rotate` 后「支」无需入屏字库，`tools/font_gen/charset.txt` 仅补「旋」一字并用项目 `tools/font_gen/gen.sh`（离线缓存）重生成字库。已逐文件用脚本断言 10 个 `ui_font_cjk*.c` 的 `--symbols` 相对原 HEAD **差集严格只有「旋」1 字、无删字**，`Opts` 注释行模板保持与 HEAD 一致，未变字库（`ui_font_med13.c` 等）还原无 diff。

- **本地自动化门禁（全部实跑通过）**：
  - `make -C firmware/test_host test` 退出码 0：`fontcheck` 通过（**UI 中文字符 457 个全收录**、数字占位与等宽检查通过）、`widget_icon_check` 通过；`test_settings` 新增断言（默认开 `1`、写 `0` 后模拟重启 `load_all` 保持 `0`、缺键保持默认 `1`、非法值 `2` 拒绝保留原值）及其余全部宿主测试 `0 failed`（`test_orient_policy` 211 checks 0 failed，Ogg 对拍通过）。
  - sim：`BOARD=desk flows` 与 `BOARD=watch flows` 均退出码 0。desk flows 新增 4 条断言并配 `--expect-auto-rotate` 检查器（在 `sim_main.c` 实现）：默认开为 `1`（`--shot auto-rotate-default-on.bmp`）、`--act 200:3:6`（即 `ui set 6` 消息）切到 `0` 且不离开设置页、连点两次回到 `1`、石墨主题下切到 `0`。既有 4 条 `--act 200:3:5` 手动格式化 flow 全部通过，证明 `ui set 5` 仍映射格式化未串行；`ui set` 唯一像素级 `cmp -s` 为汉诺塔帧、不受设置页新增行影响。新增 flow 截图已转 PNG 并读图检查：「自动旋转」第 3 行 `开 ›`／`关 ›` 显示正常、「旋」字形清晰无豆腐块、底部五项导航完整。
  - 目标构建（严格串行）：2.16（IDF 5.5.6，`build/release-0.5.11-2.16`）与 2.06（IDF 5.4，`build/release-0.5.11-2.06`）`idf.py build` 均通过。最终刷入 2.16 的 RSA 签名 bin 大小 `3,018,752 B`（`0x2E1000`，槽余量 `1,175,552 B`），sha256 **`f530faecd59a5df4c78770e8f7ee4be49b44aa19aa6373956016a6af6d50fbdd`**（固件 `esp_app_desc` 内嵌链接时刻 `compile_time`，每次重链 sha256 会不同，此处记录 14:02 最终构建并实刷的这一份）。`apps/` 未改，未跑 SwiftPM／Xcode（不记为通过）。
  - 隔离与静态检查：`git diff --check`（`beecord/` 与外层根仓）均通过；终检对 `git diff -U0` 的全部新增行以及全部未跟踪新文件做了不区分大小写禁词子串扫描（含上述三处初扫命中修正后的复扫），结果为 **0 命中**；文档引用的 6 张新增图片路径逐一核对存在并已读图检查。

- **L4 实机验收（刷写 2.16 `ota_0` `0x410000`，`Hash of data verified`，未动 `otadata`／NVS／TF）**：
  - **默认开启恢复（通过）**：设备 NVS 原本无 `autorot` 键，新固件首启读 `orient` 为 `mode=auto inverted=1 disp_inv=1 imu=online addr=0x6B i2c_err=0 scr_off=0 auto_cfg=1`（此时物理 USB 朝上，自动翻正为 `inverted=1`），确认缺省为开。
  - **设置页布局与原型同场景视觉对比（通过）**：进 `ui page settings` 用 `ui snapusb` 抓 480×480 实机帧——按严格 76 字符纯 base64 行重组，解码字节数与 `BEGIN SNAPUSB size=691254` **精确相等**（`691254 B`、BMP 头 `BM`），跳过了 2 行非致命 TWDT 告警的 ROM `Backtrace:` 行（与 §2.32 已记录的全屏 base64 慢刷屏现象一致，只告警打印不重启，下述 `diag` 证实无异常复位）。开态、关态实机抓帧分别转 PNG 并与同尺寸原型图 `montage` 并排对比，已读图检查：外观／熄屏时间／自动旋转／录音质量／提示音行序、行框 y 位置、圆角、文案与右侧 `开 ›`／`关 ›` 颜色均与原型一致。归档图在 `docs/images/2.16/settings-auto-rotate-{on,off}-live.png` 与 `settings-auto-rotate-compare-{on,off}.png`。
  - **关闭开关与「关」状态重启持久化（通过）**：在设置页发 `ui set 6`（经 `desk_settings_debug_click` 映射到 `ROW_AUTO_ROTATE` → 真实 `LV_EVENT_CLICKED` 回调 → `buzz_cmds` 队列）后约 1.5s 读 `orient`：`mode=0 inverted=0 disp_inv=0 ... auto_cfg=0`，立即切为固定默认方向。随后 `__QUIT__` 退出守护并重开串口触发一次 `reset=11(USB)` SoC 重启，重启后读 `orient` 仍为 **`auto_cfg=0 mode=0 inverted=0 disp_inv=0`**，确认 NVS 中的「关」值跨重启保持并恢复固定方向策略。
  - **关闭固定不跟转 + 真实手指点按切回开启（通过，用户目视确认）**：在 `auto_cfg=0` 状态下请用户将设备由 USB 朝下翻 180° 成 USB 朝上，用户确认屏幕画面固定不动、不再随重力翻转（符合固定正立基准方向的定义）；随后用户**用手指点按设置页「自动旋转」那一行**，右侧由 `关 ›` 变为 `开 ›`，画面在约 0.5～1s 内自动翻转成人眼正立方向。用户明确回复「正常，符合预期」。之后读 `orient` 确认已回到 `auto_cfg=1 mode=auto`。
  - **「开」状态重启持久化（通过）**：再次关守护重开触发 `reset=11(USB)` 重启，READY 后读 `orient` 为 **`auto_cfg=1 mode=auto`**，开启状态跨重启保持。
  - **复位与 I²C 健康核对（通过）**：读 `diag` 完整 16 条历史，最新序号为 `[339]`～`[343]`，全部为本轮刷机及三次守护重启测试产生的预期 **`reset=11(USB)`**；最后一条 `reset=4(PANIC)` 仍停在修复 `lv_refr_now` 之前的旧事故序号 `[338]`，说明从 13:23:31 至今整个重力方向＋设置开关验收过程（含两次 `snapusb` 非致命 TWDT 告警打印、多次 MADCTL 翻转与 NVS 写入）**零 panic、零异常复位、零欠压复位**。本轮开关测试全程 IMU `i2c_err=0`。测试后已将低功耗模式确认保持默认 `screen mode=2`、开关保持默认开启 `auto_cfg=1`（`auto`）、屏幕点亮停留在设置页显示「开 ›」，所有串口守护经 `__QUIT__` 优雅退出并确认进程结束，最后查 `ioreg` 确认 2.16 序列号 `F8:5B:1B:8D:A0:B4` 仍在 USB 总线上在线未掉电。

- **未验证／遗留边界（如实保留）**：
  - `ui set 5` 格式化映射由 sim 的 4 条 flow 验证；实机未逐一点击 `ui set 0..5`（避免实机弹出格式化确认层产生误触风险），实机只触发了 `ui set 6`。
  - 2.06 仅做目标构建通过验证（2.06 不编 `desk_settings.c`、串口 `buzz_cmds.c` 新分支有宏隔离），未对 2.06 刷机回归设置页。
  - 设置写 NVS 失败的 toast（`DEVICE_NOTICE_SETTING_SAVE_FAILED`）复用既有设置公共尾部逻辑，本次未在实机注入 NVS 写失败故障；sim 中该开关的 `buzz_cmds_cycle_setting` 桩直接翻转模拟运行值，未模拟 NVS 写失败分支。
  - 本开关为设备本地设置，未提供 Studio 远程查看／修改入口（BuzzLink 协议未改）；开关与 `orient` 临时调试覆盖叠加时的长时间混用未做专项压力（语义上重启即恢复开关持久化值，已实测）。
  - 本轮改动尚未 commit／push，版本号仍标 `0.5.11/642`（本地未发布构建）；如需回正式版，可将 `build/verify-orient-20261224/ota0_before.bin` 写回 `0x410000`。

### 2.34 2.16 自动显示方向（重力 0°/180°）本地实机验收（2026-12-24，未提交／未发布）

- **范围与版本边界**：验收对象为本地未 commit 改动（叠加在正式 `0.5.11` 提交 `ca421a2` 之后的源码树上；`fw_version.h` 未改，版本字符串仍为 `0.5.11/642`）。改动文件：`firmware/boards/board_api/include/board.h`、2.06／2.16 各自 `board/display.c` 与 `board/touch.c`、2.16 `board/include/board_config.h`（新增 `BOARD_AUTO_ROTATION`）、`firmware/main/CMakeLists.txt`、`firmware/main/ui/desktop/desk_task.c`、`firmware/main/ui/screen_pwr.c`、`firmware/test_host/Makefile`，新增 `firmware/main/sys/orient_policy.{c,h}`、`orient_service.{c,h}`、`firmware/test_host/test_orient_policy.c`。`apps/`（Studio）零改动。
- **刷写与备份**：2.16 分区为 `partitions_ota.csv`（`ota_0@0x410000`），刷前 `otadata` 两 entry 均 `VALID`、原启动槽为 `ota_0`。用 esptool 把 RSA-3072 签名镜像 `beecord-amoled-2.16.bin`（`3,018,752 B`／`0x2E1000`，对 4 MiB 槽余量 `1,175,552 B`，sha256 `cc4d16a81f0f469b787eb76da48bf0d8c2892f6e3457882952c92264d92bcba9`）写入 `0x410000`（`--flash_mode dio --flash_size keep --flash_freq 80m`），报 `Hash of data verified`；未改 `otadata`、未擦 NVS、未动 TF 卡。原正式 `ota_0` 全量镜像备份与 `otadata` 备份在 `beecord/build/verify-orient-20261224/`（`ota0_before.bin` sha256 `7b410468…`、`otadata_before.bin` sha256 `4dd571d9…`）。2.06 全程未刷机，仍为正式 `0.5.11/642`。
- **本地自动化门禁（全部实跑通过）**：
  - `make -C firmware/test_host test` 退出码 0：新增 `test_orient_policy` **211 checks / 0 failed**（覆盖正倒判据、45° 边界、过渡保持区、连续 4 样本确认、中途打断清候选、强制 0/180 模式、轴映射设置与运行中方向切换），其余宿主套件与 Ogg/libopus 对拍全绿。
  - `make -C firmware/sim BOARD=desk flows` 与 `BOARD=watch flows` 均通过（`BOARD_AUTO_ROTATION` 未定义，行为不变）。
  - 2.16 目标构建（IDF 5.5.6，`. activate_idf_880a203.sh`）与 2.06 目标构建（IDF 5.4，`~/esp/esp-idf/export.sh`）**严格串行** `idf.py build` 均通过；刷入 2.16 的 bin 为 `display.c` 最终标脏版编译后产物（13:24 刷写，刷前重跑 `idf.py build` 确认无漏编）。
  - `git -C beecord diff --check` 干净；按项目开源隔离禁词清单对全部改动与新增文件做不区分大小写子串检查 **0 命中**（禁词字面量清单属私有隔离规范，不在公开仓内列出）。因未 commit／push，云端 CI 未触发；`apps/` 未改故未跑 SwiftPM／Xcode `mac-test`（不记为通过）。
- **观测方法与失败固件史（如实记录）**：
  - 首轮把 `lv_refr_now` 直接放进 `orient_task` 的版本在实机上启动约 5～8 秒触发 `reset=4(PANIC)` 连续重启（`diag` 历史 seq `333`～`338`），随后系统卡死、2.16 USB 从 Mac 总线消失，屏幕无法点亮。用户按“拔 USB、长按 PWR 一分钟以上放电、静置后重接 USB”恢复上电枚举（13:24 在总线看到 `USB Serial Number=F8:5B:1B:8D:A0:B4`），核对 MAC 后刷入改为纯标脏的修正固件恢复。
  - 排障中发现 macOS `/dev/cu.usbmodem11101` 编号跟随物理 USB 口而非板子：2.16 插到原 2.06 口时也枚举为 `usbmodem11101`。首轮按固定端口名排除 `11101` 的监听脚本存在漏刷风险，后改为 `list_ports` 核对 `serial_number`＋`esptool read_mac` 确认 `f8:5b:1b:8d:a0:b4` 再写 `0x410000`（对 2.06 的 `B8:1F:3F:D8:34:38` 完全不碰），一次刷写成功。
  - 正式验收全程使用**单一常驻串口守护会话**（`key3_serial_daemon.py` 打开一次串口，后续命令只读写其命令文件与日志文件，不重复开关串口），避免反复打开 USB 串口触发预期外 `reset=11(USB)`。观测结束时发 `__QUIT__` 让守护进程优雅关闭串口并确认进程退出，随后核对 `ioreg` 中 2.16 序列号仍在线（未因关串口复位或掉线）。
- **L4 实机验收结果（通过项均有日志／直读数据／用户目视三方中至少两项佐证）**：
  - **启动与运行稳定性（通过）**：修正后固件自 13:23:31 启动至验收结束（约 20 分钟）持续运行，`diag` 历史记录保持 `nextSeq=340`（即本次运行内除最初上电／开串口的预期记录外**无新增重启**），日志无 `PANIC`／`Guru`／`Backtrace`／`abort`。IMU 在启动后约 6.8s 由后台任务上线（`QMI8658 online at 0x6B (bg, rst=0)`，无软复位）。
  - **亮屏自动正↔倒与平放保持（通过）**：连续采样抓到完整往返——平放桌面 `acc≈(-670,190,8025)`（`az` 占主导）保持 `inverted=0` 不翻；翻成 USB 朝上 `up=-7354` 触发 `I (77630) orient: auto rotate -> 1 (apply=ESP_OK)`（`inverted=1 disp_inv=1`）；翻回 USB 朝下 `up=+8073` 触发 `I (88630) orient: auto rotate -> 0 (apply=ESP_OK)`（`inverted=0 disp_inv=0`）。**用户目视确认每次翻转后整屏内容（时间、卡片、底部导航）一起转正，无局部残留旧方向**（首版“仅时间翻转、按 PWR 两次全刷后正常”的现象已消除），翻转中无花屏或卡死。
  - **触摸映射精度（通过，同步按住法）**：先排除固定时间窗采样与操作节奏错开的干扰（早期 60s 窗口抓到的 `(81,459)` 等底部坐标经核对为用户尚未开始目标按压时落在底部导航区的触点，非映射错误）。改用“用户按住目标字样不动并回复确认→2 秒内连续采样”的同步方法，驱动直读 `ui touch`（`esp_lcd_touch_get_data`）与 LVGL `lv_indev_get_point` 对照：

    | 显示状态 | 物理摆放与用户按压目标 | `inverted` / `disp_inv` | 驱动直读 `(x,y)`（4 次） | LVGL `pt` |
    |---|---|---|---|---|
    | 正立基准 | USB 朝下，按左上角 `BLE` 字样 | `0 / 0` | `(47,59)` | `(47,59)` |
    | 正立基准 | USB 朝下，按右上角 `100%` 字样 | `0 / 0` | `(417,50)` | `(417,50)` |
    | 180° 翻转 | USB 朝上，按人眼左上 `BLE` 字样 | `1 / 1` | `(51,54)` | `(51,54)` |
    | 180° 翻转 | USB 朝上，按人眼右上 `100%` 字样 | `1 / 1` | `(406,65)`／`(405,66)` | 与直读一致 |

    四角代表点均准确落在目标位置且正／倒方向下一致（非镜像偏移）；所按 `BLE` 与 `100%` 为非按钮区域，无误触跳页干扰。触摸直读在 10Hz IMU 采样并发下全部 `read=ESP_OK (get=ESP_OK)`。
  - **熄屏换向唤醒（默认 mode 2，通过）**：
    - 正→倒（熄屏前 `inverted=1`，用户熄屏状态翻成 USB 朝下）：点亮前读 `scr_off=1`、`up=+8345` 而 `inverted` 保持 `1`（熄屏期不翻）；`screen on` 后立刻读已为 `inverted=0 disp_inv=0 scr_off=0`。用户确认**点亮第一眼即正，无先倒后正**。
    - 倒→正（熄屏前 `inverted=0`，用户翻成 USB 朝上后**按实体 PWR 键**点亮）：日志 `I (885860) power: PWR short press IRQ` → `I (885920) screen_pwr: screen on (low power wake)`（60ms 完成唤醒流程），用户确认点亮第一眼正立。
  - **Deep Standby（mode 1）唤醒与模式恢复（通过，附既有交互现象说明）**：
    - `screen mode 1` 后单按 PWR 熄屏换向再单按 PWR 点亮：用户确认画面方向正立（内部 `inverted`／`disp_inv` 已同步）。唤醒日志出现 `co5300_spi ... 36h command ... overwritten` 警告（init 表重写 `0x36`），但 MADCTL 恢复逻辑与 wake 方向同步生效，画面无局部方向混杂。
    - **连按 PWR 导致的“点不亮”假象（非本次引入的缺陷）**：一次测试中用户在面板唤醒 init 表执行约 0.8s 未完成时连续快按 PWR 4 次以上，串口日志出现 4 次 `screen on (low power wake)` 后仅隔 **0.12～0.2s** 即接 `screen off (lp mode 1)`（如 `941080 on`→`941220 off`、`943280 on`→`943420 off`、`944920 on`→`945060 off`）。原因是排队累积的 PWR 短按事件在屏幕刚亮时连续执行了熄屏。设备全程未死机（`orient` 命令秒回、`i2c_err` 不变），随后用单条 `screen on` 及后续严格单按 PWR 均一次点亮正常。测试完成后已切回默认 `screen mode=2`（查询确认 `mode=2 supported=1`）。
  - **手动锁定与连续切换压力（通过）**：`orient 180` → `mode=180 inverted=1 disp_inv=1`；`orient 0` → `mode=0 inverted=0 disp_inv=0`（均在当前 USB 朝上物理姿态下 `apply=ESP_OK`）；`orient auto` 后约 1s 内由 AUTO 采样自动回到与姿态一致的 `inverted=1 disp_inv=1`。随后 20 轮共 **40 次连续交替 `orient 180`／`orient 0`**，`apply` 全部 `ESP_OK`，无 panic、无 LVGL 锁失败日志；内部 RAM `free=105832 B`、`min=105328 B` 与压测前持平无泄漏，`orient` 任务栈高水位余量 `hwm=2088 B`（总 4096 B，余量 >50%），LVGL 任务 `hwm=8904 B`。
  - **60 秒静置与 I²C 计数观察（通过）**：压测后 60 秒 6 次采样 `imu=online addr=0x6B` 恒定，`i2c_err` 保持为 `1` 无增长，`diag` 保持 `nextSeq=340` 无新增复位。IMU `i2c_err` 在约前 14 分钟累计由 `0` 变过 `1`（数千次读取中 1 次瞬时失败并已自恢复），后续 ≥5 分钟未再增加；IMU 采样期间 `CST9217` 未出现 `Trigger hardware reset` 或驱动层读取失败日志。
  - **数据／设置／RTC 与收尾状态（通过）**：未擦 NVS，`model`／截图确认用户外观主题保持暖瓷正常；`ls` 核对 TF 卡既有 `.OGG`／`.CSV` 等文件保留（未做任何删除或格式化；卡上历史 `snap.bmp` 按不擅删原则未动）。彻底断电恢复后 RTC 出现 `OS=1` 停走（属掉电停振既有现象），已用 `rtc set <epochMs> 480` 校准并经读回校验通过（随后 `ui snapusb` 抓屏 `build/verify-orient-20261224/snap1.png` 已转 PNG 并 ReadMediaFile 读图检查：480×480 暖瓷主页清晰正立、时间显示 `13:33:42` 与当时本地时间一致）。收尾时设备留在 `orient mode=auto`、默认 `screen mode=2`、亮屏状态，串口守护与临时监听脚本全部退出。证据文件在 `beecord/build/verify-orient-20261224/`（`serial_216.log`、`flash_216_safe.log`、`touch_samples.txt`、`touch_ble_a.txt`、`snap1.bmp`/`snap1.png` 与备份 bin）。
- **未验证／遗留边界（不写成已关闭）**：
  - 本次为 esptool 串口直刷 `ota_0` 验证，**未走 BuzzLink BLE OTA 升级路径验证**，未 bump 版本号或 build 号，未 commit／push／发版；如需回正式版可写回备份 `ota0_before.bin` 至 `0x410000`。
  - 仅覆盖 0°／180°，不含 90°／270° 横屏；方向偏好与锁定状态**不持久化**（重启恢复 `auto`），Studio／App 端无方向设置入口。
  - 触摸只实测了 `BLE`／`100%` 四个代表按压点，未在翻转态下做全屏按钮网格逐点命中（如汉诺塔拖拽、列表长距离滚动手感）与长时间主观体验验收。
  - 未做小时级长录、BLE 大流量下载／OTA 与 10Hz IMU 采样并发下的长时间共享 I²C／PMIC 稳定性 A/B 对照，也未做仪器功耗 A/B（10Hz I²C 读取本身有功耗开销，未接电流表量化）。
  - `orient` 状态行中的 `lv_pt` 在 `board_display_lock(100)` 100ms 未拿到 LVGL 锁时会省略该字段（高频 0.3s 轮询叠加 UI 重绘时偶见，已确认属观测端超时保护，非触摸功能丢失）。

### 2.33 固件 0.5.11 发布、生产渠道切换与双板线上 OTA 验收（2026-12-24）

- **范围与版本**：发布对象为提交 `ca421a24cec5901101d0f5e1ee0c54c1cb62dff9`（tag `v0.5.11`；其中包含已测固件代码提交 `904942c` 与纯图片／README／版本发布准备提交，固件产品代码自 L4 验收提交后无逻辑改动，仅 `fw_version.h` 升为 `0.5.11 / build 642`）。双板固件 `0.5.11/642` 已公开发布为 GitHub Latest（`v0.5.11`，7 项固件资产），生产 `stable.json*` 已切换到该签名清单；Beecord Studio 保持 `0.5.10 / build 18`、Appcast 未改（SHA-256 `6b5b1de7…` 前后一致），BuzzLink 帧格式不变。
- **本地发布门禁（全部通过）**：`test_host` 本机 clang 与 `gcc-16` 均 553 checks 0 失败（汉诺塔模型测试 49,808 checks 0 失败）；SwiftPM `swift test` 411 项通过、12 项环境跳过、0 失败；`validate_firmware_manifest` 工具测试 7/7、`validate_appcast` 工具测试 17 项通过（3 项按环境跳过）。此前开发主线代码的 sim scenes/themes/flows、ASan 与 L4 见 §2.29～§2.32。
- **云端 CI 与 mac-test 跳过口径（用户明确批准）**：`firmware-host-test` run `51470921568` 与 `firmware-build` run `51470921476`（4 个任务含双板 signed A/B）均 `completed success`（`head_sha=ca421a24cec5901101d0f5e1ee0c54c1cb62dff9`）。本轮 `apps/` 相对 `b9e2d16` 零改动，用户明确指示“因为没有修改 app，可以考虑跳过 mac test”——据此跳过 `mac-test` 并取消已排队 run `51470921556`（最终 `conclusion=cancelled`，不记为通过；本地非 UI 的 SwiftPM `swift test` 与双板 BLE OTA 实测仍完整执行并通过）。tag 触发的 `studio-release` 自动 run 已取消／版本不匹配门禁拦截，核查未执行签名／公证／appcast 生成／Create draft release 步骤（详情见 `APP_UPDATE_RELEASE.md` v0.5.11 记录）。
- **生产签名与包核验**：全新独立目录串行构建，双板 RSA-3072 `secure-verify-signature` 通过，`UI_INJECT`／`DIAG_TEST` 宏均 OFF、2.16 `PM_ENABLE` 关；7 项资产本地生成后经 `validate_firmware_manifest.py`、CryptoKit 独立 Ed25519 验签与 `SHA256SUMS.txt` 全部通过。`firmware-manifest.json` SHA-256 `3a8ee46437119ae293361dc54f0bd5021eeafb4dfa2322d99263cf43506fd27c`。
- **切渠道前本地候选 OTA（生产 RSA 包＋本地签名清单喂 `testRealBLEFirmwareUpdate`，单卡广播防连错）**：2.06 官方 `0.5.9/640`（`ota_1`）→`0.5.11/642`（`ota_0`）用时 **340.267s**；2.16 官方 `0.5.10/641`（`ota_1`）→`0.5.11/642`（`ota_0`）用时 **485.997s**。两板首启 `confirm()` 健康检查通过，串口核对 SD 文件集合零丢失且总数不变、存储总量不变、设置与 2.16 用药计划字段不变、新增启动记录仅 `reset=3(SW)`、另一块未升级板 `diag` 序号不变。随后写回预读 otadata 恢复原官方前版槽位 `ota_1` 并复核数据完好，保证后续线上 OTA 真正从官方前版发起。
- **镜像与零空窗核验**：draft 传齐 7 资产 → 受保护镜像 run `51474947551`（`firmware_only=true`）`success` → 在 Release 仍为 draft 时从 ModelScope 直连与 `/dl/s/studio/ms/v0.5.11/` 各完整下载 7 项，均逐字节等于本地包并通过 `SHA256SUMS.txt`、清单结构与独立 Ed25519 验签 → 设 Latest 并上传 `channels/stable.json`／`.sig` → 4 个公开 `stable.json*` URL 与 GitHub 资产 API 下载均核对为本次签名原始字节，Appcast 两处 URL 原字节不变。
- **真实生产线上 OTA（`testRealBLEOnlineFirmwareUpdate`，生产公钥与精确设备名断言）**：
  - **2.16**（`BCD-A0B6`）官方 `0.5.10/641`（`ota_1`）→`0.5.11/642`（`ota_0`）：耗时 **488.208s**，下载包 SHA-256 `6b8ab99599ebb876cf96d8225f6a83c2e23ecf3c4b89c5790bd8666d6af52275` 与本地生产包一致；首启健康确认 `idle` 通过。升级后 SD 文件数 98→98（零丢失）、`storageTotal` 不变、设置不变、用药 `planVersion=17`／`maxSeq=12`／`ackedSeq=10`／`oldestSeq=5`／`unsaved=0` 不变、录音空闲，无崩溃／WDT／欠压复位；测试期间 2.06 无意外重启。
  - **2.06**（`BCD-343A`）官方 `0.5.9/640`（`ota_1`）→`0.5.11/642`（`ota_0`）：耗时 **333.128s**，下载包 SHA-256 `bb20b10e3c6f874bcee870b1dd61ca73ff8714d79c5638a2d7a18df40cbca1e8` 与本地生产包一致；首启健康确认 `idle` 通过。升级后 SD 文件数 9→9（零丢失）、`storageTotal` 与设置不变，无崩溃／WDT／欠压复位；测试后两板蓝牙均关闭、串口均已释放，设备保留在正式发布的 `0.5.11/642`。
  - **OTA 过程串口附带观察（诚实记录）**：2.16 OTA 期间串口仍有既有共享总线瞬态告警（如个别 `rtc: read time failed: ESP_ERR_TIMEOUT` 与 `power: PMIC DCDC cfg mismatch unconfirmed ... skip writes`），电源守护按设计跳过一次未确认轨配置写入而未误写电压轨，传输与首启健康确认均完成；不据此宣称共享 I²C／PMIC／RTC 长期稳定性总项关闭。
- **微雪项目页审核状态**：更新前实浏览器确认公开页为 `0.5.9`、后台 `待审核 0`；完成封面／图集／正文／配套 Studio `0.5.10` 链接／双板 `0.5.11` 合并镜像上传与默认单型号绑定后，保存草稿重载经服务端 API 核对正文逐字、图序与固件 `size`／`sha256`／`product_ids` 一致，勾选授权提交审核。提交后页面 `已提交审核`、API `status_counts.pending=1`、后台显示 `待审核`，**为已提交审核待官方审核，不是已公开**；公开页实测仍为已发布的 `0.5.9`。证据在私有仓 `docs/beecord/waveshare-upload-11/`。
- **仍未自动验收项（沿用 §2.32 未决物理／主观项，不因发布而关闭）**：低电物理放电与拔卡注入未做；实体 KEY3 双击／PWR 实体键手感与双击未自动按键注入（PWR 双击固件未启用）；为避免改动用户真实用药计划，未做实机真实打卡写动作与自然到点用药提醒弹窗强触发；关机警告层实体键长按未注入；后台录音期间游戏／FX 静音已由 `spk_open` 增量 0 等客观指标验证，但人耳主观试听留用户复核；共享 I²C／PMIC／RTC 间歇异常与长期稳定性、仪器功耗 A/B 与 AMOLED 功耗仍开放。
- **测试文件说明**：本地与线上 OTA 升级前后 SD 既有文件全部保留；卡上此前测试留下的短录音 `.OGG` 与 `/sdcard/snap.bmp` 未删除（按不擅删用户卡上文件原则保留）。

### 2.32 2.16 三部分（首页 H1／贴纸卡 W1＋汉诺塔入口卡／汉诺塔与 L3 特效）与 2.06 实机 L4 验收（开发版未发布，2026-12-24）

- **范围与边界**：验收对象为本地开发主线提交 `904942c`（前置本地提交依次为 `7d23024`、`6c69242`、`3ece40a`、`377808d`、`a9e19db`、`e39f2f4`、`58b2ac5`、`904942c`；全部仅本地提交、**未 push**）。本次未发版、未改版本号/tag/Appcast/`stable.json`/README 宣传，微雪公开项目页未改（公开版仍为 `0.5.8`，`0.5.9` 修订仍为待官方审核）；已发布正式固件版本仍为 `0.5.10`（2.06 测试前原槽为 `0.5.9/640`，测试后已恢复原槽）。因未 push，云端 CI 未触发；本地按变更范围执行并复跑了完整本地门禁、ASan、双板串行构建与实机验收。
- **工具链、串行构建与 size/map/lock 核量（全部实跑通过）**：
  - 2.06 用独立 shell `. ~/esp/esp-idf/export.sh`（`ESP-IDF v5.4.4`），2.16 用独立 shell `. activate_idf_880a203.sh`（`ESP-IDF v5.5.6`），5 组构建严格串行（不同 `idf.py` 从不并发），`BEECORD_OTA=ON` 且同用正式 RSA3072 签名配置（`BEECORD_OTA_SIGNING_KEY` 仅传路径）；分区表 `partitions_ota.csv` 最小 app 槽为 `factory` `0x10000` 大小 `0x400000`（4,194,304 B），4MiB 槽余量按下表 `.bin` 对齐后字节数计算：

| 构建目录（`firmware/build/` 下） | 板型与宏 | `Total image size`（未对齐镜像字节） | `.bin` 字节与余量（对 4 MiB 槽） | `.bin` sha256 |
|---|---|---|---|---|
| `p5-prod-2.06`（当前 HEAD） | 2.06，`UI_INJECT=OFF` | 1,869,588 | 1,904,640 B／余 2,289,664 B | `4c11a500877ea604c6c94a9a59b3ab69f936d20d7a9653001abd71da90431ed4` |
| `base-2.06`（基线 `b9e2d16` 同配置） | 2.06，`UI_INJECT=OFF` | 1,852,868 | 1,904,640 B／余 2,289,664 B | `8ae986e3946d41a5f2e2edca109c24dc69046af6ce61d51cc759cf46f656aa52` |
| `p5-prod-2.16`（当前 HEAD） | 2.16，`UI_INJECT=OFF` | 2,960,716 | 3,018,752 B／余 1,175,552 B | `b4e4eb3fe3faa6134cb5a7edb693b0b1ab33291b8fa7df0edace7e44ed02e821` |
| `p5-l4-2.16`（L4 触控注入构建） | 2.16，`UI_INJECT=ON` | 2,962,868 | 3,018,752 B／余 1,175,552 B | `01fce97fa14fa1b95b7175b4f1202145ee399b265659d19e1394dcbf309c0fac` |
| `base-2.16`（基线 `b9e2d16` 同配置） | 2.16，`UI_INJECT=OFF` | 2,882,648 | 2,887,680 B／余 1,306,624 B | `0378601b8d0a6f8599ddc841d1828bf645f6c50f852baf02b0e19140af278ef8` |

  - 同配置（`BEECORD_OTA=ON`＋同签名 key＋同锁文件、基线独立 worktree 与独立 `managed_components`）精确未对齐镜像增量：**2.06 增加 16,720 B**、**2.16 增加 78,068 B**（测试注入 CLI 另增 `2,152 B` 镜像字节，仅存在于 `p5-l4-2.16` 非生产测试构建）。2.16 生产 `.bin` 对 4 MiB 槽余量 **1,175,552 B（约 1.12 MiB）**；2.06 余量 **2,289,664 B**。
  - 两个依赖锁 `firmware/dependencies.esp32_s3_touch_amoled_2_06.lock`（sha256 `71c0d79e0c6b6296b19541a4efa6b4e2ef29cc98b80ea1734e23763098b7758e`）与 `dependencies.esp32_s3_touch_amoled_2_16.lock`（sha256 `f94b4ca10388823dd8855fc6973dbb404ae9785919a52729471d77d4a3c1e40b`）构建前后完全一致；主仓 `git status --short` 无源码/配置残留；基线 worktree 用后已移除。
  - `.map` 隔离核查：`p5-prod-2.06` 与 `base-2.06` 的 `hanoi|desk_wcard|widget_icons|wicon_|ui_font_med1`（大小写不敏感）命中均为 **0**（2.06 未链接任何新增汉诺塔/五槽卡/贴纸/用药字号符号）；2.16 生产镜像 `p5-prod-2.16` 的 `ui_inj_` 与 `desk_hanoi_debug_state` 命中均为 **0**（注入测试代码在 `BEECORD_UI_INJECT=OFF` 生产构建下零代码零符号），而 `p5-l4-2.16` 包含这些测试符号。
- **本地门禁与 ASan 在最终代码 `904942c` 上复验全过**：
  - `make -C firmware/test_host test` 退出码 0（`fontcheck` 456 个非 ASCII 字全过、`widget_icon_check` 10 张贴纸全过、`test_hanoi_model` **49,808 checks / 0 failed**（含 1..6 层 1,092 状态穷举与 128 步撤销）、Ogg/libopus/封装对拍等全绿）。
  - `make -C firmware/sim BOARD=desk scenes` **90 张 PNG**、`themes` 暖瓷／石墨**各 90 张 PNG**（清理输出目录旧 PNG 后精确计数）全过；`BOARD=desk flows` **104 次 `ui_sim` 执行＋1 次 `cmp -s`＋45 个 `--expect-at` 检查点全过**；`BOARD=watch flows` 全过。
  - `BOARD=desk clean all SANITIZE=1`（`-j4` 干净重编）后以非受限 Python 直接传 `DYLD_LIBRARY_PATH=/opt/homebrew/lib` 跑全部 **104/104** 条 desk flows：`passed=104 failed=0`、`bmp_cmp_ok=True`（`fx-settle-final.bmp` 与静态 `hanoi-won-static.bmp` 逐字节一致、0 AddressSanitizer 报告、0 期望失败）；随后恢复正常构建并复跑 desk flows（104/104）与 watch flows 均全过。
- **实机刷写、备份与数据保护流程**：
  - 刷写前用 esptool（`--before default_reset --after no_reset` 逐条调用，避免 esptool 4.14 单命令参数限制）读回分区表并解析断言 `factory=0x10000/0x400000`、`otadata=0xC10000/0x2000`，完整备份双板 `factory`（各 4 MiB）与 `otadata`（各 8 KiB）至持久目录 `` `~/beecord-artifacts/h1w-l4-backup-20261224/` ``。备份 sha256：2.16 `factory` `dd78685f8801517bb79c978709867065484bd7bad9684cbf40ef87166a76792b`／`otadata` `273c71ea9ce364d65d7c10fb8542b56be972768e3154c524539fea50be8e50a0`；2.06 `factory` `7f0950b65fcf4ba9a1cd53a01c36d93f66eb1787aa5436eb661b09c78ae6b740`／`otadata` `e3c88424f5fa9a56a4ca70ab45ef4c62448e9dd087cecf6e4565c0c1e4c38b30`（恢复写入前已重新逐项核对一致）。
  - 2.16 刷 `p5-l4-2.16`（含测试触控注入 CLI）到 `factory`，2.06 刷 `p5-prod-2.06`（生产 OFF 构建）到 `factory`；各自 `write_flash` 报 `Hash of data verified` 且独立 `verify_flash` 报 `-- verify OK`，最后 `erase_region 0xC10000 0x2000` 清 `otadata` 并硬复位从 `factory` 启动（保留 NVS、TF 卡与 `ota_0`/`ota_1` 原内容不动）。启动核对：`diag` 最新条分别为 `slot=factory fw=0.5.10/641 board=2.16`（seq 304）与 `slot=factory fw=0.5.10/641 board=2.06`（seq 43）。
  - 刷写、重开串口与 relay 重启产生的 `reset=11(USB)` 全部发生在窗口起点之前并计入 `diag` 基线 seq；刷机完成后各正式验收窗口起点基线 `max_seq` 在窗口起点用 `diag` 实测记录，窗口内断言 `diag_new_resets_since == []` 且日志无 `Guru Meditation`/`abort()`/`assert failed`/`Brownout`/`rst:0x`，全部正式窗口均满足。
- **观测方法与首轮脚本失败复测关系（如实说明）**：
  - 直接 `ui snapusb` 在 2.16 全屏 921 KB base64 刷屏超过 5s 时会饿死 `IDLE1` 触发**非致命 TWDT 告警级打印**（`task_wdt_isr` 直接 ROM 输出 `Backtrace:` 不经 `esp_log` 屏蔽、只告警不重启，与 §2.15/§2.28 既有记录一致），ROM 输出还会冲乱 base64 流；录音中把整帧 BMP 写 SD 再拉取也曾触发同类非致命告警并使传输变慢。早期几轮 `snapusb`/录音期重抓脚本因此出现 base64 串包与超时重试，产生若干告警级 TWDT 打印，但**全程 `diag` 无异常复位、无 panic**（当时 `diag` 仅新增开串口 `reset=11(USB)`）。
  - 正式验收改用提示符严格对齐＋非阻塞增量读缓冲的常驻串口 relay（全程不反复开关串口），抓屏改为 `ui snap` 冻结到 SD 后只重拉同一文件并按 76 字符行严格重组到字节数精确；**下列正式验收窗口（H1 全窗与零快照功能窗、W1 窗、P3 汉诺塔玩法/FX 窗、FX 时序与中断矩阵/补充窗、后台录音窗、30s 电源窗、2.06 冒烟窗、20 分钟 soak 窗）实测 `twdt_nonfatal_count` 全部为 0**。保留的早期失败尝试原始日志与 JSON 已归档在证据目录备查，不以复测覆盖隐藏。
  - 另查实 2.16 `board_display_lock(0)` 语义为无限等 `esp_lv_adapter` 锁（`timeout_ms==0 -> -1`），FX 渲染负载下单条 REPL 命令取锁延迟可达数百毫秒，跨多条独立命令按宿主时钟猜时点会错过窗口；因此 FX 时序与中断矩阵改用单次串行突发原生执行＋锁内原子 `hstate` 字段组合断言（如 `fx==1 && scopa==255 && flyh==1` 直接证明交接完成且特效仍激活），不依赖宿主机轮询间隔。首轮 P3 中 3 个基于逐条命令时点假设的未命中项与 P2 中 2 个穿过文字行的白色纵段测量脚本误差，均已用上述方法在同场景/同帧上重测通过并记录精确几何。

- **Part 1：首页 H1 实机验收（20 项通过，2 项未自动验收）**
  - 窗口基线 `base_seq=307`：`new_resets=[]`、`twdt_nonfatal_count=0`、`bad_log_markers=[]`、`icovf=0`；另附**无快照纯功能窗**（真实触控主按钮开录→会话暂停→回桌面→进会话恢复→停录）状态迁移全过且该窗同样 `twdt_nonfatal_count=0`、0 新增复位。
  - 空闲暖瓷 H1：背景 `RGB565` 实测像素 `(247,247,255)`，主按钮琥珀外框 `x=24..455, y=158..233`（高 **76px**），`开始录音` 卡色采样点精确为 `action`（BMP 像素 `(247,166,33)`）；主按钮内区 9×9 共 **81 点 `hgrid`** 全部命中主按钮本身（`bad=0`、统一 `ref`）。
  - 按压态：真实指针 `idown` 按住主按钮采集（`s_saved` 冻结帧）按钮背景精确变为 `D_ACTION_PRESSED` `E0961A` 对应像素 **`(231,150,24)`**（与空闲 `(247,166,33)` 不同），随后真实 `iup` 松开触发开录（`state=1`）并自动进会话页。
  - 会话暂停与 H1 暂停态：会话暂停按钮区 81 点 `hgrid` `bad=0`，`itap` 点击后 `reclvl state=2`（暂停）；返回主页后 H1 显示 **`已暂停 · mm:ss`** 与 `双击录音键继续`（截图读图确认），卡背景 `D_NOTICE_BG` 像素 `(255,243,214)`，20 根电平柱全部压平为 3px 灰色（实测 20 组柱全 `h=3`、红像素 0），隔约 0.45s 两帧电平区裁剪 **0 像素差异**（静止不刷）。主页暂停态点主按钮按既定逻辑只回会话页（`state` 仍 2），再点会话「继续」按钮恢复 `state=1`。
  - 电平跳动与放音响应：录音主页 H1 卡背景为 `D_DANGER_BG` `(255,231,231)`，右侧电平柱为 `D_RECORDING` 红（安静底噪下可见 20 根柱位，峰值随环境变化至 18/19px）；扬声器放 `1800 Hz` 测试音后柱高均值由 **3.75 升至 11.5**（峰值柱高到 20 上限），同录音会话 `rms_max` 实测达 **4258**（较底噪 4～8 显著跃升），所有柱高均在 3..20px 范围。停录后 H1 恢复空闲琥珀卡且电平柱隐藏、红色像素 0。
  - 统计卡与最近行：存储徽章 `D_INFO_BG` 像素充足（≥575px）；待同步徽章随 `pending` 状态正确切换（`pending==0` 时绿底绿勾、`pending=7` 时杏色底同步图标，均实测像素命中）；存储细轨实测位于 `y=301`，数值文字墨底 `y=288`，**间距 13px（≥8px）**；最近行 `32×32` 徽章与状态 `pill` 在位（`已同步`／`待同步` 按文件同步态切换，读图正常）。统计卡/最近行均无新增点击拦截问题。
  - 视觉读图（`ReadMediaFile` 已逐张查看）：`2.16_h1_idle.png`、`2.16_h1_press.png`、`2.16_h1_paused_a.png`、`2.16_h1_rec_tone.png`、`2.16_home_porcelain_restored_l4.png` 等——布局对齐、圆角/描边/图标清晰、中文无豆腐块、无重叠或偏色。
  - **未自动验收项**：
  - `h1_low_bat_and_no_card_recent_row_hidden`：电池满电且 USB 供电，未做放电低电或拔卡物理注入；sim flows 对应分支已覆盖
  - `h1_physical_key3_double_resume_feel`：实体 KEY3 双击恢复/提示对应实体键手感未自动按键；暂停态“双击录音键继续”文案已截图读图确认，暂停/继续状态迁移经会话页真实触控通过

- **Part 2：通用五槽贴纸卡与 W1 贴纸卡列表实机验收（14 项通过，1 项未自动验收）**
  - 生产默认只显示 **2 张卡（W1 在前、汉诺塔在后），W2/W3 与占位“敬请期待”零出现**；同帧 BMP 用边框色 `D_LINE` 在非圆角处实测：卡 0 外框 `x=24..455, y=72..197`（宽 432、高 **126px**）、卡 1 外框 `x=24..455, y=210..335`（高 **126px**），两卡间距 **12px**；两卡 `n=2` 不滚动，页头右上无 `N 项` 副标题。
  - 徽章与贴纸：W1 徽章 `D_AMBER_SOFT` 杏色 `48×48` 实测外框 `(37,111)..(84,158)`，汉诺塔徽章 `D_BADGE_VIOLET_BG` 淡紫 `48×48` 实测外框 `(37,249)..(84,296)`；内嵌 `40×40` 贴纸真实绘制（内框非徽章底色像素分别 >860、互异颜色数 106／77，不是纯色块也不是回退线性图标）。W1 进度豆（未到时灰点）与汉诺塔 `MINIPEGS` 迷你三柱按真实模型绘制。
  - 零死区与真实触控导航：W1 与汉诺塔两卡内部各跑 `hgrid` 9×9 共 **81 点**（含徽章、贴纸、pill、进度豆/迷你柱、文案区），两卡均 `bad=0` 且 `ref` 为各自不同的整卡对象（装饰子对象 0 吞点击）。真实 `itap` 点 W1 贴纸徽章区与点 W1 卡体文字区均进入 `med` 吃药打卡页（截图读图确认 `‹ 小组件` 返回与睡前计划项显示），点底部导航「小组件」返回后 `hgrid` `ref` 精确回到原 W1 卡对象指针；真实 `itap` 点汉诺塔贴纸徽章区进入汉诺塔页。
  - 页脚与边界：两卡模式外侧页脚在卡 1 底 `335` 与导航顶之间（实测墨带 `y=373..384`），读图确认文案 **`录音优先 · 游戏静音 · 提醒规则不变`**；底部五项导航「小组件」高亮正确。进出 `med` 前后 `med status` 输出逐字节不变（`planVersion=17` 未动），SD `.OGG` 文件零丢失，`icovf=0`，窗口 `base_seq=307` 内 `new_resets=[]`、`twdt_nonfatal_count=0`。
  - 视觉读图：`2.16_widgets_2cards.png`、`2.16_w1_tap_sticker_to_med.png`、`2.16_hanoi_tap_sticker_to_hanoi.png`（后者亦为汉诺塔初始页）均清晰无重叠无豆腐块。
  - **未自动验收项**：
  - `w1_real_checkin_mutation_on_device`：为避免改动用户真实用药计划 v17 与打卡记录，实机未点真实吃药打卡/跳过按钮；W1 各状态进度豆/贴纸变体与模拟卡滚动联动由 sim scenes/flows 覆盖，实机验证 W1 真实计划卡面（下一项/时段豆/贴纸）与进入/返回页面

- **Part 3：汉诺塔玩法、触控与入口进度卡实机验收（12 项通过，0 未自动验收项）**
  - 三柱 **243/243 点**（A `x=52..143, y=88..217`、B `x=194..285`、C `x=336..427` 各 `9×9`）`hgrid` 全部 `bad=0`，三个 `ref` 指针互不相同且非空；柱杆/圆盘上部内框点阵同样 81/81 命中对应柱 `ref`。汉诺塔贴纸入口卡外观与汉诺塔页整体布局读图合格（与原型布局一致，难度选中 `4 层` 琥珀、撤销禁用态清晰）。
  - 玩法分支（全部用真实 `itap` 点击＋锁内 `hstate` 断言）：0 步时 `3/4/5/6 层` 切换 `n` 跟随且 `moves=0`；两拍 A→B（先 `sel=0` 后 `moves=1, sel=-1`）；同柱再点取消选中；`moves=1` 时切难度被锁（`n` 仍 4）；非法大盘压小盘 `try_move` 拒绝后 **保留原选中 `sel=0`、`notice=1`（非法提示）、`moves` 不变**；点空柱 B → `sel=-1, notice=2`；撤销后 `moves=0, hist=0`；重开首次点击仅进入二次确认（`cf=1, moves=1` 棋局不动），点柱取消 `cf=0`，两次点重开确认执行后 `moves=0, cf=0`。
  - 跨页保留与入口卡联动：`moves=1` 且选中 A（`sel=0`）时经底部导航离开到「桌面」再进「小组件」，汉诺塔入口卡实时变为 **`1 步`**（`4 层` pill 保留，`MINIPEGS` 迷你三柱同步更新，截图 `2.16_widgets_hanoi_inprogress_card.png` 读图确认）；从入口卡真实触控回汉诺塔页后（柱 A `ref` 指针精确一致）棋局 `moves=1` 保留而临时选中 `sel=-1` 已清，底部「小组件」高亮正确。

- **L3 通关特效时序、中断矩阵、浮层 z 序与换肤实机验收（30 项通过，5 项未自动验收）**
  - L3 时序（锁内原子 `hstate` 与原生串行突发）：3 层 7 步最少步完美序列 `[A→C, A→B, C→B, A→C, B→A, B→C, A→C]`；第 6 步后 `won=0, fx=0`；末手完成后起播确认（`won=1, moves=7`）：
    - **前交接段**：`fx=1, tmrp=0, layh=0, flyh=0`（飞冠可见）、`sch=0, scopa=0`（静态皇冠槽位在布局内但不透明占位）、`vis=14` 粒可见纸屑、`badbox=0`；
    - **交接重叠段**（`t≥500ms` 后静态皇冠亮而特效未停）：连续捕获 **7 个锁内原子样本**均为 `fx=1, tmrp=0, flyh=1, scopa=255, sch=0, layh=0`（活动皇冠已隐、静态皇冠 `opa=255` 点亮、FX 层仍在播）；
    - **自然收尾（`t≥1200ms`）**：无中断纯 FX 窗口与复测窗均实测收尾后 `fx=0, tmrp=1`（单例定时器回暂停）、`layh=1`、`vis=0`、`flyh=1`、`won=1`、`sch=0, scopa=255`；`2.16_hanoi_won_static_after_fx.png` 读图确认金冠（完美通关）＋`完美通关！7 步` 绿反馈条单行、文字无跳变、纸屑全清无残留。
  - **FX 中段实机帧**：在末手后同批立即 `ui snap` 捕获棋盘中段特效帧 `2.16_hanoi_fx_mid_real.png`：与静态通关帧棋盘区域差异像素 **2746**（>1000 硬阈值），`ReadMediaFile` 读图可见彩色纸屑与带星金冠在安全包络内（不碰柱标/页头/底部按钮、不越棋盘安全矩形），反馈条文字与静态帧位置一致；抓取返回后状态已自然收干净。纯游戏与纯 FX 多轮累计 **`spk_open` 硬件扬声器打开计数增量严格为 0**（`playErr=0`），从不弹游戏 toast（`desk_hanoi.c` 内零 `beep` 调用点）。
  - **FX 中断矩阵实机通过 6 类（均要求先确认起播 `fx_pre=1` 或前态满足，注入中断后验证统一幂等收尾 `fx=0, tmrp=1, layh=1, vis=0`，并再隔 ≥1.2～1.4s 确认不恢复重播）**：
    1. **撤销中断**：FX 中真实点「撤销」→ `moves` 退回 6、`won=0`、`fx=0`、层隐藏，1.4s 后仍不重播。
    2. **移出 C 盘回未通关**：FX 中点 C 选中顶盘再点 A 把盘移出 C 柱 → `won=0` 触发 `stop_celebration`，`fx=0`、层隐藏，1.4s 后不重播。
    3. **切导航离页再返回不重播**：FX 中点底部「桌面」离页立即 `fx=0`；再点底部「小组件」并**真实点汉诺塔贴纸卡**回汉诺塔页（`hgrid` 柱 A `ref` 指针精确匹配），`won=1`、静态皇冠 `scopa=255`，隔 1.4s 仍 `fx=0`。
    4. **熄屏与唤醒不重播**：FX 中 `screen off`（真实 `screen_pwr_set_on(false)` 路径）→ `fx=0` 收尾且 `pm scrOff=1`；`screen on` 唤醒后 `won=1`、静态皇冠在、`fx=0`，再隔 1.2s 不重播。
    5. **非破坏系统模态浮层覆盖／z 序／取消恢复**：FX 播放中通过设置行真实回调（`ui set 5`）打开「格式化存储卡？」确认层（开层距末手批量返回仅 `276.1ms`，估算 FX 年龄约 `446ms < 1200ms`，确为播放中被浮层中止而非自然结束）：`fx` 立即停止且 `pm ovly=1`（`desk_overlay_is_blocking` 为真）；浮层可见时在下方 A 柱/棋盘点对应屏幕位置 `(98,153)`、`(80,120)` 做真实 `itap` 注入触摸，下层游戏 `sel` 保持 `-1`、`moves` 不变、`won` 不变（**零穿透**，触摸被 `layer_top` 全屏遮罩拦截）；再用真实 `itap` 点左侧「取消」按钮坐标 **`(143,322)`** 命中取消回调（串口日志出现精确 toast 文案 `已取消，未写入存储卡`），取消后 `ovly` 回 0、`won=1` 静态皇冠保留、FX 保持 `idle` 不重播，且前后 `.OGG` 文件名集合与 `ls` 总文件数完全不变（**取消未写卡、零格式化副作用**，全程未执行 confirm）。
    6. **后台开录进入会话中止与恢复**：FX 中 `rec start` 开录使录音会话生效 → 在远早于 1.2s 时点观测到 `fx=0, layh=1`，`reclvl state=1` 录音正常；`rec stop` 停录后回汉诺塔页 `won=1, fx=0` 不重播，等待停录 toast 消散后后续测试不受影响。
  - **外观卡触控与暖瓷／石墨实机切换**：外观页暖瓷卡（卡 0）与石墨卡（卡 1）各 81 点 `hgrid` 均 `bad=0` 且为不同卡对象；真实 `itap` 点石墨卡切到石墨主题（NVS 经 `buzz_cmds` 服务任务保存），回主页 H1 深灰底像素 `(16,20,16)`（读图清晰、琥珀主按钮对比正常），汉诺塔页静态通关皇冠仍 `scopa=255`（`2.16_hanoi_won_static_graphite_l4.png` 读图正常）；再点暖瓷卡切回原暖瓷主题，主页背景像素恢复 `(247,247,255)`，`settings` `last save : ok`（恢复后原固件上亦复核暖瓷背景不变）。
  - 各 FX 正式窗口（含补充窗与中断矩阵窗）均实测 `new_resets=[]`、`twdt_nonfatal_count=0`、`icovf=0`、`spk_playErr=0`。
  - **未自动验收项**：
  - `fx_low_bat_abort_and_prevent_l4`：电池满电且 USB 供电，未做放电低电物理注入；sim flows 已覆盖 <15% 播放中中止与预发阻断
  - `fx_natural_med_reminder_overlay_abort_l4`：未改动真实用药计划 v17 或系统 RTC 强造提醒；同处 layer_top 且计入 desk_overlay_is_blocking 的手动格式化弹层已实测中止、遮挡拦截与取消恢复；用药浮层中止 sim flows 已覆盖
  - `fx_physical_key3_double_and_pwr_click`：实体键物理双击无生产 CLI 键值注入（BEECORD_UI_INJECT 仅注入触控指针）；会话激活/离页/熄屏/浮层中断路径已实机验证，实体键双击与 PWR 单击留用户复核
  - `fx_inpage_theme_change_abort_l4`：生产 UI 无留在汉诺塔本页内直接换肤的入口（换肤须先跳外观页，跳页已触发离页中止）；apply_theme 换肤中止条件已由 sim flows 覆盖
  - `power_overlay_over_hanoi_l4`：关机警告层需 PWR 长按 4.5s 实体键触发，未自动注入实体键避免误关机；sim 场景 hanoi-power-overlay 已覆盖 z 序

- **后台录音中游戏与 FX 无声音污染回放验收（6 项通过，1 项主观试听未自动验收）**
  - 测试文件 `REC_20261224_020812_E758.OGG`：先开始录音并退出会话页到汉诺塔桌面页（`desk_rec_is_active=false`、录音持续在后台，`reclvl state=1` 且 `pm recIdle=0`），记录开录提示音结束后的 `spk_open` 基线 `=1`。随后约 **40.2s** 内在游戏页连续打了 **4 轮 3 层 7 步完美通关并完整播放 FX**（锁内 `hstate` 直接观测到 `fx==1` 起播 **3 次**，确认 FX 在后台录音期间真实运行播放了动画），并穿插撤销、移动、非法提示与重开操作。
  - **硬件静音硬证据**：整个游戏＋FX 过程 `spk_open` 由 `1` 变为 `1`，**增量严格为 0**（4 轮各自相对基线增量序列 `[0, 0, 0, 0]` 全 0），`spk_playErr=0`、`icovf=0`；扬声器硬件从未因游戏/FX 打开过一次，且游戏全程无 toast。期间 `reclvl` 录音计时净增 **40,320 ms**，录音从未被暂停或打断。
  - **文件与回放客观校验**：`rec stop` 后日志 `recording done` 记录 `frames=2275, dur=45500ms, read_errs=0, encode_errs=0`（SD 读与 Opus 编码错误计数均为 0）。用 `get` 原样拉回 **256,817 B**（与文件大小完全一致），运行仓库 `tools/ogg_check.py`：**69 页全部校验通过**（serial `0xe758b29d`，seq `0..68`，直连型 CRC32 `0x04C11DB7`）。`ffmpeg` 解码为 16 kHz 单声道 PCM 实测时长 **45.49s**（与记录时长差 <10ms）；排除首尾各约 4s 后的游戏中段 50ms 窗 RMS 均值 **5.1**（最大 9.6，纯环境底噪水平，无提示音脉冲），窄带纯音能量占比峰值 0.0697（<0.15，无提示音窄带纯音结构）。旧 `.OGG` 零丢失、窗口 0 新增复位、0 TWDT。
  - **未自动验收项**：
  - `bgrec_user_subjective_audition`：客观证据链已自动核验（扬声器零打开、Ogg CRC、时长与无提示音频谱）；主观回放试听留用户最终复核

- **30s 自动熄屏 LVGL 暂停与空闲 3s 关麦验收（7 项通过，0 未验收项）**
  - 前置核对 NVS `screen_off : 30 s` 未改，LPM `effMask=0x03 / cap=0x03`（LVGL 暂停与空闲关麦使能位均开；2.16 `pmCompiled=0` 符合正式版不编 `PM_ENABLE` 的既有约定）。在一轮 3 层 FX **播完并回到静态皇冠态**后进入纯静置测试。
  - **零打扰 36s 静置单查窗口（期间零串口命令）**：最后一次 `screen on` 后立即纯睡 36s 再发唯一一次 `pm status`（及只读 `am`），实测 `scrOff=1`、`lvglPaused=1`、`lvglLp.paused=1`，`pauseCnt` 由 289 增至 **294**（自暂停发生）；麦由开转关：策略 `micOpen=0`、实时 `am mic_hwOpen=0`、`idleClose` 计数由 6 增至 **7**（`mic_close` 计数同步 +1、`idleClose_err=0`），同时游戏状态 `won=1` 保留、`fx=0` 未重播。随后 `screen on` 唤醒 `lvglPaused=0 / lp_paused=0 / scrOff=0` 正常恢复。该窗口 `new_resets=[]`、`twdt_nonfatal_count=0`。
  - **关麦延迟精确测量与重开验证**：另起独立窗口让最后一次 `screen on` 紧接睡眠，熄屏后用无显示锁的实时 `am status` 轻量轮询捕获 `mic_hwOpen` 1→0 时刻，实测相对 30s 自动熄屏点的关麦落地延迟为 **4.63s**（3s 空闲阈值由策略判定，关麦 I²C/codec 序列由 `power_axp` 任务 1Hz `lpm_service_mic_actuator_tick` 在下一执行节拍落地，落在 3s 后首个执行节拍内属设计行为）；多静置 2s 麦持续保持关闭不抖动。唤醒后执行 `rec start` 麦立即正常重开（`mic_hwOpen=1`、`mic_open_fail=0`）并可正常录停保存。补充观察：熄屏后极早（<1s）查询或高频串口查询会因泵 kick 使 worker 短暂处理消息再自暂停（`pauseCnt`/`resumeCnt` 同步递增），故以零命令纯静置窗口单次读数作为稳态判据，结论一致可靠。

- **内存／`diag`／稳定性长时审计（2.16 实机连续 1210.2s）**
  - 方法：独立后台脚本连续跑满 **1210.2s（计划 1200s）**，每约 30s 采样一次 `heap`（内部/总空闲、最小内部、`largest internal`）、`am status`（`spk_open/playErr`、麦开失败计数、内部余量）、`pm status`（熄屏/暂停状态、LP `pauseCnt/resumeCnt`、`micIdle` 熔断与连续失败计数、`micLp idleClose` 计数与错误数）、`ui hstate`（图标池溢出 `icovf`）、`model`（存储状态与文件数）和 `diag`（`max_seq` 复位序号），全部逐条写入 `soak_samples.jsonl`。有效堆内存样本数 **35** 个。
  - 活动强度：前 12 分钟循环执行换页（桌面/小组件/汉诺塔）、真实触控走子、周期性整轮 3 层通关与 FX、反复熄屏/亮屏低功耗进出（每轮熄屏留足时间触发空闲关麦与唤醒重开）以及暖瓷↔石墨切换（NVS 落盘路径），后段做稳态亮屏低频采样观察；结束时自动恢复暖瓷主题与亮屏主页。
  - 内存稳定性：内部 RAM 起始 109,160 B／结束 109,068 B，前段中位数 109,060 B／末段中位数 109,072 B，全程各采样点 `int_free` 最小值 109,000 B、`min_internal`（FreeRTOS 历史最低水位）最低值 107,096 B（起始 `min_internal` 107,096 B，水位未被深探）；总堆空闲起始 7,909,720 B／结束 7,909,240 B（前/末段中位数 7,909,564／7,909,676 B）。内部与总内存均无单调下降趋势（判据阈值：末段中位差 ≥ -8,192 B 内部 RAM、≥ -32,768 B 总堆，实测通过）。
  - 对象池／音频／看门狗与复位：全程图标缓冲池溢出计数 `icovf` 最大 **0**（64 槽池零溢出）；`spk_playErr` 增量 **0**、麦打开失败计数增量 **0**、空闲关麦错误增量 **0**、`mic_fused` 结束 **0**（空闲关麦未熔断，`micIdle consecFail` 全程最大 0）；LP `pauseCnt` 由 294 增至 685；窗口内 **`diag` 新增复位记录 0 条**（`max_seq` 保持窗口起点序号不变）、`bad_log_markers` 硬异常标记（`Guru Meditation`/`abort()`/`assert failed`/`Brownout`/`rst:0x`）**0 项**、非致命 TWDT 告警 **0** 次。
  - **如实保留的共享 I²C／PMIC 边界观察（该项目总项按约定仍不关闭）**：本 20 分钟窗口内串口日志仍出现既有共享总线瞬态告警行计数——`I2C timeout` **2** 行、`AXP read failed`／`PWR IRQ read failed` 类告警 **0** 行、`rtc read time failed` **2** 行（与 AGENTS.md 及 §2.28 已记录的 2.16 共享 I²C／PMIC／RTC 间歇异常一致）。上述瞬态重试未引发任何 SoC 复位、崩溃、录音异常、存储错误或关麦熔断，但**不据此声称 2.16 长期稳定性或共享 I²C／PMIC 总项已关闭**。

- **2.06 实机冒烟（11 项通过，0 未验收项）**
  - 2.06 刷入生产 `UI_INJECT=OFF` 测试镜像 `p5-prod-2.06` 后从 `factory` 启动：`diag` 最新 `slot=factory fw=0.5.10/641 board=2.06`（本轮最终干净冒烟窗口基线 `base_seq=46`），窗口内 `new_resets=[]`、`twdt_nonfatal_count=0`、无 panic/异常复位标记。
  - 手表主页与结束页 `ui snap`＋`get snap.bmp` 实机截图（`2.06_206_watch_home.png`、`2.06_206_watch_end.png`）均为 410×502 并读图正常：表盘大时钟、存储/待同步/最近录音三卡、底部 3 页分页点与提示文案清晰，**无桌面五项导航、无小组件/汉诺塔入口**；CLI `ui hstate` 与 `ui page hanoi` 均返回手表版 Usage 并以非零码 `0x1` 拒绝（不含 `hstate n=`、帮助文本不含 `hanoi`），与 `.map` 零相关符号一致。
  - 录制约 3.3s 短录音并正常停录保存：新增 `.OGG`（`REC_20261224_021442_2A25.OGG`，拉回 18,901 B）`ogg_check` **7 页 CRC 全过**，原 `.OGG` 零丢失；BLE `off → on` 到 `state=discoverable, running=yes` 再 `ble off` 到 `off/no` 干净关闭，并恢复原 `ble=off` 状态；结束内部空闲堆 **93,712 B** 量级正常。

- **测试后原固件与数据恢复（已执行并逐项核对通过）**
  - 关闭 L4 relay 后用 esptool 把双板原完整 `factory` 备份与原 `otadata` 备份逐段写回（先重新校验备份 sha256 与刷前备份一致，写后 `write_flash` 自带哈希与独立 `verify_flash` 全部通过），硬复位恢复原槽位启动；校验用的临时串口会话在核对完毕后已全部关闭、释放 USB 串口供正常使用。
  - 恢复后实测启动槽与版本：**2.16 回到 `slot=ota_1 fw=0.5.10/641 board=2.16`**（原 `0.5.10/641`），**2.06 回到 `slot=ota_1 fw=0.5.9/640 board=2.06`**（原 `0.5.9/640`）；恢复后主页截图确认 2.16 主题仍为原暖瓷（背景像素 `[247, 247, 255]`），NVS `screen_off` 保持原设置（2.16 `30 s`、2.06 `10 s`），原设置 `beep/mic_gain/rec_quality` 未改。
  - 数据完整性：2.16 用药计划 **`planVersion=17`、`maxSeq=12, ackedSeq=10, oldestSeq=5` 与测试前完全一致**（实机测试未点真实打卡动作、未改 RTC），两板刷前原有 `.OGG` **全部保留、零缺失**（`missing_old_ogg` 均为空），TF 卡存储总量不变。
  - 测试副产物如实说明：过程中为了验证录音启停与回放新增了若干短测试录音 `.OGG`（恢复后相对刷前基线新增计数：2.16 **12 个**、2.06 **3 个**；完整文件名清单见证据 `restore_verify.json`；恢复后 `ls` 总文件数 2.16 为 94（刷前 70）、2.06 为 9（刷前 2）），以及 `ui snap` 调试命令生成的 `/sdcard/snap.bmp` 截图文件——按“不擅自删除卡上文件”原则全部保留未删，用户可自行在列表或读卡器清理。`diag` 历史中保留了刷机与测试串口重开产生的若干 `reset=11(USB)` 记录（均 `reset=11(USB)`，无崩溃型复位记录）。

- **验收汇总与证据位置**
  - 合并去重后（各节断言名在组内唯一）非 soak 部分共 **100 个实测通过断言项、0 失败**；另有 **9 个未自动验收项**（低电物理放电/无卡拔卡未注入、实体 KEY3 双击/PWR 实体键手感与双击未自动按键、为避免改用户真实用药计划而未做实机打卡写动作与自然提醒弹窗强触发、关机警告层实体键长按未注入、本页内换肤无生产入口、后台录音主观试听待用户复核），已全部在上方各节逐条列明原因与对应 sim 覆盖；其中已自动完成的 L4 项目全部通过。
  - 持久证据根目录（位于 gitignored 的 `beecord/build/`，不入库）：`build/verify-h1-widgets-hanoi-l4-20261224/`：
    - `results/`：各阶段实测 `res_*.jsonl`／`.summary.json`、P2 同帧几何核对与合并表、`l4_consolidated_summary.json`、`restore_verify.json`（恢复后核对结果，归档时一并拷入）；
    - `build-audits/` 与 `build_size_facts.json`：5 组构建 `size.txt`、`summary.txt`、环境版本、`map-audit.txt`、`locks-after.txt`、`progress.log`；
    - `host-gates/`：`test_host` 最终日志、desk/watch sim `scenes/themes/flows` 与 `asan_desk_flows_904942c.log`、ASan 后普通复跑日志；
    - `l4-snaps/`：实机 AMOLED/手表抓屏 `.bmp` 与对应 `.png`；`audio/`：后台录音验收 OGG 及 2.06 冒烟 OGG；`serial-compact/`：去除纯 base64 长行后的串口会话日志（保留全部命令回显、提示符、`I/W/E (ms)` 时间戳行与 `diag` 输出）；`tools-used/`：本轮测试脚本、relay 与备份刷机脚本副本；
    - 原分区备份镜像与哈希清单保存在仓库外 `` `~/beecord-artifacts/h1w-l4-backup-20261224/` ``（含 `manifest.json`、`backup_summary.json`、`backups.sha256`）。
  - 本节记录开发版测试验收事实，**不构成已发布声明**；汉诺塔仍只在 2.16 开发主线开放（默认 `BEECORD_HAS_HANOI=1`），W2/W3 未进生产，2.06 未新增任何桌面/汉诺塔/小组件功能。

### 2.31 汉诺塔游戏页/贴纸入口卡与 L3 通关特效宿主仿真及 ASan 验收（开发版未发布，L4 实机已测见 §2.32，2026-12-24）

- **范围与接线**：`WIDGET_H1_HANOI_FIRMWARE_PLAN.md` Phase 4（Part 3）在开发主线落地（未 push、未发版）。新增 `desk_hanoi.{c,h}`（只编入 2.16 `BEECORD_HANOI_SRCS` 与桌面 sim `FW_SRCS`）；`desk_shell.h` 在 `DESK_PAGE_APPEARANCE` 后、`DESK_PAGE_COUNT` 前追加 `DESK_PAGE_HANOI`（原枚举值不变）；`desk_shell.c` 在宏内创建页面、`nav_update` 将 `HANOI` 与 `MED` 一样归 `widgets` 高亮、`refresh_theme` 调 `desk_hanoi_apply_theme`、`100ms model_timer` 经 `desk_shell_render` 调 `desk_hanoi_render`；`desk_console` 支持 `ui page hanoi`（帮助串纯 ASCII/既有字）。小组件列表默认生产顺序为 **W1（slot 0）→ 汉诺塔（slot 1）**（`BEECORD_HAS_HANOI=1`），两卡 `n=2` 不滚动、页脚 `录音优先 · 游戏静音 · 提醒规则不变`；`WLIST_POOL=4` 不变，模拟工具卡只在 `#ifndef ESP_PLATFORM` 内最多插入 `0..2` 张于 W1 与汉诺塔之间（`W1 + 2 mock + 汉诺塔 = 4` 卡上限），W2/W3 仍零生产入口、零占位卡。既有 Phase 2 多卡 flows 相应更新为生产双卡预期与 `mock_tools=1/2` 组合，并继续全过。
- **游戏页布局与命中几何（与 HTML 参考逐像素核对）**：页头高 `52/48`（modern/classic），左返回按钮高同页头、图标盒固定 16px 居中（`LV_SYMBOL_LEFT`）＋`小组件`（14px `FONT_SUBTITLE`／classic `FONT_CALLOUT`，`D_ACCENT`）——修正了 Montserrat symbol 标签盒仅约 9px 宽导致文字偏左 7px 的问题；右侧 `步数 X · 最少 M`（`FONT_CALLOUT`），后台录音/暂停时显示高 48px 透明按钮内嵌 34px `D_DANGER_BG` 胶囊（14px 线性 mic 图标＋`录音|暂停 mm:ss` label，点击 `desk_rec_show(true)` 只查看不停录；无录音时隐藏，meta 自然回最右）。内容区 column flex `pad_row=8`：棋盘 `flex_grow=1`（modern 实测外框 `y=72..236` 高 164、柱内内容高 `150`）、`pad_all=4`、`pad_column=6`，3 柱 `width=0, flex_grow=1`（实测柱宽约 `136.67px`），固定 `2px` 边选中只改色（`D_ACCENT` 边＋`D_AMBER_SOFT` 底）不跳动；柱杆 `top=4, h=ch-27`、底座宽 `72%` 位于 `ch-24`、标签高 18 贴底（`A/B` `D_TEXT2`、`C · 目标` `D_ACCENT`）；18 个圆盘槽（每柱预建 6 个复用）按 `width=40+11*size`、`barH`（n≤4:22／n=5:19／n=6:15）、`bottom=27+idx*(barH+gap)+(lifted?9:0)` 手动摆位，实测初始 A 柱底紫盘外框 `y=180..202` 与参考 PNG（内填 `181..200.5`）一致；所有圆盘/杆/底座/标签/徽章/反馈条/皇冠子对象全部 `clickable=false, scrollable=false`。反馈条高 32 单行、`s_win_crown` 18×18 用 `hidden`（未通关不占位，普通提示居中同 HTML）＋`opa` 0/255（通关飞行期 `hidden=false, opa=0` 占位）切换；完美通关用 `wicon_st_crown_perfect_18`（珊瑚宝石＋双小星），普通通关用 `wicon_st_crown_18`（纯金冠）。难度 4 按钮与操作 2 按钮高均 48；禁用直接用对象 `style_opa=107`（≈CSS `opacity:.42`）＋回调 `hanoi_can_change_level` 防御，**不用 `LV_STATE_DISABLED`**（避免 LVGL 默认主题禁用底色覆盖 `card2/active` 底色导致颜色偏蓝灰）。
- **玩法与临时态**：`peg` 点击处理逐分支对齐 HTML `hanoiTapPeg`（未选点空柱→`empty` 提示且 `s_sel=-1`；未选点非空柱→选中；再点同柱→取消；异柱 `OK`→清选择/提示，`ORDER`→保留原选中柱并 `notice=invalid` 且 `hanoi_try_move` 零改写；任意柱点击先清 `confirm_reset`）。`撤销` 先停 FX、`hist_count==0` 禁用视觉态；`重开` 在 `moves>0 && !won && !confirm_reset` 首次只进入确认态（棋局与步数不动），二次点击／0 步／通关“再来一局”立即 `hanoi_reset`；难度按钮在 `!hanoi_can_change_level`（`moves>0 && !won`）时只取消确认不改层数，允许时 `hanoi_init(n)`（3..6）。离开游戏页（`desk_shell_current()!=DESK_PAGE_HANOI`）或进入会话页（`desk_rec_is_active()`）统一在 `apply_theme` 与 100ms `render` 双路径清 `s_sel/s_notice/s_confirm_reset` 并停 FX，**模型棋局、净步数与 128 撤销栈跨页保留**。所有固定字符串 `fontcheck` 预检零缺字（`charset.txt` 未新增汉字；反馈条用 `FONT_MED_PLAN` 13px 与 `FONT_BODY_STRONG` 13b 均在字表内）。
- **L3 通关特效实现**：固定常驻 23 个特效相关 LVGL 对象＋1 个 33ms `lv_timer`（`create` 后立即 `lv_timer_pause`、永不删除）：`s_fx_layer` 为页面根下 `FLOATING` 子对象（覆盖棋盘＋反馈条矩形，z 序低于底部导航与全部 `layer_top` 提醒/系统/OTA/toast/熄屏层），内装 20 粒纸屑（`i%3==0` 为 `10×10`，其余 `8×12`，`radius=2`）＋1 个活动皇冠 `lv_image`（`s_fly_crown`），反馈条内另有 `s_win_crown`（已在上面计入 23：1 层＋20 纸屑＋1 飞冠＋1 静态皇冠）。相位全部用绝对毫秒 `t = lv_tick_get() - s_fx_t0_ms`（不数 tick，兼容 sim 50ms 步进）：
  - 纸屑数量完美 20／普通 16，哈希 `(i+11)*2654435761u`（`uint32_t` 回绕等价 JS `Math.imul`），发射中心取三柱热区实时屏幕中心 x；上抛段整数 ease-out、下落段线性插值，透明度按 `u` 0–5% 淡入、5–80% 保持 255、80–100% 淡出；每 100ms 按 `(t/100)&1` 在基色与预计算 20% 混白浅色间切色（仅变色时写 `bg_color`）。**每帧末端统一整数夹紧到棋盘内接安全矩形 `x∈[18, board_w-18-pw]`、`y∈[18, board_h-22-ph]`**（四边离棋盘外沿 ≥18px > 圆角 14px、底部留出标签区，数学上不可能越界或盖柱标/页头/按钮，无需 `CLIP_CORNER`）。
  - 活动皇冠不逐帧 `scale`（走 `RGB565A8` 快路径），按阶段离散切源 40px（`<380ms`）→28px（`380–455ms`）→18px（`≥455ms`）并同步对象尺寸；位置 `t<239ms` 从上方 14px 淡入（`opa` 0→255）就位，`239–500ms` 线性滑向 `s_win_crown` 槽实时屏幕中心（`opa=255`）；`t>=500ms` 隐藏活动皇冠并把 `s_win_crown` `opa` 设 255（槽位全程在布局中，文字零跳变）。C 柱各盘按 `delay=idx*18, dur=160ms` 做 ≤3px 回弹偏移（`s_c_bounce_dy` 数组参与统一 `layout_pegs`，不累积漂移，结束/中止清零归位）。
  - 统一幂等 `stop_celebration`：暂停定时器、`s_fx_active=false`、隐藏 `s_fx_layer`/`s_fly_crown`/全部 20 纸屑、回弹偏移清零并重摆模型标准盘位、失效静态皇冠 opa 缓存；随后 `render_hanoi_now` 按当前模型刷新静态终态（`won` 真则 `s_win_crown` `opa=255` 立即可见、反馈条 `ok` 绿条，否则普通反馈条与隐藏静态皇冠）。自然收尾 `t>=1200ms` 与所有中断共用这条路径。FX 定时器与 `render` 双重自检中断条件：离开页、`desk_rec_is_active()`、熄屏 `screen_pwr_is_off()`、系统阻塞层/用药提醒层/OTA 层/toast 可见、`!won`、电量 `<15`（`0xFF` 未知除外）、主题变更（另 `apply_theme` 每次必调 `stop_celebration`）。不 `trigger_activity`、不挂 `layer_top`、不弹 toast、不调用任何蜂鸣接口。
- **自查中修复的实现缺陷（均已复测）**：
  1. `s_win_crown_opa_cache` 原声明为 `uint8_t` 却用 `0xFF` 当失效哨兵——`0xFF` 与合法值 `LV_OPA_COVER(255)` 相等，导致 FX 中止后恢复静态皇冠 255 时被缓存相等跳过、普通通关静态皇冠透明（`hanoi-won-normal` 读图发现）。已改 `int16_t` 哨兵 `-1` 并复测读图确认。
  2. 难度按钮原用 `LV_STATE_DISABLED` 被 LVGL 主题禁用底色覆盖，改纯对象 `style_opa` 107＋handler 防御后颜色与 HTML 浅杏/浅灰禁用态一致。
  3. `lv_obj_add_flag` 在 LVGL 9.6 已标弃用（`-Werror` 拦截），改用 `lv_obj_set_floating`。
- **仿真工具增强（只改 `firmware/sim/`）**：`--ptr` 桌面符号目标 `op=16..35`（`h-a/b/c`、`h-undo`、`h-reset`、`h-d3..d6`、`h-back`、`h-reccap`、`card-med`、`card-hanoi`、5 个 `nav-*`、`home-recbtn`、`home-recdot`）在生效时刻按实时 `lv_obj_get_coords` 中心解析，目标或祖先 `hidden`／缺失记入 `s_ptr_failed` 并在末尾直接判失败退出（`SIM_POINTER_MAX_EVENTS` 提至 128）；`--expect-med-page hanoi`；`--expect-hanoi-moves/level/won/fx/selected/confirm/fb`；`--expect-nav-active`；`--expect-no-toast`；`--expect-beep-count N`（假后端 `beep_play` 与 `beep_play_tone` 统一计数）；`--expect-at ms:token`（循环每拍 `lv_timer_handler` 后检查，token 含 `h-fx-on/off`、`h-crown-fly/static`、`h-confetti-min/none`、`h-safe-box`、`h-med-open/closed`、`h-rec-live/flat`、`h-pressed`、`h-hitgrid-pegs`、`hitgrid-cards` 等，未触发到期即失败）；`--fx-stress N`（主循环后单调推进虚拟时钟执行 N 次真实 `near-win`→点 B→点 C 通关→交替 5 类中断循环，前后比较 LVGL 对象树总数与图标池 `used` 数）；sim `--act` 局部扩展码 `90`（用药提醒开关）/`91`（关机警告层开关）/`92`（`screen_pwr_set_on`）/`93`（定时 KEY3 单击真实 `ui_msg_post`）/`94`（电量注入）/`95`（后台假录音态注入）。纯静态预设全部经 `hanoi_init`＋标准序列 `hanoi_try_move` 真实合法构造（不伪造 `pegs/moves/history`）。
- **测试结果（本地实跑全过）**：
  - `make -C firmware/test_host test` 全绿（`fontcheck` 456 个非 ASCII 字符覆盖、`widget_icon_check`、`test_hanoi_model` 49,808 checks／0 failed 及既有全部套件）。
  - `make -C firmware/sim BOARD=desk scenes` **90 张 PNG**（`sim_scene_count()==90`：较 Phase 3 的 74 新增 16 个场景：`widgets-hanoi`、`widgets-hanoi-progress` 与 14 个游戏页场景，含 `hanoi-won-normal`、`hanoi-near-win`、`hanoi-restart-confirm`、`hanoi-empty-notice`、`hanoi-recording`、`hanoi-med-reminder`、`hanoi-power-overlay`、`hanoi-screen-off` 等），`themes` 暖瓷／石墨各 **90 张**全过（清理输出目录残留后实测计数）。
  - `make -C firmware/sim BOARD=desk flows` **104 次 `ui_sim` 执行 + 1 次 `cmp -s` + 45 个 `--expect-at` 时刻检查点全部通过**（其中本阶段新增 **41 次** `ui_sim` 流程：两拍合法/取消/空柱/非法保留选中/撤销/重开两段确认与取消/通关一键再来/难度锁定/后台录音提示与胶囊查看会话/6 层选中点阵；5 导航与卡往返高亮映射；FX 时序/安全包络/自然终态与静态 `hanoi-won` BMP **逐字节完全一致**（`cmp` 通过）/FX 中点阵/50 次压力＋100 次换肤；以及上列全部中断矩阵分支与低电预发阻断）。既有 flows 零回退。
  - 命中网格：`h-hitgrid-pegs` 在 FX 播放中（`t=450` 且同帧 `h-fx-on` 为真）三柱 9×9 共 **243/243** 点全部命中柱热区按钮本身（FX 层/纸屑/飞冠 0 抢占、0 死区，只搜索命中树不派发事件故棋局不变）；静态 6 层选中态同样 243/243；生产双贴纸卡 `hitgrid-cards` **162/162** 全命中整卡（装饰子对象不吞点击）。
  - 压力与池/对象守恒：`--fx-stress 50 --theme-cycles 100`（交替完美/普通通关与撤销/再来/离页回页/换肤/熄屏唤醒 5 类中断）结果 **`objects=547/547`、`pool=57/57`（预热三主题＋跨页导航色键后零增长）、`overflow=0`、`bad=0`**，结束时 FX `idle`、定时器 `lv_timer_get_paused()==true`、层隐藏、静态皇冠按模型 `won` 显示。图标池在汉诺塔＋主页三主题色键下峰值 `used=57`（64 槽容量余量充足）。
  - 静音与提示音边界：所有纯游戏与纯 FX flows 断言 `beep-count==0`（游戏和特效全程 0 次 `beep_play`/`beep_play_tone` 调用）与 `--expect-no-toast`（游戏与 FX 自身从不弹 toast）。后台录音中 KEY3 单击停录属录音核心控制：实测 `rec` 转为 `idle` 且停录由 `ui_rec` 弹系统 toast「已保存」（伴随录音停止提示音计数 +1，非游戏音），FX 按既定“toast 可见即中止”规则停住并立即露出静态皇冠、不离开游戏页——符合核心录音优先原则。
  - `make -C firmware/sim BOARD=watch flows` 通过。
  - **ASan**：`make -C firmware/sim BOARD=desk clean all SANITIZE=1`（`-j8`）干净重编后，以非受限 Python 直接子进程传 `DYLD_LIBRARY_PATH=/opt/homebrew/lib` 执行全部 **104/104** 条 desk flows **全过（0 AddressSanitizer 错误、0 期望失败）**，且 Python 内逐字节比对 `fx-settle-final.bmp` 与 `hanoi-won-static.bmp` 相等（`bmp_cmp_ok=True`）；随后已恢复正常构建并复跑 104/104 全过。
- **截图读图核验（已逐张 `ReadMediaFile`）**：`widgets-hanoi`（暖瓷／石墨双贴纸卡对照 `prototype-desktop-widgets-hanoi-porcelain.png`、`prototype-desktop-widgets-hanoi-sticker-graphite.png`）、`widgets-hanoi-progress`（`12`＋`步`＋真实迷你三柱盘色）、`hanoi`（对照 `prototype-desktop-hanoi-graphite.png`）、`hanoi-selected`／`hanoi-invalid`（对照同名参考 PNG）、`hanoi-won`（对照 `prototype-desktop-hanoi-won-porcelain.png`）／`hanoi-won-normal`（普通金冠变体）、`hanoi-six`、`hanoi-recording`（胶囊＋后台录音文案）、`hanoi-med-reminder`（提醒层在 `layer_top` 盖住游戏且 `录音中 · 仅显示提醒，不播放提示音` 静默提示正常）、`hanoi-power-overlay`（关机警告全屏盖住游戏）、`hanoi-restart-confirm`（弯引号无缺字）、`hanoi-empty-notice` 及 FX 中段帧（对照 `prototype-desktop-hanoi-celebrate-porcelain.png`）均已读图核验：卡框/徽章/贴纸、圆盘色与堆叠、选中抬起与 2px 琥珀边、反馈条单行居中/皇冠变体、按钮禁用态、页头与五项导航均对齐，中文无豆腐块。迷你三柱经逐行像素比对与参考图完全一致（仅 RGB565 末位舍入差异）。
- **L4 实机结果（2026-12-24 已执行，详见 §2.32）**：三柱 243/243 与入口卡 81/81 点零死区、玩法全分支、跨页保留、FX 前交接/交接重叠/1.2s 自然收尾、6 类可自动中断与非破坏模态浮层 z 序及真实触摸取消、后台录音 `spk_open` 增量 0 与 OGG/PCM 校验、FX 后 30s 熄屏 LVGL 暂停与 3s 空闲关麦、暖瓷/石墨切换恢复及 20 分钟内存/`diag` 审计均已实机通过；用药自然提醒浮层、关机警告实体键长按、低电物理放电、本页内换肤入口与实体键物理双击未自动注入（已明确列为未验收，sim 对应场景已覆盖）；用户主观回放试听留复核。本节及 §2.32 均不表示已上线。

### 2.30 首页 H1 固件宿主与仿真验收（开发版未发布，L4 实机已测见 §2.32，2026-12-24）

- **范围与基线**：`WIDGET_H1_HANOI_FIRMWARE_PLAN.md` Phase 3（Part 1）在开发主线 `desk_home.c` 落地 H1（未 push、未发版；已发布正式版 `0.5.10` 仍是旧主页）。时钟 `64px` `FONT_DISPLAY`（classic `FONT_TIMER`）与外框高度函数返回值均未改。
- **实现要点与几何实测**：
  - **外框修正**：原 `content`（`pad_row=10`）内 spacer 高度 `1` 且位于 stats 与 recent 之间，使 5 个子项产生 4 个 `10px` 间隙（总需求 `351px` > 容器 `340px`），导致最近行被下推 10px 至 `y=334`、底部 10px 被裁。H1 改为 `content pad_row=0`、各块 `margin_top=10`、spacer 基础高度 `0`＋`flex_grow=1` 精确对应原型 `gap:10px`＋`margin-top:auto`：现代常态实测主按钮 `158..234`、统计卡 `244..314`、最近行 `324..388`（全高 64px，底距导航顶 12px）；低电态提醒条 `158..198`（40px）、主按钮 `208`、统计卡 `294`、最近行隐藏，与参考 PNG 逐项一致；classic `84/68/62/54`、最近行贴底 `392`（底距导航顶 12px）。
  - **按压态**：主按钮固定 `1px` 边（空闲边色同底色不可见，切态内容宽度不跳）＋`LV_STATE_PRESSED` 状态样式：空闲 `D_ACTION_PRESSED`（暖瓷 `F5A623`→`E0961A` 实测）＋圆底 opa `31→51`；录音卡 `D_DANGER_CARD_PRESSED`（暖瓷 `F8DAD8`／石墨 `472125` 实测）＋1px `D_RECORDING` 边；暂停 `D_NOTICE_CARD_PRESSED`（暖瓷 `FCE4B4` 实测）；无卡不可用 `D_CARD2`（`ECECEF` 实测）。零定时器。
  - **暂停修正**：`BUZZ_REC_STATE_PAUSED` 独立分支显示 `已暂停 · mm:ss`／`双击录音键继续`、`D_NOTICE_BG`＋`1px D_ACCENT` 边＋`D_NOTICE_TEXT`、圆底 `D_ACTION`＋22px `DESK_ICON_PAUSE`（`D_ON_ACTION`）；副文案统一 `FONT_CAPTION`（11px，`text_opa=COVER`），`fontcheck` 零新增字（H1 固定文案全在词表内）。
  - **电平微柱**：固定 `98×20` 容器（无 flex 布局、手动摆位）内 20 根预建 `3px` 圆角柱（`radius=2`、`x=i*5` 步距 5、`y=20-h`、高 3～20px、活动色 `D_RECORDING`）。由 100ms `model_timer` 驱动的 `desk_home_render` 内部按 `lv_tick_get()` 200ms 节流（不新建 timer/任务），仅在“当前页为主页＋`!desk_rec_is_active()`＋亮屏＋无系统阻塞/OTA/用药提醒/toast 浮层＋`RECORDING`”时读窗口峰值 `buzz_recorder_level_peak()` 推入 20 槽环形历史并只改变化柱高（进入活动态首拍用当前峰值预填整环，截图无半排零柱）；暂停/离前台/浮层时一次性压平为 `3px` `D_CONTROL_BORDER` 灰线并停刷（柱高与颜色均做脏缓存，稳态后续 0 LVGL 调用）。点击语义不变：空闲校验存储后 `ui_rec_request_toggle()`，录音/暂停中 `desk_rec_show(true)` 回会话页查看。
  - **统计卡与最近行、顶栏**：统计卡高 62/70 不变，右上 `28×28` radius 10 徽章（存储挂载 `D_INFO_BG`＋SD `D_INFO_TEXT`／未挂载 `D_AMBER_SOFT`＋ALERT `D_NOTICE_TEXT`；待同步未挂载 info 同步／`pending>0` `D_AMBER_SOFT`＋`D_NOTICE_TEXT` 同步／`pending==0` `D_SUCCESS_BG`＋`D_SUCCESS` 勾），标签 `FONT_CALLOUT` 12px、数值 `FONT_DESK_BODY_STRONG` 16b（宽 148 `LONG_DOT`）；存储底部 `4px` 细轨（`D_CARD2` 轨、`D_SYNC` 填充，`bottom` classic `4`／modern `8`），`--expect-home-grid` 断言轨道顶减数值行底 `>=8px` 全过；统计卡与最近行根及子对象显式 `clickable=false`。最近行左 `32×32` `D_CARD2` 徽章＋18px WAVE（未挂载切 ALERT，`D_TEXT2`），右 24px `pill`（`✓ 已同步` 绿底绿字／`待同步` `card2`＋`text2`，无文案时 pill 容器隐藏）。顶栏换 `14px DESK_ICON_BT`（已连接 `D_SYNC`／窗口 `D_ACCENT`／关闭 `D_TEXT2`）＋原状态文字（12px `FONT_CALLOUT`），`%` 标签固定宽 34px 右对齐防跳动。
  - **图标池与共享缓冲安全**：`ICON_BUF_POOL` 最终扩至 **64 槽**（保留池满计数与 `used_count`）。核实 `desk_icon_recolor` 原地改共享 `draw_buf` 像素会串色，故 H1 与 `desk_wcard` 线性图标统一用带 `(icon,color)` 缓存脏检查的 `desk_icon_update`（切池内缓冲指针、不改像素）；形状切换全部预建多 `lv_canvas` 切 `hidden`。实测：单主题池 `used=22～24`、暖瓷↔石墨 100 次换肤后 `used=39`、三主题循环（`classic→porcelain→graphite` 两轮）后 `used=50`，`overflow` 恒为 0（64 槽余量充足）；100 次换肤 LVGL 对象数 `465/465` 不变（及既有对照 `431/431`）。
- **测试结果（全部本地实跑）**：
  - `make -C firmware/test_host test` 全绿（`fontcheck` 439 个汉字/符号覆盖、`widget_icon_check`、汉诺塔模型 49,808 checks 等）。
  - `make -C firmware/sim BOARD=desk scenes` **74 张 PNG**（`sim_scene_count()==74`；清理 `shots/` 根目录历史残留旧 PNG 后实测 74 张——更正 §2.29 中“76 张”系 `ls shots/*.png` 多算了 2 张残留旧图，实际 Phase 2 场景数已为 72）、`themes` 暖瓷／石墨各 **74 张**全过；`flows` **63/63** 全过（较 Phase 2 的 45 条新增 **18 条 H1 flows**，含按压 hex 背景断言、KEY3 双击暂停/恢复、微柱 `active/flat/hidden`、最近行显隐、低电/无卡/全同步、9×9 网格零死区（经 `lv_indev_search_obj` 验证 81 点全部命中主按钮本身）、三主题池检查与 100 次换肤）。
  - `make -C firmware/sim BOARD=watch flows` 通过。
  - **ASan**：`make -C firmware/sim BOARD=desk clean all SANITIZE=1`（`-j8`）干净重编后，经非受限 Python 直接子进程传 `DYLD_LIBRARY_PATH=/opt/homebrew/lib` 执行全部 **63/63** 条 desk flows **全过（0 AddressSanitizer 错误、0 期望失败）**；随后已恢复正常构建并复跑 63/63 全过。
- **截图读图核验（布局改动必做）**：`home`、`home-recording`、`home-h1-paused`、`home-low`、`home-h1-all-synced` 在暖瓷/石墨及 `home`/`home-h1-paused` 在 classic 下已逐张 `ReadMediaFile` 对照 `prototype-desktop-home-h1-porcelain.png`、`prototype-desktop-home-h1-recording-porcelain.png`、`prototype-desktop-home-h1-paused-porcelain.png`、`prototype-desktop-home-h1-low-porcelain.png`、`prototype-desktop-home-h1-graphite.png`、`prototype-desktop-home.png`：各外框 y 坐标逐项相等，电平 20 柱起点 `x=313`、右缘 `411`、底边 `y=206`（柱底局部 `y=20`）与参考图一致，暂停 20 颗灰豆位置一致，统计徽章、SD 细轨、最近行徽章与状态 pill、顶栏 BT 图标对齐；无偏色、无重叠、无豆腐块（最近行文件名比参考图长系 sim 假后端文件 ID 命名差异，未触碰 pill）。`BLE` 标签字号按实测参考墨盒高修正为 12px（`FONT_CALLOUT`）。
- **L4 实机结果（2026-12-24 已执行，详见 §2.32）**：H1 空闲/按压色、触控开录、会话暂停回主页 `已暂停 · mm:ss` 与 20 柱压平静止、恢复与电平红条及测试音响应、统计徽章状态切换与细轨间距、最近行徽章与 pill、暖瓷/石墨切换恢复与 20 分钟图标池 `icovf=0` 内存审计均已实机通过；低电/无卡物理隐藏与实体 KEY3 双击手感未自动注入（sim 已覆盖低电/无卡分支，暂停文案已读图核对），实体键手感留用户复核。本节不表示已上线。

### 2.29 2.16 通用五槽贴纸卡与 W1 贴纸卡固件宿主/仿真验收（开发版未发布，L4 实机已测见 §2.32，2026-12-23）

- **范围与基线**：本地开发主线（未 push、未发版）落地 `WIDGET_H1_HANOI_FIRMWARE_PLAN.md` Phase 1～2：通用五槽 Feature Card 组件 `desk_wcard.{c,h}`（固定 `126px` 卡高、`48×48` 徽章底座＋`40×40` `RGB565A8` 贴纸 `lv_image`、标题＋`pill`＋`›`、大状态＋次级说明＋右侧 `Visual`、单行说明，全部子对象 `clickable=false`/`scrollable=false`，对象一次性预建、按脏检查更新、徽章按压 `D_CARD2`＋下沉 `1px`）与 `desk_widgets` 新 W1 贴纸卡／多卡列表。生产可见卡仍只有 W1；`W2/W3` 与模拟工具卡不进目标固件（mock 工具卡代码整体在 `#ifndef ESP_PLATFORM` 内）。汉诺塔入口卡待 Phase 4 接入；已发布正式版 `0.5.10` 仍为旧 W1 卡面，本节结果不表示已上线。
- **W1 数据与卡面逻辑**：`allDone`（`cur == NULL && missed == 0 && time_ok`）切 `st-med-done` 笑眼绿勾贴纸，其余用 `st-med` 常态贴纸（含错过、时间未确认、时间异常均不切笑眼）；进度豆按可见时段映射（`TAKEN/SKIPPED` 及全终态无错过混合→绿实心，含 `MISSED`→主题红实心，`PENDING/SNOOZED` 与未全终态 `PARTIAL`→琥珀圈 `D_AMBER_SOFT`＋`2px D_ACCENT` 边，`UPCOMING`→`D_CONTROL_BORDER` 灰点，时间无效→空心灰圈）；`>5` 个可见时段切 `64×8` 迷你条（内填充 `pct*64/100 × 8`、绿色 `D_SUCCESS`）。到点 `cur` 选择跨天宽限优先、仅未全终态（`final_count < item_count`）时段并取首个命中，再回退首个 `UPCOMING`。
- **列表规则与几何实测（`lv_obj_get_coords` 断言）**：`1～2` 卡 `scrollable=false`、卡间距 `12px`、外侧页脚钉底；`≥3` 卡 `LV_DIR_VER` 单列滚动、间距 `8px`、外侧页脚隐藏且列表末子对象内收页脚显示（不 reparent）、页头副标题显示 `N 项`、未滚时第 3 卡露出高度现代主题（暖瓷／石墨）实测 `48px`（断言容差 ±3px 通过）、classic 实测 `56px` 通过。第 3 卡露出区可直接点击进入对应页，滚到底后第 3／第 4 卡点击与内收页脚显示均通过。
- **宿主测试**：`make -C firmware/test_host test` 全绿（含 `fontcheck` 21 个新增汉字覆盖、`widget_icon_check` 10 张 `RGB565A8` 贴纸资产校验、`test_hanoi_model` 49,808 checks／0 failed、既有各套件与 Ogg 双向校验）。
- **LVGL 仿真与 flows**：
  - `make -C firmware/sim BOARD=desk scenes`（72 张 PNG；当时输出目录残留 2 张旧 PNG 使 `ls` 计数显示 76，已在 §2.30 更正）与 `themes`（porcelain／graphite 各 72 张 PNG）全过；`make -C firmware/sim BOARD=desk flows` **45/45** 全过（新增 12 条 W1 贴纸卡与多卡列表 flows：贴纸图标／主文案／进度豆区域点击、按下松手点击、3 卡现代 48px 与 classic 56px 露出断言、点露出区第 3 卡→列表页、点第 2 卡→同步页、拖拽滚动后点第 3／第 4 卡到目标页、`wcard-med-done` 100 次换肤对象数不变且图标池零溢出）。
  - `make -C firmware/sim BOARD=watch flows` 通过；`--theme-cycles 100` 在 `wcard-med-done` 上对象数 `431/431`（及对照场景 `451/451`）不变，`desk_icons_pool_overflow_count()==0`。
  - **ASan**：`make -C firmware/sim BOARD=desk clean all SANITIZE=1` 干净重编后，desk **44/44** 条 flows 全部通过（0 AddressSanitizer 错误、0 expectation 失败；其后新增的第 45 条 classic peek flows 已在普通构建通过，后续 Phase 4/5 全量 ASan 将一并覆盖）。本机环境要点：Homebrew `libSDL2` 为 `sdl2-compat`，在 ASan 进程下 `dllinit` `dlopen("libSDL3.dylib")` 失败会弹模态 `NSAlert` 假死；需设 `DYLD_LIBRARY_PATH=/opt/homebrew/lib`，且因 SIP 会剥离 Apple 签名 `make` 进程的 `DYLD_*`，须由非受限 shell 或 `python3` 直接把该环境变量传给 `ui_sim` 子进程（本次用 Python 解析 `make -n ... flows` 命令列表逐条带超时直跑）。
- **截图读图核验（布局改动必做）**：`wcard-med-due`（及 `widgets-med`）、`wcard-med-partial`、`wcard-med-missed`、`wcard-med-done`、`wcard-med-6slots`、`wcard-med-paused-time`、`wlist-sim-3cards/4cards` 在暖瓷与石墨（部分含 classic）下已逐张 `ReadMediaFile` 对照 `prototype-desktop-widgets-med-sticker-porcelain.png`、`prototype-desktop-widgets-med-done-sticker-porcelain.png`、`prototype-desktop-widgets-three-preview-porcelain.png`：卡 0 顶 `y=72`、2 卡次卡顶 `y=210`、3 卡次卡顶 `206` 与第 3 卡顶 `340` 露出至 `388`（48px）、`title`/`pill`/`big`/`sub`/`desc` 基线位置、徽章 `(37,111) 48×48`、进度豆起点 `x=403` 与 `y=134`、页脚与导航位置均对齐；贴纸无偏色、无 alpha 黑边，中文无豆腐块。期间修复两处自查缺陷：`desk_page_head_create` 返回的是 `meta` label（原误当 `head` 容器导致页头标题/右侧 meta 样式未刷新）与 `body` 纵向 flex 行距误写为 `pad_column`（已改 `pad_row=4`）；另避免用原地改像素的 `desk_icon_recolor` 处理共享池缓冲，统一用 `desk_icon_update` 切缓冲。
- **L4 实机结果（2026-12-24 已执行，详见 §2.32）**：生产双贴纸卡（W1＋汉诺塔）几何、徽章与贴纸绘制、整卡与徽章/贴纸区零死区、W1 进入/返回 `med` 与计划零改动、汉诺塔入口卡与跨页进度联动、暖瓷/石墨切换恢复、内存审计及 2.06 生产测试镜像冒烟均已实机通过；为避免修改用户真实用药计划未在实机执行打卡写动作（各状态进度豆/贴纸变体与多卡滚动手感由 sim scenes/flows 覆盖）。本节不构成发布声明。

### 2.28 2.16 BLE 百次射频启停与下载同步禁关复验（2026-12-23）

- **对象与串口纪律**：2.16 正式版 `0.5.10 / build 641`（`ota_1`，设备名 `BCD-A0B6`），`board=2.16` 核对通过。测试在单一连续串口会话内完成；开串口触发的已知 `reset=11(USB)` 计入基线（等 ≥11s 落盘稳定后再开始），阶段内 `diag history` `nextSeq` 不变，无新增 SoC 复位。
- **连续 100 次 BLE 射频启停：通过 100/100**：
  - 每次 `ble off` 等至 `state=off / running=no`，`ble on` 等至 `state=discoverable / running=yes`；关耗时均值 **0.164s**（min 0.128／max 0.308），开耗时均值 **0.150s**（min 0.124／max 0.204）。
  - 100 次循环内 **0 新增 1Hz 电池采样失败**（`pwr` 的 `err` 计数维持基线 1 不变；该次失败发生在开串口复位后约 5.8s 的开机初始化段）、0 `power:`／RTC 告警日志、0 `PANIC`／看门狗／BOD／`Backtrace:`。结束后自动恢复 `ble off`。
- **下载中同步禁关实机命中：通过**：
  - 测试自动录 60s 临时 WAV（1,916,972B，共 8558 块，`chunkLen=224`）作负载，不占用用户录音；三次禁关验证均发生在下载中段（前约 6%～21% 进度区间）。
  - 下载中发 **2 次 REPL `ble off`** 均被底层拒绝：BLE 保持 `state=connected / running=yes`，设备 `sent` 526→1163→1764，客户端连续序号块 475→1200→1800 持续增长。
  - **同步页真实按钮点击事件**（`ui ble` → LVGL 点击回调 → `buzz_cmds_set_ble(false)`）同样被拒绝：BLE 保持连接，`sent` 1764→6282，客户端接收块 1800→6325。
  - 实时截图（`ui snapusb`）经读图核对：同步页按钮灰置显示 **“同步中，暂不可关”**，顶部“正在同步／连接与下载期间保持蓝牙开启”，画面捕获时进度 **90%**。
  - 中止与清理：客户端在设备已收完全部 8558 块（41.323s）、正处于等待 `DL_END` 确认阶段时发协议 `DL_ABORT`（返回 `status=2`，未发 `DL_END_REQ`，未打同步标记），随后 `FILE_DELETE` 返回 `status: ok` 删除临时 WAV。收尾核对：`ls` 与测试前 **70 个文件逐文件名与大小完全一致**、`pending=0` 不变、设置与用药计划（`planVersion=17`、`maxSeq=10` 等）不变、BLE 恢复 `off`、屏幕恢复熄屏低功耗（`reqMode=1`、`cap=0x03`）。
- **如实保留的电源／I²C 边界观察（稳定性总项仍不关闭）**：
  - 两轮在下载外的 BLE 广播窗口／活动转换瞬间观察到少量瞬态 I²C 重试：百次启停轮测试后接一次 `ble on`＋CLI `list`＋`ble off` 与跳页后，`I2C_DIAG` 由 `[4,0,4]` 变为 `[11,5,6]`，单次 REPL `pwr rails`／`pwr detail` 各失败一次（`sampleErr=259`、`ADC=FF` 为 `0x30` 读失败占位，同帧 `DCDC=0F001228466400` 正确；1Hz 缓存采样 `err` 未增加），随后恢复。禁关轮在下载开始前广播窗口（up 91.76s）有 1 次 `PERCENT` 读取失败跳过当次 1Hz 采样（之后 `pwr` 的 `err` 计数保持不变，全程 `133 ok / 1 err`），另在录音中有 1 次 `PWR IRQ read failed` 自恢复；下载与禁关验证期间无 `power:` 告警。
  - 禁关轮结束后的 15s 恢复观察（4 次间隔 5s 采样）`pwr detail` 全部 `rc=ESP_OK sampleErr=0`、`ADC_VALID=0x3D`、`ADC_DEBUG=0`、`DCDC=0F001228466400`，`pwr rails` 全部 `drift=0`；全程无轨漂移、无欠压／异常复位。
  - `ui snapusb` 本次导出耗时约 37s，期间每约 5s 出现一次 `Backtrace:`（共 6 次）——与本文 §2.15 记录的 `ui snapusb` 触发告警级看门狗诊断打印（只告警不重启，诊断回溯不走 `esp_log` 故未被日志级别屏蔽）一致；6 次全部落在 `BEGIN/END SNAPUSB` 区间内，下载阶段本身未出现 `Backtrace:`。导出 BMP 字节数精确（691,254B）且读图完整。
- **证据位置**（本机未跟踪 `beecord/build/` 目录）：
  - 百次启停与首跑会话：`build/verify-ble-p5-20261223/`（`ble_cycles.jsonl` 100 行全 ok、`serial_full.log`、`report.json`；首轮提示符解析中断归档在 `attempt1_prompt_parser_bug/`）。
  - 禁关专项与恢复观察：`build/verify-ble-guard-20261223/`（`report.json`、`serial_full.log`、`sync_guard_snapshot.png/.bmp`、`client_stdout.log` 与测试脚本）。

### 2.27 v0.5.10 联合发布与 Studio 播放位置/用药误报修复验收（2026-12-23）

- 最终源码 `cabe0c918310cfadd27c83b63e7dbc575a3e48ac`（tag `v0.5.10`）。Studio `0.5.10 / build 18`，双板固件 `0.5.10 / build 641`。
- 本地门禁：`test_host` 553 checks 0 失败（`gcc-16 -Wall -Wextra -Werror` 亦全量通过）；SwiftPM `swift test` 411 项（12 环境跳过）0 失败；发布工具单测 24 项 OK（3 跳过）。`fd13dac` 的 CI `firmware-host-test` 因测试数组初始化触发 Linux gcc `missing-braces` 失败，已由 `cabe0c9` 改为 `memset` 修复。
- CI/发布工作流：`mac-test` run `51247676673`（首次 15 分钟 macOS runner 排队取消后重跑 `completed success`）、`firmware-build` `51247676619`、`firmware-host-test` `51247676753`、预检 `app-update-release-check` `51247739038`（重跑后两 job 均通过）、`studio-release` `51251073810`、ModelScope 10 资产镜像 `modelscope-mirror` `51256259420` 均 `completed success`。
- 资产/签名/渠道：10 项资产在 ModelScope 直连与自有 `/dl/` 固定 URL 匿名下载逐字节一致，`SHA256SUMS.txt` 全过，清单结构与远程 Ed25519 签名、DMG enclosure Ed25519 签名均独立验签通过；App/DMG codesign 与 `spctl` `Notarized Developer ID` 通过（本地重跑 `stapler validate` 出现 Apple CloudKit 网络超时，CI 内 `stapler staple`/`validate` 已通过，挂载后 App 本地 `stapler validate` 亦通过）。Release 公开为 Latest 后匿名 `releases/latest` 元数据、清单下载与 GitHub 资产 200 复核通过。`channels/stable.json*` 与 `channels/appcast.xml` 已切到本次原始字节并四/多 URL 核验。
- 2.16 线上 OTA：正式线上渠道下从 `0.5.9 / build 640 (ota_0)` 升到 `0.5.10 / build 641 (ota_1)` 耗时 470.754s，首启确认、设置一致、SD 70 项文件保留、用药计划与计数（`planVersion=17, storeEpoch=1, maxSeq=10, dropped=2`）保留。**2.06 实机线上 OTA 本轮未执行**（按用户决定只测 2.16，2.06 生产签名包/合并镜像/CI 已验）。
- 播放位置补偿验证：回环原样 `PlayerEngine` 测得 `Progress.position` 与送达输出设备音频时差由约 `+0.11s` 收敛至 **平均 `+0.0095s`（std 4.6 ms）**；蓝牙耳机上的主观试听留给用户复核，agent 未代听。
- 生产 Studio：经真实 Sparkle 菜单从 `0.5.4 / build 17` 升级并重启为 `0.5.10 / build 18`（PID 10748→13124），28 个基线库/用药文件哈希不变、Keychain 两条目存在、偏好键保留（仅 Sparkle 时间与窗口位置键变化），再次菜单检查显示 `You’re up to date!` 并正常关闭。微雪页本轮未修改（公开页 0.5.8，0.5.9 修订仍待审核）。

### 2.26 v0.5.9 / build 640 稳定性与熄屏省电固件发布与双板线上 OTA 验收（2026-12-23）

- **发布范围与构建**：tag `v0.5.9` 指向提交 `0610d2d975b4afb93e03816abb3234116b9729eb`（合并远端 Windows 计划文档 `5340fa7`，合并后 `firmware/`、`tools/`、`apps/` 与发布准备提交 `8d3ee44` 逐字节无差异，镜像与该源码一致）。2.06 用 IDF v5.4.4（镜像 `0x1d1000`＝1,904,640 B，SHA-256 `6d2a4222…43564f`），2.16 用 IDF v5.5.6（镜像 `0x2c1000`＝2,887,680 B，SHA-256 `500620d5…17ee9`），均在全新 `build/release-0.5.9-*` 目录用 `BEECORD_OTA=ON` 和生产 RSA-3072 密钥构建；`espsecure verify_signature --version 2` 通过，两板 lock 文件与 `CMakeLists.txt` 构建前后 `git diff` 为空。USB 合并镜像（各 12,656,640 B）与官方 v0.5.8 合并包拼法逐字节同构并逐段校验。宿主 `make -C firmware/test_host clean` 后 `make test` 全过，清单校验脚本 7 项单测通过。
- **正式版 PM 编译配置**：P2 轻睡在 build 638 触发首拍真轻睡后 USB Serial/JTAG 不可恢复断链安全门禁，按批准预案在 `LPM_P2_LIGHT_SLEEP_GATE_OPEN=0` 关闭 bit2；v0.5.9 正式版进一步从 2.16 `sdkconfig.defaults` 移除 `CONFIG_PM_ENABLE`／`CONFIG_FREERTOS_USE_TICKLESS_IDLE`／`CONFIG_PM_PROFILING`（`sdkconfig` 确认 `# CONFIG_PM_ENABLE is not set`，ELF 确认不含 `__wrap_vApplicationSleep`／`__wrap_esp_light_sleep_start`，保留 TX 的 `__wrap_i2s_channel_enable` 与门禁常量）。实测 2.16 `cap=0x03`、`pm mode 1` 默认 `effMask=0x03`；`pm` 输出中 `cfgMax/cfgMin/cfgLS=-1` 为 `PM_ENABLE` 未编译时源码固定打印的哨兵值（非轻睡开启）。
- **CI、资产与渠道**：`firmware-build` run `51225914669`、`firmware-host-test` run `51225914655` 通过；本轮 `apps/` 零改动，按用户确认跳过 mac-test（run `51225914595` 已取消，不记为通过）；tag 触发的 `studio-release` run `51226932751` 已取消（`completed/cancelled`），未生成 DMG 或改 Appcast。采用“draft 传 7 资产→镜像→固定版本三侧核验→设 Latest→切 stable”零空窗顺序：镜像 run `51227128629`（`firmware_only=true`）通过；7 项资产在设为 Latest 前已在 `/dl/` 与 ModelScope 直连完整下载并通过 `SHA256SUMS.txt`（`202d60be…d7c1`）、`validate_firmware_manifest.py` 和用 Studio 内置公钥做的独立 Ed25519 验签；本机直连 GitHub 资产 CDN 因本地网络超时未下通（与 v0.5.8 记录相同），GitHub 字节由镜像 runner 全量下载核对及 Release 元数据 `digest` 确认。`stable.json`／`.sig`（SHA-256 `19c31a39…561c`／`03a733cc…4f27`）已上线，ModelScope 与 `/dl/` 同字节；`appcast.xml` 保持 `0.5.4 / build 17`（`7b400bfa…d8f3`），切换前备份在 `build/channel-backup-pre-v0.5.9/`。
- **切渠道前本地生产签名 BLE OTA（`testRealBLEFirmwareUpdate`）**：
  - 2.06 官方 0.5.8/618（`ota_0`）→0.5.9/640（`ota_1`）用 **399.281s** 通过首启健康确认；设置逐字不变、原 SD 0 文件保留、测试文件全删净；此前在 b640 上还完成 `am miccycle 20`（`ok=20 fail=0`，`create=1` 句柄单例）、10 次播音内部堆无泄漏（drop 292～308 B）、`rec stop` 幂等连按不误起录（往返 0.69s）。
  - 2.06 在 b640 上的物理按键回归（用户在场按指定序列并确认手感“都正常”）：串口捕获 9 个离散 `keyd` 事件与操作序列 1:1（6 `click`＋2 `double_click`＋1 `long_press_1.5s`），单击起录→双击暂停（90ms）→双击恢复（10ms）→长按 1.5s 标记（`value=1`）→单击停止保存→两次 PWR 屏幕切换（各 20～40ms）→静置后再起停；无漏键/重键，0 panic/assert/brownout，`GPIO0`/`GPIO10` ISR 无降级（唯一 `not mapped` 为 2.06 无 KEY3，正常）。测试产生的 2 段录音已 BLE 删除并核对 SD 回到原 0 文件。
  - 2.16 官方 0.5.8/618（`ota_1`）→0.5.9/640（`ota_0`）用 **580.536s** 通过（`failures=[]`）：设置、`SD 70` 项与用药计划 `v17` 保留，`miccycle 20` `ok=20 fail=0`（`create=1`）、10 次播音堆 drop 252B、停止往返 0.56s 且幂等，`rails=(0,0,0)`、`saveErrors=0`、0 panic，测试文件清理后 `ble off`。
- **真实生产线上 OTA（`testRealBLEOnlineFirmwareUpdate`，生产 `stable.json` + 固定版本包 URL）**：
  - 2.16 官方 0.5.8/618（`ota_1`）→0.5.9/640（`ota_0`）用 **464.383s** 通过（`LIVE_ONLINE from=618 to=640`，包 SHA-256 `500620d5d51bfec80330ddda705713c15934abac07b945bc9242da7d52917ee9`）：`reset=3(SW)`、`slot=ota_0`、`idle`，设置逐字不变、`SD 70` 项完全一致、`storageTotal=63833325568` 不变、用药计划 `storeEpoch=1 planVersion=17 maxSeq=10 unsaved=0` 不变，`rails=(0,0,0)`、`saveErrors=0`、0 panic/brownout/assert，BLE `INFO_GET` 与 `LIST` 小页通过（`listTotal=32`）。原始脚本仅 `cfgLS==0` 一条断言因 `PM_ENABLE` 未编译输出 `-1` 哨兵误报，已在源码核对并另存 `build/verify-v0.5.9/online-ota-2.16-verified.json`（原始结果 JSON 未改）。
  - 2.06 官方 0.5.8/618（`ota_0`）→0.5.9/640（`ota_1`）用 **330.695s** 通过（`failures=[]`）：`reset=3(SW)`、`slot=ota_1`，设置逐字不变、原 SD 0 文件不变，`rails=(0,0,0)`、`saveErrors=0`、0 panic/brownout/assert，升级后 BLE `INFO_GET`/`LIST` 通过并恢复 `ble off`。证据 JSON 与串口日志在 `build/verify-v0.5.9/`（`online-ota-2.16-*`、`online-ota-2.06-*`）。
- **微雪发布与边界**：微雪更新前确认 0.5.8 已公开（后台与真实浏览器公开页均为 0.5.8，非外部缓存的 0.5.1 旧页）；0.5.9 已更新正文与双板合并镜像、经保存草稿与重载验证正文逐字一致、服务端 `sha256`／`size`／`product_ids` 与默认绑定均正确，随后勾选授权并提交审核，页面显示 `已提交审核`、后台标签 `待审核 1`（项目卡同时有 `待审核` 与 `已发布` 徽标）。公开页已实测仍展示已发布的 `0.5.8`；**微雪 0.5.9 状态为“已提交审核，待官方审核”，不得写成已公开**。截图与套装在 `../docs/beecord/waveshare-upload-10/`。
- **仍未完成的项**：外接电流表 `pm mode 0` vs `mode 1` 熄屏稳态 mA 比值（本次仅有通勤自然放电参考：`07:40:25`→`09:10` 纯电池约 1.4～1.5h，电量计 100%→94%，纯电池末段 9 个样本平均 `vbat=4075.0 mV`、`flags=6027` 确认熄屏/无 BLE/未录音，`dieTemp` 约 29.9°C；估算平均电流中值约 40 mA、区间约 30～50 mA，非仪器读数且缺 `mode 0` 对照）；AMOLED 功耗 A/B、2.16 长期稳定性与既有共享 I²C／PMIC／RTC 间歇异常仍未关闭；`mac-test` 本轮未运行；2.06 的 `keyd` 改动已随本版在 2.06 实机按键回归中验证。

### 2.25 P2 PM/轻睡非默认灰度、安全门禁触发与门禁关闭（build 638 实测 → build 639 门禁关闭）（2026-12-23）

- **结论一句话**：P2 框架（`PM_ENABLE`/`TICKLESS_IDLE`、集中 PM 锁、显式 `esp_pm_configure`、`pm mode 0/1/2` 运行时切换、`pm autotest` 无人值守回退）已实现；
  灰度过程中实锤了“为何一直没轻睡”的两个独立根因（I²S TX `APB_FREQ_MAX` 锁常持、`keyd_poll` 10ms 周期延迟唤醒），并把它们与 P1b 改进一起保留；
  但当根因解除后设备首次真正进入 `esp_light_sleep_start`，**立即触发既定安全门禁（USB Serial/JTAG 断链且设备侧 EP0 不可自恢复、串口彻底失联）**。
  因此按批准预案 **P2 bit2 已门禁关闭**（build 639 `LPM_P2_LIGHT_SLEEP_GATE_OPEN=0`，`cap=0x03`，所有档位 `cfgLS=0` 恒不进轻睡）。
  **build 639 已过宿主测试、双板串行编译，并已于 2026-12-23 早晨在用户物理断电重上电恢复 USB 串口后刷入 2.16 `ota_0`，上机自动验收全部通过**（恢复现场与实测数据见 §2.25.8）。

#### 2.25.1 构建、版本与哈希边界

- 构建命令（均隔离子 shell、`BEECORD_OTA=ON` 签名镜像，严格先 2.06 后 2.16 串行）：
  - 2.06：`. ~/esp/esp-idf/export.sh` 后 `idf.py -B build/diag-power-2.06 -DBEECORD_BOARD=esp32_s3_touch_amoled_2_06 -DBEECORD_OTA=ON build`（`sdkconfig` 保持 `CONFIG_PM_ENABLE` 未开）。
  - 2.16：`. build/hardware-probe-2.16/toolchains/idf-tools/activate_idf_880a203.sh` 后 `idf.py -B build/diag-power-2.16 -DBEECORD_BOARD=esp32_s3_touch_amoled_2_16 -DBEECORD_OTA=ON build`（`sdkconfig` 为 `CONFIG_PM_ENABLE=y`、`CONFIG_FREERTOS_USE_TICKLESS_IDLE=y`、`CONFIG_PM_PROFILING=y`、`CONFIG_PM_DFS_INIT_AUTO` 未开）。
  - 全部阶段两个 `dependencies.*.lock` 与 `firmware/CMakeLists.txt` 保持 `git diff` 为空；每次刷机仅写 2.16 `ota_0`（`0x410000`），未刷 2.06 设备、未格式化 SD、未删用户文件。
- 关键镜像 SHA-256（`FW_VERSION "0.5.9"`）：
  - **build 637（最后完整矩阵验收通过的基线，归档可回刷）**：`beecord/build/fw-history/b637/beecord-amoled-2.16.bin` = `4b5d4ffb91a243e7823b3fa56283fabd2e47fa11fca1d996c4678e55af54f628`。
  - **build 638 首次 `p2_verify` 版**（含 `--wrap` TX 静默与 `is_enabled` 防重复 disable）：`608a2e48958bd781d7ca7c53e0a19a8cbc194658f322d2cd86b9a09ef280db09`（2.06 同源码构建 BIN `89a83391211e5e9ffb4ed7b6abe35b34699f6ed0a237b5f56b94e2786f17d036`）。
  - **build 638 最终刷入版（门禁触发时设备所跑版本，后被 b639 取代）**：`7cb163559181e45862bd86843e1faf890654456d6ea8766a6d7811165db41e4e`（同源码 2.06 BIN `a4a54ac856ec76016f53b1cd2ef5aec1d41e17707348aa9572d29d91ac2c31e6`）——含 `--wrap` TX 静默、麦同步双参数、`keyd` 事件化空闲与纯计数 `pm idlestat`，不含已删除的 `ls_once`/地址探针。设备已由 `autotest` 自动回退到默认 `mode 1`。
  - **build 639（P2 门禁关闭版，已刷入 2.16 并通过上机验收，见 §2.25.8）**：`beecord/build/fw-history/b639/beecord-amoled-2.16.bin`（`0x2d1000` = 2,953,216 字节）= `47bc71f021ee1b1621eb3801a4eec661beb9e91e1c664331fd969e2fa38182c6`；2.06 BIN（未刷）= `0796b0fcc981cad380278a32221e1b03892a5b06e674de5f17c6107d58e0995d`。
    该镜像与本地提交源码一致（文档提交不改 C 代码与 `sdkconfig`），宿主 `make -C firmware/test_host clean` 后 `make -C firmware/test_host test` **38 个测试程序全部通过**（含新增 `keyd_is_quiescent`/`same_cnt` 饱和与双参 `policy_mic_sync`/TX 静默单测）。

#### 2.25.2 已通过的实机 P2 框架与 `mode 0/1` 安全验证（build 638 阶段实测）

- **默认档不轻睡与自动回退保险**：
  - 开 PM 未处理 TX 锁的首版实测：默认 `reqMode=1 effMask=0x03 cfgLS=0`（不开轻睡）；`pm autotest 35` 进 `LP_TICKLESS`（`cfgLS=1 cfgMin=160`）后 35s 自动回 `mode 1`（`cfgLS=0`），`boot_id` 242→242 零复位，轨 `drift=0 fixOk=0`、`saveErrors=0`、`I2C_DIAG` 增量全 0（结果存本机 `build/p2_stage_abc.json`）。
  - `608a2e48...` 版 `p2_verify.py`（单串口会话、reader 线程收字节）通过项：默认 `mode 1 cap=0x07 effMask=0x03 cfgLS=0 cfgMin=240`；SD 起始 62 项与原始快照逐文件大小完全一致；
    `idleClose` 与 `txQuiesce` 1:1（`1/1`）；空闲时两把 `i2s_driver` 锁 `count` 均为 0、`NO_LIGHT_SLEEP` 锁计数为 0；播 `beep t 1000 120 60` 后 `spk open=1/0f err=0`、播完 TX 再次释放（`i2s` `count=[0,0]`）。
    （该脚本 `A_no_i2s_disable_error_spam` 单条判失败属**断言过严**：唯一一条 `E i2s_common ... channel has not been enabled yet` 出现在播音 `set_fmt` 内 `audio_codec_data_i2s.c:648` 固定的播前预 disable，不是我们的空闲静默发出——我们的 `board_audio_quiesce_idle_tx` 加 `is_enabled` 预检后自身 0 条 `i2s` 错误日志。）
  - 同一轮还实测通过：
    - `pm autotest 40` 到期自动回 `reqMode=1 effMask=0x03 cfgLS=0 cfgMin=240 cfgMax=240`（`autoLeftSec=0`），窗口前后 `boot` 计数无新增、无 `PANIC`、轨 `drift=0`、`saveErrors` 0→0；
    - `pm minfreq 80` 对照后自动回退且恢复 `minfreq 160`（`minFreqTarget=160 cfgMin=240`）；
    - 手动 `pm mode 2`（进 `LP_TICKLESS`）→ `pm mode 0` 立即 `cfgLS=0 cfgMin=240`、`lpm_cpu_max`/`lpm_no_ls` 自有锁全释放、亮屏后 `lvglPaused=0` 且 `micOpen=1` → 回 `pm mode 1`；
    - `mode 2` 亮屏 `ACTIVE` 态集中持双锁（`cpuMaxHeld=1 noLSHeld=1`）且 `cfgLS=0`（亮屏不轻睡语义正确）。
  - 该轮在 Stage E 首次 `ui snapusb` 处中断：**原因是测试脚本 25s 超时不足**（`691254` B BMP 的 Base64 约 921KB，在 115200bps USB 串口控制台约需 80s 输出），设备端并未花屏或异常；脚本超时前未执行任何 `rec start`，**P2 全程未产生任何测试录音文件，SD 保持原始 62 项未动**。

#### 2.25.3 “为什么一直没真轻睡”根因链（逐层实锤）

1. **第一层：TX `APB_FREQ_MAX` 锁 100% 常持，连 PM `SLEEP` 模式都进不去**。
   - 早期开 PM 版 `pm locks`（`p2_stage_abc.json`）：`SLEEP time_us=0`、`light_sleep_counts:0 reject:0`；两个 `i2s_driver` 锁 `Total_count` 均为 3，但第一把 `count=0`（`Time=16.7s/48%`）、第二把 `count=1`（`Time=34.8s/100%`）。
   - 源码闭环：`bsp_audio_init` 开机 `i2s_channel_enable` 使能 TX/RX 并各持 `APB_FREQ_MAX` 锁；ESP32-S3 未定义 `SOC_I2S_HW_VERSION_1`，关麦 `enable(IN,false)` 只 disable RX；`set_fs(IN)` 每次开麦把 TX disable 再 enable（所以两把锁 `Total_count` 同步增长），而 TX 引用计数从开机起始终回到 1 不释放。
   - 处置：`board` 级 `--wrap=i2s_channel_enable` + `board_audio_quiesce_idle_tx`（`is_enabled` 预检）后，`pm locks` 实测空闲两把 `i2s_driver` 锁 `count` 全为 **0**。
2. **第二层：BSP 覆盖放弃改 `--wrap`（仓库卫生）**。本地复制 BSP 加接口的覆盖虽能被 CMake 选中且 2.06 不受影响，但组件管理器把 `dependencies.esp32_s3_touch_amoled_2_16.lock` 写成 `type: local` 和本机绝对路径，并改写 `direct_dependencies`；故弃用覆盖、还原 lock，改用 `--wrap`（最终 ELF 确认含 `__wrap_i2s_channel_enable` 且 `2.06` ELF 无 wrap，上游 BSP 源文件纯净）。
3. **第三层：`keyd_poll` 10ms `vTaskDelayUntil` 使 `xExpectedIdleTime` 恒为 1 tick，tickless 从未调用 `vApplicationSleep`**。
   - TX 锁释放后 `pm locks` 出现 `SLEEP` 模式 `Time(us)` 增长（窗口占比实测 **79.24%**，一次 15.6s 窗口达 **89.1%**），但 `light_sleep_counts` 与 `reject_counts` **始终为 0**。
   - 源码/反汇编确认：`Mode stats` 的 `SLEEP` 行只表示 PM 锁全释放、PM 模式切到 `PM_MODE_LIGHT_SLEEP`（CPU 频率档位降到 `min_freq`），可能处于 `esp_pm_impl_waiti` 的 `WAITI`，不等于进入 `esp_light_sleep_start()`；`Sleep stats` 计数器只在 `vApplicationSleep` 真调 `esp_light_sleep_start()` 时递增。ELF 反汇编确认 `prvIdleTask` 仅在 `xExpectedIdleTime >= 3` 时 `callx8`（字面池已指向 `__wrap_vApplicationSleep`），`pm idlestat` 实测 `vsCalls` 窗口增量为 **0**。
   - 只读延迟链表遍历（`pm delayed` 临时诊断，测后已移除）6 帧快照实锤：**`keyd_poll` 每帧 `wakeVal == tick + 1`（`wakeRelTicks=1`）**；idle 探针（恒返回 `true`、不改 `can_go_idle`，测后已移除）10.6s 统计：两核 idle pass 约 134.6/104.5 Hz，排除 `uxTopReadyPriority!=0` 后 `dt < 3` 共 **2290** 次、`dt >= 3` 为 **0** 次。`keyd_gpio.c` `KEYD_POLL_MS=10` 就是永远把下一个任务唤醒截止卡在 10ms 内的源头。
   - 其它周期任务周期（`delayed` 快照）：`pwr_key` 约 100ms 级、`rtc_clock`/`power`/`med`/`buzz_cmds` 均 1Hz（`wakeVal` 步进 +100 tick），LVGL 暂停后 `lvgl` 任务进入 `sus` 不在延迟链表；`esp_timer` 活跃链表为空（`pm timers` 0 行），`iot_button` 未链接进 ELF。
4. **负面实验记录（均如实记录，错误方法已删除）**：
   - **绕过 tickless 直接调 `esp_light_sleep_start`**：临时 REPL `pm ls_once 50` 在调度器未挂起、未持 PM `s_switch_lock` 临界区下直接调 `esp_light_sleep_start()`，命令只回显后设备无任何输出，约 10s 后看门狗自复位恢复启动；随后 `diag history` 出现 **`[254] reset=4(PANIC)`（`rtc=2026-12-23 03:13:34`，区别于前后的 `reset=11(USB)` 开串口/刷机复位）**，重启后 `ota_0` 正常启动、设置/轨/SD 完好。该方法已永久从代码和命令表删除。
   - **idle 钩子返回 `false` 扰动 PM**：临时 `idleStat` 钩子返回 `false` 时，`freertos_hooks.c` 的 `esp_vApplicationIdleHook` 令 `can_go_idle=false` 直接提前返回，**跳过了 `esp_pm_impl_idle_hook()` 与 `esp_pm_impl_waiti()`**，导致 `rtos` 锁不释放、`SLEEP` 模式占比变 0%、idle 空转到约 30 万次/s。后改为返回 `true` 才确认原 PM 流程不变；最终提交连该临时钩子也已移除，只保留纯计数 `--wrap`。
   - **切档误重开空闲麦**：原 `set_mode`/`set_mask` 重置 `mic_idle_armed` 后经 `policy_mic_sync(false)` 把已关麦重开再 3s 后关（表现为 `mode 2` 进入后约 5.3s 才开始无锁窗口）。双参数 `policy_mic_sync` 与 `mic_reopen_required` 修复后，`mode 1→mode 2` 实测 `idleReopen` 增量 **0**、`idleClose` 增量 **0**、`i2s` 锁立即 `[0,0]`。

#### 2.25.4 触发 P2 安全门禁：`keyd` 事件化后首拍真轻睡使 USB Serial/JTAG 不可恢复断链

- 前置状态（build 638 `7cb16355...`，单串口会话内）：`ble off`、用药提醒弹窗不受影响地仅关提示音（`pwr medmute on` 用于防测试窗口提示音打断）、默认 `pm mode 1`、`screen off`，成功进入 `LP_PREP`（`scrOff=1 lvglPaused=1 micOpen=0`，`cfgLS=0`），随后 `pm`/`keylvl`/`pm idlestat`/`pm locks` 均正常返回并稳定运行（含 10s `mode 1` 静置窗口）。
- 随后执行 `pm autotest 35`（成功返回 `pm` summary）：`time.sleep(1.0)` 后紧接着的下一条 `pm` 在 20s 超时内**收到 0 字节**（串口彻底静默）。
- macOS 内核 `com.apple.usb` 日志（`log show --predicate 'subsystem == "com.apple.usb"'`）给出精确断链时刻与原因：
  - `03:32:21.673`：`AppleUSB20HubPort@01120000: AppleUSB20HubPort::resetAndCreateDevice: failed to address device, disabling port` 与 `terminateDevice: destroying 0x303a/1001/0101 (USB JTAG/serial debug unit): hardware connection lost`，同时 endpoint `0x82` 报 `transaction error`；
  - `03:32:22.783` ～ `03:32:28.475`：Mac 在约 8 秒内自动重试 7 次 `createDevice`/`setAddress`，每次 `AppleUSBXHCICommandRing::setAddress: completed with result code 4`（USB 事务错误，设备对地址 0 的 `SET_ADDRESS` 不应答），每次 `failed to address device, disabling port`；
  - `03:32:29.645`：`AppleUSB20HubPort@01120000: AppleUSBHostPort::disconnect: persistent enumeration failures`——Mac 正式放弃 port 2 并销毁 USB 设备节点（`/dev/cu.usbmodem11201` 消失；2.06 在 `/dev/cu.usbmodem11101`、同 hub `@01110000` 全程未受影响）。
- 失败后主机侧恢复尝试（全部安全、不碰 2.06 与供电）：
  - `ioreg` 与 `libusb` 读 VIA Labs `USB2.0 Hub`（`0x2109:0x2817`）标准 `GET_STATUS`：port 2 `wPortStatus=0x0103`（`conn=1`、`en=1`、`pwr=1`、`susp=0`）——设备物理连接与 D+ 上拉仍在，端口已使能，但 EP0 无应答；
  - 对 hub **port 2** 单独发标准 `PORT_RESET`（多次）及 `CLEAR_FEATURE(PORT_ENABLE)` 后再 `PORT_RESET`，返回 0、port 状态仍 `0x0103`，Mac 未再创建 USB 设备；读取 hub 描述符确认 `wHubCharacteristics` bit0=1（ganged 电源切换），**明确不对 hub 端口做 `PORT_POWER` 断电以免误伤同组设备**，也未做任何物理拔线。
  - BLE 侧恢复核查：设备 `ble` 事前已设为 `off`，6s bleak 扫描（周边共 9 台 BLE 设备）无任何 `BCD` 广播，无法经 BLE 下发重启或设置。
- 结论：这是 **ESP32-S3 USB Serial/JTAG 控制台外设在无 `NO_LIGHT_SLEEP` 保护（`USJ_NO_AUTO_LS_ON_CONNECTION=n`）且驱动无轻睡恢复流程下进入 `esp_light_sleep_start` 的外设级失效**——正是 Goal 预定的“轻睡唤不醒/串口无法恢复”安全门禁事件。此后串口与 esptool 均无法连接 2.16，物理 SoC 复位前无法在无人值守条件下重刷或清除 RAM 标志，故未硬闯、如实记录。

#### 2.25.5 门禁发生当时（03:36）的 2.16 设备现场、安全评估与数据/设置核对（存档）

- **SoC 运行状态安全（非变砖、非黑屏锁死）**：`autotest 35` 回退计时由 `power_poll_task` 1Hz 循环顶部的 `lpm_service_background_tick()` 检查（`power_axp.c:1010`），且每次 `esp_light_sleep_start` 有定时唤醒保底唤醒调度。门禁发生约 35s 后设备已自动切回默认 **`pm mode 1`**（`effMask=0x03`、`cfgLS=0`，熄屏 `LP_PREP`、LVGL 暂停、麦空闲关闭、不进入轻睡），至 03:36 已脱离轻睡约 3 分多钟。触摸、PWR（PMIC IRQ 100ms 轮询）、KEY3 按键路径与屏幕显示独立于 console REPL 任务，物理按 PWR/触摸可正常亮屏使用。
- **NVS 设置与 SD/计划未受影响**：失败前已核对 `settings` 为 `mic_gain 33.0 dB`、`beep on`、`screen_off 30 s`、`last save: ok`；`ble` 为 `on-demand / state: off / running: no`；`diag power` `saveErrors=0`、`saveOk=1`；`pwr rails` 为 `0x80..85=0F0012284664 drift=0 fixOk=0 fixFail=0`；SD 为原始 62 项（28 个用户录音及边车等），P2 全程未录新文件、未删用户文件、未格式化。用药计划 `planVersion=17` 存于 NVS 未改动。
- **唯一遗留 RAM 态（重启即清零）**：测试用 `pwr medmute on`（纯 RAM 静态变量 `s_diag_suppress`）在串口断线前未来得及关回。已读源码核实它**只包住 `target_play_beep` 的 `beep_play(BEEP_EVT_MEDICATION)`**（`med_service.c:1590`），即**仅把用药提醒提示音静音，屏幕提醒卡片/弹窗 `target_publish` 照常发布、打卡交互不受影响**；且不落 NVS，**一次 SoC 重启自动清零恢复提示音**。
- **诊断记录中的历史 boot**：本机 `diag history` 中出现的 `reset=11(USB)` 均为 esptool 硬复位或打开串口预期复位；非预期复位仅两次，均已解释并处理：`[254]` 是临时 `ls_once` 错误直调轻睡接口导致的看门狗 panic（命令已删），以及 633 早期未关 `CONFIG_BSP_ERROR_CHECK` 时的 `es7210` assert（§2.20 已修复）。`keyd` 修复后至 `autotest` 前的 `mode 1` 运行期未见 panic/brownout。

#### 2.25.6 晨起第一步恢复（用户物理操作）与随后自动接续

> 状态更新（2026-12-23 07:30 后）：本节恢复步骤已由用户执行完成，build 639 已刷入并通过上机验收，实测结果见 §2.25.8。以下内容保留为恢复前的存档说明。

- **为什么需要用户一次物理复位**：2.16 的 USB Serial/JTAG 外设需 SoC 复位重新初始化才能恢复 `/dev/cu.usbmodem*` 与 esptool；`medmute` 静音标志也只有重启才清零。Mac 侧 port reset / 禁用复位与 BLE 扫描均已试过无效（见 §2.25.4），无人值守下无法自行闭合这一步。
- **请用户醒来后先做这一步（2.16，约半分钟）**：
  1. **长按 PWR 10～15 秒松开，再短按 PWR 开机**（强制断电后重新开机，等价一次完整 SoC/PMIC 冷启动）。若该操作后屏幕仍不亮或电脑仍无 `usbmodem` 串口节点，再执行：**拔开电池 >10 秒 → 插回电池 → 插回 USB**，然后长按 PWR 10～15 秒松开、短按开机。
  2. 这一步完成后：`medmute` RAM 标志自动清零（用药提示音恢复）、默认以 `pm mode 1`（`cfgLS=0`）启动、USB Serial/JTAG 重新枚举（串口路径若变为其它 `/dev/cu.usbmodem*`，agent 会先读应用头核对板型为 2.16 再操作，绝不碰 2.06）。
  3. 完成后告诉 agent 一声“2.16 已重启插回 USB”，或直接让 agent 检查串口。
- **agent 接续动作（已备好归档 BIN 与脚本，无需用户再操作电脑）**：
  - 先用 esptool 读应用头/版本确认目标端口确为 2.16，并核对 `diag history` 最新复位原因（预期本次物理复位为 PMIC 断电类记录，非窗口内新 panic）与 SD/设置原值。
  - **首选**：刷入门禁关闭版 **build 639**（`beecord/build/fw-history/b639/beecord-amoled-2.16.bin`，SHA `47bc71f0...`，与本地提交源码一致）到 `0x410000` 并实测验收：`cap=0x03`、`pm mode 1` 与手动 `pm mode 2`/`pm autotest` 验证 `cfgLS=0` 与拒绝逻辑、10s 窗口 `pm idlestat` 的 `lsCalls` 增量为 0（零真轻睡）、熄屏空闲 `i2s` 锁 `count` 为 0 与 `txQuiesce==idleClose`、开关麦/切档不误重开、KEY3/PWR 物理按键手感与录音起停、唤醒后 `ui snapusb`（超时设 ≥120s）读图检查、轨 `drift=0`、`saveErrors=0`、SD 仍精确 62 项、设置 `33.0dB / beep on / last save ok`、`medmute=0` 与 `ble off`。
  - **备选回滚**：若希望立刻回到本轮已做全量 50 次矩阵验收的基线，或 build 639 上电/按键/`keyd` 出现任何异常，立即用同一命令回刷归档 **build 637**（`beecord/build/fw-history/b637/beecord-amoled-2.16.bin`，SHA `4b5d4ffb...`）并复验 `ota_0` 正常启动与上述设置/SD 原值。两镜像签名密钥/分区表与当前 2.16 一致（同一构建链 OTA 签名产物）。

#### 2.25.7 留给用户在场配合的人工验收项（不伪造数据）

1. **物理复位恢复与刷机确认**（已完成，见 §2.25.8）：§2.25.6 的物理断电重上电已执行，build 639 已刷入 `ota_0` 并自动验收通过。
2. **物理按键手感（`keyd` 事件化改动重点回归）**：2.16 的 **KEY3（GPIO18）** 单击开始/暂停/恢复录音、双击行为、长按行为（以现行 UX 映射为准），按下到提示音响应是否跟手；PMIC 路径 **PWR** 短按亮/熄屏、长按 2.5s 警告弹出与松手取消、约 6s 硬断电后开机计数 `pwr_inc` 不被 `pwroff_exp` 覆盖（此项不依赖本轮 `keyd` GPIO ISR，但需复核不受整机唤醒节奏影响）。2.06 的 BOOT/PWR 因共享 `keyd_gpio.c` 改动但本轮未刷 2.06，留待以后 2.06 单独刷机时重点回归。
3. **提示音与重开后录音主观听感**：默认 `beep on` 下听起录/停止提示音有无爆音、音量音色变化；关麦空闲后再起录的提示音完整无截尾；录一段 30s 音频导出试听电平（增益已保持 33dB）。
4. **外接电流表/功耗仪 mA 基线（P0 仪器项）**：串联电池回路测 `pm mode 0`（基线）与 `pm mode 1`（LVGL 暂停 + 3s 关麦 + TX 静默 + `keyd` 空闲事件化）的熄屏稳态平均 mA；`keyd` 事件化消除 100Hz 唤醒后 `mode 1` 自身也应较 637 进一步下降（实测后再填数字，本轮无仪器读数不编造 mA）。P2 bit2 轻睡 mA 因门禁关闭不在本轮测。

#### 2.25.8 物理恢复与 build 639 上机验收结果（已完成，2026-12-23 早晨）

- **物理恢复与整夜现场证据**：
  - 用户于 `07:27` 执行物理断电重上电，`diag history` 记录 `[267] reset=1(POWERON) rtc=2026-12-23 07:27:16 fw=0.5.9/638`；上一条非开串口记录为 `[266] reset=11(USB) rtc=2026-12-23 03:31:33`。
  - 即 **`03:31:33` 至 `07:27:16` 近 4 小时纯电池供电期间没有任何复位、看门狗或掉电**，电池电压稳定在 4148～4151 mV。这进一步证实首拍轻睡只导致 USB Serial/JTAG 外设链路与 Mac 断链且不能自恢复；设备本体在 `autotest` 约 35s 自动回退默认 `mode 1` 后整夜持续正常运行，并非变砖或死机。
  - 物理重上电后 RAM 静音标志自动清零（实测 `pwr medmute` 为 `medmute=0 (RAM only)`，用药提醒提示音恢复），`ble` 为 `off`，默认 `pm mode 1`（`effMask=0x03 cfgLS=0`）。
- **用户新录音保留与 SD 基线更新**：用户在 `07:28:50` 自行试录产生 `REC_20261223_072850_1931.OGG`（25,421 B）与 `.json`（202 B）。经比对确认非测试脚本产物后**原样保留未删**；所有原 62 项文件大小零变化，故后续零残留核对基线更新为 **64 项**（原 62 项 + 用户该 2 个文件）。
- **刷入 build 639**：向 `/dev/cu.usbmodem11201`（`board=2.16` 已核对）`ota_0`（`0x410000`）刷入归档 `build/fw-history/b639/beecord-amoled-2.16.bin`（SHA-256 `47bc71f0...`），esptool 报 `Hash of data verified`；重启后 `diag` 最新启动项为 `fw=0.5.9/639 board=2.16`、`slot=ota_0`。
- **P2 门禁与零真轻睡（实测全过）**：
  - 默认 `reqMode=1 effMask=0x03 cap=0x03 cfgLS=0 cfgMin=240 cfgMax=240`。
  - 手动 `pm mode 2`（亮屏 `ACTIVE` 与熄屏）均 `effMask=0x03`、`cfgLS=0`、`out tickless=0`、状态保持 `ACTIVE`/`LP_PREP`（绝不进入 `LP_TICKLESS`）；`pm mask 0x7` 仍被 `cap` 裁剪为 `effMask=0x03`。
  - `pm minfreq 80` 仅改 RAM `minFreqTarget=80`，`cfgMin/cfgMax` 仍为 `240/240`、`cfgLS=0`；测后已恢复 `pm minfreq 160`（`minFreqTarget=160 cfgMin=240`）。
  - `pm autotest 10` 被安全拒绝：输出 `E (...) lpm: P2 not in executable cap` 与 `P2 autotest 启动失败（本固件 cap 未含 bit2 或参数非法）` 及 `Command returned non-zero error code: 0x1 (ERROR)`；随后 `reqMode` 保持 `1`、`autoLeftSec=0`、`cfgLS=0`。
  - 熄屏 `reqMode=2`（实际态 `LP_PREP`）下 10s 窗口 `pm idlestat`：`lsCalls/lsOk/lsErr/lsSumUs` 增量**全为 0**（`vsCalls` 增量为 1221——`vApplicationSleep` 有进入，但 `cfgLS=0` 下 `esp_light_sleep_start` 零调用，与门禁设计完全一致）。
- **TX 空闲静默、麦状态机、LVGL 暂停与 kick（实测全过）**：
  - `screen off` 后 **3.93s** 进入 `LP_PREP`（`scrOff=1 lvglPaused=1 micOpen=0`）；累计 `txQuiesce == idleCloseCnt`（1/1），`pm locks` 两把 `i2s_driver` `APB_FREQ_MAX` 锁 `count` 均为 **`[0, 0]`**。
  - 麦已空闲关闭时切 `pm mode 2` 并静置 10s：`mic_idleReopen` 增量 **0**、`mic_idleCloseCnt` 增量 **0**，麦保持关闭（双参 `policy_mic_sync` 消除切档误重开生效）。
  - `mode 2` 熄屏下 `pm ping 10` 连测 **3/3 次**均为 `done=10 mergedRetry=0 failOrTimeout=0 scrOffLost=0`（单次 P95 resume-to-pump 约 100.8～101ms），且每次 3s 内均稳定回到 `state=LP_PREP`、`in_lvglPaused=1`、`out_tickless=0`、`cfgLS=0`。
  - `pm mode 0` 硬回退：熄屏下 **0.30s** 恢复开麦与 LVGL 运行（`effMask=0`）；切回 `mode 1` 后熄屏重新进入空闲关麦 + LVGL 暂停；`screen on` 后 **0.43s** 恢复 `lvglPaused=0`、`micOpen=1`。
- **真实起录路径 `rec toggle` 与零残留清理**：
  - 每轮先确认麦已被策略空闲关闭，再发 `rec toggle`（走 `ui_rec` `CUE_WAIT` 预热→提示音→起录）：`beep on` 2 次 + `beep off` 1 次共 **3/3 成功进入 `state=1` 并正常停止回 `state=0`**，录音中 `micOpen=1`。从发起到观测 `state=1` 为 0.81～1.30s（含提示音播放与脚本轮询间隔），停止观测 0.30～0.84s。
  - 3 个测试 `.OGG` 及边车经 BLE `FILE_DELETE` 全部删除（`DIRECT_DELETE_OK n=3`），测后 `ls` 与 64 项基线**逐文件名与大小完全一致**（用户 07:28 录音与原 62 项完好），`ble` 恢复 `state: off / running: no`。
- **唤醒画面快照与读图检查**：
  - 从熄屏 `LP_PREP` + 麦空闲关闭 → 亮屏恢复（`micOpen=1`、`lvglPaused=0`）→ `ui snapusb` 连测 **3/3 完整收到 `BEGIN/END`** 并解码 **691,254 B** BMP（USB Serial/JTAG 原生 bulk 实测每次传输+解码约 **14.26～14.57s**；早期按 UART 115200bps 估算的“约 80s”不适用于本控制台链路）。
  - 另在同序列复现（`mode 2` + `pm ping` + BLE 连接握手断开 + 亮屏）下再测 2 次快照也全部成功。所生成 PNG 中抽取的 4 张（含连拍首末张与序列复现图）均经 `ReadMediaFile` 读图确认：480×480 桌面布局完整、无花屏/错位/黑块，时钟逐张推进（首末张 07:40:45 → 07:41:24），列表正常显示用户 07:28 录音。
  - **首轮自动脚本两处失败项的如实说明（非固件功能失败）**：首轮 `build/b639_verify.py` 报 `pm_ping_kick_ok_still_LP_PREP` 与 `snapusb timeout` 两条失败（结果 JSON 留存 `build/b639_verify_result.json`）。逐条复现定位：
    1. `pm ping 10` 当时本身 `done=10 failOrTimeout=0 scrOffLost=0` 全成功；失败仅因脚本在命令返回后做单点采样，要求那一刻必须已是 `lvglPaused=1`，撞上了后台 1Hz `ui_msg` kick 后的短暂 resume 窗口（几十 ms 内由 `msg_pump` 尾部自动再暂停）。改为“`pm ping` 计数全成功 + 3s 内轮询稳定到 `LP_PREP/lvglPaused=1`”后 3/3 通过。
    2. 首轮 `snap_png_long` 的可观测性缺陷（已确认）：循环未在出现 `snap 失败` 或提前返回提示符时退出，超时只抛末尾 `slice[-400:]`，未落盘整段切片。已确认超时时刻（设备 `up=244s`/`up=274s`）串口尾部为正常周期 `PWR_DIAG` 日志而非 Base64，说明 `ui snapusb` 早在 160s 之前就已结束/失败并回到提示符，但那次早段返回文本未被异常信息保留（`cmd_ui` 源码失败路径必打印 `snap 失败: <err>`，正常路径先打印 `BEGIN`）。具体那一次早段文本属未留存信息、不作武断归因；改进脚本为完整保留切片、监控 `snap 失败`/`queue full` 提前报错并设 90s 上限后，后续连续 5 次快照（含同序列复现 2 次）全部在约 14.5s 一次成功，未再复现失败。
- **电源轨、NVS、落盘与复位计数**：
  - 首轮主测试窗口（约 275s）内 `diag` 的 `nextSeq` 为 **272→272 不变**（窗口内零复位、零 `PANIC`/brownout）；后续补充探针每次仅开串口时产生一次预期 `reset=11(USB)`，未见任何 `PANIC`/`BROWNOUT`。
  - `pwr rails` 测前测后均 `0x80..85=0F0012284664 drift=0 fixOk=0 fixFail=0`；`diag power` 测前测后 `saveErrors=0`、`saveOk=1`；`settings` 测前测后均为 `mic_gain 33.0 dB`、`beep on`、`screen_off 30 s`、`last save: ok`。
  - 最终收尾已显式执行并读回确认：`pwr medmute off`（`medmute=0`）、`pm mode 1`（`reqMode=1 effMask=0x03`）、`pm minfreq 160`（`minFreqTarget=160`）、`ble off`（`state: off / running: no`）、`settings beep on`、`screen off`。干净关闭串口前静置实测 `state=LP_PREP scrOff=1 lvglPaused=1 micOpen=0 cfgLS=0`（设备留在默认省电档静置态，未再做多余开串口复位）。
- **仍留给用户在场配合的人工验收项**：见 §2.25.7 第 2～4 条（物理 PWR/KEY3 手感回归、提示音与 30s 试录主观听感、外接电流表测 `pm mode 0` vs `pm mode 1` 稳态平均 mA）；2.06 共享 `keyd` 改动留待以后单独刷 2.06 时回归。

### 2.24 P1b 熄屏空闲麦下电与无损重开（build 637 内部诊断版，P1b）（2026-12-23）

- **范围与实现要点**（完整行为说明见 [FIRMWARE.md](FIRMWARE.md)「熄屏空闲麦下电与无损重开」节）：
  - `buzz_audio`：`s_mic_hold_cnt` 起录占用引用计数 + `mic_acquire_for_start`/`release_after_start`（`acquire` 失败自动回滚 `hold`）、`buzz_audio_policy_mic_sync(allow)`
    电平幂等执行器（关麦要求 `hw_open && hold_cnt==0 && !beep_is_busy()` 全在 `s_mic_mux` 内复查；`allow=false` 只把 `wasIdleClosed` 的麦恢复打开）、
    连续失败轮次 `consec_round_fails` 与清除接口、实际硬件 open 耗时 `last_open_hw_ms`/`max_open_hw_ms`（`esp_timer_get_time` 测量）、48 条麦事件时间线环；
  - `buzz_recorder_start` 投递 `REC_CMD_START` 前 `acquire`、所有返回路径 `release`（覆盖 UI 与 `rec start` 两条起录路径）；`beep_task` `req.kind==1` 在 `beep_play`
    **之前**调幂等 `buzz_audio_open_mic` 预热（`#ifdef ESP_PLATFORM` 隔离，sim 不链接此符号）；
  - `lpm_service`：2.16 `exec_cap_mask()` 开放 bit0+bit1（`0x03`），bit2 未开放仍裁为 0；默认 RAM 档 `mode 1`（2.16 开机默认 `effMask=0x03`）；策略熔断以硬件 `consec_round_fails`
    为单一事实源同步；刷新 `background_tick`（1s 开头，纯策略+LVGL 允许位）与执行器 `mic_actuator_tick`（`power_poll_task` 末尾、PMIC 采样落盘之后）分离，切换后补 60ms 总线静置；
    2.16 `POLL_TASK_STACK` 6144B（2.06 保持 4096B）；
  - 诊断与命令：`pm` 新增 `micLp:` 行、`am i2c` 双事件环时间线、`pm clearfuse`、`settings beep [on|off]`；`FW_BUILD` 升至 `637`。
- **宿主与 sim 门禁**：`test_audio_lifecycle` 扩充覆盖 `policy_mic_sync` 关/开与恢复语义、`hold_cnt` 大于 0 时禁止关麦、`hold` 下限保护、失败 `acquire` 回滚 `hold=0`、
  连续 3 轮失败 `consec_round_fails` 依次 1/2/3 且 `hold=0`、清除熔断恢复开麦、假时钟模拟 110ms open + 3ms 设增益精确断言 `lastOpenMs == 113` 且幂等命中已开不刷新；
  `make -C firmware/test_host test` **38 套件全部通过**（`ogg_check` 正反与字体检查通过）；sim 桌面/手表 `-Werror` 构建与 `flows` 均 PASS。
- **最终提交对应 BIN 与构建（先 2.06 后 2.16 串行签名构建）**：
  - 2.16 BIN `0x2c1000` 字节，SHA-256 `4b5d4ffb91a243e7823b3fa56283fabd2e47fa11fca1d996c4678e55af54f628`（已刷 `ota_0` `0x410000` 并归档 `build/fw-history/b637/`；
    正式 50 次矩阵前用脚本校验过全部 `main/`/`boards/` 源文件 mtime 均不晚于该 BIN mtime，`newer=[]`，确保测试跑的就是该源码构建产物）；
  - 2.06 BIN `0x1d1000` 字节，SHA-256 `a55d5e83dfce3254c78261957334f711b9de2cc0fb77347470591d9e150b3a1b`（只编译验证，未刷 2.06；2.06 `cap=0`）。
- **2.16 实机验收（最终矩阵全部在上述 `4b5d4ffb...` BIN 上测得）**：
  - **基础行为与计时**：开机默认 `reqMode=1 effMask=0x03 cap=0x03`；亮屏静置 3.5s 麦保持开且 `idleClose` 增量 0；熄屏后 **3.758s** 自动关麦且同时 `lvglPaused=1`（LVGL 暂停与关麦同时生效）、
    `wasIdleClosed=1`；关麦态下普通 `ui_msg`（`ui scroll 0`）不误开麦；亮屏后 **0.344s** 自动恢复开麦（`wasIdleClosed` 清 0）。开测前核对原始 SD 快照 `missing=0 / size_changed=0`。
  - **`pm mode 0` 硬回退**：切到 `mode 0` 后熄屏等 4.2s，麦保持开、`idleClose` 增量 **0**、LVGL `pauseCnt` 增量 **0**；再跑 10 次 `rec start`/`rec stop` **10/10 成功**且 `idleClose` 增量仍为 0、
    `lastOpenMs` 数值不变（未发生重开）。
  - **最终 50 次起停矩阵（`pm mode 1`，每轮先 `screen off` 并等 `LP_PREP` 无浮层空闲态，交替长空闲关麦与 0.4s 短间隔）**：

    | 组 | 起停成功 | 开始前已关麦（关→隔数秒→重开） | 开始前仍开（<3s 短间隔快起停） | 关麦轮设备内 `lastOpenMs` | 录音中麦状态 |
    |---|---|---|---|---|---|
    | Final GA（`beep on`） | **25 / 25** | 13 次 | 12 次 | 29～32ms（**均值 30.15ms**） | 全部 `micOpen=1` |
    | Final GB（`beep off`） | **25 / 25** | 13 次 | 12 次 | 29～31ms | 全部 `micOpen=1` |
    | **合计** | **50 / 50** | **26 次** | **24 次** | 27～32ms 典型 | 0 次录音中误关 |

    两组各自结束时：`idleClose` 与 `idleReopen` 一一对应相等、`idleCloseErr=0`、`hold=0`、`consecFail=0`、`fused=0`（`maxOpenMs` 含早期首次开上限 45ms）；
    每组跑完即通过 BLE `FILE_DELETE` 删除本组 25 个测试 `.OGG`，均返回 `status:ok` 且 `sd_restored_exact=True`（SD 逐文件大小与原始快照完全一致）。
  - **非默认增益保持**：`gain 27` 后在确认麦已自动关闭（`closed_before=True`）下做 3 次 `rec start`/`rec stop`：3 次起停全成功，重开后 `gain_db` 均为 **27.0**（未回默认 33dB），
    `lastOpenMs` 为 27/28/29ms；测后恢复 `gain 33`（`settings` 确认 `mic_gain 33.0 dB`）。
  - **用户真实起录路径 `rec toggle`（走 `ui_rec` `CUE_WAIT` → 预热 → 提示音 → `buzz_recorder_start`）**：
    - `pm mode 1` 下**每次都先确认麦已被策略空闲关闭**再发 `rec toggle`：`beep on` 4 次 + `beep off` 3 次 = **7/7 全部正常进入录音（观测到 `state=1`）并正常停止回到 `state=0`**；
      对照 `pm mode 0`（麦常开）`beep on` 4 次也 4/4 成功（测试脚本已修正为先观测到 `state=1` 再发停止、再等回到 `state=0` 并确认 `starting=0`，杜绝异步轮询竞态）；
    - 设备日志时间戳顺序核验：4 次 `beep on` 关麦预热全部满足 **`mic ready`（预热完成）≤ 起录提示音 `beep done` ≤ `recording started`**（4/4 顺序正确），预热在提示音前完成；
      `beep done → recording started` 间隔 P1b 为 `300/300/450/420ms`（均值 **367.5ms**），对照 `pm mode 0` 麦常开基线为 `570/550/430/430ms`（均值 **495.0ms**）——提示音播完后的起录阶段没有因关麦重开而变慢
      （重开已在提示音前完成；该段差值主要是 SD `check_can_start` 空间查询与建文件握手的正常波动）。`beep off` 关麦时 `mic ready` 到 `recording started` 为 290/420/300ms（含同样的 SD 建文件路径），实测重开本身仅 ~30ms。
  - **熔断与栈/健康指标**：`pm clearfuse` 后 `fused=0 consecFail=0 consecRoundFail=0`（硬件持续 I²C 故障注入未在实机上强造以免冲击 PMIC 总线，3 轮熔断与策略阻断逻辑已在宿主故障注入中覆盖）；
    `power` 任务 6144B 栈实测最小剩余 **3576～3612B**（约 58% 空闲，余量充足）；最终 `pwr rails` 为 `0x80..85=0F0012284664 drift=0 fixOk=0 fixFail=0`，`diag power` 为 `saveOk=1 saveErrors=0 rejected=0`；
    `diag history` 近期 `0.5.9/637` 启动全部为预期 `reset=11(USB)`（串口会话打开），窗口内 `PANIC` 计数 **0**。
  - **SD/设置零残留与静置收尾**：所有各轮产生的测试 `.OGG` 及边车全部通过 BLE 直接 `FILE_DELETE` 清除；收尾 SD 根目录 `ls` 与原始测试前快照 **62 项逐文件大小完全相等（0 缺失、0 多余）**，
    `model` 索引计数恢复 **28**（用户原有 28 个录音，未动一个）；`settings` 为 `mic_gain 33.0 / beep on / screen_off 30s / last save ok`，`ble` 为 `on-demand / state: off / running: no`；
    设备留在默认 `pm mode 1` 熄屏冷却后的**完整低功耗静置态**：实测 `state=LP_PREP scrOff=1 lvglPaused=1 micOpen=0 wasIdleClosed=1`，`idleClose=1/0err`，`gateTO=0`。
  - **共享 I²C 瞬态误报排查（诚实深挖过程与结论）**：测试中曾看到 `I2C_DIAG`（`firstErr/recoverOk/resyncFail`）和偶发 `rtc I2C timeout` 增长，未放过而是做了控制实验：
    1. **纯静默 60s 窗口对照（窗口内主机完全不发串口命令）**：`pm mode 0` 麦常开与 `pm mode 1` 麦已空闲关闭+LVGL 暂停，两组 60s 的 `d_i2c` **都是 `[0, 0, 0]`**
       （约 400+ 笔后台 I²C 事务 0 错误），`pmic err=0` 不变、`sampleErr=0`——证明 **P1b 熄屏关麦稳态本身完全不引起 I²C 错误**；
    2. **NVS 写+轮询无麦开关对照**：`pm mode 0` 下每 ~1.5s 交替 `settings beep` NVS 写并读 `pm`/`reclvl`，`d_i2c` 也是 **`[0,0,0]`**——排除 NVS 写与脚本轮询本身；
    3. **同毫秒时钟双环时间线实证（新增 `am i2c`）**：跑 6 个策略关开周期（`d_i2c=[9,6,3]`）拉取 `micev` 与 `i2cev` 按 `esp_timer` ms 合并排序——所有 `CLOSE_B→CLOSE_E` 仅 **3ms**、
       `OPEN_B→OPEN_OK` 仅 **23～29ms**，**这些麦开关区间内部没有任何一笔 PMIC 失败**；所有 `PMIC_READ_FAIL`（`err=0x107 ESP_ERR_TIMEOUT` 或 `0x103 ESP_ERR_INVALID_STATE`）都发生在麦
       **完全静止的间隔**里（距最近一次开关 1～4.5s，甚至发生在窗口第一次关麦前 1s 麦还开着时、以及最后一次开麦后 4.5s 麦一直开着脚本仅读 `pwr detail` 时）；
    4. **同负载 `pm mode 0`（零麦关开）对照 `pm mode 1`**：两组跑相同节奏的 10 次 `rec`+轮询循环，`pm mode 0`（`idleClose_delta=0`，麦全程未动）同样出现 `d_i2c=[3,3,0]`（3 次首读失败、3 次全部恢复成功），
       `pm mode 1` 为 `[5,2,3]`（小样本同量级随机波动，两组末尾 `sampleErr` 均回到 0、轨 `drift=0 fixOk=0`、`saveErrors=0`、0 panic/复位）。
    - **结论**：这些瞬时 `TIMEOUT/INVALID_STATE` 是 **2.16 既有的高负载下共享 I²C 间歇异常**（`AGENTS.md`/`FIRMWARE.md` 早已登记未关闭），与麦关开无时间相关性、非 P1b 回归；
      既有的丢弃失败样本/20ms 退避/`0x03` 探活重试/轨守护与 `clock_fail` 计数容错全部正常兜住（从未把坏值写入轨配置、从未误触发 ADC 修复写、从未因此复位）。曾尝试把麦执行器移到 tick 末尾并加 60ms 静置做 A/B，
      错误率无显著变化（`[26,7,18]`→`[25,9,16]`，因根因不在本任务紧邻读），该清晰的“策略刷新在前、麦执行器在末尾”拆分作为结构整理保留；`am i2c` 时间线环作为长期诊断工具保留供后续总线根因治理使用。
  - **顺带发现的既有 `list` 大库延迟现象（与本阶段改动无关，留档供后续评估）**：`file_index.c` 的 `index_list` 每次 `LIST` 请求都全量 `s_io.listdir` 重扫目录并 `qsort` 重建索引（无缓存）。
    当测试累积到 **123 个录音**（28 原始 + 95 测试未清理）时，单次 `LIST` 的 `0x11` 响应分片在请求后 **~8.9s** 才发出（设备日志与主机按帧时间戳确认），超过 `buzzlink_cli.py` 写死的
    `COMMAND_TIMEOUT_S = 5.0s`——导致官方未改动的 `buzzlink_cli.py list` 也在 5s 报超时，而响应随后到达（后续排队的 `PING`/`INFO_GET` 均正常响应，`buzz_cmds` 任务健康，`ble off` 队列项也正常执行）。
    不是 P1b 引入（`buzz_cmds`/`file_index`/BLE 代码本阶段未改；录音数回到 28 时 list 正常在超时内返回）。若未来桌面库长期积累上百录音，Studio 同步建索引可能面临同类超时，建议后续把文件索引改为增量维护/缓存而非每次全量扫盘排序（本次不夹带无关重构）。
  - **留待用户晨起人工确认**：关麦重开后的实际录音音质/电平试听、起录提示音是否有爆音或音色变化、物理 KEY3/PWR 按键在麦已空闲关闭时按键起录的实际手感，以及 2.16 既有 I²C 长稳问题继续跟踪。

### 2.23 P1a 熄屏 LVGL worker 事件化暂停（build 636 内部诊断版，P1a）（2026-12-23）

- **范围**：板级 `board_display_lvgl_pause_*` 三钩子（2.16 接 `esp_lv_adapter_pause(0)`/`resume()`，2.06 与 sim 返回 `false` 空实现）；`screen_pwr` `s_lvgl_gate` 互斥 +
  `screen_pwr_kick_lvgl` / `screen_pwr_set_lvgl_pause_allowed` / `screen_pwr_on_msg_pump_drained`；`desk_task.c` `ui_msg_post` 投递成功后 kick、`msg_pump` 排空末尾暂停检查；
  `lpm_policy_should_pause_lvgl` 纯谓词；`power_axp.c` 既有 1s 任务内调 `lpm_service_background_tick()` 刷新策略允许位（无新增任务、无额外 I²C）；`lpm_service` 动态 `exec_cap_mask()`
  与默认启动档 `LPM_BOOT_DEFAULT_MODE=1`（用户批准的 §9.6 推荐：P1 验证版默认 `pm mode 1`）；诊断 `lvglLp` 计数行、`pm trace`、`pm ping`。
  sim 补 `semphr.h`（pthread mutex，`trylock+usleep` 限时等待以兼容 macOS 无 `pthread_mutex_timedlock`）、`uxQueueMessagesWaiting` 并把纯逻辑 `lpm_policy.c` 纳入 sim 编译。
- **宿主与 sim 测试**：
  - `test_lpm_policy` 新增 5 个布尔输入全部 **32 种真值组合穷举**验证 `lpm_policy_should_pause_lvgl`；`make -C firmware/test_host test` **38 套件全部通过**（含 `ogg_check` 正反校验）；
  - sim 桌面与手表 `-Wall -Wextra -Werror` 编译通过，`make -C sim BOARD=desk flows` 与 `BOARD=watch flows` **操作流回归全部 PASS**（模拟器板级支持返回 false，默认行为与画面不变）。
- **双板串行构建（先 2.06 后 2.16）与刷机**：均签名构建通过。
  - 2.06：BIN `0x1d1000` 字节，SHA-256 `e3548ae7679412afb0d8b565fc22305451982b69e8fda0ef20a8d5e179dd1cc7`（只编译验证，未刷 2.06；板级 LVGL 暂停返回 false）；
  - 2.16：BIN `0x2c1000` 字节，SHA-256 `9b99a7236ed12d09089bbf55275cc08ddd9bab5eaa0428d464614cae12d5963c`（已归档 `build/fw-history/b636/`）；
    已刷 `ota_0`（`0x410000`，`Hash of data verified`），当前实机跑的即为该哈希 BIN。
- **2.16 实机自动验收结果（全部在同一最终哈希 BIN 上测得）**：
  - **默认档位与无副作用基线**：开机默认 `pm` 为 `reqMode=1 effMask=0x01 cap=0x01`，亮屏时 `paused=0`、`allow=0`；麦全程 `hwOpen=1 close=0`（P1a 不关麦），`settings` 各项不变。
  - **熄屏进入暂停**：`screen off` 到观察到 `paused=1 scrOff=1` 耗时 **0.992s**（≤1s 电源节拍刷新 + 下一次 `msg_pump` 边界，符合设计预算）。
  - **纯熄屏 10s 无串口干扰观察**：Python 主机睡眠 10s 不发送任何命令，前后两次读计数：`pauseDelta=10`、`resumeDelta=10`、`pumpCallsDelta=10`，结束 `paused=1 scrOff=1`。
    对照发现：熄屏后暂停生效期间，唯一的周期唤醒来源是 1Hz `power_poll_task` 投递的 `UI_MSG_SRC_PWR` 消息触发 `ui_msg_post` kick——每秒恰好唤醒处理一次再暂停，`gateTO=0`。
  - **5s A/B `msg_pump` 调用频率对照（同机同固件 636 纯熄屏，主机静默）**：
    - `pm mode 0`：5.003s 内 `msg_pump` 执行 **53 次 = 10.59 次/秒**（实测基线 `msg_pump` 平均间隔约 **94ms**，低于按创建周期 50ms 推算的 20Hz 理论值）；
    - `pm mode 1`：5s 内 `msg_pump` 执行 **5 次 = 1.0 次/秒**，`pauseDelta=5 resumeDelta=5`，首尾 `scrOff=1 paused=1`——**熄屏 `msg_pump` 空转次数减少约 90.6%**，且每次真实 `ui_msg` 都即时唤醒处理后再暂停。
  - **200 次唤醒→`msg_pump` 排空精确往返测试 `pm ping 200`**：
    - 最终修正版结果：`n=200 done=200 mergedRetry=0 failOrTimeout=0 scrOffLost=0 attempts=200`（200/200 全部完成、0 超时、0 与外部 kick 合并需重试、0 误亮屏）；
    - 精确配对 `resume → 下一次 msg_pump 排空入口` 间隔（µs 级 `esp_timer` 实测）：`min=49.03 mean=91.90 p50=100.09 p95=101.62 max=163.89 ms`——与基线 `msg_pump` 平均间隔（~94ms）同量级，
      因为 `pause` 会停 LVGL tick `esp_timer`，暂停期间冻结的 `msg_pump` 剩余 LVGL 周期在恢复后继续走完才触发 `msg_pump`。所有后台 `ui_msg` 均不丢失、处理完即再暂停。
  - **真实 `ui_msg_post` 批量唤醒验证**：熄屏暂停态下连续发 30 次 `ui scroll 0`（走 `ui_msg_post` 投递，间隔 60ms）：30/30 命令成功，期间 `resumeDelta=36 pauseDelta=36`
    （30 次本测试消息 + 约 6 次自然 1Hz 电源消息），结束 `paused=1 scrOff=1`（全部消息处理完并重新暂停，无一唤醒屏幕）。
  - **真暂停态下 `ui_msg` 派发截图任务**：熄屏 `paused=1` 时执行 `ui snapusb`（内部 `ui_msg_post` 投递 `UI_MSG_SRC_DEBUG code=1` 并等信号量）：快照在 LVGL worker 任务中成功执行并输出 BMP，
    执行后 worker 重新回到 `paused=1`、`scrOff=1`（命令返回后 worker 在 `msg_pump` 尾再次暂停）。说明任意 `ui_msg` 类型（不只是轮询电量）都能正确唤醒 worker 执行。
  - **直接 `screen_pwr_set_on(true)` 唤醒与画面读图验证**：暂停态下执行 `screen on`（`screen` REPL 直接调 `screen_pwr_set_on(true)`，不经 `ui_msg` 队列）后立即查 `pm`：`scrOff=0 paused=0`。
    随后 `ui snapusb` 导出恢复后主页 BMP（480×480，经串口 Base64 传回、**不写 SD 卡无文件残留**），转 PNG 人工读图检查（留档 `build/p1a-shots/wake_home.png`）：
    桌面时钟从 `01:16:40` 正常前进到 `01:16:52`（恢复后秒级 RTC/时钟刷新与 LVGL 渲染正常），日期、状态栏、开始录音按钮、三张卡片、文件列表与底部五栏导航全部**对齐完整、无花屏/错位/残影**。
    （注：另一张熄屏态快照经串口传输时丢了 1 个换行符导致主机重组行号差一位出现左移伪影，非屏幕渲染问题；且快照接口渲染主 screen 不含上层黑层，所以快照内容为桌面主页。）
  - **`pm mode 0` 硬回退立即生效**：熄屏已暂停态下发 `pm mode 0` → `paused` 由 1 立即变 0，继续熄屏等 2s `pauseDelta=0`（不再自动暂停，恢复基线 worker 常驻行为）。
  - **50 次快速熄/亮循环压力**：循环 `screen off`（等 `paused=1` 最长 1.8s）→ `screen on`（立即验证 `scrOff=0 paused=0`）共 **50 次，50/50 成功、0 失败**，无丢唤醒/死锁/误暂停。
  - **安全与设置健康**：全程 `pwr rails` `0x80..85=0F0012284664 drift=0 fixOk=0 fixFail=0`；`diag power` `saveOk=1 saveErrors=0 rejected=0`；
    `diag history` 当前窗口内 `0.5.9/636` 启动全部为预期 `reset=11(USB)`（串口会话打开），窗口内 `PANIC` 计数 0；测试结束恢复 `pm mode 1`、熄屏暂停态，设置保持 `mic_gain 33.0 / beep on / screen_off 30s / last save ok`。
  - **过程修正记录（诚实说明）**：初版 `pm ping` 用 `pauseCnt` 轮询配对且轮间 0 延迟立即重踢，trace 显示成对 `PAUSE→RESUME dt=0ms`（自己 0ms 内把刚暂停的 worker 又踢醒），并与自然 1Hz kick 重叠导致计数配对超时；
    改为 `screen_pwr` 内按 `resume` 序号无锁 seqlock 精确配对 + 轮间静置 60ms + 重叠重试后得到上述 200/200 干净结果。另过程中出现过 1 次 `power: PWR IRQ read failed 1 times` 单条瞬态告警，随后恢复、未影响采样与轨。
  - **留待用户晨起人工确认**：手指物理按 PWR 的单击亮屏/熄屏手感、长按 2.5s 警告与松手取消（脚本无法代替手指按键）；因恢复后 `msg_pump` 首次排空典型 ~100ms（与基线 ~94ms 间隔相近），
    请用户对比 `pm mode 1` 与 `pm mode 0` 手感，若觉得按键消息略慢可反馈做按键消息即时处理优化或退回 `pm mode 0`。

### 2.22 P0 纯逻辑电源策略 FSM 与 `pm` 观测骨架（build 635 内部诊断版，P0）（2026-12-23）

- **范围**：`sys/lpm_policy.c/.h` 纯逻辑 FSM + `sys/lpm_service.c/.h` 胶水 + REPL `pm`（`status`/`summary`/`mode`/`mask`/`clearfuse`）+
  4 个只读输入查询（`ui_rec_is_cue_wait`、`ui_toast_is_visible`、`screen_pwr_is_overlay_active`、`screen_pwr_is_lvgl_off_paused`）。
  **P0 `LPM_CAP_EXECUTABLE_MASK=0`、`LPM_BOOT_DEFAULT_MODE=0`、`PM_ENABLE` 未开**：所有 `pm` 操作只改 RAM 请求值与纯计算输出，不驱动任何省电动作。
- **宿主测试**：新增 `test_lpm_policy`（67 项断言，含空指针安全用例）：覆盖 `mode 0/1/2` 预设与 `cap` 裁剪（P0 cap=0 时全部裁为 0、P1a cap=bit0 时 `mode 1` 得 bit0）、
  `pm mask` 自定义掩码、`mode 0` 硬回退清熔断、四态（`ACTIVE`/`BUSY`/`LP_PREP`/`LP_TICKLESS`）真值矩阵与锁输出（亮屏与 `S_BUSY` 持 `cpuMax`+`noLS`，
  熄屏 `LP` 释放；`busy` 五类触发源逐一验证）、`P2` 位需编译 `pm_tickless_compiled` 才进 `LP_TICKLESS`、麦空闲 3s 冷却计时边界（2999ms 不许、3000ms 允许）、
  提示音 `beep_busy` 打扰后重新计满 3s、熄→亮→熄重新计满 3s、连续 3 次开麦失败熔断与单次成功清零连续失败计数、清熔断后重新计时。
  `make -C firmware/test_host test` **38 套件全部通过**（`ogg_check` 正反校验与字体检查通过）；sim 桌面与手表均 `-Wall -Wextra -Werror` 编译链接通过。
- **双板串行构建（先 2.06 后 2.16）**：均签名构建通过。
  - 2.06：BIN `0x1d1000` 字节，SHA-256 `f1d5031d84810dc30d906f46920109e190156aa27fa072f8d80f4245be95d420`（只编译验证，未刷 2.06）；
  - 2.16：BIN `0x2c1000` 字节，SHA-256 `238f3c583e86b40810eb5e8b3e6e9478ed272c6aa76c92323b15883cf799fe28`；已刷 `ota_0`（`0x410000`，`Hash of data verified`），
    `diag history` 确认 `slot=ota_0 fw=0.5.9/635`。
- **2.16 实机验收**：
  - 开机默认 `pm`：`reqMode=0 effMask=0x00 cap=0x00 state=ACTIVE pmCompiled=0`，`micOpen=1`、`micCloseAllow=0`、`lvglPauseWant=0`；
  - 依次执行 `pm mode 1`（`reqMode=1 effMask=0x00`）、`pm mode 2`（`reqMode=2 effMask=0x00`）、`pm mask 3`（原始值=P1 预设故 `reqMode=1`）、
    `pm mask 5`（`reqMode=custom`）后查 `am`：`mic: hwOpen=1 ... create=1/0fail open=1/0fail close=0`（`close` 始终为 0，麦从未被关），证明 P0 确实零副作用；
  - 非法参数 `pm mode 3`、`pm mask 0xZZ` 均打印用法并返回错误码 `0x1`，状态不受影响；
  - 输入联动：`screen off` 后 `pm` 显示 `state=LP_PREP`、`in: scrOff=1`、期望锁 `cpuMax=0 noLS=0`；`screen on` 后恢复 `state=ACTIVE`、`scrOff=0`、`cpuMax=1 noLS=1`；
  - RAM 不持久化验证：先设 `pm mode 2`，干净关闭串口再重开（产生一次预期 `reset=11(USB)`），重启后 `pm` 恢复 `reqMode=0 effMask=0x00`。
  - 健康与设置还原：`pwr rails` `0x80..85=0F0012284664 drift=0 fixOk=0 fixFail=0`，`diag power` `saveOk=1 saveErrors=0 rejected=0`；
    `diag history` 当前窗口内 `0.5.9/635` 的 3 次启动全部为预期 `reset=11(USB)`（1 次 esptool 刷机硬复位 + 2 次串口会话打开），窗口内 `PANIC`/Brownout/WDT 计数 0；
    `settings` 保持 `mic_gain 33.0`、`beep on`、`screen_off 30s`、`last save ok`，`ble` 保持 `on-demand / off / running: no`。

### 2.21 音频初始化去硬断言与句柄单例生命周期（build 634 内部诊断版，PR0）（2026-12-23）

- **动机**：① 633 刷机首启实锤 `es7210_open` 瞬时 I²C NACK → `es7210_codec_new` 返回 `NULL` → BSP `BSP_NULL_CHECK` 硬 `assert` → 整机 `PANIC`；
  扬声器 `es8311_codec_new` 失败在 BSP `:292` 有同款 `assert`；② 实机基线实测确认 `beep_play` 每次新建 `spk` 句柄且不释放导致
  **每次提示音泄漏约 220B 内部 RAM**（20→60 次 `internal free` 从 116212 掉到 107420，掉 8792B；每 10 次精确掉约 2200B，
  `min internal` 117172→115184），且 `buzz_audio_open_mic` 若重复调用会重复新建 BSP 句柄对象（BSP `microphone_init` 只幂等 `i2s_data_if`，
  不幂等 `i2c_ctrl`/`es7210`/`codec_dev`），`esp_codec_dev_open` 部分失败还会留下 `input_opened/output_opened=true` 脏标志使重试假成功。
- **改动（详见 [FIRMWARE.md](FIRMWARE.md)「音频初始化去硬断言与句柄单例」节）**：2.16 `CONFIG_BSP_ERROR_CHECK=n`（2.06 保持 `y`）；
  `buzz_audio` 麦句柄单例常驻 + `s_mic_mux` + 幂等 `open` + `open`/`set_in_gain` 失败 `esp_codec_dev_close` 回滚 + 20ms 间隔 3 次限次重试 +
  `s_mic_gain_db` 记忆恢复 + `buzz_audio_get_diag` + `buzz_audio_deinit_mic` 改 close-only；`beep_play` 扬声器单例常驻 + `s_spk_mux` 多任务串行 +
  失败统一出口 `close` 清理 + `open`/`set_out_vol` 失败 close 回滚重试 + `s_players_active`/`beep_is_busy()` + `beep_play_get_diag`；
  新增 REPL `am [status]` 与 `am miccycle <1..2000>`；`FW_BUILD` 升至 `634`。**PR0 不做麦空闲下电，麦仍开机常开。**
- **宿主测试**：新增 `test_audio_lifecycle`（直接编译真实 `buzz_audio.c`/`beep_play.c`/`beep.c`，桩模拟上游 `open` 失败留下 `opened=1` 与底层使能状态）。
  覆盖：创建失败 3 次后下次重试恢复、幂等 open 不重复调底层、27dB/30dB 增益记忆重开恢复、`open` 前 2 次部分失败后第 3 次成功且回滚 close 计数精确、
  持续失败严格 3 次尝试且不留半开状态（`opened=0/enabled=0`）与 2 次延时、`set_in_gain` 失败回滚重试、扬声器 30 次混合播音 `create` 仅 1 次/`delete` 为 0/
  播后 PA 与 `output_opened` 均关/全程不影响麦 open 状态、单音与双音字节样本结构（前导 100ms 静音样本数与收尾 250ms 静音数精确）、`open`/写 DMA/`set_out_vol`
  失败均 close 清理且 `beep_is_busy()` 归零、`beep` 静音开关路径不动扬声器、`xSemaphoreTake`/`Give` 总次数平衡。
  `make -C firmware/test_host test` **37 套件全部通过**（含 `ogg_check` 正反校验与字体检查）。
- **双板串行构建（先 2.06 后 2.16，隔离子 shell）**：均构建并签名通过。
  - 2.06：`CONFIG_BSP_ERROR_CHECK=y` 未变，BIN `0x1d1000` 字节，SHA-256 `7123f8123af3caaff203c3673d9da6eccd2025d244f0b2cfccf6ace37b20ac91`（只编译验证，未刷 2.06）；
  - 2.16：`sdkconfig` 为 `# CONFIG_BSP_ERROR_CHECK is not set`，BIN `0x2c1000` 字节，SHA-256
    `5c3a9ac53b94e49c536d84f721d0f6f68755aa53c65d734acfc134fdce2ab483`；已刷 `ota_0`（`0x410000`），`diag history` 记录 `slot=ota_0 fw=0.5.9/634`。
- **2.16 实机验收（同一串口会话为主，干净关闭）**：
  - **提示音泄漏 A/B（与 633 完全同机同命令 `beep t 1200 80 60` 共 60 次）**：

    | 固件 | 第 10/20/30/40/50/60 次后 `internal free` (B) | 20→60 变化 | `min internal` |
    |---|---|---|---|
    | 633 基线 | 118440 / 116212 / 114020 / 111820 / 109620 / 107420 | **-8792 B**（约 -220 B/次） | 117172 → **115184（持续下掉）** |
    | 634 PR0 | 119800 / 119752 / 119752 / 119752 / 119744 / 119712 | **-40 B**（基本恒定） | **116660 恒定不动** |

    继续跑满 200 次提示音（60 次单音 + 140 次事件 `0..7`）与后续录音测试后累计 `207` 次播音：
    `spk: cached=1 open=207/0fail playErr=0 busy=0`，`min internal` 依然保持 **116660**。
  - **麦单例与 close/open 压力**：`am miccycle 200` 返回 `ok=200 fail=0 aborted=0`；叠加后续增益循环累计 270 次 close/open 后
    `mic: hwOpen=1 gain=33.0 create=1/0fail open=271/0fail close=270`——`create` 恒为开机 1 次、0 失败重试、0 实例泄漏；
    整个测试过程 `min internal` 未跌破开测前水位 116660，结束 `internal free=126928`（高于开测 `am status` 的 125540），无净内存丢失。
  - **增益记忆实机验证**：`gain 27` → `am miccycle 50`（50 次重开）→ `am` 显示 `gain=27.0` 且 0 失败；恢复 `gain 33` →
    `am miccycle 20` → `gain=33.0`；最终 `settings` 确认 `mic_gain : 33.0 dB`、`beep : on`、`last save : ok`（用户设置完全还原）。
  - **极限压测的共享 I²C 争用观察（诚实记录，非隐藏）**：零间隔背靠背 200 次麦关开（每秒数十次 ES7210/I²S 配置事务）期间，
    1Hz `power_poll_task` 在串口打印过 **24 次** `power: sample_once(916): read STATUS1` 错误（单次电源样本跳过）。停止压测后查询：
    `pwr detail` `rc=ESP_OK sampleErr=0`、`I2C_DIAG firstErr=2 recoverOk=2 resyncFail=0`（已自行恢复，无残留指针错位）；全程 `pwr rails` 均为
    `0x80..85=0F0012284664 drift=0 fixOk=0 fixFail=0`（轨守护一次都没需要修），`diag power` 汇总 `saveOk=1 saveErrors=0 rejected=0`，
    0 新增 panic/复位。该现象是人为零间隔洪峰下的共享 I²C 争用，P1b 真实策略为秒级间隔单次关/开不会形成此洪峰，同时提示 P1b 实现要避免与起录并发连发。
  - **上游良性日志说明**：`miccycle` 日志中反复出现 `E i2s_common: i2s_channel_disable(1378): the channel has not been enabled yet`——
    来自上游 `audio_codec_data_i2s.c` `set_fs` 在 `out_enable==false` 分支先 `_i2s_drv_enable(TX,false)`（返回码被上游忽略），下一行紧跟
    `Open codec device OK` 与 `buzz_audio: mic ready`，全部 270 次 open `0fail`，非开麦失败。
  - **录音链路测试与测试残留清理**：自动化脚本起初用异步 `rec toggle` 时未考虑提示音 `CUE_WAIT` 期间 `reclvl` 状态仍为 0，脚本把旧状态 0 误判为“已停止”，
    多发 toggle 共产生了 4 段测试录音（`REC_20261223_004242_6F64.OGG`、`...004302_2EA1.OGG`、`...004320_4E1B.OGG`、`...004334_FE42.OGG`，
    时长分别为 2040ms / 120ms / 11520ms / 1720ms——属脚本异步轮询竞态而非固件故障，后续测试脚本统一用 `rec start`/`rec stop` 同步握手命令或先等 `state==1`
    再发停止并二次确认）。4 段 `fileinfo` 全部 `rc=0` 且 CRC16 正常（120ms 极短文件也封装完整），验证了 PR0 开关扬声器与录音并发链路完好。
    随后通过 BLE BuzzLink `FILE_DELETE`（精确按设备名 `BCD-A0B6` 锁定 2.16）删除这 4 个测试 ID：全部返回 `{"status":"ok"}`，BLE `list` 总数 **32 → 28（恰好 -4）**，
    SD 上 4 个 `.OGG` 及 4 个 `.json` 边车共 8 个文件精确消失，用户原有 28 个文件零触碰；测后 `ble off` 恢复 `mode: on-demand state: off running: no`。
  - **实测重开麦耗时反馈到省电方案**：`miccycle` 日志时间戳显示单次缓存句柄 close→open 跨度约 **100～120ms（典型 ~110ms）**（含 `set_fs`/I²S/ES7210 内部延时），
    并非初稿估算的几毫秒。已据此更新 `LOW_POWER_PLAN.md` §2.3 与 §6.3：P1b 预热改在 `beep_task` **起录提示音播放前**串行执行（扬声器未开无共享 I²S 冲突，且复用
    “麦先开 2ch → 提示音后开 1ch”的已验证开机顺序），起录延迟增量验收门槛相应修正为 P95 ≤160ms 并留用户晨起主观听感确认。
  - **20 次干净 USB 复位冷启动压测**：每轮经串口打开复位（`reset=11(USB)`），确认 REPL 就绪后查 `am`/`diag power` 并再等 6s（确保开机约 4.6s 的
    电源/启动记录已落 NVS）再干净关闭串口进入下一轮，共 **20/20 轮**：
    - 20/20 轮当前启动 `am` 均为 `mic: hwOpen=1 ... create=1/0fail open=1/0fail`（每轮开机麦初始化一次成功、零重试、零实例重建）；
    - 20/20 轮串口输出中 `assert failed`/`Guru Meditation`/`Brownout`/`PANIC`/`mic init failed` 异常标记均为 **0**；20/20 轮 `saveErrors` 均为 **0**；
    - 压测后统一查询 `diag history`：当前环形窗口内保留的最近启动记录**全部为 `reset=11(USB)` 且 `fw=0.5.9/634`**（窗口内无 `PANIC` 记录——窗口随新启动滚动，
      历史 `[165]` 633 panic 记录已自然滚出窗口，这里不表述为“设备历史上从未 panic”）；
    - 压测后 `pwr rails` 为 `0x80..85=0F0012284664 drift=0 fixOk=0 fixFail=0`，`ble` 为 `on-demand / state: off / running: no`，
      `settings` 为 `mic_gain 33.0 / beep on / last save ok`。
  - **留待用户晨起人工确认**：提示音主观听感（复用句柄后 `es8311_start` 恢复音色/音量/起音包络是否与原来一致，脚本侧已验证 open/write/close 时序、
    前导 100ms/收尾 250ms 静音字节结构与播放零失败，但 agent 无听觉不能代替人耳试听）。

### 2.20 NVS 电源落盘失败回滚、即时重试与 saveErrors 可观测性（build 633 内部诊断版）（2026-12-22）

- **修复原因（来自 §2.19 纯电池 NVS 尾部无落盘现象）**：原 `persist()` 在 `write_slot` 返回前先更新 RAM `slot->info` 的
  `saves++` 和 `last_saved_uptime_s`，写失败也不回滚——既虚增成功次数，又让后续样本按“距上次失败尝试”计算间隔而空等 30s；
  且 `saveOk` 只保存最近一次结果并在重启加载后重置为 true，纯电池断串口期间若连续写失败，事后导出完全看不出。
- **改动（`diag_power` 纯逻辑 + `diag_esp` 输出，NVSv3 二进制 blob 布局与字段偏移完全不变）**：
  - `persist` 失败回滚 `slot->info` 三项头字段到上次成功值；下一条样本立即按距上次成功落盘的时间重试（成功后整窗 blob 一次补齐 RAM 中的中间样本）；
  - `saves` 语义收紧为“仅成功落盘次数”；新增 `diag_power_save_failure_count()` 累计本启动历史窗口与事故快照 `write_slot` 失败次数（`init` 归零）；
  - `diag power` 文本行与 `diag export` `powerHistory` JSON 增加 `saveErrors`（JSON 为增量键，`tools/diag_export.py` 用宽松 `json.loads` 解析不受影响）。
- **测试**：`test_diag_power` 新增 `test_persist_failure_rollback_and_immediate_retry`（首次失败元数据回滚、失败 1s 后立即重试、
  恢复后补齐中间样本并模拟重启从存储读回验证不丢、v3 字节数不变、事故写失败计入 `saveErrors`）。`make -C firmware/test_host test`
  全量 **36 套件通过**；2.06 与 2.16 编译均通过（BIN 哈希：2.16 `0x2c1000` 字节
  `77110937d83f3661753d5c27d199361252603e655ae75a6c08a2337b9287ea84`；2.06 `0x1d1000` 字节
  `3651b99645af367125ba6f776b29dc7ee0d8490aa2d0d5b06fddfbd3e74e76ca`）。2.16 已刷入 `ota_0` 验证最新记录 `fw=0.5.9/633`、
  `diag power` 汇总 `saveOk=1 saveErrors=0`、轨基线 `0F0012284664`（2.06 未刷 633，仍运行 629）。
- **刷入 633 后首次启动出现的一次 `reset=4(PANIC)` 复盘（诚实记录，与本次 `diag_power` 改动无关）**：
  - `diag history` 序列：`[164]`（23:55:07，`fw=0.5.9/632`，`reset=11`）→ esptool 刷 633 后首次 633 启动在 `app_main` 早期 panic → 1 秒内
    自动 panic 重启为 `[165]`（`23:55:38`，`reset=4(PANIC)`，`fw=0.5.9/633`）→ 后续 `[166]`（`23:55:57`）为验证脚本打开串口的 `reset=11(USB)`。
  - core dump（`size=11300` 字节，校验和正确，`appElfSha256=ed74edd05...` 与 633 ELF 匹配，`espcoredump info_corefile` 解析）栈帧：
    `panic_abort` → `esp_system_abort` → `__assert_func` → `bsp_audio_codec_microphone_init`（`esp32_s3_touch_amoled_2_16.c:325`）
    → `board_audio_codec_microphone_init`（`boards/.../board/board.c:44`）→ `buzz_audio_open_mic`（`buzz_audio.c:20`）→ `app_main`（`main.c:79`）。
  - 代码级根因链：`audio_codec_new_i2c_ctrl` 成功（`is_open=true`），但 `es7210_codec_new` 内调 `es7210_open`（`es7210.c:405`），
    前 **9 次连续 I²C 寄存器写**（`es7210.c:415-423` 的 `0x00/0x01/0x09/0x0A/0x23/0x22/0x20/0x21`）无单步重试；其中任一写遇到共享 I²C
    瞬时 NACK 即走首个提前失败出口（`:424-426`）返回 `ESP_CODEC_DEV_WRITE_FAIL` → `es7210_codec_new` 返回 `NULL` → BSP 第 325 行
    `BSP_NULL_CHECK` 走 **`assert`** → 整机 panic。这是“可重试的瞬时 I²C 失败被 BSP 硬断言放大成崩溃重启”的明确实例，也是历史上
    “像新启动一样重启”的候选机制之一（麦克风扬声器共用 I²C，扬声器初始化 `es8311_codec_new` 失败在 BSP `:292` 也有同款 assert）。
  - 后续候选治理（需用户选型后实施）：**优先方案是配置 `CONFIG_BSP_ERROR_CHECK=n`**（`priv_include/bsp_err_check.h:11-48` 自带非断言分支，
    设 `n` 后 `BSP_NULL_CHECK` 变为 `return NULL`、`BSP_ERROR_CHECK_RETURN_NULL` 返回 `NULL`，无需分叉组件即可同时覆盖麦克风与扬声器 init；
    已逐行核对 BSP 内残留裸 `assert` 不在运行期 I²C NACK 路径上），外层再做 `NULL` 容错与限次重试；备选为 BSP 上游 PR + 本地组件覆盖。
    完整分析与验收方案见 [LOW_POWER_PLAN.md](LOW_POWER_PLAN.md) §1.2 与 PR0。本次仅记录，未改音频初始化代码。

### 2.19 纯电池熄屏功耗 A-B-A 与 TF 卡 1Hz 电源记录（build 630～632 内部诊断版）（2026-12-22）

- **前两次预试的污染因素与 NVS 观测局限**：
  - 最早两段各约 7.5 分钟纯电池预试中，用户反馈“中途都亮了一次屏，是用药提醒”；第二次完成后用户在界面顺手打卡处理了该待提醒项，
    第三次（预热 SD 记录段）即未再亮屏。查源码确认 `desk_med` 提醒浮层可见时会显式调用 `screen_pwr_set_on(true)` 自动亮屏——
    属提醒预期设计，但在电池功耗对照里属于必须排除的负载扰动。
  - 纯电池期断开 USB 串口时，NVS 电源窗口只保留最后 12 个样本（30s 周期，约 5.5 分钟），且两段预试的 NVS 窗口都停在更早的落盘点
    （如 boot 146 `lastSavedUptimeS=583`、最终样本 `rtcLocal=22:59:47`，而 USB 端口直到 `23:02:50` 才重现，中间约 3 分钟纯电池期无新样本
    落盘到 NVS；`boot=147` 同样停在 `up=513`）。`persist()` 在 `write_slot` 返回**之前**就更新 RAM 中的 `slot->info.last_saved_uptime_s`
    与 `saves`，写失败时 RAM 计时仍推进，且 `saveOk` 重启后重置为 true，使纯电池期可能的连续 NVS 写失败在事后导出中被掩盖（只有断连期间
    串口缓冲里的 `power history save failed` 日志未留存）。故纯电池定量功耗对比改用 **TF 卡直写 CSV**，不走 NVS。
- **SD 电源记录实现与踩坑修复（build 630 → 632）**：
  - `pwr slog <name> [s]`：内部 SRAM 栈独立低优先级任务以 1Hz 写 `/sdcard/PL_<name>.CSV` 并每秒刷盘；REPL `get PL_<name>.CSV` base64 取回。
  - build 630 仅 `fflush`：预热 SD 段插回 USB 后守护自动打开串口复位芯片，`f_close` 未执行，磁盘目录项 size 仍为 0，`get` 读出 0 行。
  - build 632 改为每行 `fflush` + `fsync(fileno(f))`（`fsync` 在 `vfs_fat` 映射到 `f_sync`），并做**记录途中关闭串口再打开硬复位、不执行 `f_close`** 的存活测试：成功读回中断前全部 10 行 CSV，时间戳连续。CSV 增加 `scr_off` 列逐点记录屏幕熄屏状态。
  - build 631/632 增加 `med_service_diag_set_suppress`（仅 RAM）：抑制 `desk_med` 提醒浮层与亮屏、抑制 `target_play_beep` 提示音，不改提醒状态机、次数、计划或事件/NVS；`pwr slog` 自动开启并在结束/停止时恢复原值，另有 `pwr medmute [on|off]`（`#ifdef BEECORD_HAS_MED`，2.06 无 `med_service` 依赖）。`sim_backend.c` 补桩。
  - 测试：宿主 `test_host` 全量 36 套件通过、桌面 `sim flows` 通过、2.06 与 2.16 编译均通过（build 632 哈希：2.16 BIN `0x2c1000` 字节
    `b755b32674ffc66b5acdb9ad333ca1c08aa59c923c2b798b8afe06d5e07947e8`；2.06 BIN `0x1d1000` 字节
    `dca42f547acbf1ea4b3cf9d6b6b293d2c5ef29b89742cd512005186548b48e8e`）。**本次只给 2.16 刷了 build 632 跑电池对照；2.06 仍运行 build 629。**
- **正式 A-B-A 纯电池熄屏对照（全部跑在同一固件 build 632 上，1000mAh 电池，每段单独 `pwr slog` 写独立 CSV，提醒抑制自动生效，串口会话在拔线前干净关闭）**：
  - 三段纯电池段统计（段内仅按 `st1 & 0x20 == 0` 切段，偶发 `err!=0` 行不参与拟合）：

    | 段 | 模式 | 纯电池跨度(s) | 有效 1Hz 点数 | `scr_off!=1` 行数 | 稳态段(跳过前120s)点数/跨度(s) | 稳态 VBAT 均值(mV) | 稳态 VBAT OLS 斜率(mV/min) | R² | 残差SD(mV) | 稳态 VSYS 斜率(mV/min) |
    |---|---|---|---|---|---|---|---|---|---|---|
    | A1 | 0（纯黑层） | 428 | 425 | 0 | 305 / 308 | 4093.9 | -2.648 | 0.860 | 1.60 | -2.594 |
    | B | 2（Display Off） | 430 | 431 | 0 | 311 / 310 | 4086.9 | -1.460 | 0.605 | 1.77 | -2.267 |
    | A2 | 0（纯黑层） | 424 | 425 | 0 | 305 / 304 | 4078.1 | -1.410 | 0.642 | 1.55 | -1.686 |

  - 三段纯电池样本 `st2` 均恒为 `0x55`（电池放电、未充电），`scr_off` 全程为熄屏（提醒零亮屏、零意外唤醒）。完整汇总 JSON 与三段 CSV
    保存在 `build/bod-ab-20261222/`（`A1.csv`、`B.csv`、`A2.csv`、`aba_crossover_summary.json`，不入库）。
  - **诚实结论（不能用单次斜率直接宣称模式 2 大幅省电）**：
    - A1 与 A2 **同为模式 0**，稳态 VBAT 斜率分别为 `-2.648` 与 `-1.410 mV/min`，**重复段自身差异达约 61%**；而 **B（模式 2）与 A2（模式 0）几乎相等（`-1.460` vs `-1.410 mV/min`，差约 3%）**。
    - 若机械用 `B / mean(A1, A2)` 会算出“斜率降低约 28%”，但该数字完全由 A1 偏陡拉动（A1 紧跟充电拔线、处在更高电压段 4.10V 附近的锂电 OCV 斜率更陡区间，残余充电弛豫也更长），不可信。
    - **工程结论**：在当前未启用 CPU 自动调频/轻睡（`CONFIG_PM_ENABLE=n`、CPU 固定 240MHz、LVGL worker 持续运行）的配置下，纯电池熄屏的主要功耗由 CPU/系统底噪负载主导，**模式 0 与模式 2 的熄屏电池电压下降速率在可重复段中无显著差别**；面板 Display Off 的主要确定收益是熄屏/唤醒体验与面板帧流切断（前序已验），不是靠它单独解决续航。下一阶段若要实质降低纯电池待机功耗，应优先做 **CPU 降频/轻睡与 LVGL worker 节拍/负载优化（第二阶段省电方案）**，并用仪器电流测量（mA 档）做定量 A/B。
  - 测试结束后设备已恢复：`pwr slog` 停止、`medmute=0`（提醒恢复正常）、`screen mode 2`、`screen on`，`pwr rails` 为 `0x80..85=0F0012284664 drift=0`，`DCDC` 保持 3.3V 基线。

### 2.18 2.16 桌面主按钮与小组件/用药行子容器吞点击修复（build 629 内部诊断版）（2026-12-22）

- **现象与用户线索**：2.16 触控退回 400kHz 后用户确认“其他都还好”，但桌面**“开始录音”**按钮与小组件**“吃药打卡”**卡片经常需要点几次，用户主动怀疑“点击区域问题”；日志窗口内 `CST9217` 读错/硬件复位为 **0**（触点已正常上报），且已触发的起录与开始提示音严格 1:1 配对（无 `CUE_WAIT` 误取消）、未触发时完全没有对应回调日志——定位方向指向 LVGL 命中测试与事件分发。
- **根因（LVGL 源码 + 仿真命中热力图实锤）**：
  - LVGL `lv_obj_constructor` 中基础对象默认 `clickable = 1`（`lv_obj.c`），而 `lv_label_constructor` 默认 `lv_obj_set_clickable(obj, false)`（label 触摸穿透）；`lv_indev_search_obj` 先递归子对象、命中子对象即返回，事件默认不向父级冒泡；`lv_obj_hit_test` 首行 `if (!lv_obj_is_clickable(obj)) return false;`。
  - 因此可点击卡片内部的纯布局/展示 `lv_obj` 子容器若只关 `scrollable` 而不关 `clickable`，就会把落在子容器矩形内的点击吞掉：
    - `desk_home.c` `s_record_btn` 的子容器 `s_record_icon_circle`（图标圆底）与 `texts`（`flex_grow=1` 盖住标题/副标题区）吞掉了按钮主体区域；
    - `desk_widgets.c` `card` 的子容器 `head`（标题行）与 `state_row`（状态行）吞掉了卡片标题与状态行区域；
    - `desk_med.c` 的纯展示助手 `badge_create`（状态小徽章，用于 `open_slot_clicked`/`removed_amend_clicked` 行）与 `icon_circle_create` 以及 `style_plain` 包装的纯布局容器同样未默认关 `clickable`（缝隙或落在徽章/容器上的点击会被截住）。
  - 对照正常工作的 `desk_appearance.c`（显式给 `preview`/`copy` 设 `clickable=false`）与 `desk_settings.c`（子对象全是 label）验证了这一差异。模态弹窗的 `s_dialog`/`s_ov_card` 保留 `clickable=true` 是刻意阻断点击穿透到背景层，不改。
- **修复（纯命中标志调整，零尺寸/位置/颜色/文本改动）**：
  - `desk_home.c`：`s_record_icon_circle`、`texts` 显式 `lv_obj_set_clickable(..., false)`；
  - `desk_widgets.c`：`head`、`state_row` 显式 `lv_obj_set_clickable(..., false)`；
  - `desk_med.c`：`style_plain` 默认加 `lv_obj_set_clickable(obj, false)`（与原有 `scrollable=false` 对称；`row`/`back` 等可点行随后立即显式 `set_clickable(..., true)` 覆盖，内层真按钮由命中测试优先递归命中）、`badge_create` 与 `icon_circle_create` 同样默认 `clickable=false`；
  - `sim/sim_board.c`：补 `power_axp_request_expected_poweroff` 空操作桩（修复 build 624 起桌面/手表宿主仿真链接缺符号；2.06 非桌面固件不编译上述 `desk_*.c`）。
- **仿真器自动化命中验证（真实 LVGL indev 事件路径）**：
  - 注意 `sim_main.c` 无头模式以 `shot_path != NULL`（传 `--shot`）为前提；不带 `--shot` 时 `--ptr` 会进入交互式 SDL 窗口模式不退出。本地扫描脚本 `build/sweep_clicks.py`（不入库）对每个 `(x, y)` 网格点执行 `ui_sim --scene ... --shot ... --ptr tap@150:x,y --frames-ms 2200 --expect-*`。
  - **修复前**：`home` 网格触发 52 点（`y=180..200` 按钮内部整片死区，仅上下 padding、左窄边、右侧箭头/缝隙列命中）；`widgets-med` 触发 92 点（标题行与状态行内部死区，仅卡片四边与行间水平缝隙命中）。
  - **修复后**：`home` 网格触发 **88** 点，整张按钮矩形 `x=30..450, y=160..220` 全实心命中、外部全未命中；`widgets-med` 网格触发 **132** 点，整张卡片矩形 `x=30..450, y=80..180` 全实心命中、外部全未命中。
  - **视觉零变化与回归**：`home`、`widgets-med`、`med-today` 三个场景修复前后 BMP **逐字节完全一致**（且 PNG 已 ReadMediaFile 检查清晰无乱码/裁切）；2.16 桌面 `make -C firmware/sim flows` **通过**；`make -C firmware/test_host test` **36 套件 0 失败**（含字体检查）。
- **构建与双板刷入（内部诊断版 `0.5.9 / build 629`，未公开发布，仅写各自 `ota_0` `0x410000`）**：
  - 双板串行构建通过（先 2.06 后 2.16，保留 `managed_components` 为 2.16 依赖）。2.16 BIN `0x2c1000` 字节，SHA-256
    `54df804d6295bed290828a259c2e0b9fd1202da130923064141a954c00ac6d48`；2.06 BIN `0x1d1000` 字节，SHA-256
    `3609288a8506199eef481f567fd82aac2eec0cf6c5bbd5d6e4c39781150efc58`。
  - 实机启动核对：2.16 `diag history` 最新 `fw=0.5.9/629`、`pwr rails` 为 `rails OK: 0x80..85=0F0012284664 drift=0`；2.06 `diag history` 最新 `[20] ... slot=ota_0 fw=0.5.9/629 board=2.06`。
- **2.16 实机用户点按验收**：按指示分别点“开始录音”文字正中、麦克风图标正中、副标题（每次起录后按 KEY3 正常停录），以及小组件“吃药打卡”标题/图标/状态行各一次，用户结论：**“做好了，都一点即中”**。串口窗口交叉核对：起录 `3` 次、正常完成保存 `3` 次（均 `read_errs=0 encode_errs=0`），`CST9217` 读错/复位 **0**，BOD/重启/轨漂移 **0**，结束后 `pwr rails` 仍为 `rails OK ... drift=0`。

### 2.17 2.16 DCDC 电压轨被 I²C 错写拉低与欠压锁死根因治理（build 624～627 内部诊断版）（2026-12-22）

- **18:36 欠压掉电与漏封存复盘**（原始导出 `build/bod-incident-20261222-184200/`，串口日志 `build/key3-fix-serial.log`）：
  - 插 USB 充电（VBUS≈4.95V、VBAT≈3.87V、约 37% 电量、CC 充电态）下 Studio 连续下载 12 个 OGG 后，屏幕于 uptime≈284.2s
    进入模式 2（`disp_on_off`），≈284.7s 下载 `REC_6a8683502b554e69_6A86.OGG`（558878B）并发密集 notify 时出现
    `E BOD: Brownout detector was triggered`，bootloader 打印到分区表即中断，USB 串口消失，整板黑屏约 5.5 分钟；
    短按 PWR、拔插 USB 后短按均不亮，最后“长按 PWR 10～15s 松开再短按（约 2 次）”于 18:41:41 以 `POWERON` 恢复开机。
    用户全程未动 USB 线。
  - 旧规则因 `pmicOff`（POR 域）残留 `0x01` 跳过覆盖 `pwr_inc`，导致 BOD 前 30s 未进独立事故槽；同时上一窗口留住了
    boot 128 `up=225s` 的两条 `repair` 样本（`0x34` 读到 `0xCF` 调试位后触发旧版立即修复写），以及 `ch_dbg_en` 自恢复真实生效的证据。
- **根因链三项实锤与假设验证**：
  1. **人为关机判定改为一次性 NVS `pwroff_exp`**（build 624）：`diag_power_should_capture_incident` 简化为
     `is_poweron && !expected_manual_poweroff`；2.5s 警告与松手取消均经 `power_axp_request_expected_poweroff` 交电源任务
     （内部 SRAM 栈）异步写/清 NVS，启动消费清零。宿主测试 `test_should_capture_incident_skips_manual_pwr_off` 已改为新签名断言。
  2. **I²C 指针错位把 DCDC1 从 3.3V 写成 3.1V**：干净冷启动 `0x80..0x85=0F0012284664`（`0x82=0x12`），一次串口打开触发
     `USB_UART_CHIP_RESET` 后下一启动变为 `7F6810284664`（`0x82=0x10`=3.1V）且跨热复位保持；同次启动读 `0x50` 返回
     `10 28 46 64 00 00 00`（`0x82` 起的内容）且返回码成功。原理图确认 DCDC1=`VCC3V3` 同时供 ESP32 `VDD3P3` 与 LCD 排线 11/15 脚。
     另查实 18:36 当次 DCDC1 仍为 `0x12`（3.3V），故 3.1V 是后续异步复位+总线异常引入的退化态，而原始 18:36 还涉及电源保护卡点
     （PMIC DCDC1 UVP 2.805V/60µs 先于 SoC BOD level 7≈2.44V 动作并整板锁电）。
  3. **IDF 5.5.6 错误路径级联**：NACK 返回 259 且日志为 DEBUG 静默；`fsm_rst=1` 不清中断位/不发 STOP；NACK 分支双 `trans_start`
     后关中断 mask，残留中断在下一笔 `enable_intr_mask` 时触发又被 `xQueueReset` 清掉队列事件，造成持锁空等约 100ms 后失败——
     解释了成簇 `firstErr`、~80～100ms 总线停顿与 RTC `ESP_ERR_TIMEOUT` 连带超时。另发现 `pdMS_TO_TICKS(3)` 在 100Hz tick 下等于
     **0 tick**，导致 build 626 初版 3ms 探活退避形同虚设（build 626 实测 60s 内 `i2cErr=7`、`resyncFail=5`）。
- **实现（build 625～627，均未公开发布）**：
  - build 625：只读 `pwr reg <hex> [n]`（`ONE` 逐字节与 `BLK` 块读对照）、`pwr mon` 电压流；
  - build 626：DCDC 基线守护（`power_guard_dcdc_cfg_*`，启动+周期 10s，二次 20ms 一致读 + `STATUS1` 校验确认后只写差异项并读回，
    失败即停、落一条 `state` 现场，内部 SRAM 栈任务执行）；ADC 自修复改连续 2 拍确认 + 写前即时三寄存器复核 + `repair_adc_config`
    fail-fast + `before` 不单独写 NVS；触控 SCL 400k→100kHz（仅 2.16，**628 已退回 400kHz**，见下）；后台独立任务版 `pwr mon` / `pwr mon stop` 不阻塞 REPL；
  - build 627：PMIC 读失败后 **20ms（2 tick）** 真实退避 + `0x03==0x4A` 探活校验 + 原读单次重试（写接口不自动重试）；`sample_once`
    与 `read_diag_group` 读间隔加 10ms；`rtc_pcf` I²C 超时 100→300ms；`pwr detail` 增加 `I2C_DIAG` 统计行。
- **离线测试与构建**：`make -C firmware/test_host test` 全量 **36 个测试套件 0 失败**（`test_power_guard` 新增 DCDC 基线用例并更新
  连续 2 拍确认契约，`test_diag_power` 适配新签名）。双板串行构建（先 2.06 验证共享代码编译、后 2.16 保留其 `managed_components`）
  均通过，内部诊断版 `0.5.9 / build 627`：2.16 BIN `0x2c1000` 字节，SHA-256
  `a4b6ed5fb3fd906684e21d6be02016c27ffff75c2a9940da8499ff35615034c3`；2.06 BIN `0x1d1000` 字节，SHA-256
  `ef63e0396a9adaf279fcc8a5db923d741d94ded384f4a55e0ddb974dc77e0d87`（2.06 未刷机）。2.16 只写应用槽 `ota_0`（`0x410000`），
  保留 NVS、录音与 otadata。压测辅助脚本与日志位于本地 `build/bod-ab-20261222/` 与 `build/*.py`（不入库）。
- **实机压测结果（2.16 刷入 build 627，`ota_0`；电池已充至约 84～94%）**：
  - **轨守护自动恢复验证**：刷入前 `0x82=0x10`（3.1V），刷入启动后 `pwr detail` 显示 `DCDC=0F001228466400`、`pwr rails` 为
    `rails OK: 0x80..85=0F0012284664 drift=0`；后续守护进程打开串口产生 `USB_UART_CHIP_RESET`（boot 137）后仍保持 `0F0012284664`。
  - **静置 45s 基线**：5 次完整 `diag_sample` 全部 `sampleErr=0`、`adcErr=0x0`（对比此前频繁多组 `FF` 失败明显改善）；
    `I2C_DIAG` 的 `firstErr` 仅 +2（3→5）；仍有个别时刻 `0x49` 与 RTC 同时瞬时失败（如 uptime 34.2s，在模式 2 熄屏后约 1.4s），
    初始 NACK 根因未完全归零，列为继续观察项。
  - **A 组（模式 2，每轮熄屏确认 `off=1` 后 0.5s 立即下载目标大文件，轮间亮屏，3 轮）**：3/3 下载成功且 CRC 三方一致
    （`crc16=20321`，55～61KB/s），零 `BOD`、零 `rst:` 重启、零轨漂移；1429 个有效 `PMON` 样本最小 VBAT/VBUS/VSYS 为
    **4105 / 5053 / 4340 mV**，`st1/st2` 全程恒为 `38/32`（未进 VINDPM、未限流），`reg34` 调试位 0 次异常。
  - **B 组（模式 0 纯黑覆盖层，同 A 时序 3 轮）**：3/3 CRC 一致通过，零重启零漂移；有效样本最小 VBAT/VBUS/VSYS 为
    **4113 / 5054 / 4348 mV**。A、B 两组在压测全程均稳定，未观察到模式 2 特有的欠压跌落。
  - **C 组（模式 2 全程熄屏不亮屏、连续 8 轮批下载，总时长约 190s，贴近 Studio 连续多文件同步）**：8/8 全部下载成功且 CRC 一致
    （纯传输段约 9.2～9.8s/轮，55～60KB/s），约 3700 个有效 `PMON` 样本最小 VBAT/VBUS/VSYS 为 **4116 / 5041 / 4348 mV**，
    零 BOD、零重启、零轨漂移。`pwr mon` 以 50ms 高频轮询叠加 BLE/SD 负载期间底层 `firstErr` 增加较多（大量经探活+重试恢复），
    但最终结果全部成功、`pwr detail` 收尾 `sampleErr=0 ADC_ERR=0x0`、`rails OK`。
  - **Studio 真实自动同步复测**：压测结束后重开 Beecord Studio，自动连上设备（参数与 18:36 一致：`itvl=15ms`、协商 `MTU=247`、
    DLE `251B/2120us`）并连续自动下载 **8 个 OGG 文件全部完成**（54～59KB/s，`sync marked` 正常落标记），该会话窗口内
    `buzz_dl` 完成 8/8，**0 条固件 warning/error 日志、0 BOD、0 重启、0 轨漂移**，同步后 `pwr detail` `VBAT=4122mV/94%`、`sampleErr=0`。
- **build 628 补充实机验收（2.16 与 2.06 均刷入 `ota_0` 运行 `0.5.9/628`）**：
  - **触控速率结论（已回退）**：626/627 的触控 100kHz 实机手感发涩、常需多点几次，串口日志实锤 CST9217 驱动连续报
    `esp_lcd_touch_cst9217_read_data(125): Read data failed` 与 `CST9217: Trigger hardware reset`（100kHz 下触控驱动通信异常）。
    628 将 `BOARD_TOUCH_SCL_SPEED_HZ` 退回 `CONFIG_BSP_I2C_CLK_SPEED_HZ`（400kHz）后，复测整段触控窗口内 `CST9217` 失败/复位为 **0**，用户确认“其他都还好”。
    同时 `sim` 补齐 `power_axp_request_expected_poweroff` 空操作桩（修复 624 起桌面仿真链接缺符号，watch/desk 共用 `sim_board.c`）。
  - **`pwroff_exp` 人为关机标记实机验收通过**：
    - 取消分支（627）：日志 `PWR long press 2.5s warning`（757.604s）→ `PWR warning cancel on release`（758.704s），设备未关机、无 NVS 写失败告警；警告时预断电异步落盘生效（对应窗口 `lastSave=manual`）。
    - 人为 6s 关机再开机：首次在 627 上测时守护脚本等端口重现 4s 即开串口（4.51s），早于 4.61s 的 `diag_esp_record_boot`（`I (4614)`）约 0.1s 触发 `USB_UART_CHIP_RESET`，把首次 `POWERON` 启动在落盘前重启掉，只留下 `reset=11`；将守护重连打开等待改为 **10s** 后复测（628），`diag history` 记录到 **`[143] reset=1(POWERON)`（22:35:20，`fw=0.5.9/628`）**，随后守护打开串口产生 `[144] reset=11(USB)`；`pwr_inc` 事故快照槽仍为 **`boot=96`** 未被覆盖。证明 `pwroff_exp` 写入、跨 PMIC 断电保存、首次 `POWERON` 消费清零并跳过 `pwr_inc` 封存全链路实机生效。
- **尚待确认／边界说明**：
  - BOD 等级与 PMIC `0x23`/`0x81` 欠压去抖阈值本轮刻意未改；若后续纯电池低电量或更重负载下仍复现深跌，再单独出方案评审
    （如把 BOD 调到约 2.98V 让 SoC 在 PMIC UVP 之前复位自愈，或增加 UVP 去抖，须用户明确同意）。
  - `pwr mon` 在 `vTaskDelayUntil` 后的时间戳仍受总线事务耗时与 `fflush` 影响，分析电压应以有效样本值与 `err` 列为准。

### 2.16 录音启停意图幂等与异步提示音修复（KEY3 停不了／补按重开）（2026-12-22）

- **问题现象**：用户反馈按 KEY3 不能停止录音（一下一下短按、未出现“已暂停”），TF 卡上多出连续多个分段录音，
  其中一段 45.5s 录音因后续 agent 切主页打开串口触发 USB 复位（18:12:49，`reset=11`）由 journal 恢复保存（已告知用户）。
- **根因（长开串口实时日志实锤）**：按键识别本身正常（三次按键日志均为 `key=KEY3 event=click`），问题在控制队列：
  `ui_rec_task` 的同一队列 `s_q` 混装用户 `TOGGLE` 命令与提示音事件，而 `beep_play` 为同步阻塞播放（codec 重开＋
  100ms 前导静音＋两声音调＋250ms 尾静音＋DMA 排空，实测单次约 **1.05 秒**）。事件分支又在 `beep_for_event` 之后才
  `forward_to_ui` 转发 UI 状态。实测时间线：按下停止 `31.134s` → `33.304s` 才 `recording done`（延迟 **2.17s**）→
  停止提示音播到 `34.534s` → `'已保存'` toast 直到 `34.774s`（距按下 **3.64s**）；用户等待期在 `33.594s` 补按的一次
  `click` 以相对翻转 `TOGGLE` 入队，等队列排空轮到执行时（`35.97s` 后）录音已回 IDLE，于是 `TOGGLE` 执行成了**新起录**
  （`36.044s`），造成“停完自动回到 00:00 重开、越按段越多”。
- **修复（`ui_rec` 公共层，不改按键映射与 300ms 双击窗口）**：
  - 新增硬件无关纯逻辑状态机 `main/sys/rec_intent.{c,h}`：用户意图在控制任务串行循环内计算，与底层 `recorder_idle`
    双向对齐；`STOPPING` 期间重复 toggle 幂等忽略；停止完成后 **1.5s 冷却窗口**拦截补按重开（冷却后可正常重录下一段）；
    开录提示音阶段为 `CUE_WAIT`（暂不真正起录），期间再按或超时回 IDLE 并作废旧 token，迟到的 `cue_done` 绝不误起录；
    静音模式（`sound_enabled=false`）直接 `START_REC`。
  - `ui_rec.c` 新增独立提示音任务 `beep_task`（prio 1）与独立队列 `s_beep_q`：全固件唯一的 `beep_play` 调用点迁到该任务；
    `ui_rec` 事件分支改为非阻塞投递提示音（队列满只丢提示音）并**立即 `forward_to_ui`** 转发页面/toast；`EXEC_START`／
    `EXEC_STOP` 由控制任务串行调用 `buzz_recorder_start/stop`；低电停止保留 `s_stop_low_pending` 三短音及 toast 抑制逻辑。
  - 仿真兼容：补 `sim/stubs/esp_timer.h` 与 `sim_freertos.c` 的 `esp_timer_get_time`（`mach_absolute_time` 实现）；
    `sim/Makefile` 与 `main/CMakeLists.txt` 加入 `rec_intent.c`。
- **离线测试与构建**：`test_rec_intent` **35 checks，0 failed**（正常 cue/起停、停止幂等与 1.5s 冷却拦截补按、CUE_WAIT
  取消与旧 token 作废、静音直开与 cue 超时、外部启停对齐与起录失败回 IDLE），`make -C firmware/test_host test` 全量
  通过（含字体检查）；2.16 与 2.06 `sim flows` 全部通过（含用药提醒中 KEY3 停录 `med-stop-alert` 场景）。双板串行签名
  构建通过（`0.5.9 / build 623`，内部诊断版不发布）：2.16 SHA-256
  `3cff13494b83371b61034f54b738803e33d08e33022b5ecd89e2ee6fcfe54c69`；2.06 SHA-256
  `790df3708dd2589538d2332bae4ee0bf49ecc193b8f68a6303c39f5329045edb`（2.06 未刷机，共享 `ui_rec` 逻辑）。
- **2.16 实机长开监听验收**（证据 `beecord/build/key3-fix-serial.log`，设备 `ota_0 / 0.5.9 / 623`，同一串口连接全程不断开）：
  用户按之前习惯反复启停与连续尝试停止，确认“做了几次，都正常”。日志统计：`recording started` 3 次、
  `recording done` 3 次、STOPPED 事件 3 次严格配对；三次 `click` → `recording done` 延迟分别为 **250ms、300ms、170ms**
  （修复前为 2170ms），`已保存` toast 在封尾后 **130～270ms** 弹出；`task_wdt` 0 次、`Backtrace` 0 次、`stop failed` 0 次、
  panic 0 次；最终 `reclvl` 为 `state=0` 空闲，最后一段录音 9.02s 完整保存。测试间的录音均正常落盘保留在卡上。

### 2.15 2.16 熄屏面板低功耗三模式与实体按键验收（2026-12-22）

- **实现范围**：2.16 熄屏新增低功耗模式（基于官方 `esp_lv_adapter_set_dummy_draw` 切断 SPI 帧流、LVGL worker 与
  `msg_pump` 不停摆 + CO5300 官方面板命令），三模式可通过 REPL `screen mode [0|1|2]` 切换，不持久化，重启默认
  **模式 2（Display Off + dummy draw）**。板级接口在 `boards/board_api/include/board.h` 声明，2.16 在
  `boards/.../display.c` 实现薄封装，2.06 与 `sim` 返回不支持桩并退回原纯黑层。`screen_pwr.c` 负责进入顺序、
  唤醒顺序（恢复面板命令→隐藏黑层→关 dummy 全屏重绘）与失败回滚／熔断（`screen_pwr_low_power_fused()` 可查）。
- **仿真与构建**：修复 `sim_board.c` 缺少 `power_axp_request_power_flush` 桩的链接问题并补低功耗板级桩后，
  `make -C firmware/test_host test` 全量通过（含 `fontcheck`），2.16 与 2.06 `make -C firmware/sim flows` 操作流
  回归均通过（仿真 `panel deep sleep=0` 走原纯黑层）。双板隔离环境串行签名构建通过（`0.5.9 / build 621`，不发布）：
  2.16 `0x2c1000` 字节，SHA-256 `55a191786207969e135b1568c84c281e48d3b13d80e0a6c34f6ff8733ecb83f4`；
  2.06 `0x1c1000` 字节，SHA-256 `85f7bde59eb3e6a3b8653cbdffb348e41cd4c7232af72eed64968feaf7f499ea`。
  2.06 仅构建验证未刷机、行为不变。
- **2.16 实机三模式延迟与稳定性**（证据 `build/verify-modes-621-20261222-175609/`，设备 `ota_0 / 0.5.9 / 621`）：

  | 模式 | 循环次数 | 熄屏命令平均／最大耗时 | 亮屏命令平均／最大耗时 | 结束 `fused` |
  |---|---|---|---|---|
  | 0 纯黑层基线 | 30 | 12.7ms / 74.8ms | 19.9ms / 54.9ms | 0 |
  | 1 Deep Standby | 20 | 165.4ms / 169.7ms | 1396.2ms / 1399.8ms | 0 |
  | 2 Display Off | 50 | 39.2ms / 199.3ms | 24.8ms / 270.8ms | 0 |

  全程 `Backtrace` 0 次、`panic` 0 次、core dump 为空。模式 2 下 0.07s 间隔快速交替切换后以 `off` 结束，
  收敛检查 `off=1` 与最后一次目标一致；随后唤醒正常。模式 1 的约 1.4 秒亮屏延迟来自官方驱动 `disp_sleep` 唤醒时
  硬件 reset（10+150ms）及重发整套 init 命令表，故默认选模式 2 保证日常手感。
- **画面与实体按键验收**：模式 2 下“设置页→熄屏→唤醒”后用 `ui snap` 存 SD 卡并经 `get snap.bmp` 拉回，
  字节数 691,254B 与声明完全一致，转 PNG 读图确认文字／图标／布局完整、无花屏／残影／偏色（证据文件
  `snap_after_wake.png`）。用户实体按键验收四项全部通过（用户原话“1-4 全部正常，符合预期，熄屏亮屏都很快”）：
  ① 主页物理屏幕显示正常；② PWR 短按熄／亮反复 5 次均快速且画面正常；③ 熄屏状态下长按 PWR 约 3s 能从黑屏唤醒
  弹出关机警告、松手取消且不关机；④ 录音中熄屏再唤醒录音正常继续并最终保存（TF 卡新增
  `REC_183132121209439b_1831.OGG` 206,944B 与元数据）。复核 `screen mode=2 supported=1 fused=0 off=0`、
  core dump 无有效记录、VBAT 3756mV／电量 24% 真实有效（`build/verify-lp-user-*`）。
- **附注（非本改动缺陷）**：测试早期用 `ui snapusb` 经串口导出 921KB base64 时，快照在 LVGL 任务内连续 `printf`
  导致 IDLE 任务看门狗（5s，配置只告警不重启）周期告警并把 `Backtrace:` 文本插进 base64 流（addr2line 证实为
  `task_wdt_timeout_handling`／`lv_refr` 快照渲染帧）；改用 `ui snap` 存 SD 卡后零告警、文件字节无损。
- **补充：录音会话页计时与格式说明间距对齐原型（build 622）**：用户反馈录音时 `12:47` 大字号计时与下方
  “Ogg Opus…”提示间距过近。原型 CSS `.rec-format` 虽写 `margin-top:3px`，但 `.rec-time` 带 `line-height:66px`
  行框下留白，Chrome headless 渲染暖瓷原型实测两行实际像素间隙为 **14px**（计时字形底 y=160、提示顶 y=175），
  而 LVGL `FONT_TIMER` label 紧贴字形无行框余量，原 `margin_top=3` 在仿真图中实测间隙仅 **5px**（y=147→153）。
  将 `desk_rec.c` 的 `s_format_label` `margin_top` 改为 **12**，仿真 `rec` 场景改后实测提示顶移至 y=162、
  实际像素间隙 **14px**，与原型一致；`rec` 与 `rec-paused` 两张渲染图均经 `ReadMediaFile` 读图确认下方电平带／
  按钮／提示无重叠无裁切。`sim flows`、全量 `test_host test`、2.16 目标构建通过。
- **尚未完成／边界**：纯电池 30 分钟 VBAT 放电功耗 A/B 对照尚未做（验收时电量仅约 24%，需充高后由用户配合拔 USB
  测试模式 0 与模式 2 的压降／续航差）；模式参数不持久化（重启固定回模式 2，若需长期默认关闭可后续改配置项）；
  数小时以上连续熄屏、OTA／下载中熄屏、mode 1 深睡长期循环未做长测；CPU 240MHz 与部分外设静态供电仍在，本模式
  主要节省面板显示扫描／像素发光与 SPI 刷屏功耗，实际省电幅度以纯电池对照实测为准。当前仅 2.16 支持，2.06 未改行为。

### 2.14 电池欠压关机实锤、断电池 POR 对照、ADC 自恢复与 PWR 按键链路诊断（2026-12-22）

- **02:16 与 12:35 两次自动关机定性为电池耗尽欠压保护断电，排除软件崩溃与低温**：
  - 事故快照机制首次捕获真实 `POWERON` 路径（`build/diag-incident-20261222-161955/`）：boot 79 在电池供电下
    最后成功落盘于 `12:34:42`（uptime 9170s，30 秒周期连续未中断、当拍 `sampleErr=0`），下一拍起停止写 NVS；
    boot 80 于 `16:18:14` 以 `ESP_RST_POWERON` 启动。昨晚 boot 73 同样在电池供电运行 2h11m（7865s）后停止落盘。
  - 读数失真根因：`pwr raw` 逐字节单读返回正确芯片 ID（`0x03=0x4A`）与 `0x34=0xD0`、`0x30=0xFF`，排除 I²C
    字节错位，证实 `0x34` bit7:6 的 `ch_dbg_en` 被异常置位导致 ADC 复用锁定，VBAT 恒显 4157mV、电量恒为 100%；
    插 USB 后 `0x01=0x32` 为 CC 恒流充电态，直接证伪“满电”。断电前样本 `flags` 为 `SCREEN_OFF=1`、未录音、未开 BLE。
- **断电池 >30 秒 POR 基线对照**（`build/por-baseline-20261222-164238/`）：用户断开电池超过 30 秒后插回并按 PWR
  开机（boot 86 `POWERON`、`pmicOn=0x01`），原锁存的 `pmicOff=0x20`（DCDC 欠压来源）POR 后归零为 `0x00`，证实上次
  关机来源确为欠压；`0x30=0x1F`、`0x34=0x0D`（`ch_dbg_en=0`）、真实 `VBAT=3396~3499mV`、`PCT=3%`、`VSYS=3732mV`、
  `ADC_VALID=0x3D`、`0x80=0x0F` 全部恢复。1000mAh 电池在熄屏纯电池下约 2h11m～2h32m 耗尽至约 3%；2.16 熄屏仅为
  纯黑覆盖层加触摸停用（CPU／LVGL／外设未休眠），平均放电电流偏高属独立功耗课题，本版未改电源策略。
- **内部诊断固件 `0.5.9 / build 619`（仅本地刷 `ota_0`，不发布、不进 OTA 渠道）**：
  - `main/sys/power_guard.{c,h}` 接入 `power_axp.c`：检测 `0x30` 与 `ch_dbg_en` 异常自动清除并读回校验（只写 `0x30`、
    `0x34` 高 2 位、`0x36` bit6，绝不写 DCDC／LDO 开关、充电或保护阈值），`saveReason=repair` 前后样本落盘与
    `ADC_REPAIRED`（`flags` bit13）标记，冷却与失败退避；1Hz 无效电压／电量不喂 `power_feed_sample`，连续 3 拍不可信
    才将 UI 置 `--`；`diag_power_adc_valid_mask` 收紧调试位检查；低压（未充电 <3.6V）5 秒周期采样与跨档／跌 ≥50mV
    加密落盘（`saveReason=lowvolt`，5 秒最小强制间隔）；3.45V 连续 8 拍电压低电兜底（复用 `handle_low_battery()`，
    仅活动录音自动保存停录，空闲仅日志）；PWR 中断使能位丢失走冷却重配。启动 `s_boot_config` 保留未修改的原始快照。
  - 导出 JSON `powerSample` 新增 `slot` 字段；`adc_debug` 在 `0x34..0x3D` 组读失败时记 `0xFF`（未知，不再把填充
    `0xFF` 伪算成 `7`）；手动 `diag flush` 同步更新窗口最后一条样本的 `saveReason=manual` 以便导出直接追溯；
    `diag_export.py` 自动打印最近 `POWERON`、事故快照末段与当前最新样本摘要。
  - **2.16 PWR 按键时序实测（固件内 50ms 采样 `pwr keytrace` 命令，采样期暂停后台按键清位）**：清除低 4 位状态后
    实测得到干净脉冲——按下沿锁存 `0x02`、按住满 1500ms 锁存 `0x04`（`ponlp`）、短按松手同拍锁存 `0x09`（`0x01`
    松手沿 + `0x08` 短按位）、长按松手仅锁存 `0x01`；这些状态位在 `0x41` 对应使能位关闭时也会锁存。
  - **PWR 单击／2.5s 长按警告／松手取消（按用户评审阈值）**：独立 100ms 任务 `pwr_key_task` 调纯逻辑
    `pwr_key_fsm_step` 跟踪上述位（读完清除状态位、漏按下沿用 1.5s 回推起点），松手 `0x08` 立即发单击（不加双击
    等待窗口），按住满 **2.5s** 投递关机警告事件并弹出原型已有的“即将关机…”层（倒计时 3→2→1，3.5s 窗口覆盖到
    6s 硬件断电），警告后松手投递 `KEYD_EVENT_WARN_CANCEL` 立即收起警告不关机；1.5～2.5s 中按松手无操作；
    **双击仍未启用**。预断电落盘通过 `power_axp_request_power_flush()` 异步通知电源轮询任务执行，禁止在 LVGL 任务
    上下文直接写 NVS。
  - **人为正常按键关机不覆盖事故快照**：`ESP_RST_POWERON` 时若 `pmicOff` 读取成功且恰为 `0x01`（纯 PWR 拉低
    OFFLEVEL 关机），跳过 `diag_power_capture_poweron` 保留原事故快照；欠压 `0x20` 等其他来源照常封存。
- **修复一次自引入实机 panic（PSRAM 栈写 NVS）**：首版把 `diag_esp_flush_power()` 直接放进 `lvgl` 任务的按键
  分支，导致长按 4.5s 时 Flash 写关 Cache 触发 `cache_utils.c:141 esp_task_stack_is_sane_cache_disabled()` 断言
  崩溃，提示层在 `flush` 之后未能显示。core dump（`build/key-test-diag-20261222-171915/coredump.elf`，raw 格式
  `-t raw` 解析）栈帧确认 `lvgl` 任务栈地址位于 `0x3c2e...`（PSRAM），调用链 `handle_key_msg`→`diag_esp_flush_power`
  →`nvs_set_blob`→`spi_flash_disable_interrupts_caches_and_other_cpu`。改为异步请求后该断言消除。测试前已用
  `esptool erase_region 0xc12000 0x10000`（OTA 布局 `coredump` 分区，`parttool.py` 核实偏移）清除旧转储作干净基线。
- **测试与双板构建**：`make -C firmware/test_host test` 全量通过（`test_power_guard` **190 checks，0 failed**、
  `test_diag_power` **208 checks，0 failed**；覆盖 `pwr_key_fsm` 实测脉冲回放、2.5s 边界、松手取消、同拍松手不补发
  警告、边沿补偿与读失败推进）。双板隔离环境严格串行签名构建通过：2.16 `0x2c1000` 字节，SHA-256
  `4cc40de55d20b7b2ba2158002c8d1bf7a1d4fb56ac0a1b16c65075141755e835`；2.06 `0x1c1000` 字节，SHA-256
  `602602e11b50619397c2078f32fc3b6b61db1816a78175c5dd4fe32d212ae8db`。
- **2.16 实机验收通过项**（最终二进制证据 `build/verify-key25-final-20261222-173209/`）：
  - 设备运行 `ota_0 / 0.5.9 / 619`，真实电压电量恢复：`VBAT=3679mV`、`VSYS=3913mV`、`PCT=18%`（充电中真实回升）、
    `ADC=0x1F`、`ADC_VALID=0x3D`、`ADC_DEBUG=0`、`DCDC=0F...`；同会话 `diag flush` 后导出确认当前窗口末样本
    `saveReason=manual`。
  - 实时串口监听（`build/key-live-serial.log`）与用户视觉确认一致：`t=39.885s PWR short press IRQ`（短按亮灭屏正常）；
    `t=48.885s PWR long press 2.5s warning` → `t=48.925s power history flushed`（40ms 完成内部 RAM 栈落盘）→
    `t=49.385s PWR warning cancel on release`（用户确认 2.5s 弹出关机提示、松手立即取消且不关机，第 2 步符合预期）。
  - 人为长按 6s 正常关机再按 PWR 开机（boot 110 `POWERON`、`pmicOn=0x01`、`pmicOff=0x01`）后，`pwr_inc` 保持
    `bootSeq=96` 未被覆盖（`build/verify-key25-result-20261222-172517/`）；多轮长按与正常开关机后 core dump 均为空。
- **尚未实机验证的边界**：断电池 POR 后 ADC 正常，运行中自动写入清除异常 `ch_dbg_en` 的路径未在实机触发（仅宿主
  测试和手册位属性保证）；新固件尚未经历下一次真实电池耗尽断电（低压加密曲线与事故快照叠加效果待验）；3.45V
  电压兜底停录未做真实放电触发验证；`pwr keytrace` 仅作本地诊断观测命令，采样期间临时接管按键轮询（最长 30s）。
  共享 I²C NACK（259）与 PMIC 寄存器被异常改写的底层根因未根治。仓库正式最新发布版本仍为 0.5.8／build 618，
  源码当前改为 0.5.9／build 619 不得表述为已发布。

### 2.13 异常断电事故快照与 PMIC 有效性诊断（2026-12-22）

- 电源诊断升级为 **4 个轮换窗口 + 1 个独立事故快照**：`pwr_a..pwr_d` 轮换，`ESP_RST_POWERON`
  后先将最近旧窗口复制到 `pwr_inc`，再创建当前窗口；USB 复位不触发事故封存。格式 v3 可读取既有 v2
  窗口，封存旧窗口时升级为 v3；事故写入失败保留上一份快照。诊断阶段由每 5 分钟改为每 30 秒落盘。
- 运行样本新增 STATUS1/2、VBUS good、ADC 调试通道、逐通道有效位、`0x22..0x24` 保护配置和
  `0x80..0x86` DCDC 配置，配置变化参与事件保存。保留位、通道开关、量程和运行中零值参与有效性判定；
  VBAT 高位按数据手册改为 6 位。PWRON／PWROFF 经数据手册确认为只读，只保存快照，不做软件清零或写入。
- `test_diag_power` **168 checks** 通过，覆盖四窗口淘汰、POWERON 事故封存、后续 USB 启动不覆盖、
  事故写失败保留旧快照、v2 读取与 v3 封存、ADC 饱和／零值／保留位及无效通道不误报电压事件。
  `make -C firmware/test_host test` 全量通过，`git diff --check` 通过。
- 双板签名构建通过：2.16 `build/diag-power-2.16`，BIN `0x2c1000` 字节，SHA-256
  `78ad00e26f4e616b6964f61423d0098931ffaa8176ac07ca50e4364c6fec873a`；2.06
  `build/diag-power-2.06`，BIN `0x1c1000` 字节，SHA-256
  `a339816c705d6b20befa163eb4777e39ccf5bfedd0573b5a4055e343f9bf1ad5`。
- 2.16 已写入 `ota_0`，保持 0.5.8/build 618、NVS、录音和启动历史。两轮导出确认 v2 boot 75/76
  与 v3 boot 77/78 可共存，`rejected=0`；boot 78 在运行 3/32/62/92 秒留下 4 条样本，随后 boot 79
  USB 复位后旧窗口仍完整，`saveOk=true`。`pwr detail` 可读 `STATUS=3832`、`PROTECTION=063F00`，
  DCDC 成功时读到 `7F001228466400`，总线失败时保存 `FF` 与错误码。core dump 为空。
- 当前 `adcCtrl=0xFF`、ADC debug=3，故逐通道有效位为 0；VSYS／PMIC 温度继续标为无效，不解释为零值测量。
  事故封存的真实 POWERON 路径尚未人工触发，本轮实机验证覆盖的是 v2 迁移、30 秒落盘和 USB 跨启动恢复。
- 实机证据：`build/verify-diag-power-v3-20261222-100019/first/` 与 `second/`。此前异常断电的原始 NVS
  恢复记录保存在 `build/diag-incident-20261222-091115/`。

### 2.12 双窗口掉电现场与温度诊断（2026-12-22）

- 新增 `diag_power` 硬件无关双窗口格式：NVS `bee_diag:pwr_a/pwr_b` 分别保存当前／上一启动窗口，
  每窗口 12 个样本，带启动序号、样本序号、保存原因和逐窗口／逐条 CRC32。每 30 秒采样，首样本及
  每 5 分钟保存；电源／温度／状态／错误变化触发限频 30 秒的事件保存，主动 `diag flush` 可立即落盘。
- 启动保存 PMIC `0x20..0x27`、`0x80..0x86`、`0x50..0x57`、IRQ 与初始化前状态；运行样本含 RTC、
  VBAT／VBUS／VSYS、全部 ADC 原始字节、PMIC 温度／TS、ESP32-S3 独立温度、录音／BLE／熄屏／存储和
  内部堆。`diag power`、`diag export`、`pwr detail` 均已接入，`diag_export.py` 同步导出上述内容。
- ADC 映射按数据手册详细寄存器表修正为 `VBAT(34/35) → TS(36/37) → VBUS(38/39) →
  VSYS(3A/3B) → PMIC 温度(3C/3D)`；无效通道显式输出 `null`。ESP 温度量程采用芯片驱动支持的
  −10～80℃，避免超出可选量程导致初始化失败；TS 测量使能保持原值，避免改变无热敏电阻板卡的充电行为。
  PWR 初始化只清自身 IRQ 位，保留其他电源事件。
- `make -C firmware/test_host test` 全量通过；新增 `test_diag_power` **97 checks** 覆盖双窗口重启恢复、
  环绕、周期／事件／主动保存、写失败及 CRC 隔离。2.16／IDF 5.5.6 与 2.06／IDF 5.4.4 签名 OTA 构建通过；
  签名镜像分别为 `0x2c1000`、`0x1c1000` 字节。
- 当前 2.16 已部署基于 0.5.8/build 618 的该诊断镜像至 `ota_0`，NVS、录音和启动历史保留。实机两轮独立
  导出确认 boot 68/69 双窗口均恢复、`rejected=0`、JSONL 全量可解析；VBAT≈4157mV、VBUS≈5072mV、
  ESP 温度 41℃。另一次 35 秒同会话验证第二样本、主动落盘和录音 idle；随后导出确认上一窗口 boot 70
  的 2 个样本完整保留且当前窗口独立，未见 PANIC／重启，core dump 为空。
- **新暴露的硬件诊断事实**：VSYS 与 PMIC 温度 ADC 持续读零，TS 原始值为 16371（饱和无效），ADC 控制
  运行中曾读到 `0xFF`；部分启动的 DCDC／温度配置读取出现 `ESP_ERR_INVALID_STATE`。这些通道现在均保留
  原始值／错误码，不能标记为有效测量。当前只验证了 USB 复位下的跨启动恢复，尚未人工制造低温欠压断电。
- 实机证据：`build/verify-diag-power-20261221/verified/`、`final-export/`、`final-second/`、
  `final-35s.log`、`boot-and-flush.log`。

### 2.11 2.16 列表清空后导航崩溃修复与 v0.5.8 发布（2026-12-20）

- 现象与定位：0.5.7 在 2.16 上运行期间再次 PANIC（`diag history` reset=4，boot seq 43）。core dump：`task=lvgl`，`desk_list_apply_theme()`（`desk_list.c:323`）→ `lv_obj_set_height()` → `lv_obj_set_style_height()` → `lv_obj_send_event(LV_EVENT_STYLE_CHANGED)` → `lv_event_send()` 崩溃；调用来自底部导航 `nav_clicked → desk_shell_navigate(DESK_PAGE_HOME) → desk_shell_refresh_theme()`。根因：`desk_list_render()` 在空列表／存储不可用／格式化分支执行 `lv_obj_clean(s_box)` 销毁全部行对象，但 `s_rows[]` 缓存仍保留已释放的 LVGL 对象指针；之后任意导航触发主题刷新时访问悬空行对象（PSRAM 堆复用后表现为事件列表损坏）。
- 修复（提交 `21dac9b`，随 v0.5.8 发布）：`desk_list.c` 新增 `list_rows_reset()`，在每次 `lv_obj_clean(s_box)` 后清空 `s_rows[]`；`desk_list_apply_theme()` 与 `list_visible_update()` 对空行指针跳过；保留 0.5.7 的全部修复。
- 验证（本地签名 2.16 镜像写入 factory 测试，保留 NVS）：录一段 2.04s 录音使列表生成行对象 → 触发设置格式化路径进入非挂载存储分支清理列表 → 在录音列表与桌面间多次往返，无 PANIC，启动/导航正常；证据 `firmware/build/fix-2.16/list-clear-repro.log`。`make -C firmware/sim flows` 通过。
- **v0.5.8 发布验收**：源码提交 `21dac9b`（tag `v0.5.8`）。本轮仅固件变更，经用户确认跳过 mac-test（自动触发 run `50633204057` 已取消）；最终 `firmware-build` run `50633204126`、`firmware-host-test` run `50633204106` 均通过。Release 7 项资产已发布为 Latest（`2026-12-20T13:52:45Z`）；镜像 run `50633794305` 直传 ModelScope `v0.5.8/`，`/dl/` 与 ModelScope 7 项资产完整下载与摘要复核通过；stable 切换为 `cb4000cd…8cfc` / `281d0f4d…c344`，Appcast 保持 0.5.4（备份 `build/channel-backup-pre-v0.5.8/`）。
- 双板线上 OTA：2.16 修复验证构建 factory 0.5.7/617→0.5.8 用 **462.552s**，确认 `ota_0 / 0.5.8 / 618 / idle`，`storageTotal`、1 条录音、用药计划 v17／4 条事件保留；2.06 官方 0.5.7→0.5.8 用 **300.891s**，确认 `ota_0 / 0.5.8 / 618 / idle`，5 条录音／10 个文件保留。微雪项目页已撤回 0.5.7 审核修改并更新提交 0.5.8 审核（待官方审核），证据在 `build/verify-v0.5.8/` 与 `../docs/beecord/waveshare-upload-09/`。
- 边界：2.16 仍存在既有共享 I²C／PMIC／RTC 间歇错误；mac-test 本轮未运行，不应写成已通过。

### 2.10 2.16 蓝牙启动崩溃与主页日期观感修复（2026-12-20，v0.5.7 已发布）

- 现象：0.5.6 在 2.16 点主页/同步页开启蓝牙时 PANIC（`diag history` reset=4；coredump `nimble_host` `assert failed: xQueueSemaphoreTake queue.c:1713 (pxQueue->uxItemSize == 0)`；复现时 `buzz_cmds` 在 `esp_nimble_init → npl_freertos_eventq_init` 触发 TLSF `remove_free_block` 异常，串口先出现 `BLE_INIT: Malloc failed`）。
- 定位：2.16 主题版把 LVGL 对象/文本/样式堆（约 90KB）放在内部 RAM，`desk_ui: UI model up` 内部空闲由主题前 83.5KB 降至 69.8KB；存在 6.3s 录音后更降至 62.7KB，启动后 `heap` 仅 `internal free 36924 / largest 15360`。BLE 控制器需要内部 DMA 内存，开启前可用量不足导致 `esp_bt_controller_init` 分配失败并引发堆/队列损坏；“无录音”或无主题状态仅勉强通过，属于脆弱边界。
- 修复：仅 2.16 启用 `CONFIG_LV_USE_CUSTOM_MALLOC`（`boards/esp32_s3_touch_amoled_2_16/sdkconfig.defaults`），新增 `main/ui/desktop/lv_mem_esp.c` 用 `heap_caps_malloc(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)` 实现 `lv_malloc_core`／`realloc`／`free` 等 LVGL 分配钩子（PSRAM 分配失败回退内部堆），`desk_task.c` 在 `ui_init` 保留链接锚点；2.06 继续使用 C 库分配。同时主页暖瓷／石墨日期字号由 `FONT_SUBTITLE` 14 改为 `FONT_DESK_BODY` 16，时间/日期间距由 4 改为 16（时钟区仍 100px），对应原型 `.theme-modern .clock-date` 同步为 16px。
- 验证（本地签名 2.16 镜像临时写入 `factory` 0x10000、保留 NVS 与录音）：启动后 `heap` 内部空闲 **127,908B**、最大块 **86,016B**；`ble on` 后内部空闲 **85,860B**、最大块 **53,248B**，连续 `ble on/off/on` 无 crash；走同步页真实路径 `ui page sync` + `ui ble` 开启/关闭蓝牙、CLI INFO/LIST/med events 全部通过；逐页导航（settings/about/appearance/widgets/med/list/home）与 `ui snapusb` 抓帧无异常，内部空闲保持约 127.6KB。实机抓帧 home（`build/fix-2.16/home-live.png`）确认日期 16px 与间距改善。`make -C firmware/test_host test` 553 checks 通过；`make -C firmware/sim flows` 通过。
- **0.5.7 发布与双板 OTA（2026-12-20）**：源码提交 `b330d0b`（tag `v0.5.7`）；最终 mac-test run `50626644492`、双板构建 run `50626644495`、固件宿主 run `50626644536` 均通过；受保护镜像 run `50629326695` 直传 ModelScope `v0.5.7/`，`/dl/` 与 ModelScope 7 项资产完整下载与摘要复核通过；生产 stable 切换为 `819b9731…805d` / `4514e01e…26b`，旧渠道备份在 `build/channel-backup-pre-v0.5.7/`，Appcast 保持 0.5.4。2.06 官方 0.5.6→0.5.7 线上 OTA **299.013s**→`ota_1 / 0.5.7 / 617 / idle`，5 条录音／10 个文件保留；2.16 修复验证构建 factory 0.5.6/616→0.5.7 线上 OTA **462.136s**→`ota_0 / 0.5.7 / 617 / idle`，`storageTotal` 与用药计划 v17／4 条事件、1 条录音保留。微雪项目页已更新并提交 0.5.7 审核（待官方审核）。证据在 `build/verify-v0.5.7/`。
- 边界：2.16 仍存在既有共享 I²C／PMIC/RTC 间歇错误；0.5.6 已发布的 2.16 固件仍有蓝牙启动崩溃问题，已由 0.5.7 修复；受影响且无法开启蓝牙的设备需经 USB 合并镜像升级后恢复备份。

### 2.9 v0.5.6 固件发布与双板生产 OTA 验收（2026-12-20）

- 发布源码 `f24ad78d6efc9c72bbebd45d0b877a3a9b5481a7`（tag `v0.5.6`），双板固件 **0.5.6 / build 616**，Studio 保持 **0.5.4 / build 17**，Appcast 不变。最终 mac-test run `50619358556`、双板固件构建 run `50619358578`、固件宿主测试 run `50619358561` 均通过；本地生产 RSA 签名、合并镜像逐段校验、`validate_firmware_manifest.py`、独立 Ed25519 验签及 7 项资产 `SHA256SUMS.txt` 均通过。
- Release 已发布为 Latest（`2026-12-20T11:57:36Z`，7 项固件资产）。受保护镜像 run `50622014886` 使用 `firmware_only=true` 完成 GitHub 下载、元数据与摘要校验后直传 ModelScope `v0.5.6/`；本机通过自有 `/dl/` 与 ModelScope 完整下载 7 项，`shasum -a 256 -c SHA256SUMS.txt`、清单结构与三地址校验、逐字节复核均通过。生产 `channels/stable.json*` 切换为 `9180c3e9…a374` / `e5c3fe73…5c64`，直连与 `/dl/` 同字节；`channels/appcast.xml` 保持 v0.5.4（`7b400bfa…d8f3`），旧渠道备份在 `build/channel-backup-pre-v0.5.6/`。
- 2.06 真实线上 BLE OTA（0.5.5→0.5.6）通过：`testRealBLEOnlineFirmwareUpdate` 耗时 **302.589s**，包 SHA-256 `2d005d93…39d9`，最终 INFO 为 `0.5.6 / 616 / ota_0 / idle`，`storageTotal` 保持 15,923,707,904，5 条录音／10 个文件与存储占用保留；证据在 `build/verify-v0.5.6/production-ota-2.06.log`、`production-final-info-2.06.log`、`production-final-list-2.06.log`。
- 2.16 双主题测试固件（保留的 P3 factory 0.5.5/615）首轮完整传输与首次 RSA 验签通过，但 FW_APPLY 时 `esp_ota_set_boot_partition` 的第二次 RSA 验签返回 `mbedtls_rsa_public failed, err: -17040`（RSA_PUBLIC_FAILED + MPI_ALLOC_FAILED），设备返回 4500 storage_error 并留在 factory 0.5.5；根因是主题 UI 使运行态内部 RAM 余量下降（BLE 开启时更紧）。随后恢复正式 0.5.5 应用至 factory 并清空 otadata（保留 NVS 与分区表），再执行真实线上 OTA：正式 0.5.5 从日志记录的偏移 2,887,680 续传，`fw_update: resume ota_0 at 2887680`、两次 `Signature verified successfully` 与 `boot partition selected: ota_0` 均通过，测试耗时 **13.464s**，首启健康检查通过并确认 `0.5.6 / 616 / ota_0 / idle`。最终独立 INFO 的 `storageTotal` 保持 63,833,325,568；`med status` 与 BLE `med events` 保持 `storeEpoch=1 / planVersion=17 / maxSeq=4` 及 4 条事件；`ls`/`list` 均为 0 条录音，与升级前基线一致。证据在 `build/verify-v0.5.6/ota-serial-2.16.log`、`production-ota-2.16.log`、`production-final-info-2.16.log`、`production-final-med-2.16.log`。
- 后续项：0.5.6 正常启动（BLE 关闭）时 `desk_ui: UI model up, internal free=69784 bytes`，而 OTA 首启保持 BLE 时仅 28,032 B；0.5.6 升往后续版本时应评估避免 `esp_ota_end` 与 `esp_ota_set_boot_partition` 重复 RSA 验签或进一步释放内部 RAM，本版已按 2.16 硬件预览限制记录。
- 微雪 Beecord 项目页更新了封面、gallery-05／06、正文和双板 0.5.6 合并镜像默认映射；重载草稿后 SSR 预览返回的两个 0.5.6 条目 `size=12656640`、SHA-256 与本地合并镜像一致且 product_ids 分别为 2.06／2.16，页面确认**已提交审核，待官方审核**。提交后页面不是已公开状态，公开版本仍以官网为准。截图与字段见 `../docs/beecord/waveshare-upload-07/`。

### 2.8 2.16 外观主题 P3 设置与持久化（2026-12-20）

- 范围：设置首行“外观”（显示当前主题并进入外观二级页）；外观页用 LVGL 绘制暖瓷／石墨色板卡片、选中描边与勾选标记（不保存预览位图）；
  点击即时应用运行态，持久化经 `buzz_cmds` 服务任务写入 NVS（`SETTINGS_THEME`，`bee_cfg/theme`，1=暖瓷默认／2=石墨），
  结果以 `DEVICE_NOTICE_THEME_SAVE_OK / DEVICE_NOTICE_THEME_SAVE_FAILED` 通知 UI；失败 toast「已应用，保存失败，重启后可能恢复」；
  启动在 UI 创建前加载持久化主题，缺失／非法回退暖瓷。`ui_toast` 文本缓冲 48→64 字节，容纳 16 汉字失败文案；字体词表补 25 个字符。
- `make -C firmware/sim themes`：暖瓷／石墨各 **64 张**，共 **128 张**真实固件 C 页面＋LVGL 帧（新增 `appearance`、`appearance-save-failed`）；
  新增外观场景、保存失败、设置页与外观行双主题逐张读图核对，其余既有场景回归；日志无 LVGL 图片源错误或断言失败。
- `make -C firmware/sim flows`：全部通过。新增 P3 操作流：设置首行触摸进入外观页、点击石墨／暖瓷卡片切换主题并断言持久值、
  `--saved-theme graphite` 启动恢复、`--theme-save-fail` 注入写失败（运行态 graphite、持久值仍 porcelain）、返回设置；既有格式化调试行索引随首行插入由 4 更新为 5。
  100 次连续切换后对象树计数 **257/257**（较 P2 的 230 增加外观常驻页面对象）。
- `make -C firmware/test_host test`：全部套件通过，端到端 **553 checks, 0 failed**；`test_settings` 覆盖主题默认值、合法值 1/2、classic/越域拒绝与重启往返；
  字体门禁通过（**437** 个 UI 中文字符、数字占位符与等宽居中）及 Ogg 对拍／反向验证通过。
- `make -C firmware/sim BOARD=watch clean all flows`：2.06 构建与 10 条按键／触控操作流通过；2.06 无外观入口，仅共享字体、设置表与通知枚举产生镜像增量。
- 双板串行目标构建通过。2.16／IDF 5.5.6：`beecord-amoled-2.16.bin` **2,807,376 字节（`0x2ad650`）**，4 MiB 槽余量 **1,386,928 字节（`0x1529b0`）**；较 P2 增加 **29,184 字节（`0x7200`）**。
  2.06／IDF 5.4.4：`beecord-amoled-2.06.bin` **1,784,400 字节（`0x1b3a50`）**，4 MiB 槽余量 **2,409,904 字节（`0x24c5b0`）**；较 P2 增加 **19,888 字节（`0x4db0`）**。
- **实机验证（2026-12-20，2.16）**：
  - 测试前备份 NVS／otadata／分区表／factory 到 `~/beecord-artifacts/*-2.16-20261220-pre-p3*`；用本地生产 RSA 密钥构建签名 P3 镜像，
    仅写 `factory` 槽（0x10000）并清空 `otadata`；bootloader、A/B 分区表、NVS 保持，启动为 `factory / 0.5.5 / 615 / board=2.16`，
    用药计划 v17、4 条事件、设置与录音保持。首启偶发一次 RTC 读取失败（既有共享 I²C 问题，随后恢复，不归因于本阶段）。
  - **实机缺陷 1（P2 遗留）**：`*_apply_theme()` 在栈上拷贝 6.3KB `device_snapshot_t`（`desk_med_apply_theme` 另加 2KB `med_snapshot_t`），
    导致 `task main` 栈溢出（3584B，随后表现为日志锁内存损坏／异常）。修复：`desk_shell_device_snapshot()` / `desk_shell_med_snapshot()`
    使用桌面外壳静态 PSRAM 共享快照替代所有桌面页大栈副本；2.16 主任务栈 3584→8192。修复后启动至 `UI up`，`tasks` 显示 lvgl 栈高水位 9232/16384B。
  - **实机缺陷 2**：点击外观卡片触发 PANIC（`assert failed: esp_task_stack_is_sane_cache_disabled()`）——LVGL 任务栈位于 PSRAM，
    不可直接执行 NVS/Flash 写。修复：新增 `buzz_cmds_set_theme()`，持久化在 `buzz_cmds` 服务任务执行并发布主题保存通知，UI 显示结果 toast。
  - 修复后实机抓帧：设置页及外观页暖瓷渲染正常（`build/verify-p3-2.16/`，文档图 `images/2.16/p3-live-*.png`）；
    用户点击「石墨」后出现 toast、界面即时切为石墨且选中态更新；复位／重连后启动日志 `theme=2`，设置行显示 `石墨 ›`、外观页选中石墨，确认 NVS 持久化恢复。
  - 验证后写回原 factory／otadata／NVS 备份并确认设备恢复 `ota_1 / 0.5.5/615`（用药计划 v17、4 条事件、设置与存储保持）。
  - **30 分钟稳定性冒烟（2026-12-20，2.16；按用户指示保留 P3 测试固件）**：重新写入签名 P3 镜像至 `factory` 并清空 `otadata`，
    单串口会话每 20s 保屏、每 40s 轮换 桌面→设置→外观页、每 5min 采样 `heap`／`tasks`；30.0 分钟无 PANIC／WDT／断言／栈溢出／重启
    （`crash=false`，`reset_banners=0`）。内部 RAM free 43,564～43,576 B（结束 43,292 B，min 42,828 B），PSRAM free 8,195,244 B 恒定，
    LVGL 栈高水位 9,152～9,232 B（16KB 栈）。期间既有共享 I²C／PMIC 异常复现：RTC 读取失败 2 次（启动 `ESP_ERR_INVALID_STATE`、
    43s `ESP_ERR_TIMEOUT`）、PMIC 采样失败 7 次（STATUS1/STATUS2/PERCENT/VBAT）、PWR IRQ 读取失败 1 次，均自行恢复且未重启，不归因于 P3。
    证据：`build/verify-p3-2.16/soak/soak.log`、`soak-summary.json`。冒烟后按用户指示保留 P3 factory 镜像与当前 NVS，
    未恢复 0.5.5（原备份仍在 `~/beecord-artifacts/`）。
- 证据边界：30 分钟冒烟不等同长期稳定性验收；AMOLED 功耗未测（需外接功耗仪）；实机未注入 NVS 写失败（失败提示由宿主／仿真覆盖）；Studio 远程选择未开放。

### 2.7 2.16 外观主题 P2 全页面迁移（2026-12-20）

- 范围：暖瓷／石墨覆盖主页、独立录音屏、录音列表、同步、设置、关于、小组件、用药动态内容与系统／OTA 浮层；取消未迁移页经典回退，classic 仅用于开发对照。新增 16px Regular、16px Bold 与 16px 动态用药字体。
- `make -C firmware/sim themes`：暖瓷／石墨各 **62 张**，共 **124 张**真实固件 C 页面＋LVGL 帧，已逐张读图；日志无 LVGL 图片源错误或断言失败。关于页底部说明曾受导航遮挡，改为独立纵向滚动区后，双主题均经真实 `down → move → up` 触摸路径确认两行说明完整可达；回归截图已纳入 `make flows`。
- `make -C firmware/sim flows`：导航、双主题启动、跨页换肤、列表与设置、用药操作流全部通过；100 次连续切换后对象树计数 **230/230**。关于页新增滚动容器，因此计数较 P1 的 229 增加 1。
- `make -C firmware/test_host test`：全部套件通过，端到端 **553 checks, 0 failed**；字体门禁（410 个 UI 中文字符、数字占位符与等宽居中）及 Ogg 对拍／反向验证通过。
- `make -C firmware/sim BOARD=watch clean all flows`：2.06 的 10 条按键／触控操作流通过；`make BOARD=watch scenes` 生成 9 张场景，抽帧确认主页、录音错误 Toast 和 OTA 接收／就绪／回滚保持现有外观。
- 双板串行目标构建通过。2.16／IDF 5.5.6：`beecord-amoled-2.16.bin` **2,778,192 字节（`0x2a6450`）**，4 MiB 槽余量 **1,416,112 字节（`0x159bb0`）**；较 P1 增加 **561,984 字节（`0x89340`）**。新增 `ui_font_cjk16b.c.obj` 为 **75,052 字节**，`ui_font_med16.c.obj` 为 **504,904 字节**。
- 2.06／IDF 5.4.4：`beecord-amoled-2.06.bin` **1,764,512 字节（`0x1aeca0`）**，4 MiB 槽余量 **2,429,792 字节（`0x251360`）**。
- 证据边界：P2 仅有宿主仿真与目标构建结果，未进行新固件实机烧录、AMOLED 功耗或长期稳定性验收。正式外观设置入口与 NVS 持久化属于后续 P3，Studio 远程选择未开放。

### 2.6 2.16 外观主题 P1 技术试验（2026-12-20）

- 范围：暖瓷／石墨仅覆盖主页／设置页及共享导航；未迁移页面和独立录音屏统一回退经典外观，未开放正式外观设置入口或 Studio 远程选择。
- `make -C firmware/test_host test`：553 checks、字体门禁与 Ogg 对拍全部通过。
- `make -C firmware/sim scenes`：62 张真实固件 C 页面＋LVGL 帧已逐张读图；`make -C firmware/sim flows` 全部通过，日志无 LVGL 图片源错误或断言失败。主题启动、未迁移页经典回退、独立录音屏经典回退、跨页换肤与 100 次连续切换均通过，末次对象树计数 **229/229**。
- `make -C firmware/sim BOARD=watch clean all flows`：2.06 构建与按键／触控操作流通过；抽帧复核现有手表外观未改变。
- 双板串行目标构建通过：2.16 固件 **2.114 MiB**，4 MiB 槽余量 **1.886 MiB**；相对既有诊断镜像增加 **70.3 KiB**，新增 `ui_font_cjk16` 对象约 **70.8 KiB**，三套主题描述合计 **288 字节**。2.06 固件 **1.683 MiB**，与既有镜像差 **−48 字节**。
- 附加 AddressSanitizer 构建在 SDL 初始化阶段阻塞，已停止，未计入通过证据；普通构建、对象树计数和完整操作流均通过。P1 仅有宿主仿真与目标构建结果，未进行新固件实机烧录、AMOLED 功耗或长期稳定性验收。

### 2.5 0.5.4 正式发布与生产升级验收（2026-12-20）

- 发布标签 `v0.5.4` 对应提交 `bb9d68c`，包含 Studio UI 设计令牌与共享组件收敛（`a6c052d`）和 `DSInlineProgress` 原生进度无障碍值修复；Studio 为 0.5.4 / build 17，双板固件保持 0.5.2 / build 614。
- 本地 SwiftPM 测试通过；本地 UI 定向验证设置（含官网入口）、控制台、设备删除进度/结果条与全部用药弹窗用例通过。`AccessibilityAuditUITests` 在本机环境报 `Audit failed to complete in time`，由 CI 复核。
- 最终 mac-test run `50513348092` 全绿；生产预检 run `50513355757` 通过；正式签名公证构建 run `50513796271` 通过；镜像 run `50514336997` 将 10 项资产直传 ModelScope `v0.5.4/`。
- 本机从 `/dl/` 完整下载 10 项并通过 `shasum -a 256 -c SHA256SUMS.txt`；DMG 通过 `codesign --verify --deep --strict`、`spctl`（Notarized Developer ID）、DMG/App `stapler validate`；appcast 版本 17、固定 URL、长度与 Ed25519 验签通过；固件清单校验和独立 Ed25519 验签通过，固件资产与 v0.5.2 同字节。
- 生产 Studio 已通过 Sparkle 从 0.5.3 / build 16 实际发现、下载、安装并重启为 0.5.4 / build 17，安装后签名、公证与 staple 复核通过；`channels/appcast.xml` 与直连 ModelScope、`/dl/` 返回同字节（SHA-256 `7b400bfa…d8f3`），`channels/stable.json*` 保持 0.5.2 原始字节。

### 2.4 0.5.3 正式发布与生产升级验收（2026-12-19）

- 发布标签 `v0.5.3` 对应提交 `6a95cfd`，含 PR #33 设备用药事件序号回退游标修复；Studio 为 0.5.3 / build 16，双板固件保持 0.5.2 / build 614。
- 最终源码 mac-test run `50340846228` 通过；生产预检 run `50340868342` 首次因 runner 排队超时取消，重跑后 `verify-key` 与 `sign-notarize-check` 通过；正式签名与公证构建 run `50348461286` 通过。本地 SwiftPM 407 项通过（12 项跳过），Studio 构建成功。
- 镜像 run `50349621999` 完成 GitHub 下载、元数据与校验文件核对后直传 ModelScope `v0.5.3/`；本机通过 `/dl/` 完整下载 10 项并通过 `SHA256SUMS.txt`。镜像 DMG 通过 `codesign --verify --deep --strict`、`spctl`（Notarized Developer ID）、DMG/App `stapler validate`；appcast 结构、版本 16 与 enclosure Ed25519 签名通过；固件 BIN / 清单 / 签名与 v0.5.2 同字节。
- 生产 Studio 已通过 Sparkle 从 0.5.2 / build 15 实际发现 0.5.3 发布说明、下载、验签、安装并重启为 0.5.3 / build 16；再次检查显示“You're up to date!”。生产 `channels/appcast.xml` 与直连 ModelScope 同字节，`channels/stable.json*` 保持 0.5.2 原始字节。

本地 SwiftPM 包的测试 target 不属于 xcodeproj scheme，故 L1 与 L2/L3 分两条命令。
上述命令按表选择，不再作为所有提交的统一前置条件；**CI 的完整工作流不变**，`mac-test` 执行前两条，
`firmware-host-test` 与 `firmware-build` 覆盖固件宿主测试和目标构建，`asr-bridge` 按既有规则运行。
本地按范围减少重复跑批不等于可以合并红色 CI。

**当前规模（2026-12-15 源码与本机门禁跑批复核）**：SwiftPM 六个 test target 共 **348 项**；
默认运行有 **8 项按环境跳过**（BLE 活体、loopback 活体、真实删除、真实固件检查与写入、真实线上更新、真实重连、
2 小时波形基准等），其余通过。
Xcode scheme 共 **62 个场景**：10 个 App 层单元测试（9 个关键活动协调／安装选择 + 1 个真实菜单 action）、
13 个骨架/设置（含连接方式默认值与持久化 4 项）、20 个设备/录音库、4 个控制台、7 个 Accessibility Audit、
4 个 Studio 辅助固件更新场景，以及 4 个 App 自动更新场景。计数用于说明覆盖面，不代替每次提交的最新 CI 结果。

**2026-12-17 用药提醒落地后的规模补充**：SwiftPM 六个 test target 共 **401 项**，默认运行 **12 项按环境跳过**
（原 8 项 + 4 项 2.16 实机用药活体 `MedicationLiveTests`），完整跑批 401 项 0 失败；新增用药 UI 用例
`MedicationUITests` 9 项已并入 Xcode scheme，由 mac-test CI 与既有 UI/AX/审计场景一起执行（P4/P5 验收记录见
[MEDICATION_PLAN](MEDICATION_PLAN.md) §12.7/§12.8）。Xcode 场景总数以当次 CI 输出为准，不在本文静态累加。

App 更新测试使用 `BeecordStudioTests` 覆盖活动组合、全部活动类型、终止提交、等待期间新增活动、安装选择、
待安装“稍后”不永久跳过版本、普通退出先取消待安装再退出与真实菜单 action；`AppUpdateUITests` 覆盖默认自动检查、偏好重启持久化、
关键任务等待和取消。UI 启动参数统一带 `-uiTestWindow`，隔离真实 Sparkle 更新器，使用无网络演示后端；
`-resetAppUpdateSettings` 只重置测试专用偏好，不清空生产 Sparkle 状态。

2026-12-15 PR2 首轮完整 Xcode 跑批：60 个场景中 **53 项通过**；App 单元测试 8/8、
App 更新 UI 4/4、辅助固件更新 UI 4/4 通过。7 个 Accessibility Audit 仍复现本机系统 `Code=-56` 超时，
因此首轮不记为全量通过。第二轮为 **52/60 通过**：7 个相同 AX 系统审计失败，另有自动检查偏好
用例在设置窗已存在时重复点击侧栏入口而失败，已修正测试辅助方法。随后专项复测持续在应用启动注册阶段
报告 `does not have a process ID`，清理残留实例后仍未形成有效结果，故该修正与完整门禁均交由干净 CI 复核，
不记为本机专项通过。设置与菜单已实拍并读图核对：
[设置页](images/app-update-settings-actual.png)、[App 菜单](images/app-update-menu-actual.png)，
未见截断或异常布局。

CI 最终复核：main `58c95d1` 的 mac-test run
[49440302182](https://github.com/scottli139/beecord/actions/runs/49440302182) 全部通过，SwiftPM **348 项**
（8 项按环境跳过、0 失败）、appcast **11 项**、Xcode **52 个 UI 场景 + 8 个 App 单元测试（共 60/60）**；
此前失败的 AX 审计与窗口恢复用例均通过。发布检查 run
[49440338454](https://github.com/scottli139/beecord/actions/runs/49440338454) 的 Secret／公钥与独立验签通过，
App 和 DMG 均获 Apple `Accepted`，staple 与 Gatekeeper 检查通过。双板普通／签名 A/B 构建 run
[49440302348](https://github.com/scottli139/beecord/actions/runs/49440302348) 全部通过。
首次发布检查曾因官方 tar 的 `bin/` 目录层级写错而失败，已在 `58c95d1` 修正并重跑通过。

公证 artifact 本机复核：下载的 DMG SHA-256 为
`8196ddea6bc5f041f2be587552b06affd162d3ef1a3025668044e659b18a07ba`，与 CI 输出逐字节一致；
DMG `stapler validate` 通过，App 经 `spctl` 接受为 `Notarized Developer ID`，嵌套签名 `codesign --verify --deep --strict`
通过。App 单独执行 `stapler validate` 时，本机两次遇到 Apple CloudKit `NSURLErrorDomain Code=-1005`，
该在线复核未完成；同一 artifact 已在 CI 完成 App staple 和 Gatekeeper 验证，不以本机网络失败否定 CI 结果。

2026-12-15 appcast 发布工具本机验收：`test_validate_appcast.py` **11 项全部通过**，含临时密钥的
真实 feed／DMG 验签及篡改拒绝；实际生成 appcast 经结构、签名与 SHA-256 复核通过。
`sign_studio_app.sh` 已对临时副本完成 Sparkle helper 与主 App 分层签名，并核对展开后的 Sandbox mach-lookup 权限。
独立 Release 副本另已使用正式生产 Developer ID 身份完成分层签名，
主 App、Sparkle framework、Installer／Downloader、Autoupdate、Updater 均确认该身份、Team ID 和 runtime；
`codesign --verify --deep --strict` 通过，最终 entitlements 包含正确的 `com.beeuc.beecord.studio-spks/-spki`。
正式公证与 protected Secret 的工作流结果单独记录，不用开发签名代替。

2026-12-15 PR4 staging 实收与修复：

- 完整 SwiftPM **348 项、8 项按环境跳过、0 失败**；`AppActivityCoordinatorTests` **9/9** 通过，
  包含全部活动类型和待安装普通退出取消。完整 scheme 中 App 层单元测试 **10/10**（含真实菜单 action）通过。
  appcast 工具 **14 项**通过，新增 DMG Apple Developer ID 验签、身份不符及未签名拒绝。
- 完整 Xcode 跑批的 UI 测试运行器停在系统“XCTest 启用 UI 自动化”授权，最终报
  `Timed out while enabling automation mode`，因此本机没有形成 62 个场景的完整通过结果。
  测试运行器另遇到测试 Keychain 登录密码授权，已拒绝调试进程读取，未读取或修改登录密码和真实凭据。
- 并行 Xcode 构建曾因共享 ASR 临时产物发生 `lipo` 文件竞争；改为顺序构建后，9 项更新相关测试通过。
  本机门禁不并行执行多个 Xcode 构建。
- N→N+1、异常恢复、A→B 密钥轮换、临时书签目录中的 4 条录音和 13 个文件均已实收。
  清理辅助样本后，最终复核又以 3 条录音、10 个文件重复验证正常升级、待安装普通退出不安装和轮换，
  设备页三条录音均显示已校验。
  最终三版 CI（`49478653325`、`49478668723`、`49478687426`）中 App 与 DMG 的公证均为 `Accepted`，
  DMG 本体满足 Developer ID 要求，三个版本目录的匿名下载与摘要全部通过。
  首轮待安装退出自动安装及 DMG 缺少 Apple 签名的问题已修复；三份工作流均改为公证前给 DMG 做
  Developer ID 签名。最终干净提交的 mac-test
  [49485418994](https://github.com/scottli139/beecord/actions/runs/49485418994) 全部通过：
  SwiftPM **348 项**（8 项环境跳过）、appcast **14 项**、Xcode **62 项**。
  详细版本、CI run、镜像和恢复证据见 [APP_UPDATE_PLAN.md §12](APP_UPDATE_PLAN.md#12-pr4-实收与修复记录2026-12-15)。
  额外 DMG 内 bundle id 不一致场景的边界也在该节单列，不写成拒绝通过。

2026-12-15 正式发布与公开升级验收：

- v0.4.6 / build 11：生产预检 run `49495046498`、正式构建 run `49496057119`、完整 mac-test run `49495039052` 全部通过。
- v0.4.7 / build 12：生产预检 run `49507410469`、正式构建 run `49508818833`、完整 mac-test run `49507403165` 全部通过。
- 两版均包含 App DMG、appcast、Markdown、双板 OTA BIN、双板 USB merged BIN、固件清单、清单签名和 `SHA256SUMS.txt`，共 10 项资产。
  GitHub 与 ModelScope 的全部资产均已匿名完整下载并逐项核对 SHA-256 和同字节；appcast 独立验签通过。
  固件仍为 0.4.1 / build 611，`channels/stable.json` 与签名原始字节不变。
- 生产 `channels/appcast.xml` 已指向 v0.4.7，远程内容与版本目录一致，`sign_update --account beecord-studio --verify` 通过。
- 已从 `/Applications` 的公开生产 0.4.6 完成发现、发布说明、下载、验签、安装和重启为 0.4.7 / build 12，随后检查显示已是最新版本。
  三条真实同步录音及 10 个文件的 SHA-256 保持一致，设备页三条录音均显示“✓ 已校验”；设置、两个 Keychain 条目存在性、bundle id 和 feed URL 一致。
  生产环境使用默认容器下载目录，无自定义安全作用域书签，升级后仍为默认目录。

2026-12-14 转写 Markdown 导出本机跑批：SwiftPM **341 项**（7 项按环境跳过）与
`DeviceSyncUITests` **20/20 通过**。完整 scheme 首轮同时命中菜单通知、系统权限弹窗和 7 项
Accessibility Audit `Code=-56` 超时；其中本次相关的禁用态与重启竞态两项失败已修复，并经定向复跑
和上述 20 项全套复核。main 的完整 mac-test 已由 GitHub Actions run
[49204744704](https://github.com/scottli139/beecord/actions/runs/49204744704) 复核通过。

2026-12-07 删除功能本机跑批：`DeviceSyncUITests` **19/19 通过**（含新增 6 项），并另对混合选择／下载
选择保留做了单用例复跑。完整 scheme 的本机运行遇到菜单通知、键盘注入及 7 个 Accessibility Audit
系统超时（Code=-56，与既有环境记录一致）；这些本机环境问题不删场景或放宽审计规则。
main 分支 CI run [47799119198](https://github.com/scottli139/beecord/actions/runs/47799119198)
已成功，SwiftPM 与完整 Xcode 两条门禁均通过；首次运行仅因未分配 runner 被取消，没有执行测试步骤。

> 调试附记：`swift test` 输出重定向到文件/管道时 XCTest stdout 为块缓冲，
> 不可流式观察（T2 调试期实测）；需要实时输出时直接前台跑。

## 3. 测试向量（协议行为的唯一事实来源）

- 向量格式为 **JSON**（可读性优先），schema 定义在 BuzzLinkCore（字段：命名的时间戳、
  方向 `tx/rx`、帧 type、channel、payload hex、注释 `comment`；可选 `flags`：缺省 0 表示不分片，
  `"0x01"` 表示 FRAG 分片帧——超过单帧 232 B 的消息逐片列出，payload 含 4 字节分片头）；一文件一会话。
- **合成向量入库**：`Packages/BuzzLink/Tests/BuzzLinkCoreTests/Fixtures/`（Mac 侧）与经转换脚本生成的 C 表
  （固件侧，工具在 `tools/`）。同一份 JSON 两端消费，保证 Mac 与固件对协议的理解一致。
  当前 fixture：`basic-session.json`、`delete-session.json`、`firmware-update-session.json`、
  `med-session.json`（v0.6 MED_*，22 帧 → 14 条消息，含 FRAG 分片帧）与 `med-model-vectors.json`
  （schema `med-vectors/1`：planDigest 规范序列化/FNV-1a 与事件合并全序向量；C 侧由
  `tools/med_vectors2c.py` 转表，Swift 侧直读 JSON）。
- **控制台导出即回放输入**（T7）：协议控制台"导出向量"经 `FrameLogBuffer.exportVector()`
  **零 schema 变更**直接产同一份 JSON（ts/direction/type/session/channel/payloadHex），
  可喂固件 `test_host` 回放（ux-design §3.5）；UITest 以 `-consoleExportPath` 注入直写、
  测试侧解码 `BuzzLinkTestVector` 断言。
- 修改协议行为 = 先更新 [`BUZZLINK.md`](BUZZLINK.md) 与向量，再改实现。

## 4. AI 手工测试规范（一线手段）

UI 的自动化验收以 **AX 树驱动** 为准，自动化回归中禁止坐标点击与截图比对（脆弱且不可评审）。
布局/样式改动的一次性人工验收除外——必须做截图自检，见 §4.5。

1. **入口**：DESIGN_SYSTEM §4 R1-R8。可交互控件必有稳定 `accessibilityIdentifier`；
   进度/开关暴露 `AXValue`；状态徽标为可读文本（可断言）；Toast 走 `common.toast`。
2. **驱动方式**：XCUITest（首选，脚本入库 `apps/mac/BeecordStudioUITests/`）；
   探索性场景可用 AppleScript / JXA（需授予辅助功能权限，脚本放 `apps/mac/Tests/ax/`）。
3. **对端**：一律使用 BuzzLinkSim（虚拟设备），不依赖实体硬件；Sim 的故障注入开关
   覆盖异常路径（见 §5）。
   - **传输通道**：同机联调/UITests 走 **loopback TCP**（`127.0.0.1:40404`，Sim 默认开启）——
     平台限制：同一台 macOS 上 Central 无法发现本机 Peripheral 的 BLE 广播（半双工无线电
     不收自身发射时隙，CoreBluetooth 无软件回环，2026-10-15 实测确认），因此 Sim 提供
     与空口同构的本地字节流通道（帧协议不变，§3.3 重组天然适配流式 socket）。
     设备流/库流/控制台流 UITest 均由测试进程内 UITestSimServer 供设备源（端口冲突自动
     XCTSkip）；库流设备源为**进程内合成 Ogg 静音流**（SyntheticOgg，零文件依赖——UITest
     runner 沙箱读仓库 Fixtures 会被 TCC 拒绝，120s 仅 18KB，转码链全路径可消费）。
     控制台流前置**开发者模式门控**（设置开关 `settings.developerModeToggle`，同骨架类现成
     路径）；发送类断言先等 `console.sendGateTip` 消失（同步中禁用的门控语义）。
     **CI 现场取证**（2026-10-16，教训：CI 失败 5/5 无窗口）：app 侧 `LaunchTrace`
     仅在 `-libraryRoot` 注入时写 `<libraryRoot>/uitest-launch-trace.log`，用例失败时
     回读进失败信息；工作流失败时自动上传 xcresult（截图/AX 树/屏幕录像）为 artifact。
     启动后若主窗口未随启动出现，用例先关闭恢复态带回的设置窗（本机连续跑批实录：
     零窗口时系统会自动开出设置场景窗——启动“只还原设置窗”与关主窗后均复现），
     再经 Dock 图标点击补建主窗（applicationShouldHandleReopen 真实用户路径，重建后
     为窗口态；Dock 图标缺席时退回 Finder 中转重激活触发 AppDelegate 零窗口补窗，
     该路径实测不稳定仅作兜底；⌘N 对 Window 场景为 no-op 且本机键盘注入不进事件
     循环，已弃用）。被关闭窗口在 AXWindows 的释放是异步的，补窗按轮有界重试。
     另注意：主窗全屏时独占 Space，打开设置窗后活动 Space 切走、主窗退出 AXWindows
     （恢复态会跨用例继承全屏）——主窗内容断言放在启动后或关设置窗后，缺席时经
     补窗重试恢复再断言；传输栈重建事实可改断言 LaunchTrace 落盘行（连接方式
     默认值/持久化与重建用例即按此编排）。
     **键盘注入与系统审计环境**（2026-10-30，macOS 26.5 实录）：本机 XCUITest `typeKey`
     可不进入应用事件循环，设置/切页/关窗等回归一律走应用菜单、侧栏与窗口按钮的 AX 路径；
     真实键盘 ⌘, 由 AppDelegate 监视器保留，不能据 typeKey 失败判产品快捷键失效。
     Accessibility Audit 的 `Code=-56` 统一超时发生在系统 `audit()` API 内，导航与前置断言
     全部通过时应登记为本机环境限制并交 CI 复核，不得删场景或放宽豁免凑绿。
     **CI 环境三条认知**（2026-10-17 固化，排障先核对）：
     1. CI runner 屏幕恒 **1024×768**、可视区约 **1024×674**（菜单栏 + Dock 占用）——
        任何"窗口大于可视区导致控件被推出屏外/侧栏被折叠"的表象先查这一条
        （`-uiTestWindow` CI 档即为此设：min 1024×560 / ideal 1140×680，min 宽对齐
        产品最小宽——详情区多区块固有宽 ~460，窗口 900 时详情列仅剩 ~350 会溢出右缘
        导致最右按钮 AX frame 落窗外点击被丢，run 39040395432 实录；库页需 ≥1024，
        更窄屏不支持，操作行断两行仅收缩操作行、救不了整体溢出）；
     2. **WindowGroup 在 CI 不自动建主窗**（恢复态无窗口可还原时静默跳过建窗，
        本机手动 `open -a` 亦可复现）——每个用例启动后须探测侧栏/窗口，缺失则
        `activate + ⌘N` 兜底；
     3. 该恢复模式**骨架类与库页类 UITest 都需要**（`BeecordStudioUITests` 与
        `DeviceSyncUITests` 的 launch helper 均已内置；新增用例类照抄同款）。
     **弹出式容器 AX 不可靠**（2026-10-18 固化，与 DESIGN_SYSTEM R9 并列）：
     1. Menu 弹层内 **Toggle 的 AX id 不透传**（Button 菜单项可——导出菜单项按 id 查询 CI 已验；
        Toggle 实测 NOTFOUND）；
     2. **Popover 内容对 AX 遍历不可见**（展开时进程仅 1 窗口、零内容元素，本机实测）；
     3. `menuActionDismissBehavior` 是 **iOS-only**（macOS 不存在）。
     结论：**多选/复合控件用内联展开面板**（控制台 type 过滤实例；AX id 全可达）。
     另：`Text+Spacer+尾部按钮` 的面板标题行结构在 CI 测试窗（1024×664）下尾部钮 AX 缺席
     （run 39102093567 实录）——尾部动作钮内联到工具行同排（done 钮实例）。
     **聚合行计入可见行数**（2026-10-18 固化）：帧日志断言统计元素数时 `.row.` 与 `.agg.`
     双前缀都要算（勾选 DL_CHUNK 后个体行全折叠成聚合行，只数 `.row.` 得 0——
     run 39100523966 实录）；"含某 type"断言同样扫聚合行（其 label 含 type 名）。
     **慢 runner 时序加固**（2026-10-17）：`SyncEngineRecoveryTests.
     testDisconnectMidDownloadReconnectsAndResumes` 曾因 30s 轮询窗口被节流拉伸击穿
     flake 一次（rerun 自过）——重连+整文件重下轮询上限放宽至 60s（≈名义 8.5x 裕量，
     仍有界轮询非固定 sleep，断言语义不变）；同类先例见 `testCancelSyncStopsQueue`。
     **二次复发根因更正**（2026-10-17，run 39043423121）：60s 窗口仍被"恰好吃满"——
     非单纯慢，是**限速器 × 看门狗死锁空转**：throttle 的 Thread.sleep 只保下限，
     慢 runner 上块间隔被抢占拉长超 chunkTimeout → 整文件重试 3 趟全灭 → 行回 failed、
     终态条件永假。修复 = 断连确认后 `updateFaults` 解除限速（限速使命仅是制造断连窗口，
     已由 pollUntil(isDownloading) 锁定），重下全速 <0.1s 对抢占免疫；轮询收回 30s。
     **教训**：限速类故障注入只用于"制造时序窗口"的环节，后续阶段应解除——
     否则看门狗会把调度停顿当链路静默无限重试。
     **短驻留断言紧跟交互**（2026-10-17，run 39046000493）：toast 类驻留仅秒级的元素，
     断言必须排在触发它的交互之后立即执行——排在其他有界等待（行消失/noSelection 等，
     CI 上每步实际耗时数秒）之后必然错过驻留窗。另记：NSSavePanel 在 AX 中为
     `AXWindow/AXDialog` subrole，XCUITest 归类 `.dialog` **不进 `app.windows`**，
     面板判定用 `app.dialogs` / `app.sheets` 双通道。
   - **真 BLE 链路**：Sim 跑在另一台 Mac 或 iPhone/iPad（同一 App 双平台 target）上，
     作为 Studio 跨机联调与固件到货前的 BLE 演练对端。
   - **跨机实测（2026-10-16 已闭环，T5）**：`BLE_LIVE_SMOKE=1 swift test --filter
     BLELiveSmokeTests` 跑 BLE 全会话（扫描/连接/INFO/LIST/全量下载/CRC 验收 + 吞吐日志），
     Mac Central ↔ iPhone Sim 实测 ≈39.8 KB/s；该实测发现并修复了 BLETransport 的
     跨 actor 断言崩溃（@preconcurrency 同步见证在非主队列调用 SIGTRAP）。
     无环境变量时自动 skip，不进 CI；`LoopbackLiveSmokeTests` 只覆盖 loopback 通道。
4. **流程**：启动 Sim → 启动 Studio → 按 P0 流程脚本执行 → 断言 AXValue/静态文本/库目录产物。
5. **缺口处理**：发现无法通过 AX 表达的操作 = 实现缺陷，先补 AX id 再测；
   发现的问题记录为 GitHub issue（附脚本与断言输出）。

**P0 流程必须 100% AX 可驱动**（DESIGN_SYSTEM §4.2 验收项）：扫描 → 连接 → 列表 →
勾选/全选下载 → 进度 → CRC 校验通过 → 库内出现 → 播放 → 暂停 → 自然播完后不切换录音直接重播 →
导出 → 设置读写。

## 4.5 布局视觉自检（截图自检，布局/样式改动必做）

自动化回归禁止截图比对；但任何布局/样式改动（frame/padding/对齐/卡片结构）的一次性验收
**必须**实拍截图人工对比——AX 断言验证元素**存在**，验证不了元素**位置**
（2026-10-16 设备页空态按钮沉底 / 页头被居中 / 卡片悬空三例，全部发生在 UITest 9/9 全绿的
代码上）。方法（AI 执行，约 1 分钟）：

1. **环境清场**（跑 UITest 前同样必做）：`pkill -f MacOS/BeecordStudio`（进程名**无空格**）、
   `killall BuzzLinkSim`、`lsof -nP -iTCP:40404 -sTCP:LISTEN` 应为空。
   残留 app 实例会抢 AX 归属，导致用例随机失败（实录 2 例）。
   本机 `swift test` 与 Xcode UITest 应顺序执行：UITestSimServer 占用 40404 时会同时启用
   `LoopbackLiveSmokeTests`，外部冒烟与 UI 用例会互相结束连接，不能把这种并行结果记为产品失败。
   手工验收注记（2026-10-17 实录）：CLI 构建产物若被签名（含 app-sandbox entitlement，
   如 UITest 探测后），`-libraryRoot` 指向的任意目录写入会被 kernel deny（`/tmp`、
   `$TMPDIR` 均不豁免）——手动验证需重签去掉 sandbox（`codesign --force --sign -
   --entitlements <无 sandbox 的 plist>`）或以未签名产物直接运行可执行文件。
2. `open -a <DerivedData 下的 BeecordStudio.app>` → 等目标状态稳定
   （空态需等自动连接失败回落，约 15s）→ AppleScript 取窗口框
   （进程名按当前运行目标读取；2026-12-08 实测为 **BeecordStudio，无空格**，不要沿用旧的带空格写法）：
   `osascript -e 'tell application "System Events" to tell process "BeecordStudio" to get {position, size} of window 1'`
   → `screencapture -Rx,y,w,h -o /tmp/shot.png` → ReadMediaFile 检查。
3. 原型对照：headless Chrome 截同场景（场景值见原型页面右上角场景选择器）：
   `"/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" --headless=new --disable-gpu --screenshot=/tmp/proto.png --window-size=1280,800 "file://$PWD/docs/prototype/index.html?state=<场景>"`
4. **v1.30 几何与折叠**：录音库展开、`&nav=closed` 收起两张原型均须对照真实 App。品牌头仍为
   52pt，纵向为 22pt 红绿灯安全区＋28pt Logo／折叠按钮行＋2pt 底间距；容器 id 的 AX frame
   也必须等于实际外框，不能把子内容高度／宽度误当顶栏或侧栏尺寸。透明几何锚点只承载容器 id，
   实际按钮仍作为兄弟子元素暴露。按钮只有单一实例且
   两种状态下都完整落在侧栏内，列表标题始终只保留 20pt 左缩进。逐张读图检查 Logo 与按钮垂直居中、
   唯一贯通横线、材质背景，以及侧栏／设置 Phosphor Regular 图标：折叠 22pt，其余 20pt。连续切换至少 5 次，核对
   当前录音、导航选中项和列表滚动位置不变，并分别验证按钮、⌃⌘S、Tooltip 与 AX 名称；
   不添加自定义蓝色焦点框，也不再要求该项焦点环视觉验收。隐藏系统标题栏后，主窗口 AX 标题仍为
   “Beecord Studio”；“录音库”与详情标题须同为 17pt Semibold 左对齐；转写正文顶部不得被弹性 Spacer 推下。
   导出／Finder／删除须同为 h28、controlBackground 与 1pt controlBorder；导出还须点击验证
   NSMenu 四项可见（三种音频 + 转写 Markdown），并至少验收一个菜单项能打开对应保存面板；
   转写项还须覆盖未转写禁用、已转写可用与实际文件内容。AX 全绿不能替代截图。
   局部波形须显示“当前范围／总时长”；初始范围、±15s 后的非零范围、点击／拖动 seek 后的时间标签
   必须一致。用 95 秒样本确认初始 `0:00–0:06 / 1:35`，跳转到 15 秒后为 `0:12–0:18 / 1:35`，
   不把局部视窗误改为完整波形，也不通过硬编码末刻度掩盖范围问题。真实鼠标可用 `cliclick` 先移动
   再点击，以 `dd`／移动／`du` 验证拖动，并滚轮验证缩放；只做 AX `click at` 不能覆盖自绘手势。
   滚轮监听层若参与命中测试，会拦截 Canvas 手势，必须同时做一次真实鼠标验收。
   透明侧栏／详情锚点还须验证可读标签、真实外框和子控件独立性；`sidebar`、`sidebar.brand`、
   `library.detailHeader` 的 Other 角色限制只按精确 id 登记，禁止扩大为匿名容器通用豁免。
   主窗口隐藏标题栏后仍须断言 `app.windows["Beecord Studio"]` 存在。
5. 对比结论连同门禁结果一并汇报；用户要求时展示截图。
6. **动态态（hover）验证**：静态截图覆盖不了指针悬停态。方法——同一命令链内
   `open -a` 置前目标 app（screencapture 抓的是坐标处**顶层窗口**，命令间隙终端可能被
   重新置前导致误拍，2026-10-16 实录一例）→ 合成事件触发 hover
   （`CGWarpMouseCursorPosition` 不产生追踪区域事件，必须用
   `CGEventCreateMouseEvent(kCGEventMouseMoved)` + `CGEventPost`）→ 截图 + 像素采样比对
   （`fill.hover` 仅 5% 透明度，肉眼不可靠，用采样数值断言）。

## 5. 故障注入矩阵（Sim 必须支持）

| 注入 | 期望行为 |
|---|---|
| 随机丢块（如 2%） | CRC 校验失败 → 自动整文件重下（≤2 次）→ 行内标注重试过程 |
| 限速（1 KB/s） | 进度/速率/剩余时间诚实更新，UI 不冻结 |
| 推流中途断连 | 文件标"未完成"，重连后可重新下载，整体进度暂停并提示 |
| 末帧 CRC 错误 | 行内红色标记 + 重试入口；连续失败出卡片级提示 |
| 空文件列表 | 设备页空态文案 |
| 超长文件名 / 非法字符 | UI 截断不溢出；入库文件名安全化 |
| 存储将满（>90%） | 同步前警告条 |
| 忽略 TIME_SET（旧固件兼容，v0.2） | 客户端对时超时 → 降级继续同步，仅 warning 无失败事件 |
| 旧固件不支持用药（`INFO.med` 缺失 / 忽略 `MED_*`，v0.6） | 客户端不发送任何 `MED_*`；极端兜底 `MED_STATE_REQ` 超时或 ERROR 4003/4000 → 标记不支持，不阻断录音同步 |
| 用药写忙（OTA 接收／校验期间，v0.6） | 写命令（PLAN_SET／EVENTS_ACK／EVENT_PUT）返回 in-payload 4009，本机脏状态保留稍后重试；读命令可用 |
| 用药存储失败（v0.6） | 写命令返回 in-payload 4500，设备运行态与持久态保持旧值；Studio 显示失败、不清空本机计划／事件 |
| 计划版本冲突（设备版本更高／同版本摘要不同，v0.6） | 不自动覆盖；UI 提示并提供"采用设备计划（`MED_PLAN_GET`）／以本机覆盖（`max+1`）" |
| 设备事件存储重置（`storeEpoch` 变化，v0.6） | Studio 游标归零、全量重拉可拉记录并提示"设备记录已重置，本机历史未受影响" |
| 事件游标落入淘汰区间（`oldestSeq > sinceSeq+1` / `maxSeq < sinceSeq`，v0.6） | 从 `oldestSeq-1` 重拉；`dropped` 增大显示可见警告 |
| 设备时间无效／可疑（v0.6） | 状态提示提醒已暂停；PUT 被拒 4603 `time_untrusted`；拉取与计划对账继续 |
| 用药入向超 4096 B 缓冲或超 24 片位图（v0.6） | 设备回 ERROR 帧 4130；请求被拒且不影响后续通道消息 |
| PUT 后未拉空即 ACK（v0.6） | 客户端纪律：先拉空再 ACK；PUT 不隐式推进 `ackedSeq`，测试证明不丢记录 |
| 设备事件分片损坏／meta 损坏（v0.6） | 分片损坏视为该日无记录并计诊断；meta 损坏计数归零且 `storeEpoch` +1 |

每条注入场景至少有一个 L2/L3 自动化用例或 AI 手工测试脚本。

2026-12-17 用药提醒故障注入矩阵已落地并全跑（`swift test` 401 项、12 项按环境跳过、0 失败）：

| 注入 | 自动化/实机证据 |
|---|---|
| 旧固件不支持用药（INFO 缺 `med` / 忽略 `MED_*`） | `MedicationSyncTests.testUnsupportedDeviceSendsNoMedFramesAndCreatesNoEntries`（不发送任何 `MED_*`、不建设备条目）；`ClientMedicationTests.testOldFirmwareSilentTimeout`、`testInfoMedCapabilityOptionalDecode`；`MedicationUITests.testUnsupportedDeviceAllowsLocalEditing` |
| 用药写忙 4009 / 存储失败 4500 | `SimMedicationTests.testPlanSetRulesAndGet`、`testEventPutMergeAndAckDiscipline`、`testEventPutValidationErrors`、`testReadCommandsStayAvailableWhileBusyOrStorageError`（写拒绝、读可用、状态不变）；`ClientMedicationTests.testMedStateInPayloadError`、`testSetMedPlanInPayloadErrorsMapToBuzzLinkError`、`testPutMedEventsInPayloadError`；`MedicationSyncTests.testBusyAndStorageErrorsKeepDirtyStateForRetry`（本机计划/事件脏状态保留，故障清除后自动重试成功） |
| 计划版本冲突 | `SimMedicationTests.testPlanSetRulesAndGet`（同版本幂等、旧版本 4601）；`MedicationSyncTests.testConflictAdoptAndOverwrite`；`MedicationUITests.testConflictShowsActionsAndAdoptFlow`；实机 `MedicationLiveTests` conflict-adopt / conflict-overwrite |
| `storeEpoch` 变化 / `oldestSeq` 缺口 / `dropped` | `SimMedicationTests.testStoreResetBumpsEpochAndClearsEventsKeepsPlan`、`testRetentionEvictionPrefersAckedAndProtectsToday`；`MedicationSyncTests.testStoreEpochResetAndDroppedGapWarning`；实机 `MedicationLiveTests.testLiveEpochReset`（NVS `bee_med:meta` 损坏注入） |
| 设备时间无效 / 可疑 | `SimMedicationTests.testEventPutValidationErrors`（4603 `time_untrusted`）；`MedicationSyncTests.testTimeUntrustedSkipsPutAndKeepsPending`（拉取与计划对账继续、PUT 保留待同步、对时后自动重试）；`test_med_service.c` `test_time_guard_and_time_set`；实机 RTC 跳变与启动回退（§12.8） |
| 入向超 4096 B 缓冲 / 超 24 片位图 | `firmware/test_host/test_server.c` 5 用例（16 片 3600 B、18 片 4104 B 超缓冲、25 片超位图、与普通分片/PING 交错、单帧与错误路由）→ ERROR 4130 |
| PUT 后未拉空即 ACK | `SimMedicationTests.testEventPutMergeAndAckDiscipline`（PUT/拉取不隐式推进 `ackedSeq`）；`MedicationSyncTests.testPullPagingAndAckDiscipline`、`testPutLocalEditOnlyCurrentDayAndPastStaysLocal`、`testPutAfterPendingDeviceEventsPullsAndAcksWithoutLoss`（断连期间设备事件 + 本机回改先拉空再 ACK，无丢记录）、`testAckLossRecoveryAcksPersistedCursorWithoutNewEvents`（`medicationDropAckOnce` 的 ACK 响应丢失后，下一轮即使无新事件也补确认已持久化游标） |
| 分片/meta 损坏 | `firmware/test_host/test_med_store.c` `test_shard_corrupt_diagnostic`、`test_meta_corrupt_increments_epoch`；`test_med_store_esp.c` 假 NVS 失败注入；实机 meta 损坏（§12.8） |

`MedicationLiveTests` 默认全部跳过（未设置 `BLE_LIVE_MEDICATION=1`）；实机跑法、阶段前置条件与证据见
[MEDICATION_PLAN](MEDICATION_PLAN.md) §12.8，不得把运行过本机 Sim 当成实机通过。

2026-12-07 设备文件批量删除故障注入已落地：`deleteUnsupported`（旧固件 4003）、
`deleteStorageErrorIDs`（指定 ID 4500）、`deleteSilentAt`（第 N 条执行后丢响应）和
`disconnectAfterDelete`（第 N 条执行后由壳层真断连）。自动化覆盖串行停止、LIST 对账、
重连不续删、剩余项重新选择与二次确认；130+ 条由合成 Sim 回归覆盖。

真实 BLE 删除用例 `SyncEngineDeleteTests/testRealBLEDeleteExplicitTestFiles` 默认跳过，只在
`BLE_LIVE_DELETE_IDS` 传入本轮创建的至少 20 个逗号分隔 ID 时运行。另设
`BLE_LIVE_DELETE_INTERRUPT=1` 可在首条成功后主动断连，验证重连对账和再次确认。测试使用
独立临时录音库，先下载前三条并在设备删除前后逐字节对拍；不得传入用户既有文件 ID。
本轮实机完成 22 条 OGG/WAV 混合删除、主动断连后重连对账与二次确认，以及下载／录音 busy、
幂等重删和路径穿越；无卡删除实测 4500、INFO 容量为 0。所有新增样本均清理，既有录音保持不变；
断电插回并重启后，卡挂载、原有 24 条与剩余空间复核通过。

## 6. 提交门禁（DoD 的测试部分）

1. 按 §2 的变更范围完成门禁；涉及 Studio 时 `xcodebuild test`、涉及固件时 `make test` 等对应套件全绿，
   纯文档/图片按表中的链接、素材和差异检查验收，不强行跑产品自动化测试；
2. 新增/变更逻辑带测试：**协议层无测试不合并**；
3. P0 流程脚本（受影响的）重跑通过；Accessibility Inspector Audit 无 error 级问题；
4. 覆盖率目标：BuzzLinkCore 行覆盖 ≥ 90%（帧编解码、CRC、重组要求 100%）；
   状态机迁移全覆盖；UI 不测像素、不测布局坐标。

## 7. L4 实机验收清单（维护者执行）

以下为 2.06 的现有清单。2.16 是桌面摆件／桌面录音终端，正式双板构建和候选板级驱动已落地，
但尚未做硬件验收，也尚未完成桌面页面实拍；其独立构建、桌面端交互与 480×480 截图、按键映射、
TF 总线和双板回归门槛见
[2.16 适配计划](HARDWARE_PORT_AMOLED_2_16.md)，不得把本节的 2.06 实测结果记到 2.16 名下。
2.16 到货后先复用 `firmware/tools/repl.py` 经 `firmware/tools/bringup_2_16.py` 采集只读基线，
并复制[到货自检记录模板](templates/AMOLED_2_16_BRINGUP_RECORD.md)逐项留存证据；采集命令成功
不等于外设通过。

2.06 板卡到位后、每个里程碑出口前执行：烧录 → 按需模式确认开机不可见 → 同步页/`ble on` 开启后
广播可见（服务 UUID）→ Studio 连接 → 同步 ≥ 3 个不同长度录音（含 >10min）→ CRC 全过 →
活动同步断连恢复 → 空闲 60s 自动完整关闭且 Studio 不自动重连 → 连续启停与同步无异常 →
自动熄屏后 PWR 唤醒、BOOT 录音/停止 → 记录吞吐（KB/s）、失败率和同场景功耗 A/B 到里程碑记录。
触控容错另需覆盖故障降级：触控初始化失败不得阻断 UI/REPL/按键任务，运行期 I2C 错误不得导致
永久卡死；串口验证保持同一会话，避免开 port 复位破坏现场。

实机联调工具（M4 落地，2026-10-20）：

- `tools/ble_smoke.py`：BLE 冒烟（发现/三 UUID/写入/订阅，10 项 PASS）；
- `tools/buzzlink_cli.py`：协议级验收一线手段——`info`/`list`/`fileinfo`/`download`
  （三方 CRC 比对 + 落盘 + 吞吐打印，`--abort-after N` 异常路径，`--probe` 下载中并行 PING）；
- Studio 连接方式默认值：未保存偏好时 **Release 构建缺省 BLE**，**Debug/UITest 构建缺省
  loopback**（连 BuzzLinkSim）；已保存偏好（设置页或 `defaults write
  com.beeuc.beecord.studio settings.transportMode ble|loopback`）始终优先，升级不覆盖。
  Debug 构建要连实体设备需显式切 BLE（设置页或上述 defaults 写入），实机验证后按需切回；
- 串口 REPL `ble`：查询按需/常开模式、状态机、协议栈运行标志、窗口和连接态；
  `ble on|off` 异步执行完整启停，可循环做生命周期与功耗 A/B；
- 注意 macOS 终端/Studio 各自需已授蓝牙权限；串口脚本须 `dtr=False`（开port复位芯片）。

M5.5 手表快照与真实 BLE 验收补充：

- `ui tile <c> <r>` 跳页、`ui scroll <y>` 验证虚拟列表、`ui set <0-3>` 在 LVGL 任务中触发真实设置行
  点击事件（3=蓝牙模式）；`ui ble` 触发同步页开关，`ui format cancel|confirm` 触发格式化按钮，
  `model` 只读输出存储/文件/BLE/传输快照。
- `ui snap` 存 `/sdcard/snap.bmp`，导出前执行 `screen off` 再 `get SNAP.BMP`；未挂载卡时用
  `ui snapusb` 直接输出 Base64 BMP（LVGL 只抓帧，REPL 逐行节流输出）。主机只接受完整 Base64 行，
  并校验 BMP 头与声明长度，缺行必须重试，不得交付不完整截图。
- Studio 命令行实测使用独立库，避免污染用户录音。若已恢复的设置状态干扰传输选择，可只对测试进程
  注入偏好参数：`<BeecordStudio 可执行文件> -libraryRoot /tmp/beecord-l4 \
  -settings.transportMode ble -settings.autoSyncEnabled YES`。验收至少 3 条 `Library/*/audio.ogg`
  与 `meta.json` 齐备，并对拍 CRC、时长和文件字节；结束测试进程即可，无需改用户默认设置。

BuzzLink v0.3 录音身份与起录元数据验收补充：

- 宿主覆盖 UUIDv4/时间冻结、sidecar 正常/损坏/未对时、旧文件降级、空目录、130 条动态翻页、
  OOM 显式错误、V8 帧向量及 journal 路径规范化；Clang/GCC 均跑全量。
- Swift 覆盖 V8 对拍、非法时间拒绝、显式时间与原始 UTC 偏移入库、schema 1 读取、同文件名
  跨卡 recordingID 去重、旧文件跨设备 deviceID 去重；该阶段全量 234 项通过（1 项跨机 BLE skip）。
  后续测试规模以 §2“当前规模”为准，不沿用此历史计数。
  历史时间手动修正另有模型回归与 UITest：未知→展开/取消→保存→meta.json→App 重启后人工值
  不被同步覆盖。
- 实机已验收 OGG/WAV 新命名与 sidecar、INFO deviceID、LIST/FILE_INFO 元数据、三方 CRC、
  Studio 隔离库 schema 2 入库及音频逐字节对拍。异常复位后 journal 恢复成功，recordingID/
  起录时间保留，恢复文件下载与 Ogg 页 CRC 通过。
- sidecar CRC 持久化补充：宿主必须对拍 OGG 全页／WAV 最终文件头与 PCM 的整文件 CRC，
  覆盖 CRC 分段拼接、sidecar 可选字段、尺寸变化回退和异常中止不写 CRC。`fileinfo <id>` 只读
  测量冷／热耗时；`fileinfo <id> persist` 才允许显式迁移已有有效身份，不得把迁移后的快速读取
  冒充旧 sidecar 的冷启动结果。实际案例与未覆盖边界见 `HARDWARE_PORT_AMOLED_2_16.md` A.9。
- **串口纪律**：开 port 即使 `dtr=False` 也观察到 `USB_UART_CHIP_RESET`。录音开始、保持、停止
  和列文件必须在同一串口会话完成；断电恢复测试则在录制会话结束后重新开端口并读取启动日志。
- 本机完整 Xcode 25 项中，18 个功能用例全部通过（含新增手动时间用例）；7 个无障碍审计均
  在系统 `audit()` 内统一报 `Code=-56 Audit failed to complete in time`，导航与前置断言已通过，
  按既有环境限制留 CI 复核，不删场景、不放宽豁免。最终源码的新增用例随后单独重跑再次通过。
- 物理换卡与格式化会擦除当前卡，需另行授权测试；本轮以跨卡同名合成回归代替，未声称已做物理擦卡。

用药提醒（W1，2.16）L4 验收补充：

- 自动化 L1–L3 见 §5 用药故障矩阵与 MEDICATION_PLAN §7.1；实机全链路记录见 MEDICATION_PLAN §12.8。
- 新增真实 BLE 用药活体测试 `MedicationLiveTests`（默认全部 skip），四个阶段共用同一 store 文件，
  阶段之间由 USB REPL / 独立 CLI 修改设备计划或注入 NVS `bee_med:meta` 损坏：

```bash
BLE_LIVE_MEDICATION=1 \
BLE_LIVE_MEDICATION_PHASE=primary|conflict-adopt|conflict-overwrite|epoch-reset \
BLE_LIVE_MEDICATION_STORE=/tmp/beecord-med-live/state.json \
BLE_LIVE_MEDICATION_DEVICE=BCD-XXXX \
  swift test --filter MedicationLiveTests
```

- `primary` 会让设备计划版本 +1 并写入今日 Studio 事件，只应对可丢弃测试数据或已备份 NVS 的设备运行；
  其余阶段的前置条件与逐项证据见 MEDICATION_PLAN §12.8。串口操作须保持同一会话（或使用持久辅助脚本），
  不要为逐条 REPL 命令反复打开端口，避免 USB Serial/JTAG 复位中断提醒/录音现场。

## 8. 测试数据纪律

- 测试音频一律**合成样本**（脚本生成 16kHz 单声道 Ogg Opus：`tools/make_sim_samples.sh`，
  产物提交在 `apps/mac/BuzzLinkSim/Resources/Samples/`）；
  真实录音、个人数据不入库。
- 向量中的文件名/设备名使用虚构值（如 `REC_20260101_120000`、`BCD-DEMO`）。

## 9. Studio 辅助固件 OTA 验收

L1～L3 使用 `FirmwareUpdateServiceTests`、`ClientFirmwareTests`、`SimFirmwareTests` 和
`FirmwareUpdateUITests`。双板 SDL 场景为 `ota-receive`、`ota-verify`、`ota-ready`、`ota-pending`
与 `ota-rollback`，必须实际读图，不能以 HTML 原型代替设备界面。

实机写入测试默认关闭，只有显式提供本地签名案例目录才运行：

```bash
BLE_LIVE_FIRMWARE_CASE=/绝对路径/单板案例目录 \
  swift test --filter FirmwareUpdateServiceTests/testRealBLEFirmwareUpdate

# 可选：约 20% 时主动断连，重连后必须返回非零偏移再续传
BLE_LIVE_FIRMWARE_CASE=/绝对路径/单板案例目录 \
BLE_LIVE_FIRMWARE_DISCONNECT_AT=0.2 \
  swift test --filter FirmwareUpdateServiceTests/testRealBLEFirmwareUpdate
```

案例目录由 `tools/sign_firmware_manifest.swift` 生成，包含清单、Ed25519 签名、公钥和实际
`firmware.bin`。测试使用与 Studio 相同的 `FirmwareUpdateEngine`、真实 BLE 和设备端 RSA-PSS 验签；
运行前必须核对板型、提供更高 build、保证供电和 TF 卡健康，并关闭另一块开发板的广播，避免连错设备。
测试结束核对目标槽、`fwBuild` 和首启状态。它只用于维护者 L4，不上传开发私钥或开发清单到发布渠道。

正式线上更新使用真实 HTTPS、生产清单公钥和目标设备名，不使用本地 StubFetcher。先编译，再开启目标板
BLE 窗口，避免编译时间耗尽 60 秒窗口；另一块板必须保持广播关闭。目标名在写入前断言，不能只靠扫描先后：

```bash
swift build --build-tests
BLE_LIVE_FIRMWARE_PUBLIC_KEY='<生产清单公钥Base64>' \
BLE_LIVE_FIRMWARE_DEVICE_NAME='BCD-目标设备' \
  swift test --skip-build --filter FirmwareUpdateServiceTests/testRealBLEOnlineFirmwareUpdate
```

2.06 的只读检查使用相同的生产清单公钥和目标名。测试并发请求两个发布源，实际下载并验签首个有效清单，
将检查保持 75 秒，验证同步引擎用 INFO_GET 跨越设备 60 秒业务空闲阈值，结束后核对连接与 FW_STATUS；
不下载 BIN、不写入固件。
先编译，再开启同步页并立即执行；日常诊断可另设 `BLE_LIVE_FIRMWARE_CHECK_DELAY_SECONDS=0`，
省去人为保持时间，正式 60 秒空闲验收仍使用默认 75 秒：

```bash
BLE_LIVE_FIRMWARE_CHECK=1 \
BLE_LIVE_FIRMWARE_PUBLIC_KEY='<生产清单公钥Base64>' \
BLE_LIVE_FIRMWARE_DEVICE_NAME='BCD-目标设备' \
  swift test --skip-build --filter FirmwareUpdateServiceTests/testRealBLEFirmwareCheckSurvivesIdleDeadline
```

2026-12-14 已在 2.06（0.4.1 / build 611）执行上述只读场景，83.167 秒通过；
75 秒检查后 BLE 保持 ready，FW_STATUS 为 idle，GitHub 清单及签名真实下载和验签成功。
本次保活回归的完整 Swift 套件为 346 项、8 项环境跳过、0 失败，`FirmwareUpdateUITests` 4 项通过。
本机并行跑批暴露上述 40404 竞争和首启重连时序失败，顺序复跑完整 Swift 套件通过；并行 UI 跑批中的
`testCancelDuringDownload`、`testConnectShowsDeviceCardAndFileList` 两项也已分别复跑通过。
两源并发加载优化后的完整 Swift 套件为 348 项、8 项环境跳过、0 失败，`FirmwareUpdateUITests` 4 项通过；
真实 2.06 快速检查含 BLE 连接共 2.615 秒，清单 0.43 秒、签名 0.35 秒。

真实 BLE 重连用例由 `BLE_LIVE_RECONNECT_DEVICE_NAME` 显式开启。维护者在同一串口会话中编排
`ble off`／`ble on`，制造远程断连和恢复；不得再开一个串口导致开发板复位。该用例不重写固件，但仍须核对
恢复后的设备名、构建号和存储容量。线上测试失败时须区分设备签名／健康结果与客户端重连结果，不能只凭
新应用启动就把整个 Studio 流程记为通过。

2026-12-14 的本机完整 Xcode 跑批中，`DeviceSyncUITests` 19 项与 `FirmwareUpdateUITests` 2 项通过；
菜单遍历及 7 个系统 Accessibility Audit 仍有本机环境失败，不能记为全量通过。随后 3 个固件更新
专项场景（含延迟首启确认）全部通过。新增第 4 个断连重连场景已编译，本机运行器受锁屏认证阻断，
随后完整 mac-test（run `49151962219`）及最新 main 跑批（run `49156118125`）均通过，覆盖第 4 个断连重连场景；不能用专项通过或编译成功替代全量绿色结果。

双板正式升级补充：2.16 与 2.06 均完成 `factory build 610 → ota_0 build 611`，设备验签和首启健康确认通过。
2.06 使用正式 Studio 0.4.2 完成检查、下载、BLE 写入、显式重启和自动重连，App 显示更新成功；独立 INFO
复核 `0.4.1 / 611 / ota_0 / idle`，12 条录音及全部列表元数据保持一致，26,157 字节样本三方 CRC=41665。
首启的控制台创建失败与触控读错误另列为硬件诊断，正常重启后的 INFO、清单和 CRC 通过不代表这些长期
稳定性问题已关闭。

### 2026-12-17 本机 UI 测试阻塞与抓帧纪律

- 本机完整 `xcodebuild test` 的 UI 目标可能被**系统弹窗**阻塞，表现为 `Failed to timed out while waiting for menu open
  notification`、`Audit failed to complete in time` 或 `Can't do regex matching on object 1`：测试版 App 启动时会读取钥匙串
  （`com.beeuc.beecord.studio.ai`）并申请蓝牙权限，弹窗未处理时 XCTest 无法驱动界面。处理方式：先在弹窗中完成授权
  （钥匙串选 Always Allow），再重跑；SwiftPM、固件宿主测试与 `BeecordStudioTests` 单元目标不受影响。
  2026-12-17 四次本机跑批的结论：单元目标全绿；UI 目标在隐藏其他前台应用并完成钥匙串授权后仍有 9 项失败
  （7 个 Accessibility Audit 超时、菜单遍历与开发者模式等超时），与 2026-12-14 记录的本机失败集合一致，
  未随环境清理消除，判定为本机运行器环境限制。CI 环境没有这类弹窗，本机未全绿时不得记为全量通过，仍以 CI 为门禁。
- 设备端抓帧：录音期间 `ui snapusb` 的 Base64 输出会与日志交错而丢字节（解码长度与 `size=` 不符）；
  改为录音中 `ui snap` 写 SD、停止录音后再 `get snap.bmp` 取回，并按 `size=` 校验长度。


### 2026-12-20 持久化启动历史与崩溃诊断

- 固件宿主全量 `make -C firmware/test_host test` 通过；新增 `test_diag_history` 78 checks，
  覆盖 16 条环绕、重启恢复、保存失败、单条 CRC 损坏隔离、坏头／截断与清空。
- 2.06／IDF 5.4.4（`build/diag-2.06`）与 2.16／IDF 5.5.6（`build/diag-final-2.16`）
  默认构建均通过；普通 2.16 镜像不含 `diag clear/fill/crash/coredump erase` 等故障注入入口。
- 2.16 实机启动历史可跨 USB 串口复位保留，并同时记录成功的 PMIC 来源与共享 I²C 读取错误。
  注入 18 条后只保留序号 6～21；再次重启后为 7～22，容量、顺序和持久化均符合预期。
  测试记录随后已导出并清除。
- `diag crash` 受控崩溃生成 23,460 B ELF，重启历史记录 `PANIC`；`diag coredump` 返回
  `console_repl` 与 `diag crash injection`。`tools/diag_export.py` 同会话导出 JSONL、摘要和 ELF，
  官方 `espcoredump.py info_corefile -t raw` 已解析到 `cmd_diag → esp_system_abort` 的调用栈。
  测试 core dump 随后已导出并清除。原始证据在本机 `build/diag-acceptance-20261220/`。
- 真实 PWR 长按关机、短按开机后，首条记录为 `POWERON`、`pmicOff=0x01`、`pmicOn=0x01`；
  随后导出产生的 USB 复位独立成条。最终默认镜像实机复核 `diag crash` 只返回用法，
  BLE 进入 discoverable 后可正常关闭，录音保持 idle，core dump 测试数据保持已清除状态。


### 2026-12-20 v0.5.5 固件发布与生产 OTA 验收

- 发布源码：`64c085c`（诊断功能）与 `4837b94`（0.5.5 / build 615 发布准备）。最终 mac-test run `50588867734`、双板构建 run `50588867807` 均通过；生产 RSA 签名、独立 Ed25519 清单验签、双板清单校验和 7 项资产 SHA-256 均通过。
- 镜像 run `50591144954` 使用 `firmware_only=true` 完成受保护 ModelScope 上传；自有 `/dl/` 与 ModelScope 的 7 项资产均完成匿名完整下载和逐字节复核。生产 stable 与 GitHub latest 清单一致，Appcast 保持 0.5.4。
- 2.16 与 2.06 的本地签名 BLE OTA 分别用 359.392s、302.680s 完成且零失败。2.16 本地 INFO 为 `0.5.5 / 615 / ota_1 / idle`，用药计划 v17 与 4 条事件保留。
- 首轮生产线上测试暴露测试实现问题：`pendingVerify` 时连接仍有效，下一轮却重复 `connect()`，导致 `confirmed` 无法再次执行。修复提交 `650154b` 将重连与首启确认分开，完整 SwiftPM 407 项通过（12 项环境跳过），后续 mac-test run `50592954188` 全绿。随后生产线上 OTA 复验用 **362.348s** 完成且零失败，确认 `0.5.5 / 615 / ota_1`。
- 最终独立 INFO 为 `0.5.5 / 615 / ota_1 / idle`，存储总容量与剩余空间不变，用药计划 v17 与 4 条事件保留，录音保持 idle；`diag history` 可读取本次 SW 启动与后续 USB 复位记录。证据在本机 `build/verify-v0.5.5/production-ota-retest-2.16.log`、`retest-final-info.log` 与 `retest-final-serial.log`。
- 固件专用 tag 触发的 `studio-release` run `50591846850` 已取消，没有生成新的 App 资产或修改 Appcast。
