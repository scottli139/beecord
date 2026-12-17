# Beecord Studio 辅助固件 OTA 计划

> 状态：**双板正式版本升级链已验收**；完整异常矩阵与长期硬件稳定性验收仍按本文单列，不以 OTA 成功替代。
> 配套原型：[`prototype/firmware-update.html`](prototype/firmware-update.html)，全部版本和进度均为 mock。
> 发布镜像现状见 [RELEASE_MIRRORS.md](RELEASE_MIRRORS.md)。评审通过前不修改产品 UI、不刷写新分区表。

## 1. 已定边界

1. **固件只通过 Beecord Studio 更新**：App 检查、下载并验证发布清单与固件包，再经 BuzzLink BLE
   写入设备；设备不主动联网检查、不自行通过 Wi-Fi 下载，也不提供独立 HTTP OTA。
2. **双板分别发布**：2.06 与 2.16 继续各自构建、签名和传输 BIN，不做单 BIN 双板兼容。
3. **A/B 双应用槽**：当前运行槽不被覆盖；首启自检通过才确认新固件，失败回退到上一可用槽。
4. **USB 负责首次迁移与最终恢复**：现有 `factory` 单应用设备无法原地获得 OTA 分区，必须先刷一次
   支持 OTA 的过渡版本；保留 USB 救援入口，不把无线升级当作唯一恢复手段。
5. **先完整镜像，后评估优化**：首版不做差分、不升级 bootloader／分区表，不启用强制静默更新。
6. **ModelScope 是镜像，不是信任根**：GitHub 保留正式 Release，ModelScope 提供同文件的国内镜像；
   App 必须验证清单签名与固件摘要，设备必须验证固件签名，不能只凭下载域名、CRC 或 SHA-256 就安装。
7. **固件与 App 更新分离**：App 自身的 Sparkle 2 更新按 [APP_UPDATE_PLAN.md](APP_UPDATE_PLAN.md)
   独立评审与验收，二者共享发布产物规范，不共享设备传输状态机。设备端 Wi-Fi 直连 OTA 本期明确不做。

## 2. 当前事实与前置修正

- 两块板当前分区表只有一个 4MB `factory` 应用，没有 `otadata`、`ota_0`、`ota_1`：
  `firmware/partitions.csv`、`firmware/boards/esp32_s3_touch_amoled_2_16/partitions.csv`。
- v0.3.0 双板 BIN 经 `esptool image_info` 检查为 ESP32-S3 应用程序镜像；它们没有 OTA 发布清单，
  不能因扩展名相同就当成可直接升级的包。OTA 使用**签名的应用程序镜像**，USB 恢复可使用包含
  bootloader／分区表的合并镜像，发布命名必须区分。
- BuzzLink INFO 目前双板都报告 `model="beecord-watch"`，不足以选择固件。新增可选字段不改变旧
  `model` 和 frame version；旧客户端继续忽略未知字段。
- NVS 与 `phy_init` 保持原偏移；录音与 sidecar 在 TF 卡，不在 Flash 应用分区中。内部 `storage` 分区
  当前没有业务挂载点，但迁移前仍须读取确认，不能把“未使用”直接当作“可丢弃”。
- 2.16 的共享 I²C／PMIC／RTC 可靠性尚未关闭。不能把“能启动”当作 OTA 自检通过，也不能用回滚机制
  掩盖已有硬件异常；健康门槛与故障处理必须先单独验收。

## 3. 分区与迁移方案

推荐两板采用相同的逻辑布局，容量按各自真实 Flash 校验：

| 分区 | 建议大小 | 职责 |
|---|---:|---|
| `nvs` / `phy_init` | 保持现状 | 保留设置与 RF 校准，不改变偏移 |
| `factory` | 4MB | USB 过渡镜像与救援入口；不计入自动 A/B 回滚槽 |
| `ota_0` | 4MB | 第一 OTA 应用槽 |
| `ota_1` | 4MB | 第二 OTA 应用槽 |
| `otadata` | 两个 Flash 扇区 | 启动槽选择与新镜像状态 |
| `coredump` | 64KB | 调试转储；迁移前按需导出 |
| `storage` | 1MB | 保留原用途；迁移前读取确认 |

三个应用区合计 12MB，16MB 的 2.16 也能容纳；具体偏移、对齐和剩余空间以构建工具与实际
`flash_id` 复核为准，不直接套用本文示意值。

### 首次 USB 迁移

