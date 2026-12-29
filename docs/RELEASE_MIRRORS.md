# Beecord 发布镜像

> 当前状态：**双板设备固件 v0.6.6 / build 649 已发布（2026-12-28）**；**Beecord Studio v0.6.0 / build 20 已发布（UTC `2026-12-29T06:53:36Z`／北京时间 2026-12-29 14:53:36，切入 0.6 系列并修复沙盒下导出 WAV 报文件不存在）**。
> 生产 `channels/stable.json*` 保持固件 `0.6.6`（清单 `5c04453e…e5fa` / `.sig` `a59ceb99…6344`）不变；`channels/appcast.xml` 已切至 Studio `0.6.0`（`8bd2ba9b…1fad9`）。GitHub Latest 现为 `v0.6.0`（含同字节固件 `0.6.6` 清单与签名，固件回退入口不受影响）。
> 方案见 [APP_UPDATE_PLAN.md](APP_UPDATE_PLAN.md) 和 [APP_UPDATE_RELEASE.md](APP_UPDATE_RELEASE.md)。

## 渠道分工

- **正式源码与 Release**：<https://github.com/scottli139/beecord/releases>
- **统一下载入口（0.5.0 起）**：<https://beecord.beeuc.com/dl/>；固定路径返回 302 到 ModelScope 同字节资产，
  公开跳转统计见 <https://beecord.beeuc.com/dl/stat.html>。
- **实际文件镜像**：<https://www.modelscope.cn/models/zhongmou/beecord-releases>
- 镜像用于分发同一份 DMG、双板 BIN 与 SHA-256 文件，不替代签名、发布审核或版本兼容判断。
- 文件按不可复用的版本目录保存，例如 `v0.3.0/`；不要发布或消费内容可变的 `latest.bin`。
- 自动更新清单应固定到经过验收的文件版本和仓库 revision，并同时记录大小、SHA-256 与签名。
  镜像故障不能阻断本地录音；发布者签名才是安装内容的信任根，镜像账号不是信任根。
- **固件检查入口（0.5.0 起）**：Studio 并发请求自有 `/dl/firmware/stable.json` 与 GitHub 最新正式 Release 的
  `firmware-manifest.json`，采用第一份通过验签的清单并取消另一源；自有入口实际指向 ModelScope `channels/stable.json`。
  同名 `.sig` 是清单原始字节的 Ed25519 签名。清单只指向固定版本文件，不能以 master 提交时间或
  `latest.bin` 代替版本判断。
- **验签职责**：Studio 验证清单签名与固件大小／SHA-256；设备验证 ESP32-S3 RSA-PSS / RSA-3072
  应用签名。首个 USB 过渡应用必须签名，才能建立后续更新的信任链；摘要不等于固件验签。
- **App 更新入口（0.5.0 迁移）**：Sparkle stable feed 为 `/dl/appcast.xml`，固定跳转到 ModelScope
  `channels/appcast.xml`，与固件 `channels/stable.json` 完全分离；App 使用独立 EdDSA 密钥签署 appcast 和最终 DMG。
  新 appcast 的 enclosure 使用 `/dl/s/sparkle/ms/v<版本>/`，旧版继续从原 ModelScope feed 发现新版。
  DMG、appcast 与 Markdown 发布说明在 GitHub 和 ModelScope 保持同字节。详见 [APP_UPDATE_PLAN.md](APP_UPDATE_PLAN.md)。

## 当前发布清单

