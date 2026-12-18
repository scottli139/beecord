# Beecord Studio App 自动更新计划（Sparkle 2）

> 状态：**PR1～PR4 已完成；v0.5.1 / build 14 与双板固件 0.5.1 / build 613 已发布，v0.5.2 / build 15 与双板固件 0.5.2 / build 614 准备中（Studio 录音库多选与批删 + 2.16 用药提醒熄屏修复），Issue #25 已完成**。配套原型：
> [`prototype/app-update.html`](prototype/app-update.html) 已于 2026-12-14 评审通过，原型中的版本、构建号、任务与进度均为 mock。
> 跟踪：Issue [#25](https://github.com/scottli139/beecord/issues/25)。当前公开生产版本为 Studio 0.5.1 / build 14 与双板固件 0.5.1 / build 613，
> 生产 appcast 与 stable channel 已指向该版本；v0.5.2 发布说明、Studio 与固件版本号已准备，尚未完成正式预检或发布。
> **固定版本镜像默认通过受保护的 GitHub 工作流直传 ModelScope，本机从 `beecord.beeuc.com/dl/` 完整验收。**

## 1. 范围与基本原则

本计划只覆盖 macOS Studio App 自身更新。设备固件继续按 [`FIRMWARE_OTA_PLAN.md`](FIRMWARE_OTA_PLAN.md)
使用 BuzzLink、固件清单、设备验签和首启健康确认，两条更新链独立验收。

首版定案：

- 使用 Sparkle **2.11.0 exact version**，提交 Xcode workspace 的 `Package.resolved`；升级依赖单独评审。
- stable 单通道、完整 DMG、Apple silicon、macOS 15+；不做 delta、beta、critical、分阶段推送或强制静默更新。
- **默认启用自动检查**，不弹出自动检查授权询问。首次启动没有历史检查记录时由 Sparkle 安排首次检查，之后按上次检查时间每 24 小时调度；App 未运行时不检查，到期后的下次启动再检查。用户可在设置中关闭。
- 下载、安装和重启始终由用户当次确认；`SUAllowsAutomaticUpdates=NO`，不是只关闭默认自动下载。
- 使用 Sparkle 标准检查、版本说明、下载和安装窗口；自研 UI 只覆盖设置入口、关键任务等待及手动下载兜底。
- 更新失败保留当前可用版本；首个包含 Sparkle 的版本 N 手动安装，N 才能自动升级到后续 N+1。

## 2. 用户流程

1. 用户从 App 菜单或“设置 → 关于”点击“检查更新…”；自动检查只复用同一 stable feed。
2. Sparkle 验证 appcast 签名及 bundle 绑定，再比较 `CFBundleVersion`；无新版时明确提示已是最新。
3. 发现新版后展示 `MARKETING_VERSION`、build 和内嵌 Markdown 发布说明，用户确认后下载。
4. 下载完成后先验证 DMG 的 EdDSA 签名，再解包并检查新旧 App 的 Apple Developer ID 身份。
5. 安装前检查关键活动。存在活动时保留已下载更新并说明原因，Studio 继续运行；活动清零后仍需用户再次确认。
6. 用户点击“安装并重启”，Studio 正常退出，Sparkle 安装助手替换 App 并启动新版。
7. 升级后复核录音库、设置、Keychain 项、下载目录书签和设备列表。

“跳过此版本”和“稍后提醒”按 build 区分：

- **跳过此版本**：Sparkle 记录当前 `sparkle:version`（build），后续自动检查不再提示同一 build；下一 build 正常提示。
  用户随时手动“检查更新…”仍可重新发现被跳过的 build，不需要额外的跳过列表管理 UI。首版普通 stable 更新不启用 major-upgrade 的跨小版本跳过规则。
- **稍后提醒（发现新版阶段）**：不记录跳过，只关闭当次窗口。后续自动调度（默认启用时通常是下一次 24 小时检查）或手动检查可以再次提示；
  具体呈现由 Sparkle 在启动、返回 App、系统空闲等合适时机决定，不额外承诺固定多少分钟后提醒。用户关闭自动检查时，之后通过手动检查或重新开启后的调度再次发现。
- **稍后提醒（已下载／待安装阶段）**：结束当前安装会话，之后仍可提醒，但正常退出 App 不得静默安装。
  此阶段用 `SPUUserUpdateChoiceSkip` 取消安装，避免 `Dismiss` 保留 install-on-quit。Sparkle 2.11.0 的
  `SPUUIBasedUpdateDriver` 在 installing 分支仍写入永久跳过记录，与 `showReadyToInstallAndRelaunch` 的接口契约不一致；
  `ActivityAwareUserDriver` 因此在回复前保存 `SUSkippedVersion`、`SUSkippedMajorVersion` 和
  `SUSkippedMajorSubreleaseVersion`，待 Sparkle 处理回复后恢复快照，保证“稍后”及“取消本次更新”不永久跳过版本。
  该项有回归测试；升级 Sparkle 时必须复核此兼容逻辑及真实更新行为。

用户取消检查或下载后不立即重复打断。等待安装时可以“继续当前任务”或“取消本次更新”；不得把取消等待误实现成永久跳过该版本。

## 3. 生产配置契约

`BeecordStudio/Info.plist` 的生产配置如下。独立 EdDSA 密钥已生成，公钥已写入工程；PR3 的签名与恢复验收已完成。

| 配置 | 值／约定 |
|---|---|
| `SUFeedURL` | 0.5.0 起：`https://beecord.beeuc.com/dl/appcast.xml`；旧版继续使用原 ModelScope feed |
| `SUPublicEDKey` | 独立 Sparkle EdDSA 公钥，实施时生成 |
| `SUEnableAutomaticChecks` | `YES`（默认启用，用户可关闭） |
| `SUAllowsAutomaticUpdates` | `NO` |
| `SUAutomaticallyUpdate` | `NO` |
| `SUScheduledCheckInterval` | `86400` |
| `SUEnableSystemProfiling` | `NO` |
| `SUEnableInstallerLauncherService` | `YES` |
| `SUVerifyUpdateBeforeExtraction` | `YES` |
| `SURequireSignedFeed` | `YES` |
| `SURequireFeedBundleIdentifier` | `YES` |
| `SUAllowsPackageUpdates` | `NO` |
| `SUAllowsKeyRotationBeforeExtraction` | `YES` |
| `SUSignedFeedFailureExpirationInterval` | 不自定义，使用默认 1728000 秒（20 天） |

自动检查以 Sparkle 的 `lastUpdateCheckDate` 和调度器为准，不是每日固定时钟，也不新增后台守护进程。
启动时仅在自动检查已开启且已经到期的情况下检查；App 持续运行时，下一次检查按上次检查时间约 24 小时后触发，
实际延迟受睡眠和系统状态影响。修改开关后由 Sparkle 重排调度。手动检查不受 24 小时限制，并可重新发现用户跳过的版本；
网络失败不另建高频重试器，等待下一次 Sparkle 调度或用户手动检查。

Sandbox 沿用现有 `network.client`，只启用 Installer Launcher XPC，并增加：

- `com.apple.security.temporary-exception.mach-lookup.global-name`：源文件写 `$(PRODUCT_BUNDLE_IDENTIFIER)-spks`、`-spki`；
  `tools/sign_studio_app.sh` 在签名前展开为真实 bundle id，并检查最终签名中的 `-spks`、`-spki` 条目。
- 不启用 Downloader XPC；框架附带的 Downloader 一并签名，但不配置其启用项或 mach-lookup 权限。
- 签名时逐层处理 `Installer.xpc`、`Downloader.xpc`、`Autoupdate`、`Updater.app`、`Sparkle.framework` 和主 App；
  不使用 `--deep` 代替逐层签名。

自动检查偏好直接读写 `SPUUpdater.automaticallyChecksForUpdates`，由 Sparkle 持久化；`SettingsModel` 不再维护一份 `settings.*` 副本。最近检查时间读取 `lastUpdateCheckDate`，检查过程状态只保存在当前更新会话。

测试 feed、fake updater 和短轮换宽限期只允许进入 Debug／UITest／专门 staging 配置；正式 Release 不接受启动参数覆盖 feed 或公钥。

## 4. 清单、镜像与签名职责

### 4.1 主入口

- 0.5.0 起，Studio 的唯一 stable feed 是 `https://beecord.beeuc.com/dl/appcast.xml`，固定 302 到 ModelScope
  `channels/appcast.xml`；首版不在 Sparkle 内实现双源故障转移。
- appcast 的 `enclosure.url` 指向 `https://beecord.beeuc.com/dl/s/sparkle/ms/v<版本>/` 下的最终 DMG，
  再固定跳转到 ModelScope 对应版本目录，不使用 `latest` 或内容可变的下载文件。
- GitHub Release 保存同字节 appcast、DMG、发布说明及原有固件资产，用于发布审计和手动下载。
- 自动检查或下载失败时提供对应版本的 GitHub Release 手动入口。跳转域名和镜像域名都不是信任根，签名才是。

旧 Studio 不会因服务端修改 appcast 而更改自己的 `SUFeedURL`。0.4.7 继续从原 ModelScope feed 发现 0.5.0；
安装 0.5.0 后，后续检查才走自有域名。新旧 feed 读取同一份 ModelScope channel 文件，不能维护两份可能漂移的
stable 内容，原 feed 必须长期保留。自有入口可用性、证书与错误率监控是生产迁移门禁，统计故障不得影响 302。

### 4.2 appcast

每次发布只保留当前 stable item，字段必须满足：

- `sparkle:version = CURRENT_PROJECT_VERSION`，严格递增整数；`sparkle:shortVersionString = MARKETING_VERSION`。
- `length`、`sparkle:edSignature` 对最终已签名、公证、staple 的 DMG 计算。
- channel 包含 `sparkle:bundleIdentifier=com.beeuc.beecord.studio` 和 Sparkle 生成的整份 feed 签名。
- item 包含 `minimumSystemVersion=15.0`、`hardwareRequirements=arm64`，无 `sparkle:channel` 即 stable。
- 发布说明使用与 DMG 同 basename 的 Markdown，经 `generate_appcast --embed-release-notes` 内嵌，随 feed 一起验签。
- feed 签名内嵌在 XML 中，不创建固件清单式 `.sig` sidecar。

App 与固件版本独立演进。`firmware-manifest.json` / `.sig` 和 `channels/stable.json` 继续只服务设备固件；App appcast 不复用这些文件、版本号、私钥或信任链。

### 4.3 资产

在现有 DMG、双板 BIN、固件清单、签名和 `SHA256SUMS.txt` 基础上，新增：

- `appcast.xml`：GitHub Release 与 ModelScope 当前版本目录各一份，同字节。
- `Beecord-Studio-X.Y.Z-macos-arm64.md`：发布说明源文件。
- ModelScope `channels/appcast.xml`：与当前版本目录的 appcast 同字节，最后更新。

`SHA256SUMS.txt` 覆盖最终 DMG、appcast、发布说明及原有固件资产（自身除外）。SHA-256 用于镜像审计，不能替代 Sparkle EdDSA 或 Apple Developer ID 验证。

## 5. 密钥与自动轮换

Sparkle 使用独立 EdDSA（Ed25519）密钥：私钥签署 appcast 和最终 DMG，App 内置公钥验证。它与 Apple Developer ID、固件清单 Ed25519、设备固件 RSA 密钥完全分离。

实施门禁：

1. 已用 Sparkle `generate_keys` 生成密钥，只提交公钥。私钥保存在 macOS 登录钥匙串的 `beecord-studio` 账户，
   另经官方 `-x` 导出到 Git 忽略目录 `build/ota-release-keys/sparkle-ed25519.key`（文件权限 600），并已通过独立公钥验签；
   本机导出文件不替代加密离线备份及干净环境恢复演练。
2. 已创建 `studio-app-update-production` Environment，要求仓库所有者人工审批，并配置
   `SPARKLE_ED25519_PRIVATE_KEY` Secret。发布工具经 `--ed-key-file -` 从标准输入读取；
  `app-update-release-check.yml` 提供人工触发的 Secret／公钥检查，以及 Developer ID 分层签名、
  App 与 DMG 公证和 staple 检查；只保留临时 CI artifact，不创建 Release 或修改更新渠道。
3. 已生成 `build/ota-release-keys/sparkle-ed25519.key.enc`（AES-256-CBC、PBKDF2、1,000,000 轮，权限 600）。
   随机备份口令单独保存在 macOS 钥匙串的 `com.beeuc.beecord.studio.sparkle-backup` 服务中。
   已在全新测试账户完成导入与公钥比对，并用恢复文件直接签名、经 App 公钥独立验签；临时明文和测试账户已删除。
   用户应将加密文件与口令分别保管到离线介质，正式 stable 上线前复核可读取性。
4. 私钥不得进入仓库、命令行 `-s`、日志、`GITHUB_ENV`、DMG、appcast 或镜像。

**保留自动轮换能力**：丢失 Sparkle 私钥后，用新私钥签署新版 DMG 和 appcast，新版 App 内置新公钥；Apple Developer ID 身份保持不变，且同一次恢复更新只轮换 Sparkle 密钥。旧版经过 signed-feed 验证失败的默认 20 天宽限期后，可由 Sparkle 通过 Developer ID 签名确认新版身份并完成轮换。恢复路径可能不展示发布说明，需实收记录。

staging 使用测试专用短宽限期完成“旧 EdDSA 密钥 → 新 EdDSA 密钥”演练，正式包保留默认值。两套签名身份同时更换或 Developer ID 也无法通过时，提供带新公钥的手动恢复版本。

## 6. App 内组件与关键活动

候选组件：

- `AppUpdateController`：持有 updater、标准驱动及代理，提供检查、设置、最近检查时间、状态和手动下载入口；`canCheckForUpdates` 用 KVO 驱动菜单和按钮。
- `ActivityAwareUserDriver`：转发到 `SPUStandardUserDriver`，只在已下载待安装／正在安装的呈现和回复处增加活动门控。
- `AppActivityCoordinator`：主 actor 上的 token／来源登记、活动清零通知和终止提交状态。

安装保护分三道：

1. 用户确认安装时再次读取活动表；忙时不转发 `.install`，等待期间新增活动会重新进入等待。
2. 活动清零后提示可安装，由用户再次确认；不得在清零瞬间自动重启。
3. 转发 `.install` 后进入终止提交态，暂停创建关键任务；`applicationShouldTerminate` 再检查并在需要时 `.terminateCancel`。Sparkle 标准驱动保留 retry termination 路径，取消终止后恢复任务入口。

`shouldPostponeRelaunch` 只延迟重新启动，不能单独承担防止任务被退出打断的职责。

活动来源：

| 活动 | 登记依据 |
|---|---|
| 列表同步、队列下载、删除 | `listing / syncing / deleting / cancelling` |
| 设备固件更新 | `FirmwareUpdateController.State.isActive`，包含 `ready`、`pendingVerify` |
| 设备栈切换 | 旧栈取消与断连收尾完成后再释放过渡 token |
| 转写 | 与 `transcriptionDidStart/DidEnd` 同生命周期，`defer` 释放 |
| 模型下载、导入、删除 | 包裹现有 `isBusy` 操作区间 |
| 音频与 Markdown 导出 | Task 移至 `LibraryViewModel`，每个任务独立 token |
| 入库音频转码 | 覆盖 `transcodeTask` 和串行队列实际执行区间 |

普通连接、空闲重连、播放和主线程同步原子 JSON 导出不作为长期阻断活动。`DeviceViewModel.isOperationBusy` 是 UI 派生门控，不能直接替代全局活动表。

## 7. 发布顺序与停止推送

1. 完成 App／helper 逐层签名、主 App 与 DMG 公证、staple 和现有 Gatekeeper 检查；此后 DMG 字节不得再变。
2. 定稿 Markdown，运行 `generate_appcast --maximum-deltas 0 --maximum-versions 1 --embed-release-notes`，私钥只走标准输入。
3. 在受保护任务内用 `sign_update --verify` 验证 DMG 和 appcast；校验版本递增、bundle id、固定 URL、长度、系统／架构要求和无 delta。
4. 校验脚本确认当前 build 大于上一 tag build；所有文件修改后重新生成签名和 `SHA256SUMS.txt`。
5. 先上传固定版本目录中的 DMG 与说明，再上传版本化 appcast。GitHub Release 保持 draft，直到 staging 验收完成。
6. 公开正式 Release 后，最后把同一 appcast 写到 ModelScope `channels/appcast.xml`；这一步是 stable 上线开关，
   原 ModelScope feed 与 `beecord.beeuc.com/dl/appcast.xml` 必须取得同一份签名 XML。
7. 匿名完整下载 GitHub、ModelScope 与自有入口三侧正式资产，复核 302 目标、SHA-256、appcast 同字节和独立验签；
   生产 0.4.7 必须从原 feed 完成到 0.5.0 的升级，新版再次检查必须走自有 feed。

需要停止推送时，用上一版已验签 appcast 替换 `channels/appcast.xml`，保留固定版本 DMG，避免已读 feed 的用户下载 404。停止推送不等于降级已经安装的新版，手动恢复包另行验收。

## 8. 原型与 AX

原型入口：[`prototype/app-update.html`](prototype/app-update.html)。14 个场景已渲染并读图检查，另检查深色设置页；关键截图：

- [设置默认启用](images/prototype-app-update-settings.png)
- [自动检查开启与调度说明](images/prototype-app-update-settings-auto.png)
- [App 菜单入口](images/prototype-app-update-menu.png)
- [发现新版与发布说明](images/prototype-app-update-available.png)
- [关键任务等待](images/prototype-app-update-waiting.png)
- [任务完成后确认安装](images/prototype-app-update-ready.png)
- [检查失败与手动下载](images/prototype-app-update-error-feed.png)

PR2 实窗核对：[设置页](images/app-update-settings-actual.png)、[App 菜单](images/app-update-menu-actual.png)。
两张实拍已读图检查，版本与 build、检查入口、默认开启状态、最近检查及说明文字均完整，未见截断或异常布局。

![设置默认启用自动检查](images/prototype-app-update-settings.png)
![关键任务等待](images/prototype-app-update-waiting.png)
![任务完成后确认安装](images/prototype-app-update-ready.png)

候选 AX 标识：

- 设置：`settings.about.checkAppUpdatesButton`、`settings.about.automaticAppUpdateChecksToggle`、`settings.about.lastAppUpdateCheck`。
- 菜单：`app.menu.checkForUpdates`。
- 更新：`app.update.{waiting,continueButton,cancelButton,manualDownloadButton,retryButton,installAndRelaunchButton}`。
- Sparkle 自有窗口使用原生 AX 标识，AX 驱动测试，不用坐标代替。

## 9. 测试与交付门禁

自动化：

- App 单元测试 target：活动组合、重复开始、失败／取消释放、设备栈换代、等待期间新增活动、清零后再次确认、终止提交与取消恢复。
- UITest：fake updater 覆盖设置和等待交互，常规 CI 不访问公网；设置页按 `TESTING.md` 做真实窗口截图与原型同场景核对。
  更新选择另覆盖“跳过当前 build 后自动不提示／手动可找回／下一 build 恢复提示”、稍后不跳过，以及待安装阶段稍后退出不安装。
- appcast 校验脚本：本地 fixture 覆盖字段、错误 URL、build 倒退、缺少 bundle id、delta、错误长度、坏 feed／DMG 签名。
- 完整门禁沿用 `swift test`、完整 `xcodebuild test`、AX 审计和签名／公证工作流。

真实双版本验收：

1. N 为首个 Sparkle-capable、Developer ID 签名且公证的版本；N+1 增加 build，使用独立 staging feed 和公开测试资产。
2. 从 `/Applications/Beecord Studio.app` 验证发现、说明、下载、解包前验签、安装和重启，以及无新版与取消。
3. 分别在同步、固件 `ready/pendingVerify`、转写、模型下载、音频／Markdown 导出和转码中尝试安装，确认 App 不退出。
4. 注入无网络、feed 损坏、feed／DMG 签名错误、bundle id 错误、下载中断和目录无权限；旧版可启动，GitHub 手动入口可用。
5. 比较升级前后的录音库清单与哈希、设置、Keychain 项存在性、书签解析和设备列表；Console 无 Sparkle XPC／Sandbox 错误。
6. 完成短宽限期密钥轮换演练后，才发布 N 的 stable appcast。真实公开 N → N+1 完成后再关闭 Issue 的最终 stable 验收项。

## 10. PR 顺序

1. **PR1：设计与契约（已完成，2026-12-14 评审通过）**：本文件、原型、截图、UX 与镜像职责。
2. **PR2：Sparkle 核心与活动协调（已完成，2026-12-15）**：依赖锁、Sandbox、设置／菜单、安装门控、导出任务上移和自动化测试。
   完整 CI run `49440302182` 通过，共 60/60 个 Xcode 场景，并完成实窗截图核对。
3. **PR3：发布链（已完成，2026-12-15）**：helper 签名、appcast 生成与校验、受保护 Secret、镜像和停止推送流程。
   CI run `49440338454` 的密钥检查与 App／DMG 公证通过；公证 DMG 与本机 SHA-256、staple、Gatekeeper 和嵌套签名复核一致。
4. **PR4：双版本实收（已完成，2026-12-15）**：staging N → N+1、异常与数据完整性、密钥轮换；随后发布首个 stable 并完成公开版本验收。

## 11. PR4 staging 实施约定（2026-12-15 启动）

- `app-update-staging.yml` 通过人工输入版本、build、密钥别名、轮换宽限秒数和 Markdown 发布说明，产出 Developer ID 签名、
  Apple 公证并 staple 的 DMG、appcast 和 `SHA256SUMS.txt`。artifact 保留 7 天，不创建 Release 或修改正式渠道。
- staging App 使用独立 `com.beeuc.beecord.studio.staging`，与正式 App 的容器、偏好和录音库隔离；
  `SUFeedURL` 固定为 ModelScope `staging/pr4/channels/appcast.xml`，测试密钥存放在受保护的
  `studio-app-update-staging` Environment。
- 正常升级使用 N=`0.4.6/build 11`（密钥 A）和 N+1=`0.4.7/build 12`（密钥 A）；
  轮换演练使用 `0.4.8/build 13`（密钥 B），staging 专用宽限期为 60 秒，正式配置仍使用默认 20 天。
- CI 生成最终 DMG 后，再上传 `staging/pr4/<version>/` 固定目录；最后更新 staging channel。
  生产 `channels/appcast.xml`、生产 Sparkle 私钥和现有正式 Release 均不用于 staging 实收。
- 实收覆盖 N→N+1、取消与稍后、关键活动保护、数据完整性、异常恢复和密钥轮换；
  完成后再决定首个正式 N 及 stable 发布时间。

官方参考：[Basic Setup](https://sparkle-project.org/documentation/)、[Sandboxing](https://sparkle-project.org/documentation/sandboxing/)、[Customization](https://sparkle-project.org/documentation/customization/)、[Publishing](https://sparkle-project.org/documentation/publishing/)、[Sparkle 2.11.0](https://github.com/sparkle-project/Sparkle/releases/tag/2.11.0)。

## 12. PR4 实收与修复记录（2026-12-15）

### 12.1 版本、升级与提示策略

- N=`0.4.6/build 11`、N+1=`0.4.7/build 12` 均由密钥 A 签名，最终 CI run 分别为
  [49478653325](https://github.com/scottli139/beecord/actions/runs/49478653325) 和
  [49478668723](https://github.com/scottli139/beecord/actions/runs/49478668723)。App 的 Developer ID、Apple 公证、staple
  及嵌套签名检查通过，本机 Gatekeeper 显示 `Notarized Developer ID`。
- 已从公开 staging feed 完成 N→N+1：显示内嵌 Markdown 说明、下载、EdDSA 验签、待安装确认、替换和重启。
  新版本菜单再次检查显示 `0.4.7 is currently the newest version available`。
- “跳过此版本”持久化为 build `12`，自动检查不再提示，手动检查能重新发现；“稍后提醒”未留下跳过记录，
  后续自动检查可再次提示。下载中取消不会安装。跳过与自动调度验证只把 staging 的上次检查时间调到过去，
  正式 24 小时间隔未改。
- 待安装状态直接退出最初实际触发了安装，已修正为：普通退出先用 `SPUUserUpdateChoiceSkip` 取消本次安装会话，
  等待 Sparkle 完成清理后再允许退出，并恢复取消前的跳过记录；用户明确选择“安装并重启”仍按原流程执行。
  本地 Developer ID 签名副本复验普通退出后仍为 `0.4.6/build 11`，未新增跳过记录。
- `AppActivityCoordinatorTests` 9/9 通过，覆盖全部 9 种活动类型（包括设备同步、固件、转写、模型管理、音频／
  Markdown 导出和转码，以及删除和连接切换）、普通退出延迟回复和安装选择。全部活动类型均验证了等待或取消，
  没有把仅创建活动令牌表述为全部长耗时业务实收。

### 12.2 异常与恢复

异常资产仅位于 `staging/pr4/failures/`，固定版本资产不用于故障注入。每次失败后均验证当前版本可用，
再用有效的版本化 appcast 手动恢复检查。

- feed 地址不可连接、XML 损坏均显示“无法检查更新”；有效 feed 指向不可连接的 DMG 地址时显示
  “无法下载或验证更新”。
- 对已签名 DMG 再篡改一个字节，feed 签名仍有效而 DMG EdDSA 验签失败，更新被拒绝。
- 签名有效但 `sparkle:bundleIdentifier` 与宿主不符的 feed 被拒绝，日志明确指出
  `SURequireFeedBundleIdentifier` 的绑定失败。
- 将 App 所在目录临时改为 `0555`，安装日志出现 `Operation not permitted`，旧版保持 `0.4.6`。
  恢复 `0755` 后旧版可启动，并实际升级到 `0.4.7`。

### 12.3 密钥轮换

- `0.4.8/build 13` 的最终受保护 CI run 为
  [49478687426](https://github.com/scottli139/beecord/actions/runs/49478687426)，使用密钥 B；
  旧版 staging 和新版的 `SUSignedFeedFailureExpirationInterval` 均为 60 秒。
- 旧密钥 A 首次拒绝密钥 B 的 feed，并记录首次失败时间；超过 60 秒后允许进入恢复流程。
- 首次恢复暴露了发布链缺项：DMG 只经过公证，文件本身没有 Apple 代码签名，Developer ID 回退报
  `OSStatus -67062`。在本机给 DMG 补签 Developer ID、重新生成密钥 B 的 appcast 后，日志依次出现
  旧 EdDSA 不匹配、尝试 Developer ID 回退、更新包验签通过；最终实际安装到 `0.4.8/build 13`，
  新版公钥为 B，随后检查显示已是最新。
- `app-update-staging.yml`、`app-update-release-check.yml`、`studio-release.yml` 已补上
  `codesign --force --options runtime --timestamp --sign … DMG` 和 `codesign --verify`，位置在公证之前。
  `validate_appcast.py` 也会校验 DMG 的 Apple Developer ID：原未签名包被明确拒绝，补签包通过；
  appcast 工具测试共 14 项通过。本机补签的 0.4.8 仅用于验证恢复链；最终分发包须由修正后的 CI
  在公证前完成 DMG 签名并重新生成全部摘要。

### 12.4 数据完整性

- 基线为 3 条真实同步的隔离合成录音，另加 1 条临时书签路径样本，共 4 条录音、13 个文件。
  升级前后逐一比较 SHA-256、设置、书签字节和两个测试 Keychain 条目的存在性。
- N→N+1 以及轮换后的 N+2 均在实际录音库页面显示同一批 4 条录音，包含 `PR4 书签路径验证`。
  书签字节保持一致；临时样本已在验收后删除。App 内页面验证书签目录，不能用非沙盒进程解析
  app-scope 书签的结果代替宿主 App 的实际访问。
- 临时样本清理后，又以 3 条真实同步录音、10 个文件完成最终复核：N→N+1 正常升级、待安装普通退出
  保持 N+1、A→B 轮换安装，设备页三条录音均显示已校验。

### 12.5 最终复核结果与额外边界

- 最终三版 staging 构建（`49478653325`、`49478668723`、`49478687426`）均完成 DMG 的 Developer ID
  签名，App 与 DMG 公证结果均为 `Accepted`，staple 和 appcast 校验通过。三个固定版本目录的匿名完整下载
  与摘要全部通过。干净提交的完整 mac-test `49485418994` 全部通过；本机补签 DMG 未作为分发资产。
  正式 stable、生产 Sparkle 私钥、既有正式 Release 和 `channels/appcast.xml` 未用于 staging 实收。
- 额外构造“feed 的 bundle id 正确、DMG 内 `CFBundleIdentifier` 错误”的包时，Sparkle 2.11.0
  在 EdDSA 与 Developer ID 均有效的情况下实际完成了替换。原生验签不比较新旧 bundle id；
  发布工具会核对 appcast 与预期 App 的 bundle id，防止正常发布链误配。这个额外场景已恢复并保留证据，
  未记为拒绝通过。用户已确认本轮按既定 appcast bundle 绑定验收，DMG 内身份校验另行立项。

官方 Sparkle 验签实现：[SUUpdateValidator.m](https://github.com/sparkle-project/Sparkle/blob/2.11.0/Sparkle/SUUpdateValidator.m)。

## 13. 正式发布实施

首个生产版本的准备、生产预检、tag、完整资产、draft 验收、镜像、feed 开关和公开 N→N+1 流程，见
[APP_UPDATE_RELEASE.md](APP_UPDATE_RELEASE.md)。

- v0.4.6 / build 11 与 v0.4.7 / build 12 的生产预检、正式构建、完整 mac-test 和全部资产镜像验收均通过。
- 生产 `channels/appcast.xml` 已指向 v0.4.7。真实生产 0.4.6 已完成下载、验签、安装和重启为 0.4.7，
  三条录音与 10 个文件完整，设备列表、设置、Keychain 条目存在性、bundle id 和 feed URL 保持一致。
  本次使用默认容器下载目录，无自定义安全作用域书签。详细证据见 [TESTING.md](TESTING.md)。