1. 记录旧分区表、固件版本和文件清单，备份旧应用及需要保留的 Flash 数据；不整片无差别擦除。
2. 刷入包含 OTA 能力的新 `factory`、新分区表和初始 `otadata`，保留 NVS／phy_init；TF 卡不参与刷写。
3. 验证设置、同步标记、录音列表、录音／停止和 Studio 下载；确认救援镜像可用。
4. 通过 Studio 将签名固件写入 `ota_0`，完成首启确认；之后更新在 `ota_0`／`ota_1` 间交替。
5. 若两个 OTA 槽均不可用，通过 USB 清除启动选择并回到 `factory` 或重新烧录。`factory` 是救援基线，
   不承诺随每次 OTA 更新，也不宣称它参与 ESP-IDF 的 OTA 槽自动回滚。

分区布局升级只能经 USB 或另行评审的迁移包完成。普通 OTA 清单必须拒绝不匹配的
`partitionSchema`，避免把应用写入错误地址。

## 4. 身份、清单与签名

### 板型与版本

复用构建期 `BEECORD_BOARD` 全名作为 `boardId`，例如 `esp32_s3_touch_amoled_2_06`；
不把产品显示名或 `model="beecord-watch"` 当作机器唯一标识。INFO 增加可选字段：

- `boardId`、递增的 `fwBuild`、`partitionSchema`；
- `ota.supported`、`ota.state`、活动槽、可续传位置和最近错误；
- 已有 `fwVersion` 继续用于展示，版本比较使用构建号而非字符串字典序。

固件 `esp_app_desc_t.project_name` 已由 `BEECORD_IMAGE_NAME` 区分两板。设备收到镜像头后还要再次
核对镜像自身的项目标识，不能仅相信 Studio 传来的元数据；错误板型在写入 OTA 槽之前拒绝。

### 清单与包

**版本检查入口（0.5.0 发布迁移）**：

- 主入口（0.5.0 起）：`https://beecord.beeuc.com/dl/firmware/stable.json`
- GitHub 回退：`https://github.com/scottli139/beecord/releases/latest/download/firmware-manifest.json`
- 自有主入口固定 302 到 ModelScope `channels/stable.json`；同名 `.sig` 保存清单原始字节的 Ed25519 签名。
  两路并发加载，第一份通过完整验签的清单胜出；`latest` 只用于 GitHub 回退发现清单，不能作为 BIN 下载地址，
  也不能以 master 最后提交时间判断版本。

Studio 先通过 BLE 读取 `boardId`／`fwBuild`／`partitionSchema`，再获取清单、验签并选择兼容版本。
两路清单一源失败时可采用另一源，两边都必须验签。版本化文件和校验结果固定后不可替换，过期清单不得
诱导降级。公开生产渠道仍以当前 Release 为准，0.5.0 的自有入口迁移在正式发布验收后生效。

每块板独立记录：`boardId`、`version`、`build`、`partitionSchema`、大小、SHA-256、固件签名、
最低 App／协议版本、下载地址数组和发布说明。App 与固件版本各自演进，用兼容性字段约束，不强行同号。

- 更新清单的原始字节使用独立 Ed25519 发布密钥签名，App 内置对应公钥；不做“自行规范化 JSON 后再猜签名”。
- **实现核对修正**：ESP32-S3 对应 ESP-IDF Secure Boot v2 的 **RSA-PSS / RSA-3072** 签名块，
  不是草稿先前假设的 ECDSA P256。启用 `CONFIG_SECURE_SIGNED_APPS_NO_SECURE_BOOT` 与
  `CONFIG_SECURE_SIGNED_ON_UPDATE_NO_SECURE_BOOT`，可在不启用硬件 Secure Boot 的情况下验证更新。
- 当前运行应用的**第一个签名块公钥**是后续更新的信任根。USB 过渡 factory 和初始 OTA 槽必须用同一
  签名体系建立信任链；无有效签名的旧 factory 不能直接开始签名 OTA。此模式下的固件密钥轮换需要
  USB 或另行评审的硬件 Secure Boot 方案，不能承诺在线轮换。
- **职责区分**：Studio 验证清单签名与固件大小／SHA-256；设备验证完整固件摘要与 RSA-PSS 签名。
  摘要匹配不能写成固件验签通过，设备 END 验证完成前不得报告 ready。
- 固件签名私钥与清单私钥分离；测试与生产密钥分离。私钥只在受保护的发布环境中使用，不进入仓库、
  ModelScope、App 或设备。公钥指纹可用于诊断。
- 首版不烧写 Secure Boot／Flash 加密／anti-rollback eFuse。硬件信任根与不可逆防回滚另立专项，
  不随普通功能 PR 默认开启。