- v0.6.0（Studio 构建 20，固件保持 `0.6.6 / build 649`）Studio 切入 `0.6` 系列并修复沙盒下导出 WAV 报 `The file “.audio-export-…” doesn’t exist.`：根因是 `0.5.13` 在目标目录创建旁路临时文件超出 `user-selected.read-write` 授权范围；修复改为在 App 容器 `temporaryDirectory` 子目录写临时文件成功后提交，`replaceItemAt` 跨卷失败回退 `removeItem`+`moveItem`（WAV 与 m4a/ogg 直拷共用）。修复提交 `871fcd3`，bump 提交 `5cf2a03`（tag `v0.6.0` 对象 `a1baa485…` 指向最终全绿提交 `50bb247`，该提交仅比 bump 多 2 个 UI 测试文件的加固与诊断、产品源码不变；版本号由 `0.5.13` 切入 `0.6.0`、build `19→20`）。新增 `sandbox-export-test` CI job（启用沙盒 entitlement 签名）首跑 `success`，`mac-test`（run `52458132175`）与生产预检（run `52447827088`）均 `success`，`studio-release`（run `52461862312`）完成签名公证并建 draft。Release [`v0.6.0`](https://github.com/scottli139/beecord/releases/tag/v0.6.0) 共 **10 项资产**（3 Studio＋固件 `0.6.6` 6 项＋覆盖其余 9 项的 `SHA256SUMS.txt`），ModelScope `v0.6.0/` 与 GitHub 两侧零空窗逐字节核对、`codesign`／`stapler`／`spctl` 与 CryptoKit 独立验签全过。`published_at=2026-12-29T06:53:36Z`，`channels/appcast.xml` 已切至 `0.6.0`（SHA `8bd2ba9b…1fad9`），enclosure DMG（SHA `9cb9017d…3b880`）线上下载逐字节一致，固件 `stable.json*` 保持 `0.6.6`（`5c04453e…`／`a59ceb99…`）不变。本机 `/Applications` 已用官方验签 DMG 原位更新至 `0.6.0`（核心数据/偏好/Keychain 核验全过，详见发布记录）。微雪项目页未改动。完整记录见 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) v0.6.0 与 [TESTING.md](TESTING.md) §2.47。
- v0.5.13（Studio 构建 19，固件保持 `0.6.6 / build 649`）Studio 单独修复导出 WAV 闪退：根因是 `AudioExporter` 误用 AAC 音频 `nominalFrameRate`（48 kHz AAC 为 `46.875` 每秒帧数）作采样率得 `46 Hz`，触发 `AVAssetReaderTrackOutput` 抛 `NSInvalidArgumentException` 闪退且 Downloads 无文件；修复改从 `ASBD` 读取采样率／声道并预校验合法范围，改流式写临时文件成功后替换目标。修复提交 `c8090f7`，bump 提交 `136f213`（tag `v0.5.13` 对象 `5959ea02…` 指向 `136f213`；版本号跳过已被固件占用的 `v0.5.11`／`v0.5.12`）。`mac-test`（run `52311433650`）与生产预检（run `52311696942`）均 `success`，`studio-release`（run `52323865604`）完成签名公证并建 draft。Release [`v0.5.13`](https://github.com/scottli139/beecord/releases/tag/v0.5.13) 共 **10 项资产**（3 项 Studio＋固件 `0.6.6` 的 4 BIN／清单／签名＋覆盖其余 9 项的 `SHA256SUMS.txt`），本机 `ms-hub upload` 直传 ModelScope `v0.5.13/` 后完成两侧零空窗逐字节核对、DMG／App 公证 `codesign`／`spctl`／`stapler` 与 CryptoKit Ed25519 独立验签。`published_at=2026-12-28T17:28:39Z`，`channels/appcast.xml` 已切至 `0.5.13`（SHA `09d46ddd…ce132`），enclosure DMG（SHA `7760b8af…a50`）线上下载逐字节一致，固件 `stable.json*` 保持 `0.6.6`（`5c04453e…`／`a59ceb99…`）不变。本机 `/Applications` 已用同一验签 DMG 原位更新至 `0.5.13`（29 个库／用药文件、14 项偏好、2 项 Keychain 全保留）；因本机屏幕锁屏，Sparkle 菜单 GUI 点击升级未执行，如实留待解锁后确认「检查更新…」显示已最新并实测一次导出 WAV。微雪项目页未改动。完整记录见 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) v0.5.13 与 [TESTING.md](TESTING.md) §2.46。
- v0.6.6（双板固件构建 649，发布时 Studio 为 `0.5.10 / build 18`）2.16 电源页开关机时间标签跨天仍显示「今天」修复固件专用更新：新增纯函数 `pwrw_review_cache_refresh_due` 在原刷新条件上增加 RTC 有效状态翻转与本地日历天数跨天变化触发，`pwrw_bridge` 1 Hz 判定且平时不增加每秒持锁历史拷贝。修复提交 `74fa29e`，bump 提交 `1c267e1`（tag `v0.6.6` 对象 `7b141a8e…` 指向 `1c267e1`）。`firmware-build` run `52298075288` 4/4 `success`（`firmware-host-test` 按 paths 未触发但在 `74fa29e` 已 `success`），`mac-test` 按既定批准取消；`studio-release` run `52299001641` 经前置门控 `gate` 后自动 `skipped`。Release [`v0.6.6`](https://github.com/scottli139/beecord/releases/tag/v0.6.6) 含精确 7 项固件资产（ID `500873287`），ModelScope `v0.6.6/` 与生产 `channels/stable.json*` 已切至 `0.6.6`（清单 `5c04453e…e5fa`／`.sig` `a59ceb99…6344`），两侧零空窗与切后 4 个公开 URL 核对全过。切渠道前双板本地冻结包 BLE OTA 通过并回原槽；切渠道后双板真实线上 BLE OTA 通过并留在正式 `0.6.6/649`（2.16 `ota_0→ota_1` `538.804s` 无 fallback、含 `gate=ota_busy` 探针；2.06 `ota_1→ota_0` `336.455s`，OTA 后主机重开串口 REPL 超时 fallback `hard_reset` 核对 `reset=3(SW)` 切槽与序号 +1，列为观察项），双板冒烟与短录四方 CRC 全过。微雪项目页未更新（提审授权另计）。完整记录见 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) v0.6.6 与 [TESTING.md](TESTING.md) §2.45。
- v0.6.5（双板固件构建 648，Studio 保持 `0.5.10 / build 18`）2.16 底部 dock 点击与触摸采样／渲染调度修复固件专用更新：触摸改 16 ms 纯周期轮询退出适配层 IRQ 二值信号量门控（`int_gpio_num=GPIO_NUM_NC`，删除 20 ms 补触发），`touch_hold` 预算缩至 32 ms 避免松手拖尾并点；列表／同步／设置／主页／页头标签与样式加变更守卫消除空闲重绘（3 s 空闲 `refrN` 32→0）；切页只对目标页应用主题与缓存导航样式（启动一次性全量初始化底色与主题），换肤仍全量。2.06 同步版本号重建。Release [`v0.6.5`](https://github.com/scottli139/beecord/releases/tag/v0.6.5)（tag 目标提交 `a3f957f`，功能提交 `631128c`）仅含 7 项固件资产且已公开为 Latest；`firmware-build` run `51895898272` 与 `firmware-host-test` run `51895898266` 均 `success`，`mac-test` 按既定批准取消（`51895898249` `cancelled`），`studio-release` run `51896520387` 已取消（`steps_total=0`）。7 项资产经本机 `ms-hub upload` 传至 ModelScope `v0.6.5/`，两侧匿名下载逐字节一致并通过 `SHA256SUMS.txt`、清单 CLI 与 CryptoKit 独立验签；清单 `8a441003…77af`／`.sig` `b6c9834a…aec5`；生产 `channels/stable.json*` 已切至 0.6.5 且 4 个公开 URL 同字节，Appcast 保持 `0.5.10`（`6b5b1de7…e589`）不变。切渠道前双板本地候选 OTA（2.16 `538.039s`、2.06 `333.136s`）与双板线上 OTA（2.16 `549.89s` 至 `0.6.5/648` `ota_0`、2.06 `345.178s` 至 `0.6.5/648` `ota_1`）均通过且数据／设置／用药计划保留，两板现均运行正式 `0.6.5/648`、蓝牙关闭；物理 dock 手感已获维护者确认（「很好」）。微雪项目页：已撤回 `0.6.4` 在审稿并提交 `0.6.5` 审核（含 `video_url` `BV1oYSgzPEyo`，`check_report.status=passed`，提审后 `pending`，文档定稿复核 `pending`）。完整记录见 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) v0.6.5 执行记录与 [TESTING.md](TESTING.md) §2.44。
- v0.6.4（双板固件构建 647，Studio 保持 `0.5.10 / build 18`）2.16 电源页滚动与触控链路修复固件专用更新：修复滚动体不可点击导致卡片区域滑动落在外层不可滚动 `page` 的结构缺陷（改滚动体 `clickable=true`）、适配层忽略 `read_data` 返回值把旧缓存当新样本（公开 `custom_touch_read`＋`touch_hold` 原位保持状态机，失败不取旧缓存）、100 ms 无脏检查样式 setter 与隐藏页刷新导致的 10 Hz 空闲假重绘（空闲重绘 81→7 帧、触摸采样约 11→50 Hz），并加开机触控有界重试；`touch_io` 保持官方 100 ms I/O 时序。2.06 同步版本号重建、不含触控保持层与桌面代码。Release [`v0.6.4`](https://github.com/scottli139/beecord/releases/tag/v0.6.4)（tag 目标提交 `5651918`，功能提交 `85f8417`）仅含 7 项固件资产且已公开为 Latest；`firmware-build` run `51835550766` 与 `firmware-host-test` run `51835550743` 均 `success`，`mac-test` 按既定批准取消（`51835550863` `cancelled`），`studio-release` run `51836355950` 已取消（`steps_total=0`）。7 项资产经本机 `ms-hub upload` 传至 ModelScope `v0.6.4/`，两侧匿名下载逐字节一致并通过 `SHA256SUMS.txt`、清单 CLI 与 CryptoKit 独立验签；清单 `d9ed574e…c1a8`／`.sig` `81153432…2d14`；生产 `channels/stable.json*` 已切至 0.6.4 且 4 个公开 URL 同字节，Appcast 保持 `0.5.10`（`6b5b1de7…e589`）不变。切渠道前双板本地候选 OTA（2.16 `538.041s`、2.06 `353.306s`）与双板线上 OTA（2.16 `527.951s` 至 `0.6.4/647` `ota_1`、2.06 `335.241s` 至 `0.6.4/647` `ota_0`）均通过且数据／设置／用药计划保留，两板现均运行正式 `0.6.4/647`、蓝牙关闭。物理手指主观手感已于 2026-12-26 经维护者实机复核确认满意（反馈「现在手感非常好」）。微雪项目页：已撤回 `0.6.3` 在审稿并提交 `0.6.4` 审核（含新 `video_url` `BV1oYSgzPEyo`，`check_report.status=passed`、当前 `pending` 待官方审核），审核期公开页仍为已发布的 `0.6.1`。完整记录见 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) v0.6.4 执行记录与 [TESTING.md](TESTING.md) §2.43。
- v0.6.3（双板固件构建 646，Studio 保持 `0.5.10 / build 18`）稳定性修复与电源健康恢复分级固件专用更新：修复 2.16 用药快照 seqlock 低优先级写者被高优先级读方自旋饿死导致的界面死锁（改优先级继承 mutex＋读方非阻塞 trylock），并将已恢复采样的 I²C 重同步失败从锁存「需检查」改为「已自愈」；2.06 同步版本号重建、无桌面功能代码变化。Release [`v0.6.3`](https://github.com/scottli139/beecord/releases/tag/v0.6.3)（tag 目标提交 `9d3895e`）仅含 7 项固件资产且已公开为 Latest；`firmware-build` run `51811732226` 与 `firmware-host-test` run `51811732539` 均 `success`，`mac-test` 按既定批准取消（`51811732261` `cancelled`），`studio-release` run `51812521719` 已取消（`steps=[]`）。7 项资产经本机 `ms-hub upload` 传至 ModelScope `v0.6.3/`，两侧匿名下载逐字节一致并通过 `SHA256SUMS.txt`、清单 CLI 与 CryptoKit 独立验签；清单 `71cecb98…eef4`／`.sig` `ec81c63f…c526`；生产 `channels/stable.json*` 已切至 0.6.3 且 4 个公开 URL 同字节，Appcast 保持 `0.5.10`（`6b5b1de7…e589`）不变。切渠道前最终包双板本地候选 OTA（含实机 `gate=ota_busy` 门禁探针与 10 分钟活性 L4）与双板线上 OTA（2.16 `541.983s`、2.06 `344.072s`）均通过且数据／设置／用药计划保留，两板现均运行正式 `0.6.3/646`、蓝牙关闭。微雪项目页：微雪已撤回原 `0.6.2` 在审稿并重新提交 `0.6.3` 审核（`check_report.status=passed`、当前 `pending` 待官方审核），公开页审核期仍为已发布的 `0.6.1`。完整记录见 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) v0.6.3 执行记录与 [TESTING.md](TESTING.md) §2.42。
- v0.6.2（双板固件构建 645，Studio 保持 `0.5.10 / build 18`）2.16 电源与诊断小组件与全量诊断导出固件专用更新：2.16 生产小组件变为四卡「吃药打卡 → 节拍器 → 电源 → 汉诺塔」，新增电源页（三态供电解释与计时、异常复盘、健康四档、5／10／20 分钟熄屏电压变化率体检）与电源页／设置双入口全量诊断导出到 TF 卡（默认药名脱敏、`manifest.json` 完整性语义、录音抢占无清单让路）；2.06 同步版本号重建、不含 W2 代码与入口。Release [`v0.6.2`](https://github.com/scottli139/beecord/releases/tag/v0.6.2)（tag 目标提交 `ca6d354`）仅含 7 项固件资产且已公开为 Latest；`firmware-build` run `51772522873` 与 `firmware-host-test` run `51772522797` 均 `completed success`，`mac-test` 按既定批准跳过（run `51772522782` `cancelled`，不记为通过），`studio-release` run `51789655041` 已取消（`steps=[]`）。7 项资产经本机 `ms-hub upload` 传至 ModelScope `v0.6.2/`（提交 7 文件、0 删除），切 Latest／切渠道前两侧匿名下载逐字节一致并通过 `SHA256SUMS.txt`、清单结构与 CryptoKit 独立验签；清单 `560035be…0705`／`.sig` `ef8e4123…d86d`；生产 `channels/stable.json*` 已切至 0.6.2 且 4 个公开 URL 同字节，Appcast 保持 `0.5.10`（`6b5b1de7…e589`）不变。切渠道前双板本地候选 OTA 与双板线上 OTA（2.16 `537.632s` 至 `0.6.2/645` `ota_1`、2.06 `341.66s` 至 `0.6.2/645` `ota_0`）均通过且数据／设置／用药计划保留，双板冒烟抓屏与短录 CRC 全过，两板现均运行正式 `0.6.2/645`、蓝牙关闭。微雪项目页：已按维护者授权提交 `0.6.2` 审核并通过平台自动检查，当前 `pending`「已提交审核，待官方审核」（后台 `pending=1`／`draft=0`），审核期公开页仍为已发布的 `0.6.1`。完整记录见 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) v0.6.2 执行记录与 [TESTING.md](TESTING.md) §2.41。
- v0.6.1（双板固件构建 644，Studio 保持 `0.5.10 / build 18`）2.16 机械风节拍器与并发稳定性固件专用更新：仅 2.16 新增机械风节拍器（39 档刻度配重滑块 40～208 BPM、五档铃拉杆含无铃、三档音量、发条圆钮启停、连续 PCM 预合成与 DMA 相位锚定、5B 独立发声、录音硬互斥、保亮与熄屏硬阻断、参数合并持久化，生产小组件三卡「吃药打卡 → 节拍器 → 汉诺塔」），修复 `beep_play_get_diag` 锁车队与 2.16 LVGL worker 零 tick 自旋；2.06 同步版本号重建、零节拍器符号。Release `v0.6.1`（tag 目标提交 `85a762a`，功能提交 `9d79008`）仅含 7 项固件资产且已公开为 Latest；`firmware-build` run `51623718404` 与 `firmware-host-test` run `51623718532` 均 `completed success`，`mac-test` 按用户既定批准跳过（run `51623718401` `cancelled`，不记为通过），`studio-release` run `51625346331` 已取消（`steps=[]`）。7 项资产经本机 `ms-hub upload` 传至 ModelScope `v0.6.1/`（`Committed 7, Failed 0`），切 Latest／切渠道前两侧匿名下载逐字节一致并通过 `SHA256SUMS.txt`、清单结构与 CryptoKit 独立验签；清单 `e0242821…0cbd22`／`.sig` `b7c3d373…a519`；生产 `channels/stable.json*` 已切至 0.6.1 且 4 个公开 URL 同字节，Appcast 保持 `0.5.10`（`6b5b1de7…e589`）不变。切渠道前双板本地候选 OTA（2.06 314.707s、2.16 490.681s）与双板线上 OTA（2.16 482.008s 至 `0.6.1/644` `ota_0`、2.06 312.120s 至 `0.6.1/644` `ota_1`）均通过且数据／设置／用药计划保留。微雪项目页已撤回 `0.5.12` 待审并更新为 `0.6.1` 与新封面重新提交审核（当前待官方审核，公开页仍为 `0.5.11`）。完整记录见 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) v0.6.1 执行记录与 [TESTING.md](TESTING.md) §2.37。
- v0.5.12（双板固件构建 643，Studio 保持 `0.5.10 / build 18`）2.16 自动显示方向与设置开关固件专用更新：2.16 按 QMI8658 重力在 0°／180° 间自动保持人眼正立（插线 USB 朝上或朝下均可正看、平放保持、唤醒首帧同步），设置页「自动旋转」开关默认开并以 NVS `bee_cfg/autorot` 持久化（关闭固定默认正立方向）；2.06 仅同步版本号重建、无该功能与开关。Release 仅含 7 项固件资产且已公开为 Latest（tag 提交 `d9cc7d3`）；`firmware-build` run `51526265379` 与 `firmware-host-test` run `51525488754`（前置同代码提交 `aae60b0`）通过，`mac-test` 按用户批准跳过（run `51526265299` `cancelled`，不记为通过）。7 项资产经本机 `ms-hub upload` 传至 ModelScope `v0.5.12/`，两侧匿名下载逐字节一致、清单 `b908d391…f4ec9`／`.sig` `b5f81a11…5a84` 独立验签通过；生产 `channels/stable.json*` 已切至 0.5.12 且 4 个公开 URL 同字节，Appcast 保持 `0.5.10`（`6b5b1de7…e589`）不变。2.16 已完成本地候选 BLE OTA 与真实生产线上 BLE OTA（485.914s 至 `0.5.12/643` `ota_1`）；2.06 本轮未做 OTA。微雪项目页未改动（`0.5.11` 仍在审核中，公开页仍为 `0.5.9`）。完整记录见 [`APP_UPDATE_RELEASE.md`](APP_UPDATE_RELEASE.md) v0.5.12 执行记录。
- v0.5.9（双板固件构建 640，Studio 保持 0.5.4 / build 17）稳定性与熄屏省电更新：录音停止幂等与提示音独立任务、音频句柄单例与播音泄漏修复、2.16 音频初始化容错与桌面点击命中修复、电源轨／共享 I²C／NVS 落盘加固；2.16 默认熄屏 LVGL 暂停与空闲 3s 关麦，双板按键空闲事件化唤醒；P2 轻睡因 USB Serial/JTAG 门禁关闭，正式版不编译 `PM_ENABLE`。
  最终 `firmware-build` run `51225914669`、`firmware-host-test` run `51225914655` 均通过；mac-test run `51225914595` 按固件专用发布方案跳过并取消（`apps/` 未改动）。Release 7 项资产已发布为 Latest（`2026-12-23T02:24:28Z`）；受保护镜像 run `51227128629` 直传 ModelScope `v0.5.9/`，在 Latest 公开前先完成 `/dl/` 与 ModelScope 7 项资产完整下载、`SHA256SUMS.txt` 与逐字节复核；生产 stable 切换为 `19c31a39…561c` / `03a733cc…4f27`，Appcast 保持 0.5.4（SHA `7b400bfa…d8f3`）。
  双板真实线上 OTA 均通过：2.16 官方 0.5.8/618→0.5.9 耗时 464.383s，最终 `ota_0 / 0.5.9 / 640 / idle`，`storageTotal`、SD 70 项与用药计划 v17（`storeEpoch=1, maxSeq=10`）保留；2.06 官方 0.5.8/618→0.5.9 耗时 330.695s，最终 `ota_1 / 0.5.9 / 640 / idle`，设置与 SD 0 文件保留。切渠道前双板另已通过本地候选生产签名 BLE OTA（2.06 用 399.281s、2.16 用 580.536s）。微雪项目页已更新 0.5.9 正文与双板合并镜像默认映射并**已提交审核，待官方审核**（公开页继续展示已发布的 0.5.8），证据见 `../docs/beecord/waveshare-upload-10/`。

- v0.5.8（双板固件构建 618，Studio 保持 0.5.4 / build 17）热修复发布：修复 2.16 录音列表在清空／存储不可用／格式化分支后返回桌面或切页时访问已释放 LVGL 行对象的崩溃（清理列表时重置 `s_rows[]` 并加空指针保护）；保留 0.5.7 的 LVGL PSRAM 堆与主页日期调整；2.06 同步版本号重建。
  最终 `firmware-build` run `50633204126`、`firmware-host-test` run `50633204106` 均通过；mac-test run `50633204057` 按用户决定跳过并取消（本轮仅固件变更，Studio 未改动）。Release 7 项资产已发布为 Latest（`2026-12-20T13:52:45Z`）；受保护镜像 run `50633794305` 直传 ModelScope `v0.5.8/`，`/dl/` 与 ModelScope 的 7 项资产完整下载与摘要复核通过；生产 stable 切换为 `cb4000cd…8cfc` / `281d0f4d…c344`，Appcast 保持 0.5.4。
  双板真实线上 OTA 均通过：2.16 修复验证构建（factory 0.5.7/617）→0.5.8 耗时 462.552s，最终 `ota_0 / 0.5.8 / 618 / idle`，`storageTotal`、1 条录音、用药计划 v17／4 条事件保留；2.06 官方 0.5.7→0.5.8 耗时 300.891s，最终 `ota_0 / 0.5.8 / 618 / idle`，5 条录音／10 个文件保留。微雪项目页已撤回审核中的 0.5.7 修改并更新提交 0.5.8 审核（待官方审核），证据见 `../docs/beecord/waveshare-upload-09/`。

- v0.5.7（双板固件构建 617，Studio 保持 0.5.4 / build 17）热修复发布：2.16 将 LVGL 对象、文本和样式堆迁至 PSRAM，修复 0.5.6 开启蓝牙／同步时内部 RAM 耗尽崩溃；主页暖瓷／石墨日期字号调至 16px、时间／日期间距调至 16px；2.06 同步版本号重建。
  最终 mac-test run `50626644492`、双板固件构建 run `50626644495`、固件宿主 run `50626644536` 均通过；受保护镜像 run `50629326695` 使用 `firmware_only=true` 直传 ModelScope `v0.5.7/`。自有 `/dl/` 与 ModelScope 的 7 项资产完成完整下载、`SHA256SUMS.txt` 和逐字节复核；生产 stable 切换为本次清单（`819b9731…805d` / `4514e01e…26b`），Appcast 保持 0.5.4。
  双板真实线上 OTA 均通过：2.06 官方 0.5.6→0.5.7 耗时 299.013s，最终 `ota_1 / 617 / idle`，5 条录音／10 个文件保留；2.16 修复验证构建（factory 0.5.6/616）→0.5.7 耗时 462.136s，最终 `ota_0 / 617 / idle`，录音与用药计划 v17／4 条事件保留。微雪项目页撤回 0.5.6 审核修改后已更新并提交 0.5.7 审核，待官方审核；证据见 `../docs/beecord/waveshare-upload-08/`。

- v0.5.6（双板固件构建 616，Studio 保持 0.5.4 / build 17）已发布：2.16 新增暖瓷／石墨双主题、设置首行“外观”页与 NVS 持久化，修复主题切换路径的栈溢出与 NVS 写入问题，2.06 同步重建；Release 仅含 7 项固件资产。
  最终 mac-test run `50619358556`、双板固件构建 run `50619358578`、固件宿主测试 run `50619358561` 均通过；受保护镜像 run `50622014886` 使用 `firmware_only=true` 完成下载、元数据与摘要校验后直传 ModelScope `v0.5.6/`。自有 `/dl/` 与 ModelScope 的 7 项资产均完成完整下载、`SHA256SUMS.txt` 和逐字节复核；生产 stable 已切换为本次清单（`9180c3e9…a374` / `e5c3fe73…5c64`），Appcast 保持 0.5.4。
  双板 0.5.5→0.5.6 真实 OTA 均通过：2.06 耗时 302.589s，保留 5 条录音／10 个文件；2.16 恢复正式 0.5.5 factory 后在线续传应用，双次 RSA 验签与首启健康确认通过，最终均为 `0.5.6 / 616 / ota_0 / idle`。微雪页面更新双板合并镜像、正文与图片后已**提交审核，待官方审核**，证据见 `../docs/beecord/waveshare-upload-07/`。

- v0.5.5（双板固件构建 615，Studio 保持 0.5.4 / build 17）已发布：新增持久化启动／电源历史、诊断导出与 Flash core dump；
  Release 仅含 7 项固件资产，不含新的 Studio 安装包。最终 mac-test run `50588867734`、双板构建 run `50588867807` 均通过，
  镜像 run `50591144954` 使用新增 `firmware_only=true` 流程完成下载、元数据与摘要校验后直传 ModelScope `v0.5.5/`。
  自有 `/dl/` 与 ModelScope 的 7 项资产均完成完整下载、`SHA256SUMS.txt` 和逐字节复核；生产 stable 已切换为本次清单，
  Appcast 保持 0.5.4。2.16 与 2.06 的本地签名 BLE OTA 分别用 359.392s、302.680s 完成且零失败；2.16 生产 Studio 线上
  OTA 复验用 362.348s 完成并确认 `0.5.5 / 615 / ota_1 / idle`，用药计划与事件保留。

- v0.5.4（App 构建 17，固件保持 0.5.2 / build 614）已发布：Studio 统一 UI 设计系统令牌与共享组件，关于页与系统关于弹窗显示官网地址；Release 的 10 项资产中固件 BIN、`firmware-manifest.json` / `.sig` 与 v0.5.2 同字节。
  镜像工作流 run `50514336997` 在 GitHub runner 完成全量下载、元数据与摘要校验后直传 ModelScope `v0.5.4/`；本机从 `/dl/` 完整下载 10 项并通过 `SHA256SUMS.txt`。生产 appcast 已切换（SHA-256 `7b400bfa…d8f3`），`channels/stable.json*` 保持 0.5.2 原始字节；生产 Studio 已完成 0.5.3 → 0.5.4 Sparkle 升级。
- v0.5.3（App 构建 16，固件保持 0.5.2 / build 614）已发布：Studio 修复设备用药事件序号回退时游标不重拉；Release 的 10 项资产中固件 BIN、`firmware-manifest.json` / `.sig` 与 v0.5.2 同字节。
  镜像工作流 run `50349621999` 在 GitHub runner 完成全量下载与摘要校验后直传 ModelScope `v0.5.3/`；本机从 `/dl/` 完整下载 10 项并通过 `SHA256SUMS.txt`。生产 appcast 已切换，`channels/stable.json*` 保持 v0.5.2 原始字节，双板仍为 0.5.2 / build 614；生产 Studio 已完成 0.5.2 → 0.5.3 Sparkle 升级。
- v0.5.2（App 构建 15、双板固件 0.5.2 / build 614）已发布：Studio 新增录音库多选与本地批量删除，2.16 修复用药提醒熄屏后按钮无响应，2.06 同步重建且不含用药业务代码；Release 共 10 项资产（含双板 0.5.2 OTA 应用与 USB 合并镜像、签名清单）。
  镜像工作流 run `50336659040` 在 GitHub runner 完成全量下载、元数据与摘要校验后直传 ModelScope `v0.5.2/`；本机按用户决定跳过缓慢的 GitHub 直链下载，从 `/dl/` 完整下载全部 10 项并通过 `SHA256SUMS.txt`。生产 `channels/appcast.xml` 与 `channels/stable.json*` 已切换为本次字节并复核；双板真实 BLE OTA（`ota_0 / build 614 / idle`）与生产 Studio 0.5.1 → 0.5.2 Sparkle 升级均完成。
- v0.5.1（App 构建 14、双板固件构建 613）包含 DMG、appcast、Markdown、双板 OTA BIN、双板 merged BIN、清单、签名与 `SHA256SUMS.txt`，共 10 项资产。
  镜像工作流 run `50104316921` 在 GitHub runner 完成全量下载和逐项摘要校验后直传 ModelScope；本机通过 `/dl/` 与 ModelScope 完整下载全部 10 项并逐字节核对一致。
  生产 `channels/appcast.xml` 和 `channels/stable.json` 已更新且原始字节一致；GitHub 最新 Release 包含同一份清单及签名。
  双板真实 OTA 与首启健康通过。匿名 GitHub 下载在本机持续超时，不记为通过；生产 App 的 Sparkle 界面升级仍待可操作桌面复核。
- v0.5.0（App 构建 13、双板固件构建 612）包含 DMG、appcast、Markdown、双板 OTA BIN、双板 merged BIN、清单、签名与 `SHA256SUMS.txt`，共 10 项资产。
  镜像工作流 run `50070730020` 在 GitHub runner 完成全量下载和逐项摘要校验后直传 ModelScope；本机通过自有 `/dl/` 完整下载全部 10 项并核对一致。
  生产 `channels/appcast.xml` 和 `channels/stable.json` 已更新；GitHub 最新 Release 的清单及签名与固定版本一致。
  生产 0.4.7 已实际升级为 0.5.0，167 个库文件、4 项设置和两个 Keychain 条目完整保留。
- v0.4.0（App 构建 5、固件构建 610）与 v0.4.1（App 构建 6、固件构建 611）均包含 DMG、双板 OTA 应用 BIN、双板 USB 合并 BIN、清单、签名和 `SHA256SUMS.txt`，共 8 项资产。
- ModelScope 的 `v0.4.0/`、`v0.4.1/` 均已匿名完整下载全部 8 项并重新执行 `shasum -a 256 -c`，结果全部通过。
- `channels/stable.json` 与 v0.4.1 清单原始字节一致，`.sig` 通过 App 内生产公钥的 Ed25519 验证。清单只引用固定版本的签名应用 BIN，不引用 USB 合并镜像。
- 2.06 与 2.16 均已完成从 v0.4.0 factory 到 v0.4.1 `ota_0` 的真实升级及首启健康确认；2.06 另通过正式 Studio 0.4.2 的成功界面、12 条既有录音元数据不变和样本三方 CRC 复核。
- v0.4.2（App 构建 7）是首启重连修正版，固件保持 0.4.1 / build 611，清单继续指向固定 v0.4.1 固件。
  完整 mac-test 与 App 签名、公证已通过；8 项资产已发布并完成 ModelScope 匿名下载校验，不将 App 修正版误认为新固件。
- v0.4.3（App 构建 8）新增转写 Markdown 导出，固件继续保持 0.4.1 / build 611。GitHub 与 ModelScope
  各 8 项资产均已匿名完整下载并通过 SHA-256 校验；清单和签名与 v0.4.1 原始字节一致，
  `releases/latest/download/firmware-manifest.json` 已复核可用，stable 渠道无需更新。
- v0.4.4（App 构建 9）修复固件检查与更新期间的 BLE 空闲断连，固件继续保持 0.4.1 / build 611。
  GitHub 与 ModelScope 各 8 项资产均已匿名完整下载并通过 SHA-256 校验；最新清单和签名与 v0.4.1
  原始字节一致，生产公钥验签通过，stable 渠道保持同一清单。
- v0.4.5（App 构建 10）并发加载 GitHub 与 ModelScope 清单，采用首份通过验签的结果并取消较慢请求。
  ModelScope 8 项资产已匿名完整下载并通过 SHA-256 校验，stable 清单和签名与 v0.4.1 原始字节一致。
  GitHub 正式 Release 的 8 项资产及摘要、公开 `SHA256SUMS.txt` 和 `releases/latest` 清单已核对；
  本机到 GitHub 资产 CDN 的连接持续被重置，8 项匿名完整下载复核尚未完成，不记为该项通过。
- v0.4.6（App 构建 11）是首个 Sparkle 生产版本。正式 Release 的 10 项资产已完成 GitHub 与 ModelScope
  匿名下载和 SHA-256 校验，并已实际通过生产 appcast 升级到 v0.4.7。固件保持 0.4.1 / build 611，
  `channels/stable.json` 及签名原始字节不变。
- v0.4.7（App 构建 12）完成公开生产 N→N+1 验收。正式 Release 的 10 项资产已完成 GitHub 与 ModelScope
  匿名下载和 SHA-256 校验，生产 `channels/appcast.xml` 指向本版且独立验签通过。真实 0.4.6 安装已升级为
  0.4.7，三条录音与 10 个文件保持完整；固件仍为 0.4.1 / build 611，stable 渠道和签名不变。

## 历史已验收镜像（v0.3.0）

| 文件 | 字节数 | 用途 |
|---|---:|---|
| `v0.3.0/Beecord-Studio-0.3.0-macos-arm64.dmg` | 26,585,936 | Apple silicon，macOS 15+；Developer ID 签名与公证版本 |
| `v0.3.0/beecord-0.5.4-m5-esp32-s3-touch-amoled-2.06.bin` | 1,663,472 | 2.06 应用程序镜像，当前需 USB 烧录 |
| `v0.3.0/beecord-0.5.4-m5-esp32-s3-touch-amoled-2.16.bin` | 1,804,656 | 2.16 应用程序镜像，当前需 USB 烧录 |
| `v0.3.0/SHA256SUMS.txt` | 331 | 上述三项的 SHA-256 |

两块板的 BIN 不能混用。上述 v0.3.0 固件是不具备当前 A/B OTA 能力的旧版应用镜像，不应与
USB 整片合并镜像混用；当前分区、签名、清单与 Studio 辅助升级规范见
[固件 OTA 计划](FIRMWARE_OTA_PLAN.md)。

2026-12-13 验收：从 GitHub 下载原始 Release，计算三个二进制文件的 SHA-256 均与 `SHA256SUMS.txt`
一致；上传 ModelScope 后，再通过不携带凭据的公开 HTTPS 地址完整下载全部四个文件，重新执行
`shasum -a 256 -c`，三个二进制文件均为 `OK`。DMG 下载曾中断，使用 HTTP Range 断点续传后完成相同校验。

## 手动下载

以下示例不需要 ModelScope SDK 或访问令牌：

```bash
curl -fLO 'https://www.modelscope.cn/models/zhongmou/beecord-releases/resolve/master/v0.3.0/SHA256SUMS.txt'
curl -fLO 'https://www.modelscope.cn/models/zhongmou/beecord-releases/resolve/master/v0.3.0/Beecord-Studio-0.3.0-macos-arm64.dmg'
shasum -a 256 -c SHA256SUMS.txt
```

如果没有对应的全部二进制文件，校验命令会报告缺失；不能只下载 DMG 后把“缺少其他文件”当成通过。

官方 SDK 也支持按单文件和 revision 下载：

```bash
uvx --from modelscope-hub ms-hub download \
  zhongmou/beecord-releases v0.3.0/SHA256SUMS.txt
```

## 新版本的镜像发布流程

1. 先完成源码、双板固件、App 和 Release 的正常验收；不能只把 CI 构建产物直接当作已验收发布。
2. 在 GitHub 发布包含 DMG、两块板的独立 BIN 和 `SHA256SUMS.txt` 的同一 Release。
3. 在开源仓 `build/` 下的独立临时目录下载该 Release，按校验文件验证所有二进制文件。
4. 使用官方 CLI 登录后上传到相同版本目录。令牌只走登录状态或环境变量，不写入脚本、仓库和文档。

```bash
TAG=v0.4.0  # 示例；替换为实际已发布标签
STAGE=build/modelscope-mirror
mkdir -p "$STAGE/$TAG"
gh release download "$TAG" --dir "$STAGE/$TAG"
(cd "$STAGE/$TAG" && shasum -a 256 -c SHA256SUMS.txt)

uvx --from modelscope-hub ms-hub upload \
  zhongmou/beecord-releases "$STAGE/$TAG" "$TAG" \
  --commit-message "Mirror $TAG release assets"
```

`gh release download` 若中断，应重新执行标准下载或按原地址断点续传；发布前仍须核对准确字节数
和 SHA-256，不能把部分文件上传。上传不使用 `--sync`，避免以本地不完整目录删除远端历史文件。

5. 用公开 URL 重新下载到另一个临时目录，重复 SHA-256 校验，并检查仓库页面中的文件映射。
6. OTA 版本须同时上传签名应用程序包、清单和签名；清单由 Studio 校验后才允许进入升级流程。
   旧版应用镜像不会因为出现在 ModelScope 就自动获得 OTA 能力。

## Studio App 自动更新发布

正式发布操作清单见 [APP_UPDATE_RELEASE.md](APP_UPDATE_RELEASE.md)。

Studio 的 App 更新使用独立 EdDSA 密钥，不复用固件清单私钥或固件 RSA 私钥。正式发布由
`studio-app-update-production` Environment 人工审批，Sparkle 私钥只从该环境的 Secret 经标准输入传给官方工具。
`app-update-release-check.yml` 可检查 Secret 与 App 公钥是否匹配并执行独立验签，还可验证 Developer ID 分层签名、
App 与 DMG 公证和 staple；只保留临时 CI artifact，不创建 Release 或修改更新渠道。
在 main 合入该工作流后运行 `gh workflow run app-update-release-check.yml`，并在 Actions 中分别批准两个 job 的
`studio-app-update-production` 部署。签名与公证 DMG artifact 只保留 1 天，不能作为正式发布或 staging 实收包。

每个正式 tag 必须先提交 `docs/releases/vX.Y.Z.md`。`studio-release.yml` 校验市场版本和递增 build，
使用 `tools/sign_studio_app.sh` 逐层签名 ASR 运行时、Sparkle Installer／Downloader／Autoupdate／Updater／framework
和主 App，再完成 App 与 DMG 的公证、staple 和 Gatekeeper 检查。脚本会展开并核对 `-spks`／`-spki` 的真实
bundle id；Downloader 只签名，不启用。

最终 DMG 字节固定后，`tools/prepare_appcast.py` 调用 Sparkle 2.11.0 官方 `generate_appcast` 与
`sign_update`，生成当前单版本 stable appcast、内嵌同 basename 的 Markdown 发布说明，并校验版本、bundle id、
固定下载地址、系统／架构要求、长度、feed／DMG 的 EdDSA 签名及 DMG 的 Apple Developer ID 身份。发布工具下载固定版本的 Sparkle 分发包并核对
SHA-256=`34940e60a4f8a0b1c3bcbb8a6ecc15a0708b55d0b667e9a3bfc732df354bb89e`。

发布顺序：

1. 上传固定版本目录中的 DMG 和 Markdown，再上传同版本 appcast；GitHub 先保持 draft。
2. 合并双板固件资产并运行 `validate_firmware_manifest.py`，重新生成覆盖其余全部资产的 `SHA256SUMS.txt`，包括 appcast 与 Markdown。
3. 仅在 App 与固件版本都变化时才更新签名固件清单及 stable channel；仅 Studio 更新时沿用上一固件版本的 BIN、清单、签名和 stable 原始字节。
4. 验收后公开正式 Release，最后将同一 appcast 写入 ModelScope `channels/appcast.xml`。
5. 匿名完整下载 GitHub、ModelScope 与自有入口三侧资产，复核 302、摘要、appcast／清单同字节及签名。
   停止推送时恢复上一份已验签 appcast，保留各固定版本 DMG，保证已读取 feed 的用户仍能下载。

生产私钥的加密备份位于本机 Git 忽略目录 `build/ota-release-keys/sparkle-ed25519.key.enc`，
口令单独保存在 macOS 钥匙串，已完成恢复、公钥比对与独立验签。加密文件和口令由用户分别保管到离线介质；
私钥、备份口令及恢复明文均不得进入发布资产、镜像或日志。

### staging 验收记录（2026-12-15）

- 测试 Release：<https://github.com/scottli139/beecord/releases/tag/app-update-staging>，明确标记 prerelease。
  两份 arm64 构建分别为 9000／9001，使用独立 staging 密钥和开发签名，仅验证发布链，不作为正式安装包。
- GitHub 与 ModelScope `staging/releases/` 各发布 8 项资产：两份 DMG、两份 Markdown、当前／回滚／可变
  appcast 和 `SHA256SUMS.txt`。ModelScope 的 8 项已通过匿名完整下载、逐项 SHA-256 和同字节核对；
  当前 channel 与 9001 feed 一致，feed 和对应 DMG 验签通过。
- 停止推送已把 `staging/channels/appcast.xml` 回退到 9000 的已验签 feed；回滚 feed 和 9000 DMG 再次验签通过，
  两个固定版本文件均保留。GitHub 的 `appcast-rollback.xml` 保存同一份回滚 feed。
- 两份匿名下载的 DMG 均已通过独立 staging 公钥验签。使用 staging App bundle、测试公钥和官方
  `SPUUpdater.checkForUpdateInformation()` 的真实 feed 检查成功：当前 build 9001 高于回滚 9000，
  按 `SUNoUpdateError=1001` 正常报告无更新，没有下载或安装 DMG。
- 正式 `channels/appcast.xml` 仍为 404，固件 `channels/stable.json` 与既有正式清单逐字节一致，
  GitHub 最新正式 Release 仍为 v0.4.5。staging 不进入生产更新渠道。
- GitHub 直连 CDN 的匿名下载多次超时后，改用官方 releases/assets API 和 HTTP Range 续传；8 项资产均已匿名完整下载，
  7 项内容通过 `SHA256SUMS.txt`，校验文件自身的摘要另经元数据比对。三份 appcast 与 ModelScope 同字节。
  两侧匿名下载、摘要、签名和镜像一致性验收均已通过。
- 最终 CI：mac-test run `49440302182` 全绿，发布检查 run `49440338454` 的密钥检查与 App／DMG 公证通过，
  双板构建 run `49440302348` 全部通过。公证 DMG 与本机 SHA-256、staple、Gatekeeper 和嵌套签名复核一致；
  详细结果见 [TESTING.md](TESTING.md)。

### PR4 staging 实施与实收（2026-12-15）

PR4 使用 `app-update-staging.yml` 和受保护的 `studio-app-update-staging` Environment。N 为
`0.4.6/build 11`（密钥 A，最终 CI run `49478653325`），N+1 为 `0.4.7/build 12`（密钥 A，run `49478668723`）；
轮换演练使用 `0.4.8/build 13`（密钥 B，run `49478687426`）及 staging 专用 60 秒宽限期。
App 使用独立 bundle id、容器和偏好，feed 位于 `staging/pr4/channels/appcast.xml`，DMG 位于
`staging/pr4/<version>/` 固定目录。生产渠道、生产私钥和既有正式 Release 不用于这些测试。

- 三版 CI 均完成 App 的 Developer ID 签名、Apple 公证和 staple，DMG 本体也完成 Developer ID 签名。
  App 与 DMG 的公证结果均为 `Accepted`，staple 与 appcast 校验通过。
  三个固定版本目录的 DMG、Markdown、appcast 和 `SHA256SUMS.txt` 均已匿名完整下载并逐项通过摘要校验，
  实际完成 N→N+1 的版本说明、下载、验签、安装和重启。
- 首轮 A→B 轮换暴露了 DMG 本体没有 Apple 代码签名的问题，Developer ID 回退验证失败。
  本机补签 Developer ID 并重新签署密钥 B 的 appcast 后，匿名下载的 `SHA256SUMS.txt` 全部通过，
  `codesign --verify` 通过，实际完成 `0.4.7 → 0.4.8` 并确认新版公钥为 B。
- `app-update-staging.yml`、`app-update-release-check.yml`、`studio-release.yml` 已加入 DMG 的
  Developer ID 签名与验证，且必须在公证前完成。`validate_appcast.py` 同步检查预期的 Apple 签名身份，
  原未签名包拒绝、补签包通过，appcast 工具测试 14 项通过。本机补签的 0.4.8 只用于 staging 恢复链验证；
  最终资产须由修正后的 CI 重建，当前不作为正式分发包。
- staging channel 当前指向上述密钥 B 的 0.4.8；异常 feed 和更新包分别放在 `staging/pr4/failures/`，
  不替换正常版本目录。网络失败、损坏 feed、错误更新包签名、错误 feed bundle id 和目录权限的
  恢复结果，以及额外 DMG 内 bundle id 不一致的边界，详见 [APP_UPDATE_PLAN.md §12](APP_UPDATE_PLAN.md#12-pr4-实收与修复记录2026-12-15)。
  测试规模、自动化结果与本机环境限制见 [TESTING.md](TESTING.md)。

## 签名固件清单

`tools/sign_firmware_manifest.swift` 读取实际 BIN，计算大小与 SHA-256，复制版本化镜像，并用独立
Ed25519 私钥签名清单原始字节。私钥参数只接受本机受保护路径；工具不会读取 ModelScope 令牌，
也不会把私钥写入输出目录。以下命令中的版本和构建号只是占位，必须与固件头及 App 最低版本一致：

```bash
TAG=vX.Y.Z
BUILD=<递增构建号>
OUT="build/release-$TAG"
BEECORD_RELEASE_NOTES='在此填写已经验收的发布说明' swift tools/sign_firmware_manifest.swift \
  /受保护路径/manifest-ed25519.raw "$OUT" "${TAG#v}" "$BUILD" 5 \
  "https://beecord.beeuc.com/dl/s/studio/ms/$TAG" \
  "https://www.modelscope.cn/models/zhongmou/beecord-releases/resolve/master/$TAG" \
  "https://github.com/scottli139/beecord/releases/download/$TAG" \
  esp32_s3_touch_amoled_2_06="$OUT/beecord-${TAG#v}-esp32-s3-touch-amoled-2.06.bin" \
  esp32_s3_touch_amoled_2_16="$OUT/beecord-${TAG#v}-esp32-s3-touch-amoled-2.16.bin"
python3 tools/validate_firmware_manifest.py "$OUT/firmware-manifest.json" \
  --version "${TAG#v}" --build "$BUILD" --assets-dir "$OUT"
```

- 双板共用一份 `firmware-manifest.json`，Studio 按 `boardId` 和 `partitionSchema` 选择对应 BIN。
- 每个镜像的 `urls` 必须依次为自有 `/dl/s/studio/ms/`、ModelScope 固定版本目录、GitHub 固定版本资产；
  下载器串行尝试，只有前一地址失败或摘要不符才回退。`validate_firmware_manifest.py` 锁定顺序、文件名与摘要。
- GitHub 最新正式 Release 附加 `firmware-manifest.json` 与 `.sig`；ModelScope 的
  `channels/stable.json` 与 `.sig` 必须是同一份字节，不能重新序列化或重新签名出不同副本。
- 清单只指向不可变的版本目录，不指向 `latest.bin`。`manifest-public-key.txt` 只用于核对公钥，
  生产私钥不得随 Release、镜像或微雪项目上传。
- 单板开发清单还会生成 `firmware.bin`，供显式 L4 测试使用；它不是双板通用镜像，也不能据此
  对外宣称一个 BIN 同时适配两种硬件。

## OTA 应用包与 USB 合并镜像

OTA 清单中的 BIN 是签名的**应用程序镜像**，包含应用描述和签名块，用于写入非活动 OTA 槽。
微雪或 USB 整片烧录使用独立的 `*-merged.bin`，由 bootloader、分区表、签名应用和初始 `otadata`
组成；两种文件不能改名混用，OTA 清单不得指向合并镜像。

合并镜像必须使用该版本对应的签名应用、bootloader、分区表和初始数据逐段组包，并检查
`merged[0x10000..]` 与签名应用逐字节一致。**不能在新版本构建目录里只改输出文件名来生成旧版合并包。**
整片烧录会清除 Flash 中的 NVS 设置，发布说明必须明确；TF 卡录音不在合并镜像内。实机验收合并包时，
可先备份并在烧录后恢复 NVS，不能把恢复分区误记为 TF 卡备份。

已加入受保护的 `modelscope-mirror.yml` 手动工作流，后续发布默认使用此流程：在 GitHub runner 中下载指定 Release 的全部资产，
逐项核对 Release 元数据中的大小／SHA-256、`SHA256SUMS.txt` 和双板清单，再使用受保护的 ModelScope
凭据上传到固定版本目录，不使用 `--sync`，也不改写生产 channel。这样可将大文件下载转移到 GitHub 的网络，
本机再通过 `beecord.beeuc.com/dl/` 做匿名完整下载和验签。
仅 Studio 更新时 App 版本与固件版本不同：工作流从 `firmware-manifest.json` 读取固件版本与 build 校验资产，
固件 BIN 文件名与清单 URL 继续使用固件版本（例如 `beecord-0.5.1-...`），上传目录使用 App Release tag（例如 `v0.5.2/`）。工作流输入为已存在的 Release 标签：

```bash
gh workflow run modelscope-mirror.yml -f tag=v0.5.0
# 仅固件发布时使用 7 项资产，不要求 Studio DMG / Appcast：
gh workflow run modelscope-mirror.yml -f tag=v0.5.9 -f firmware_only=true
```

默认仍校验 10 项 App＋固件资产；`firmware_only=true` 只校验双板 OTA／USB 镜像、清单／签名与 `SHA256SUMS.txt`。
工作流需在 `studio-app-update-production` 环境审批，使用其中的 `MODELSCOPE_TOKEN`；令牌通过标准输入交给官方 CLI，
不写入命令参数或发布资产。本地下载中断时仍可使用上述标准 `gh release download` 或 Range 恢复；是否启用
自动镜像以工作流实际运行和匿名下载复核结果为准。