依据：[ESP-IDF OTA](https://docs.espressif.com/projects/esp-idf/en/v5.4.4/esp32s3/api-reference/system/ota.html)
与[ESP32-S3 Secure Boot v2](https://docs.espressif.com/projects/esp-idf/en/v5.4.4/esp32s3/security/secure-boot-v2.html#signed-app-verification-without-hardware-secure-boot)。

## 5. BuzzLink v0.5 建议契约

保持 frame `version=0x01`，增加可选固件通道和命令；不支持的老固件按现有未知命令／ERROR 行为处理，
Studio 显示“需先用 USB 升级到支持 OTA 的版本”，不尝试写入 `factory`。

| type | 命令 | 载荷与用途 |
|---|---|---|
| `0x50/0x51` | FW_STATUS_REQ / RESP | 控制通道 JSON；能力、槽位、进度、最近错误 |
| `0x52/0x53` | FW_BEGIN_REQ / RESP | 板型、构建号、布局、大小和完整 SHA-256；返回目标槽、下一块偏移与块上限 |
| `0x54/0x55` | FW_CHUNK_REQ / RESP | 固件通道；32 位 offset + 数据，应答连续确认位置与下一期望位置 |
| `0x56/0x57` | FW_END_REQ / RESP | 结束接收；完成长度、SHA-256、镜像与签名校验后才报告 ready |
| `0x58/0x59` | FW_APPLY_REQ / RESP | 用户在 Studio 显式确认重启后，切换启动槽并重启 |
| `0x5A/0x5B` | FW_ABORT / RESP | 取消本次传输，不改变当前运行槽，不触碰录音或设置 |

建议固件通道为 `0x0003`，与现有控制、录音文件通道隔离。具体错误码、大小上限和完整帧向量先写入
`BUZZLINK.md`，再实现固件、Swift SDK 和 Sim；至少区分 busy、wrong_board、bad_layout、hash、
signature、low_battery、state、not_ready 和 storage 错误，不把全部失败压成“内部错误”。

### 传输与恢复

- App 预检后 BEGIN；设备验证元数据和镜像头，选择非活动槽，再按 offset 接收。
- 同一连接代次内，重复 offset 与重试必须幂等；错误 offset、溢出和跨会话旧包必须拒绝。
- 每个固件命令都是业务活动，更新期间禁止 BLE 空闲关闭、录音、文件同步／删除和格式化。
- 断连不改变当前运行固件。只有设备 ID、板型、镜像摘要、目标槽与已提交位置全部匹配才允许续传；
  无法确认一致性就从零重写非活动槽，绝不从猜测的偏移继续。
- 持久化提交粒度与 Flash 擦写对齐，不为每个 BLE 小包写一次 NVS。重启后的续传必须以可验证记录为准。
- END 之前不切换启动槽；APPLY 之前不重启。任何下载／验签失败都不能使当前应用失效。

## 6. Studio 与设备端交互

以[评审原型](prototype/firmware-update.html)为准，首版采用**手动检查、显式确认、显式重启**：

- Studio 设备页显示当前版本、可用版本和“固件更新”入口，不侵占现有文件同步状态。
- App 在隔离缓存目录下载，不进入录音库，不需要 ModelScope 凭据；下载与设备传输分别报告进度。
- 确认页说明目标板型、版本、供电、连接和中断恢复语义。更新需要设备空闲，建议接电；
  未接电时至少 50% 电量才允许开始，电量读数不可信时拒绝而不是当作 100%。
- Studio 暂停该设备的自动同步与删除队列，整个升级过程由单一更新状态机串行编排。
- 从检查更新开始到首启确认结束，Studio 每 15 秒发送 INFO_GET 续期；已有命令等待响应时跳过该拍，
  不与 FW_BEGIN／FW_END 等请求并发占用控制通道。普通 PING 不重置设备业务空闲计时，不能代替业务续期。
  异常断连按活动任务自动重连；检查终态、失败、取消或重连耗尽后恢复空闲规则。
- 发布资产请求的数据停滞超时为 10 秒、单请求资源超时为 120 秒；INFO、FW_STATUS、清单下载与验签
  分阶段记录日志，便于区分设备命令无响应和网络等待。GitHub 与 ModelScope 的清单和签名并发请求，
  采用第一份通过验签的结果并取消较慢请求，避免主源超时阻塞镜像；取消检查同时取消在飞请求。
- 设备显示真实接收／校验进度，阻止冲突操作；传输和首启阶段不允许熄屏吞掉错误。
- 只有固件完整验证后才出现“重启并完成更新”。`pendingVerify` 与 `rolledBack` 启动自动打开 BLE
  重连窗口，便于 App 核对构建号和 OTA 状态；普通按需启动仍保持完整关闭，未收到确认不能显示成功。
- 回滚、错板、验签失败、低电、存储错误及老固件不支持均给出可操作的解释；错误不能阻断本地录音。

## 7. 首启健康检查与回滚

启用 ESP-IDF 应用回滚。新槽第一次启动进入 pending 状态后，在限定时间内检查：

1. NVS、设置读取和现有录音索引没有因迁移损坏；不通过测试录音来制造验证文件。
2. UI、触控、存储、BLE、RTC 和 PMIC 的必要初始化完成；共享总线读取必须有界且有恢复路径。
3. 最多 15 个采样周期内取得 3 次连续健康样本后才调用 `esp_ota_mark_app_valid_cancel_rollback()`；
   启动时尚未采样或单次总线失败会重试，持续失败、超时或异常复位不得确认。健康任务预留 8KB 栈，
   覆盖回滚时的 RSA 验签调用。
4. 记录精简的最近失败原因，回滚后允许 Studio 读取；不记录令牌、录音正文或其他隐私数据。
5. 回滚后核对原版本与槽位，恢复录音／同步能力，再向用户报告，不把回滚显示成升级成功。

2.16 若仍存在持续 I²C 卡死、任务看门狗或 PMIC 失联，则对应验收不通过，不能开放生产 OTA。

## 8. 实施顺序与验收

1. **评审与发布规范**：确认本文、原型、签名密钥职责和包命名；补 BuzzLink v0.5 规范与双向向量。
2. **不刷分区的基础改动**：INFO `boardId`／构建号、固件传输纯状态机、Swift 下载器、Sim 与故障注入。
3. **A/B 后端**：双板分区表、签名构建、ESP OTA 封装及宿主 mock；先 USB 迁移，再 CLI 验证槽切换。
4. **端到端**：Studio、Sim、设备页和设备界面按已确认原型实现；完成 L1～L3 门禁与截图自检。
5. **双板 L4**：每块板分别完成正常升级、跨版本再升级、断连续传、断电、错板、坏 SHA、坏签名、
   低电、busy、首启失败回滚、设置与录音保留、USB 救援；不能用一块板的结果代替另一块。
6. **发布**：生成签名应用包与清单，上传 GitHub 和 ModelScope，匿名下载复核后做真实旧版到新版升级；
   App Sparkle 2 按 [APP_UPDATE_PLAN.md](APP_UPDATE_PLAN.md) 独立实收，不能用任一更新链的结果替代另一链验收。

每次提交按 `TESTING.md` 的变更范围执行宿主测试、SwiftPM、Xcode 与双板目标构建；分区或硬件行为
变更必须追加实机验收，不能以仿真截图代替。

## 9. 本期非目标

- 设备自行联网检查或下载固件；
- 单 BIN 适配双板、差分升级、后台强制升级；
- OTA 更新 bootloader 或分区表；
- 默认开启 Secure Boot／Flash 加密／eFuse 防回滚；
- 以镜像站的下载成功代替签名验证、首启健康检查或真实双板验收。

## 10. 实施验收记录（2026-12-14，双板正式升级已通过）

- 双板普通 factory 与签名 A/B 构建通过；宿主覆盖真实 ESP 镜像头布局、初始化回调组合、回滚后重试和
  有界连续健康策略。Studio 的 3 条专项 UI 场景通过，覆盖正常更新、延迟首启确认和回滚，截图已逐张检查。
- 2.16 已从 `factory` 的 build 601 经 BLE 写入 `ota_0` 的 build 602，再写入 `ota_1` 的 build 603。
  两次均完成设备 RSA-PSS 验签、首启健康确认和设置／录音保留；build 603 的开机重连窗口已让
  `FirmwareUpdateEngine` 自动确认成功。另一次 build 601 到 602 的健康确认成功，但当时尚未加入自动
  重连窗口，手动开启后已核实版本和槽位。
- 实机曾出现首拍 `pmic_ok=0` 导致回滚，以及回滚验签时 3KB 健康任务栈溢出。现已分别用有界连续
  健康采样和 8KB 任务栈修复；后续首启日志确认恢复。显式回滚后重试会清理 NVS 失败标记并重新验签。
- 2.16 对 2.06 包返回 `wrong_board`，对 `factory-v1` 元数据返回 `bad_layout`，两次写入偏移均为 0。
- 2.16 的 build 604 在约 20% 处主动断连后重连，以非零确认偏移续传并完成验签和首启确认。
  新固件另完成一次 3.38 秒真实录音，下载的 19,175 字节三方 CRC 一致；随后仅删除该测试文件，
  其余录音保留。
- 2.06 已 USB 建立签名 A/B 布局并确认 `supported=true`；正式无线升级结果见下。
- 正式 v0.4.0 双板 factory（build 610）和 v0.4.1（build 611）已发布。2.16 已使用生产清单和真实
  `URLSessionFirmwareFetcher` 从 factory build 610 写入 `ota_0` build 611，清单 Ed25519 验签、固件 SHA-256、
  设备 RSA-PSS 验签和首启 3 次连续健康采样通过；随后 INFO 复核为 `0.4.1 / 611 / ota_0 / idle`，
  存储总量保持 15,923,707,904 字节。此结果不替代 Studio 客户端的重连验收。
- 首次线上升级测试暴露了旧 BLE 回调、扫描超时与断连快照竞争。Studio 0.4.2 修正 BLE／Loopback
  连接代际隔离、首启重连接口及 `notConnected` 处理；真实 BLE 远程关闭／开启后首次重连成功，并新增
  同步竞争回归和第 4 个 UI 场景。最新 main 的完整 mac-test（run `49156118125`）已通过，覆盖新增断连重连场景。
- 2.06 装入 FAT32 卡后，已使用正式 Studio 0.4.2 从 factory build 610 经生产清单升到 `ota_0` build 611。
  正式 App 显示“固件更新完成，录音与设置已保留”；串口确认镜像与 RSA-PSS 验签通过、首启健康检查通过。
  独立 INFO 为 `0.4.1 / 611 / ota_0 / idle`；12 条既有录音及全部列表元数据保持一致，存储总量不变，
  26,157 字节样本下载的三方 CRC=41665 一致。首启曾有单次 `pmic_ok=0` 和一次 RTC 瞬时错误，随后
  连续 4 次健康采样通过并确认新应用；这不等同于长期总线稳定性证明。
- 2.06 首启曾出现 `console: repl create failed`，正常重启后 INFO、清单和 CRC 复核通过；首启还记录
  FT5x06 连续读错误。上述诊断单独保留，不把 OTA 成功写成控制台、触控或共享 I²C 的长期稳定性验收通过。
- 正式公钥已接入 Studio，生产私钥只保存在本机忽略目录。v0.4.0～v0.4.5 的 ModelScope
  镜像均已匿名完整下载并通过 SHA-256 校验，`channels/stable.json` 与 v0.4.1 清单原始字节及签名一致。
  Studio 0.4.3 已发布，新增转写 Markdown 导出；完整 mac-test 与 App 签名、公证均通过，最新 Release
  保留同字节清单和签名。Studio 0.4.4 已发布固件检查保活修复，完整 mac-test（run `49218047453`）与
  签名／公证构建（run `49221491951`）通过。Studio 0.4.5 已发布两源并发清单加载优化，完整 mac-test
  （run `49228340353`）与签名／公证构建（run `49231317397`）通过。GitHub CDN 的匿名全量下载复核
  受本机网络限制尚未完成，详见发布镜像记录。2.16 共享 I²C／PMIC 和长期稳定性风险不因 OTA 成功而关闭。
- 2026-12-14 固件检查保活实测：2.06（0.4.1 / build 611）经 Studio 共用的
  `SyncEngine` 与 `FirmwareUpdateEngine` 请求 INFO、FW_STATUS 和生产清单，收到 GitHub 清单后将检查
  继续保持 75 秒，再下载签名并完成验签。全程 83.167 秒后连接仍为 ready，FW_STATUS 为 idle，
  覆盖原 60 秒空闲关闭场景。INFO 34 ms 返回、FW_STATUS 45 ms 返回，清单 3.97 秒、签名 3.01 秒；
  证据见 `build/firmware-keepalive-live-2.06.log` 和系统固件诊断日志。
- 同日两源并发加载优化实测：真实 2.06 从建立 BLE 连接到完成检查共 2.615 秒，ModelScope 清单 0.43 秒、
  签名 0.35 秒，首份有效清单验签后即返回；证据见 `build/firmware-race-live-2.06-final.log`。
- 2026-12-17 的 0.5.0 / build 612 发布候选已完成双板独立签名构建、镜像头与合并包校验。2.16 和 2.06 均从正式 0.4.1 / build 611 经真实 BLE 写入 `ota_0`，设备验签、首启健康与最终 INFO 为 612 / idle；既有录音和设置保留。2.16 用药计划、事件与断连重连链路通过；2.06 不含 `med` 能力，新增短录通过 BLE 下载、独立 CRC、Ogg 页与完整解码校验。生产公钥清单使用自有下载入口、ModelScope 和 GitHub 三地址，公开发布结果见 [RELEASE_MIRRORS.md](RELEASE_MIRRORS.md)。
