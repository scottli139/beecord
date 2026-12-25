# Beecord Studio 正式发布流程

> 状态：**双板设备固件 v0.6.3 / build 646 已发布（2026-12-25，固件专用更新）**；Beecord Studio 保持 v0.5.10 / build 18，Appcast 不变。
> 下载入口统一为 `beecord.beeuc.com/dl/`，后续固定版本镜像默认通过受保护的 `modelscope-mirror.yml` 工作流发布。
> 本文是生产发布操作清单；staging 版本、密钥和 feed 仅用于验证，不进入正式发布。

v0.6.3 固件执行记录（固件专用更新，Studio 不动）：
- 版本与源码：设备固件统一为 `0.6.3 / build 646`（`fw_version.h` 单点版本源），本地提交 `8707643`（死锁根治）、`8bbedbb`（健康方案 1 分级修订）、`9d3895e`（版本 bump 0.6.3/646），附注 tag `v0.6.3`（tag 对象 `9df00aab5a200b3c89fe964051b12bd7159e2b10`）指向发版 HEAD `9d3895e6b2420eaa2aeb3b6a9b478ee8e0995609`（基于远端 `main` `0eabac0`，发版前核对远端无新提交或已线性整合）。本版修复 W1 用药快照 seqlock 读方在奇数序号无界自旋导致的界面死锁（实机 `23:01` 命中，`lvgl` prio 3 自旋饿死同核 prio 2 的 `med` 写者与 prio 2 REPL 及 `IDLE0`；改为单 PSRAM 缓冲＋写方优先级继承 mutex 满等待＋读方非阻塞 trylock，静态 `.bss` 与 PSRAM 零增量），并将 I²C 重同步失败后的健康分级改为采样恢复成功（`consec_sample_errs==0`）即自动归 `已自愈`（不再单次开机锁存 `需检查`）。2.06 仅同步版本号重建、不含桌面电源/死锁相关差异代码（2.06 ELF 七项隔离符号 `nm` 全 0、`.bin` 尺寸同前）。Studio 保持 `0.5.10 / build 18`，Appcast 与 BuzzLink 协议／帧格式不变。发布说明 `docs/releases/v0.6.3.md` 与 `CHANGELOG.md` 已新增。
- 本地门禁：宿主 `test_host` 在 `clang`、`gcc-16`、恢复 `clang` 下均 `clean test` 退出码 0（**48 套件、325,938 checks、0 failed**，`fontcheck` 614 字不变），并补加 `_POSIX_C_SOURCE` 守卫防 Linux 严格 `-std=c11` 原型可见性问题；`test_device_model`（含新增 2 写＋4 读、12,000 次发布＋160,000 次读逐字节模式校验与 10 s 看门狗测试）普通 clang 5 轮、ASan+UBSan 3 轮全过且 **TSan 0 数据竞争报告**；sim 桌面 **211** 条 flow 全执行 0 FAIL、手表 **10/10** 全过；新场景 `pwr-health-bus-recovered` 原型双主题与 sim 三主题均读图（既有原型场景重渲像素 0 差异）；`check_product_copy.py` 与 12 项单测通过。完整离线证据与死锁根因栈分析见 [TESTING.md](TESTING.md) §2.42。
- CI 与自动工作流隔离：推送 `main`（发版 HEAD `9d3895e`）后 `firmware-build` run `51811732226`（`success`，4 个构建任务 `4/4 success`）与 `firmware-host-test` run `51811732539`（`success`）通过；`apps/` 相对 push 前远端 `main` **0 文件改动**（`0` 文件），按固件专用发布既定批准取消 `mac-test` run `51811732261`（`conclusion=cancelled`，**跳过不记为通过**）。附注 tag `v0.6.3` 推送触发的 `studio-release` run `51812521719` 立即取消，最终 `completed`／`conclusion=cancelled`、`steps_total=0`、无 bot 自动建 Release。
- 本地生产构建与签名：双板在全新独立目录 `firmware/build/release-0.6.3-2.16`（IDF v5.5.6）与 `release-0.6.3-2.06`（IDF v5.4.x、`env -i` 干净环境）严格串行干净构建（要求工作区干净 `git diff --quiet`），`espsecure verify_signature --version 2` 对生产公钥验证双板均 `Signature block 0 verification successful using the supplied key (RSA)`；`sdkconfig`（2.16 `312c6e98…8fd4`、2.06 `7a37c342…9447`）与依赖锁哈希构建前后不变。2.06 OTA `2,035,712 B`（SHA-256 `3ff54db6d6f09b5b1cab1717a806557cbac8a5490d25930efbddb05737de4889`），2.16 OTA `3,280,896 B`（SHA-256 `53226de99bc108a582f26466be0c1a54c335d2b603f04841bc8c094454767ef5`）；USB 合并包均 `12,656,640 B`（2.06 `4e17db782c35633ea953b340a6d56121045cc0c08c527343deeef6d427667247`、2.16 `e301865c5553f17609ad764f1fd7f66a90bac09f30406910061df81954c39b10`）。`firmware-manifest.json` SHA-256 `71cecb98b54791fdebfbf9a03b23f69e14f856ed64f27b4cd92b64fb5adbeef4`（`releaseNotes` 非空一致）、`.sig` `ec81c63f884a35aabd329fe61060f115bf0432e756e13bca784011be4870c526`、`SHA256SUMS.txt` `26a1525707041badf17513fb53457b87ee0737bb4c499599c0dc63b48a17ac9c`，经 `validate_firmware_manifest.py` CLI／单测（7 项）与 CryptoKit 独立验签全过。上传目录仅精确 7 文件。
- 切公开渠道前本地候选 BLE OTA 与实机 L4（直接对冻结上传的同一 `.bin` 实测）：
  - 2.16 官方 `0.6.2/645`（`ota_1`）→ 候选 `0.6.3/646`（`ota_0`）：本地 OTA `passed`（端到端 **539.93 s**），`reset=3(SW)` 切槽与 `review kind=sw_reset unread=0` 通过；**OTA 传输期 `diag exportsd` 实机探针命中 `gate=ota_busy` 拒启且无导出启动（`st=0(idle)`、`manifest=0`）**，补齐 `gate=ota_busy` 物理注入项。随后留在候选 `0.6.3/646` 做 **10 分钟高负载活性 L4**（600.36 s 内 967 条 UI 切页与只读命令混合负载，超时 0、最大单条耗时 `1.189 s`、`task_wdt:`／`Guru Meditation`／`Backtrace:`／`assert failed` 关键字全 0、零自发重启、用药 `planVersion=17` 与设置/SD 不变、双页抓屏证实实时重绘并读图、USB 下 `pwrw test start 5` 返回 `gate=vbus` 拒启无文件写入、独立短录四方 CRC 冒烟全过）。测后回写预读 `otadata` 恢复官方 `0.6.2/645` `ota_1` 供线上 OTA。
  - 2.06 官方 `0.6.2/645`（`ota_0`）→ 候选 `0.6.3/646`：本地生产包 OTA `passed`（端到端 **343.036 s**），候选版主页截图读图中文无豆腐块、短录 `crc16=62208` 四方一致；测后回写预读 `otadata` 恢复官方 `0.6.2/645` `ota_0` 供线上 OTA。
- 零空窗 Release 与镜像：draft Release（ID `497491686`，标题 `Beecord 固件 0.6.3（build 646）`）传齐精确 7 项固件资产，API 核对 `size` 与 `digest` 全一致；本机 `ms-hub upload`（`--no-cache`、无 `--sync`）直传 ModelScope `v0.6.3/`（7 文件提交、0 失败、0 删除）。在 Release 仍为 draft、`channels/stable.json` 仍为 `0.6.2`（SHA `560035be…0705` 未变）时，从 ModelScope 直连与自有 `/dl/s/studio/ms/v0.6.3/` 两侧匿名完整下载全部 7 项：逐字节等于本地、`SHA256SUMS.txt` 全 OK、清单 CLI 与 CryptoKit 验签全过、302 `Location` 全部正确指向 ModelScope `v0.6.3/`。随后公开 `v0.6.3` 为非 draft／非 prerelease **Latest**（`published_at=2026-12-25T16:14:22Z`），并只切 ModelScope `channels/stable.json`／`.sig`（无 `--sync`、只提交 2 文件）：切后 4 个公开 `stable.json*` URL 逐字节等于已签名清单（`71cecb98b54791fdebfbf9a03b23f69e14f856ed64f27b4cd92b64fb5adbeef4`／`ec81c63f884a35aabd329fe61060f115bf0432e756e13bca784011be4870c526`）；GitHub `latest/download` 本机匿名 curl 因 CDN 超时未完整取回（gh_cdn_err 已存证），已用 `gh api` 认证按资产下载逐字节核对一致（API fallback 通过，随后线上 OTA 的 productionLoader 双源加载实测兜底），两侧 Appcast 保持 `0.5.10`（SHA `6b5b1de7…e589`）未变。
- 真实生产线上 BLE OTA 与冒烟（切渠道后立即实测，升级后均留在正式版）：
  - 2.16 官方 `0.6.2/645`（`ota_1`，`BCD-A0B6`）→ 线上正式 `0.6.3/646`（`ota_0`）：端到端 **541.983 s**（用例 536.387 s），线上包 SHA-256 `53226de9…7ef5` 与正式冻结包一致，`LIVE_ONLINE confirmed version=0.6.3 build=646 slot=ota_0`；串口 `diag` 最新启动记录 `[458] reset=3(SW) pmicOn=0x01 pmicOff=0x01 slot=ota_0 fw=0.6.3/646 board=2.16`（`reset=3(SW)` 切槽）；`review` `review: ready=1 kind=sw_reset seq=458 ack=416 unread=0`；`settings`、SD（`91→91` 一致）与用药 `planVersion=17` 保留。冒烟 `all_ok=True`，主页读图无豆腐块，短录 `REC_20261226_002542_7F4B.OGG` `crc16=48333` 四方一致。
  - 2.06 官方 `0.6.2/645`（`ota_0`，`BCD-343A`）→ 线上正式 `0.6.3/646`：端到端 **344.072 s**（用例 335.577 s），线上包 SHA-256 与正式包一致，`LIVE_ONLINE confirmed version=0.6.3 build=646 slot=ota_1`；串口 `diag` 最新启动记录 `[88] reset=3(SW) pmicOn=0x04 pmicOff=0x20 slot=ota_1 fw=0.6.3/646 board=2.06`（`reset=3(SW)` 切槽）；`settings` 与 SD（`25→25` 一致）保留。冒烟 `all_ok=True`，主页读图无豆腐块，短录 `REC_20261226_003226_4856.OGG` `crc16=32571` 四方一致。
  - 最终两板均运行正式 `0.6.3/646`、蓝牙 `off`、串口无占用；TF 卡按维护者决定保留全部文件不清理。
- 微雪项目页：按维护者明确授权「微雪可以撤回重提交」，先用真实浏览器界面在「项目预览 · 待审核」页点击「撤回并编辑」并确认撤回，将原 `0.6.2` 在审修订撤回为 `draft`（撤回后独立核对 `status=draft`、`draft=1 / pending=0`，公开页正文逐字节未变；截图 `withdraw-after.png` 已读图）。随后立即用 `publish_waveshare.py save-draft --submit-review` 提交 **`0.6.3`（build 646）**：正文健康四档更新为「已恢复采样的总线重同步异常归为已自愈」，版本段更新为 `0.6.3（build 646）` 并链接 GitHub `v0.6.3`（发布已完成，链接有效）；保留已补齐的 5 张实机插图（可见正文图 10 张），封面 `ce1b9de8…`、5 张图库图与现有动图均未动；双板 `0.6.3` 合并镜像（各 `12,656,640 B`，SHA-256 `4e17db78…`／`e301865c…`）重新上传并单型号默认绑定（别名 `Beecord 0.6.3（…）`）。提审后 submit 先返回 `checking`，平台自动检查通过（`check_report.status=passed`，`hashes` 两个合并包哈希核对一致）进入 **`pending`**，当前状态为 **`pending`（已提交审核，待官方审核）**：后台 `status_counts` `pending=1 / draft=0`，「我的项目」页与预览页两张截图已读图确认「待审核 1」双徽标与「项目预览 · 待审核」、右侧默认固件 `Beecord 0.6.3`。**审核期间公开页仍展示已发布的 `0.6.1（build 644）`**（公开 API 正文与撤回前逐字节一致、`published_at=2026-12-25T09:15:55.073115+08:00` 与封面不变，公开 HTML 不含 `0.6.3（build 646）` 且无待审横幅）。证据归档于私有仓 `docs/beecord/waveshare-upload-17/`（撤回核验与重提分步执行，独立复核 17 项全 True）。另因平台「每个型号最多 10 个固件」硬上限，本次用新增 `--max-firmwares-per-model`（CLI 默认 10）自动保留新 `0.6.3` 首位与最近历史绑定、仅省略最旧的 `0.4.1` 绑定（不写入 `discarded_asset_ids` 删除底层资产文件），门禁与 31 项单测全过。另在在审预览页实拍正文电源页实机插图完整渲染与图注清晰（`preview-pwr-image-pending.png` 已读图，右侧默认固件 `Beecord 0.6.3`、更新时间 `2026-12-26`）。

v0.6.2 固件执行记录（固件专用更新，Studio 不动）：
- 版本与源码：设备固件统一为 `0.6.2 / build 645`（`fw_version.h` 单点版本源），附注 tag `v0.6.2`（tag 对象 `44664e196fb18a796c16823025785e3b6ae4a41f`）指向发布提交 `ca6d354c3a2b3e3de089bbca040ca3459d854322`（前置版本提交 `f594a7b` 等，基于远端 README 更新 `6794e86` rebase 后线性历史）。仅 2.16 上线 **W2 电源与诊断小组件**（生产小组件四卡顺序「吃药打卡 → 节拍器 → 电源 → 汉诺塔」：三态供电解释与本次供电时长、异常关机／低电关机／异常重启复盘与最近开关机列表、供电健康四档哨兵、5／10／20 分钟纯电池熄屏电压变化率体检（含用药提醒不静默、亮屏时长剔除、互斥自停保留记录、取消删除与上次报告回看））与**全量日志与诊断数据导出到 TF 卡**（电源页与设置「诊断与导出」双入口、默认药名脱敏、`manifest.json` 完整性清单语义、录音抢占自动让路无清单、OTA／体检／低电／并发门禁）；2.06 仅同步版本号重建、不编译 `BEECORD_HAS_PWR_WIDGET`（最终 2.06 ELF `pwrw_`、`desk_pwr`、`metronome` 等 7 项符号 `nm` 计数全 0）。Beecord Studio 保持 `0.5.10 / build 18`，不生成新 Appcast，BuzzLink 协议版本／帧格式不变。发布说明 `docs/releases/v0.6.2.md`、CHANGELOG、README（含四卡模拟器渲染图 `docs/images/pwr-widgets-porcelain.png` 与中英文产品描述）已更新。
- 本地门禁：宿主 `test_host` 在本机 `clang`、`gcc-16`、恢复 `clang` 三轮 `make clean test` 均通过（**48 套件、合计 325,917 checks、0 failed**，`fontcheck` **614** 字与贴纸 12 项检查通过；`_POSIX_C_SOURCE` 修复后复跑同样全过）；sim 桌面 `flows` **207/207**、手表 `BOARD=watch flows` **10/10** 全过，ASan sim 207 flows 0 报告（守卫 UI 补丁前跑的版本已如实区分记录），`test_pwrw_test`／`test_pwrw_test_esp` 单套件 ASan/UBSan 0 报告；`check_product_copy.py` 与 `test_product_copy.py` 12 项单测通过；微雪文案门禁与 30 项单测通过；开源隔离禁词／私有路径扫描对全部新增行与提交信息 0 命中。7 批 2.16 实机 L4（USB 综合批 35 项、`b1` 5 分钟纯电池 15 项、`early`+`cancel` 15 项、`b2` USB 自停+`b4` 录音抢占 20 项、`med` 提醒自停与 NVS 整片回滚、正常长按关机 `b3` 13 项、32 分 40 秒纯电池长稳与 `0.6.1` 基线对照）全部实测完成且每轮恢复官方 `0.6.1/644` 核对通过，详细数据见 [TESTING.md](TESTING.md) §2.41。
- CI 与自动工作流隔离：最终提交 `ca6d354` 上 `firmware-build` run `51772522873`（4/4 任务 `success`）与 `firmware-host-test` run `51772522797`（`success`）均通过。`apps/` 相对推送前远端 `main`（`6794e86`）**零改动（0 文件）**，按固件专用发布既定批准取消 `mac-test` run `51772522782`（`conclusion=cancelled`，**跳过不记为通过**）。附注 tag `v0.6.2` 推送自动触发的 `studio-release` run `51789655041` 在 7.2 s 内定位并取消，最终 `completed`/`conclusion=cancelled`、`steps_total=0`（job `steps=[]` 未执行签名／DMG／Appcast／建草稿步骤），GitHub 无自动化生成的 Release 或 App 资产。过程记录：首次推送 `f594a7b` 时 `firmware-host-test` run `51771599909` 在 Ubuntu Linux gcc 严格 `-std=c11`（`__STRICT_ANSI__`）下报 `pwrw_test_esp.c` `fileno` 隐式声明失败（`firmware-build` 当时已 4/4 通过）；在该文件 include 前加带守卫的 `_POSIX_C_SOURCE 200809L` 提交 `ca6d354` 并本机三轮 clean test 全过后推送，新一轮 CI 全绿；因 ESP-IDF 干净构建嵌入编译时间戳导致 `.bin` 哈希变化，已基于 `ca6d354` 干净重建产物重新冻结 7 资产并**重跑双板最终包本地候选 OTA 与冒烟**，确保测的就是上传的那一份 `.bin`。
- 本地生产构建与签名：双板在全新目录 `firmware/build/release-0.6.2-2.16`（IDF v5.5.6）与 `release-0.6.2-2.06`（IDF v5.4.x、`env -i` 干净环境）严格串行干净构建，`BEECORD_OTA=ON` 生产 RSA-3072 密钥，`espsecure verify_signature --version 2` 对生产公钥验证两个 OTA 包均 `Signature block 0 verification successful using the supplied key (RSA)`；`BEECORD_UI_INJECT=OFF`、`BEECORD_DIAG_TEST_COMMANDS=OFF`、2.16 `PM_ENABLE` 关闭；构建 `sdkconfig`（2.16 `312c6e98…8fd4`、2.06 `7a37c342…9447`）、根 `sdkconfig` 与两份依赖锁哈希构建前后不变。2.06 OTA `2,035,712 B`（SHA-256 `65b6926853c3c3d130d8e5f382ccce37bc95ca98c77f510675b7f7e0bac4a6b9`），2.16 OTA `3,280,896 B`（SHA-256 `54aebf2970a8f43ba485099879323d1db4dfb4075efcdd0062c8a6031cb01d31`）。USB 合并镜像按 `flasher_args.json` 四段组包（配方此前对官方 `0.6.1` 合并包逐字节复现一致），大小均 `12,656,640 B`（2.06 `d8b5be33691fcff53c02fac4f86bb69f6e0ec6201bbf042b2f8f8772c03fafcb`、2.16 `95cb31139a9db50f66dae9041cfac8fbca85eee7abfa7e75310f7b1cc0efe889`）。`firmware-manifest.json` SHA-256 `560035be311dd7b8af9ec083d6e4d23e2cdaad4bae60443b49696c12ae390705`（两条 `images[]` 均含非空 `releaseNotes`）、`.sig` SHA-256 `ef8e41236b7acf31449cc7f3455943b126cb05c0b35e441dfb16964d43a6d86d`，经 `validate_firmware_manifest.py` 与 CryptoKit 独立 Ed25519 验签通过，`SHA256SUMS.txt`（SHA-256 `344522646eb6de39bcd5932c987c53f41e41168f485ff880a4127c689007aa19`）覆盖其余 6 项。上传目录 `build/release-v0.6.2-upload/` 仅含精确 7 项资产。
- 切公开渠道前本地候选 BLE OTA（最终冻结 `.bin` 重测，`testRealBLEFirmwareUpdate`，每次仅目标板广播、另一板 `ble off`）：
  - 2.16 官方 `0.6.1/644`（`ota_0`）→ 候选 `0.6.2/645`（`ota_1`）：测试 `passed`（用例 559.540 s，脚本端到端 **566.592 s**）；`diag` `[449] reset=3(SW) pmicOn=0x01 pmicOff=0x01 slot=ota_1 fw=0.6.2/645 board=2.16`（`reset=3(SW)` 切槽），W2 复盘 `review: ready=1 kind=sw_reset seq=449 ack=416 unread=0`；传输期 4 次 `reclvl` 探针全 OK；`settings`、SD `87→87` 文件名与大小完全一致、用药 `planVersion=17` 全字段与 coredump 均保留；随后回写预读 `otadata` 恢复官方 `0.6.1/644` `ota_0`（`[450]`）供线上 OTA。
  - 2.06 官方 `0.6.1/644`（`ota_1`）→ 候选 `0.6.2/645`（`ota_0`）：测试 `passed`（用例 **344.654 s**，脚本端到端 **350.072 s**），OTA 后 BLE 重连、版本与槽位断言通过，`diag` 历史含 `[80] reset=3(SW) slot=ota_0 fw=0.6.2/645`。如实记录：OTA 后 `open_noreset` 60 s 未收到 `beecord>` 提示符（设备本身已正常运行 `0.6.2` 并通过 BLE 校验），脚本串口重连步骤报错；测试框架 `finally` 回写预读 `otadata`（`verify_flash` 通过）先恢复官方 `ota_1`（`[81]`），再以标准 CRC `otadata`（`seq=15`）选中启动同一 `ota_0` 候选分区跑完整冒烟：`all_ok=True`，主页抓屏读图中文无豆腐块，短录 `REC_20261225_210142_BA14.OGG`（`30,915 B`）11 页 CRC 通过、`crc16=9500` 与时长 `5.44 s` 四方一致、零重启、设置与 SD 不变；测后写回原 `otadata` 恢复官方 `ota_1` `0.6.1/644`（`[83]`），蓝牙 `off`。
- 零空窗 Release 与镜像（全部核验通过后切渠道）：draft Release（ID `497334048`，标题 `Beecord 固件 0.6.2（build 645）`，正文与 `docs/releases/v0.6.2.md` 一致）传齐精确 **7 项固件资产**（不含公钥 txt），GitHub API 逐项核对 `size` 与 `digest`（`sha256:...`）全一致。沿用已批准先例由本机已登录 `zhongmou` 的 `ms-hub upload`（`--no-cache`、不带 `--sync`）直传 ModelScope `v0.6.2/`：`committed 7 file(s)`、失败 0、删除 0（未触发 `modelscope-mirror.yml`）。在 Release 仍为 draft、`channels/stable.json` 仍为 `0.6.1`（SHA-256 `e0242821…0cbd22` 与 `.sig` `b7c3d373…a519` 字节比对未变）时，从 ModelScope 直连与自有 `/dl/s/studio/ms/v0.6.2/` **两侧匿名完整下载全部 7 项**：逐字节 `cmp` 等于本地、`shasum -a 256 -c SHA256SUMS.txt` 全 OK、`validate_firmware_manifest.py` 与 CryptoKit 独立验签全过；7 个 `/dl/s/studio/ms/v0.6.2/` URL 无跟随请求均返回 302 且 `Location` 指向 ModelScope `.../resolve/master/v0.6.2/<同名文件>`。随后公开 `v0.6.2` 为非 draft／非 prerelease 的 **Latest**（`published_at=2026-12-25T13:09:22Z`，`releases/latest` API 核对 tag `v0.6.2`、7 资产），并用本机 `ms-hub upload`（无 `--sync`、只提交 `stable.json` 与 `.sig` 两文件、`Deleted=0`）切换 ModelScope `channels/stable.json`／`.sig`：ModelScope 直连与 `/dl/firmware/stable.json*` **共 4 个公开 URL** 逐字节等于已签名清单（`560035be311dd7b8af9ec083d6e4d23e2cdaad4bae60443b49696c12ae390705`／`ef8e41236b7acf31449cc7f3455943b126cb05c0b35e441dfb16964d43a6d86d`），GitHub `releases/latest/download/firmware-manifest.json` 与 `.sig` 也完整下载逐字节一致。切换前线上 `0.6.1` `stable.json*` 与 `0.5.10` Appcast 已备份到 `build/channel-backup-pre-v0.6.2/`；两侧 Appcast 均保持 `0.5.10` 原字节（SHA-256 `6b5b1de7…e589`）未变。
- 真实生产线上 BLE OTA（`testRealBLEOnlineFirmwareUpdate`，生产 `stable.json`＋GitHub latest 双源加载、生产公钥与精确设备名断言；两块板同时接在 Mac USB 上，非目标板保持 `ble off`，扫描断言仅目标板 `BCD-` 广播后才连接；升级后均留在正式版不恢复旧槽）：
  - 2.16 官方 `0.6.1/644`（`ota_0`，`BCD-A0B6`）→ 线上 `0.6.2/645`（`ota_1`）：测试通过（端到端 **537.632 s**，用例 531.538 s），日志 `LIVE_ONLINE package verified sha256=54aebf2970a8f43ba485099879323d1db4dfb4075efcdd0062c8a6031cb01d31`（与正式冻结包一致）、`LIVE_ONLINE confirmed version=0.6.2 build=645 slot=ota_1`。串口 `diag` 最新启动记录 `[451] reset=3(SW) pmicOn=0x01 pmicOff=0x01 slot=ota_1 fw=0.6.2/645 board=2.16`（`reset=3(SW)`，OTA 软重启直达新槽）；`review` 实测 `review: ready=1 kind=sw_reset seq=451 ack=416 unread=0`（`unread=0`，不误报复盘）；传输期 4 次串口只读探针 OK；`settings`、SD `87→87` 文件名与大小完全一致、用药 `planVersion=17` 各字段与 coredump 均保留。升级后冒烟 `all_ok=True`：主页抓屏 `smoke_online_2.16/2.16_home.png` 读图中文完整无豆腐块，短录 `REC_20261225_212029_1DBE.OGG`（`168,724 B`）`crc16=20841` 四方一致。
  - 2.06 官方 `0.6.1/644`（`ota_1`，`BCD-343A`）→ 线上 `0.6.2/645`（`ota_0`）：测试通过（端到端 **341.66 s**，用例 333.107 s），日志 `LIVE_ONLINE package verified sha256=65b6926853c3c3d130d8e5f382ccce37bc95ca98c77f510675b7f7e0bac4a6b9`（与正式冻结包一致）、`LIVE_ONLINE confirmed version=0.6.2 build=645 slot=ota_0`。串口 `diag` 最新启动记录 `[84] reset=3(SW) pmicOn=0x04 pmicOff=0x20 slot=ota_0 fw=0.6.2/645 board=2.06`（`reset=3(SW)`，OTA 软重启直达新槽）；`settings` 与 SD `21→21` 文件名与大小完全一致、coredump 均保留。升级后冒烟 `all_ok=True`：主页抓屏 `smoke_online_2.06/2.06_home.png` 读图中文完整无豆腐块，短录 `REC_20261225_212737_F635.OGG`（`30,915 B`）`crc16=44982` 四方一致。
  - **最终状态**：两块板均停留在正式发布的 **`0.6.2/645`**（2.16 `ota_1`、2.06 `ota_0`），`ble` 均为 `state: off`，串口会话全部关闭。测试新增文件（各轮 `DIAG_20261225_*` 导出目录、`PL_W2T_*.CSV/.json` 体检文件、短录 `REC_*.OGG/.json` 等）按约定**全部保留未删**在 TF 卡上，未经用户确认不清理。
- 微雪项目页（已按维护者明确授权提交审核，当前待官方审核）：先分两步用 `publish_waveshare.py save-draft`（未加 `--submit-review`）保存并强校验通过 `0.6.2（build 645）` 草稿——先更新正文为四卡说明与「电源状态与待机体检」「全量诊断导出到 TF 卡」产品小节及 `0.6.2` 版本段，再按惯例补齐 5 张新功能实机抓帧插图（平台原生 `asset:` 静态图，小组件四卡图替换旧三卡静态图，电源主页与体检报告、导出确认与完成各 2 张；可见正文图 10 张），草稿预览页逐张滚动加载实拍读图全部通过。封面 `cover_id`（`ce1b9de8…0e95`）、5 张 `gallery` 图片及顺序、现有动图 `original.webp` 与锚定 `asset:` 引用始终未动；双板 `0.6.2` 合并镜像（各 `12,656,640 B`，SHA-256 `d8b5be33…`／`95cb3113…`）单型号默认绑定（SHA 命中复用未重传 BIN）。随后维护者明确指示「提交审核」，执行 `save-draft --submit-review`：保存强校验通过后提交返回 `checking`，平台自动检查通过（`check_report.status=passed`，`check_report.hashes` 中两个合并包哈希与本地完全一致）进入 **`pending`**（总耗时约 111.7 s）。提审时核对服务端 `summary`/`body` 与主稿逐字一致、`body_html` 可见图 10 张无 `md-image-missing`、`media` 共 15 个。**当前状态为「已提交审核，待官方审核」**：`status=pending`、`status_counts` `pending=1 / draft=0 / approved=0`、`review_note` 为空；后台列表截图与在审预览截图均已读图确认 `待审核 1` 与「待审核＋已发布」双徽标、「项目预览 · 待审核」横幅及右侧默认固件 `0.6.2`。**审核期间公开页仍展示已发布的 `0.6.1（build 644）`**（脚本 `public_unchanged_during_review=true`；独立匿名 `curl` 核对公开 API `/api/v1/projects/WS-YV59FHSD/` 正文逐字节未变、`published_at=2026-12-25T09:15:55.073115+08:00` 与封面不变，公开 HTML 含 `0.6.1（build 644）` 且不含 `0.6.2（build 645）`、无待审横幅）。过程快照在私有仓 `docs/beecord/waveshare-upload-14/` 与 `15/`（不改），提审证据归档于私有仓 `docs/beecord/waveshare-upload-16/`；审核通过后公开页与默认固件才会原子切换。

v0.6.1 固件执行记录（固件专用更新，Studio 不动）：
- 版本与源码：设备固件统一为 `0.6.1 / build 644`（`fw_version.h` 单点版本源），附注 tag `v0.6.1`（tag 对象 `2b70b305518719eddf128fae8ff19b02332e5080`）指向发布准备提交 `85a762afcedb9a8d160dc452fd9e0f2638815eef`，前置功能提交 `9d79008`（基于 `2f7e6fe`）。仅 2.16 新增机械风节拍器（W5：39 档刻度牌配重滑块 40～208 BPM、`±1/±10`、五档铃拉杆含无铃保留拍号、三档音量 `中→高→低`、发条圆钮启停与摆杆拍点、连续预合成 PCM 流与 DMA 锚定相位、5B 独立发声、录音硬互斥多层防线、方案 A 保亮与熄屏停止、熄屏态 `metro start` 硬阻断 `METRONOME_START_BLOCKED_SCREEN`、参数 `bee_cfg/metro_cfg` 停止/离页合并写一次；生产小组件三卡顺序「吃药打卡 → 节拍器 → 汉诺塔」，W2/W3 不进生产），并修复扬声器诊断锁车队卡死（`beep_play_get_diag()` 改无锁原子快照）与 2.16 `lvgl_worker` 在 `CONFIG_FREERTOS_HZ=100` 下 `task_min_delay_ms=1` 截断为 0 tick 自旋饿死 `IDLE0` 两处并发缺陷。2.06 同步版本号重建，不含节拍器代码（最终 2.06 ELF `metronome` 符号 `nm` 计数 0）。Beecord Studio 保持 `0.5.10 / build 18`，不生成新 Appcast，BuzzLink 协议版本／帧格式不变。发布说明 `docs/releases/v0.6.1.md`、CHANGELOG、README（含节拍器演示 GIF `docs/images/metronome-demo-sim.gif` 与中英文产品向功能描述）已更新。
- 本地门禁：宿主 `test_host` 在 clang 与 `gcc-16` 下均全绿（`test_metronome_model` 203,755 checks、`test_metronome_service` 213 checks、全量 `test_e2e` 553 checks 均 0 失败，`fontcheck` 469 字与贴纸图标检查通过，`ogg_check` 正反例过）；sim 桌面 `flows` 155 场景与手表 `flows` 10 场景全 PASS，ASan `SANITIZE=1` 155/155 PASS 且 0 ASan 报告（恢复普通 sim 后复跑 155 PASS）；SwiftPM `swift test` 411 项通过、12 项跳过、0 失败；`check_product_copy.py` 与 12 项单测通过，清单／Appcast 工具 24 项测试通过（3 项环境跳过）；开源隔离严格扫描（含品牌子串规则）0 命中。L4 实机打断矩阵、录音互斥与两段 OGG CRC／时长／窄带零串音复核、200 次启停、25 次离页、四档 BPM 定速、10 分钟 137 BPM 长稳（OLS 15998.238 Hz、拍残差 0.5091、全程 `total_twdt=0`、`nextSeq 373→373`）完整数据见 [TESTING.md](TESTING.md) §2.37。
- CI 与自动工作流隔离：推送两个提交 `9d79008`、`85a762a` 到 `main`（远端 `main` SHA 核对为 `85a762af…`）。`firmware-build` run `51623718404`（在 `85a762a` 上 `completed success`，2.06／2.06 signed A/B／2.16／2.16 signed A/B 四任务全过）与 `firmware-host-test` run `51623718532`（在 `85a762a` 上 `completed success`）均通过。`apps/` 相对推送前 `origin/main`（`2f7e6fe`）**零改动（0 文件）**，按用户对固件专用发布的既定批准跳过 `mac-test`：run `51623718401` 已主动取消，最终 `conclusion=cancelled`（**跳过，不记为通过**）。tag `v0.6.1` 推送自动触发的 `studio-release` run `51625346331` 处于 Environment `waiting` 时立即取消，最终 **`completed` / `conclusion=cancelled`**，job `build-sign-notarize` `steps=[]` 未执行签名／DMG／Appcast／建草稿步骤，GitHub 无自动化生成的 App 资产。
- 本地生产构建与签名：双板在全新独立目录 `firmware/build/release-0.6.1-2.16`（IDF v5.5.6）与 `release-0.6.1-2.06`（IDF v5.4.4）严格串行干净构建，`BEECORD_OTA=ON` 生产 RSA-3072 密钥，`espsecure verify_signature --version 2` 对生产公钥验证两个 OTA 包均 `Signature block 0` 验签通过；`BEECORD_UI_INJECT=OFF`、`BEECORD_DIAG_TEST_COMMANDS=OFF`、2.16 `PM_ENABLE` 关闭；双板 `sdkconfig`（2.16 `312c6e98…8fd4`、2.06 `7a37c342…9447`）、依赖锁与 `sdkconfig.defaults` 哈希构建前后不变。2.06 OTA `1,904,640 B`（SHA-256 `5a16740d24d0af6d394c732ca2c83ce58c2900b6cafe20b29013d5ec5cf02505`），2.16 OTA `3,018,752 B`（SHA-256 `e167a7e543e5516721316f39012181c887f0e16925e0cd41d0718d01cd04ce30`）。USB 合并镜像按 `flasher_args.json` 四段组包（配方此前对官方 `0.5.12` 合并包逐字节复现一致），大小均 `12,656,640 B`（2.06 `d6bc003e…4eaa3b`、2.16 `72aa9d40…75416`），应用段与 OTA 包逐字节一致。`firmware-manifest.json` SHA-256 `e024282135fa1421fa07c2a7653761899b537fcbf84ab054a372c1b78d0cbd22`、`.sig` SHA-256 `b7c3d373ceef1316a7da36dd56553428a752049117d74d29cc1819eaafe4a519`，经 `validate_firmware_manifest.py` 与 CryptoKit 独立 Ed25519 验签通过，`SHA256SUMS.txt`（SHA-256 `22bada68…c4f4`）覆盖其余 6 项。上传目录 `build/release-v0.6.1-upload/` 仅含 7 项资产。
- 切公开渠道前本地候选 BLE OTA（`testRealBLEFirmwareUpdate`，生产 RSA 包＋生产 Ed25519 本地清单，每次仅目标板开广播、另一板 `ble off`）：
  - 2.06 官方 `0.5.11/642`（`ota_0`）→ 候选 `0.6.1/644`（`ota_1`）：测试 `passed`（**314.707s**），首启 `confirm()` 通过、`state=idle`；`diag` `[64] reset=3(SW) slot=ota_1 fw=0.6.1/644` 无 panic，`settings` 与 SD **11 个文件名称与大小完全一致**。测后写回官方 `0.5.11/642` `ota_0` 备份与预读 `otadata` 恢复前版供线上 OTA。
  - 2.16 官方 `0.5.12/643`（`ota_1`）→ 候选 `0.6.1/644`（`ota_0`）：测试 `passed`（**490.681s**），首启确认通过、`slot=ota_0`、`fwBuild=644`、`state=idle`；`diag` `[379] reset=3(SW) slot=ota_0 fw=0.6.1/644` 无 panic，`settings`（熄屏 30s 等）、SD **24 个文件名称与大小**、用药 `planVersion=17`（`maxSeq=14, ackedSeq=12, oldestSeq=7, dropped=2` 等）全部不变。在该 OTA 升上来的正式包上另做冒烟通过：节拍器页启动持续运行 5s（`state=1 hold=1`，拍点与样本持续增长）、开录即停（`reason=2`）、录音中 `metro start` 拒绝（`result=1`）且扬声器 `open_calls` 零增量、停录不恢复；非默认 `bpm=137, bar=6` 跨两次重启 NVS 读回保持（后恢复默认 `120/4` 并持久化）。测后写回 `otadata_before.bin`（`seq=8` → `ota_1`）恢复官方 `0.5.12/643`（`ota_1`）供线上 OTA。
- 零空窗 Release 与镜像（含工具链路径差异如实说明）：draft Release（ID `496357418`）传齐精确 **7 项固件资产**（不含本地 `manifest-public-key.txt`），GitHub API `size`／`digest` 7/7 与本地一致（draft 不能用 `/releases/tags/` 查询，按 release ID 查 `/releases/<id>` 核对）。沿用 `0.5.12` 已批准方式由本机已登录 `zhongmou` 的 `ms-hub upload`（`--no-cache`、不带 `--sync`）直传 ModelScope `v0.6.1/`：`Committed 7, Failed 0, Deleted 0`（本轮未触发 `modelscope-mirror.yml`，避免 Environment 审批等待）。在 Release 仍为 draft、`channels/stable.json` 仍为 `0.5.12`（字节比对备份确认未变）时，从 ModelScope 直连与自有 `/dl/s/studio/ms/v0.6.1/` **匿名完整下载全部 7 项**：逐字节 `cmp` 等于本地、`shasum -a 256 -c` 全 OK、`validate_firmware_manifest.py` 与 CryptoKit 独立验签全过；`/dl/s/studio/ms/v0.6.1/` 7 个文件 302 `Location` 全部指向 ModelScope `v0.6.1/`。随后公开 `v0.6.1` 为非 draft／非 prerelease 的 **Latest**（`releases/latest` API 核对 tag `v0.6.1`、7 资产），并用本机 `ms-hub upload`（无 `--sync`、`Deleted=0`）切换 ModelScope `channels/stable.json`／`.sig`：ModelScope 直连与 `/dl/firmware/stable.json*` **共 4 个公开 URL 逐字节等于已签名清单**（自有 `/dl/` 不支持附加查询参数，须用干净原始 URL 核验），GitHub `releases/latest/download/firmware-manifest.json` 与 `.sig` 也完整下载逐字节一致。切换前线上 `0.5.12` `stable.json*`（`b908d391…f4ec9`／`b5f81a11…5a84`）与 `0.5.10` Appcast 已备份到 `build/channel-backup-pre-v0.6.1/`；两侧 `channels/appcast.xml` 与 `/dl/appcast.xml` 均保持 `0.5.10` 原字节（SHA-256 `6b5b1de7…e589`）。
- 真实生产线上 BLE OTA（`testRealBLEOnlineFirmwareUpdate`，生产 `stable.json`＋GitHub latest 双源加载、生产公钥与精确设备名断言，每次仅目标板广播）：切换 `stable.json` 后实测两板均从各自官方前版直接升级——2.16 从官方 `0.5.12/643`（`ota_1`，`BCD-A0B6`）→ 线上 `0.6.1/644`（`ota_0`）耗时 **482.008s**，日志 `LIVE_ONLINE package verified sha256=e167a7e5…ce30`（与正式包一致）、`confirmed version=0.6.1 build=644 slot=ota_0`，测试 `passed`；串口 `diag` `[388] reset=3(SW) slot=ota_0 fw=0.6.1/644`，`settings`、SD 26 个文件（含本地候选冒烟新增 1 组录音）与用药 `planVersion=17` 全部保留。2.06 从官方 `0.5.11/642`（`ota_0`，`BCD-343A`）→ 线上 `0.6.1/644`（`ota_1`）耗时 **312.120s**，日志 `LIVE_ONLINE package verified sha256=5a16740d…0505`（与正式包一致）、`confirmed version=0.6.1 build=644 slot=ota_1`，测试 `passed`；串口 `diag` `[70] reset=3(SW) slot=ota_1 fw=0.6.1/644`，`settings` 与原 11 个 SD 文件不变；升级后 6s 冒烟录音 `ogg_check` 12 页 CRC 通过、`ffprobe` `6.260s` 与 `durationMs=6260` 一致，`ui snapusb` 主页抓屏中文无缺字。测试结束后**两板均停留在正式发布的 `0.6.1/644`**（2.16 `ota_0`、2.06 `ota_1`），节拍器默认参数 `120/4` 未运行，蓝牙均关闭，串口会话已释放。
- 微雪项目页：先撤回仍处于待审的 `0.5.12` 修订（撤回后 `draft`、公开页仍为 `0.5.11`），更新为新封面（深色实物三机渲染、精确透视合成）＋含机械风节拍器产品小节与插图的面向用户正文＋双板 `0.6.1` 合并镜像默认绑定，保存强校验后提交审核。平台自动检查 `checking` 通过后为 **`pending`**（后台 `pending=1 / draft=0`，预览页显示「项目预览 · 待审核」，默认固件 `Beecord 0.6.1（…）`）；**当前为已提交审核，待官方审核，公开页仍展示已发布的 `0.5.11（build 642）`**。详见私有仓 `docs/beecord/waveshare-upload-13/` 与 `WAVESHARE_FIRMWARE_HUB.md`。

v0.5.12 固件执行记录（固件专用更新，Studio 不动）：
- 版本与源码：设备固件统一为 `0.5.12 / build 643`（`fw_version.h` 单点版本源），附注 tag `v0.5.12` 指向发布准备提交 `d9cc7d3709315f8003607e35b479bb0ad2c64b67`（前置功能提交 `aae60b07f50eac1037cc91f9a94beb2e9021b95d`）。仅 2.16 新增基于 QMI8658 重力的 0°／180° 自动显示方向（MADCTL＋触摸同步翻转、LVGL worker 整屏重绘、亮屏唤醒首帧同步与 Deep Standby 唤醒 `MADCTL` 恢复）与设置页「自动旋转」开关（默认开、NVS `bee_cfg/autorot` 持久化、关闭固定默认正立方向）；2.06 同步版本号重建、不含自动方向代码与设置开关。Beecord Studio 保持 `0.5.10 / build 18`，不生成新 Appcast，BuzzLink 帧格式不变。发布说明 `docs/releases/v0.5.12.md` 新增，CHANGELOG 与 README 固件说明同步更新。
- 本地门禁：`test_host` 在本机 clang 与 `gcc-16` 下均退出码 0（`fontcheck` 457 个中文字符全收录、`widget_icon_check` 通过，新增 `test_orient_policy` 211 checks 0 failed 与 `test_settings` 默认值／持久化／越界断言）；sim `BOARD=desk flows`（含新增 4 条自动旋转 flow 与既有格式化下标回归）和 `BOARD=watch flows` 通过；SwiftPM `swift test` **411 项通过、12 项环境跳过、0 失败**；固件清单工具 7/7、Appcast 工具 17 项通过（3 项按环境跳过）。2.16 L4 重力方向、触摸与熄屏唤醒验收记录见 [TESTING.md](TESTING.md) §2.34、§2.35。
- CI 与跳过口径：`firmware-build` run `51526265379`（在 tag 提交 `d9cc7d3` 上 `completed success`，4 个构建任务全过）与 `firmware-host-test` run `51525488754`（在代码逻辑相同的前置提交 `aae60b0` 上 `completed success`；`d9cc7d3` 仅改 `fw_version.h` 与文档，不在该 workflow 的 `paths` 过滤内未重复触发）通过。`apps/` 相对推送前 `origin/main`（`f6fe568`）**零改动（0 文件）**，用户明确决定「`mac-test` 可以跳过」：`mac-test` run `51526265299` 首次 attempt 1 因 macOS runner 排队 15 分钟超时自动取消（`steps=[]` 未执行任何测试步骤），重跑 attempt 2 按用户批准主动取消，最终 **`conclusion=cancelled`（跳过，不记为通过）**。tag `v0.5.12` 推送自动触发的 `studio-release` run `51531099039` 立即被取消（`conclusion=cancelled`、`steps=[]` 未执行签名／DMG／appcast／创建草稿步骤），GitHub 无自动化生成的 App 资产，Appcast 未改动。
- 本地生产构建与签名：双板在全新独立目录 `firmware/build/release-0.5.12-2.06`（IDF 5.4）与 `release-0.5.12-2.16`（IDF 5.5.6）严格串行构建，`BEECORD_OTA=ON` 配生产 RSA-3072 密钥；`espsecure verify_signature --version 2` 对生产公钥验证两个 OTA 包均 `Signature block 0 is valid (RSA)`。`BEECORD_DIAG_TEST_COMMANDS=OFF`、`BEECORD_UI_INJECT=OFF`、2.16 `CONFIG_PM_ENABLE` 关闭；`sdkconfig`（SHA-256 `f7b904fd…a84c`）与双板依赖锁哈希构建前后不变。2.06 OTA `1,904,640 B`（SHA-256 `4905e39f80ba910eeac73990f349fbbab8f38fe48d07502857260ed890538e15`），2.16 OTA `3,018,752 B`（SHA-256 `401a5268c582565deb47f150aa6da0f5ba5303f60203d4e84986a14917826357`）。USB 合并镜像按 `flasher_args.json` 四段组包（配方先用官方 `0.5.11` 合并包验证逐字节复现一致），大小均 `12,656,640 B`（2.06 `206d494b…7255`、2.16 `7ce9dea3…8c1ff`），应用段与 OTA 包逐字节一致。`firmware-manifest.json` SHA-256 `b908d39188241d1075500b6165a61ef2febe9e7e6e21fdfeb8905d594dff4ec9`、`.sig` SHA-256 `b5f81a118f9d07f99668fdc9da21d0a048f71749963f9ec1ac4cdd6dd055a84d`，经 `validate_firmware_manifest.py` 与 CryptoKit 独立 Ed25519 验签通过，`SHA256SUMS.txt`（SHA-256 `0c30d92c…18f7`）覆盖其余 6 项。
- 切渠道前本地候选 BLE OTA（2.16，生产 RSA 包＋本地双板清单喂 `testRealBLEFirmwareUpdate`）：2.16 从 `0.5.11/642`（`ota_0`）→`0.5.12/643`（`ota_1`）耗时 **485.136s**，首启健康确认 45s 内通过、`state=idle`、`fwBuild=643`；测试前用 CoreBluetooth 只读扫描确认周围仅 `BCD-A0B6` 广播（无 2.06 广播干扰）。升级前故意将「自动旋转」设为**非默认「关」**（`auto_cfg=0`），升级后读回仍为 `auto_cfg=0`（非默认 NVS 设置跨 OTA 持久保留）；TF 卡 10 个文件及大小、`storageTotal/free`、录音质量／增益／提示音／熄屏时间与用药计划 `planVersion=17` 等字段全部不变；`diag` 新增 OTA 重启为 `reset=3(SW)` 无 panic。测后已恢复开关为默认开。2.06 仅版本号重建，本轮未做本地候选或线上 OTA（如实记录，不写成双板 OTA）。
- 零空窗 Release 与镜像（含工具链差异如实说明）：draft Release 传齐精确 **7 项固件资产**（不含本地 `manifest-public-key.txt`），GitHub API `size`／`digest` 7/7 核对一致。`modelscope-mirror.yml` run `51531261519` 触发后停在 `studio-app-update-production` Environment `waiting` 审批（`pending_deployments` API 新版参数 schema 与本机访问 `api.github.com` 偶发超时导致未完成审批），改用 [`RELEASE_MIRRORS.md`](RELEASE_MIRRORS.md) 标准步骤 4 的官方方式由本机已登录 `zhongmou` 的 `ms-hub upload`（不带 `--sync`）直传 7 项资产到 ModelScope `v0.5.12/`（`Committed 7, Failed 0`），随后将 waiting 的 run `51531261519` 取消（`conclusion=cancelled`，未执行上传）。在 Release 仍为 draft、`channels/stable.json` 仍为 `0.5.11` 时完成 ModelScope 直连与自有 `/dl/` 两侧**匿名完整下载全部 7 项**：逐字节 `cmp` 等于本地构建、`shasum -a 256 -c`、`validate_firmware_manifest.py` 与 CryptoKit 独立 Ed25519 验签全部通过；`/dl/s/studio/ms/v0.5.12/` 302 正确指向 ModelScope `v0.5.12/`。随后公开 `v0.5.12` 为非 draft／非 prerelease 的 **Latest**（`releases/latest` API 核对 7 资产），并用本机 `ms-hub upload`（无 `--sync`、`Deleted=0`，只覆盖两文件）切换 ModelScope `channels/stable.json`／`.sig`：ModelScope 直连与 `/dl/firmware/stable.json*` **共 4 个公开 URL 首次检查即逐字节等于已签名清单**（`b908d391…f4ec9`／`b5f81a11…5a84`），GitHub `releases/latest/download/firmware-manifest.json` 也完整下载并逐字节一致。切换前线上 `0.5.11` `stable.json*` 与 `0.5.10` Appcast 已备份到 `build/channel-backup-pre-v0.5.12/`；两侧 `channels/appcast.xml` 与 `/dl/appcast.xml` 均保持 `0.5.10` 原字节（SHA-256 `6b5b1de7…e589`）。
- 真实生产线上 BLE OTA（`testRealBLEOnlineFirmwareUpdate`，生产 `stable.json`＋GitHub latest 双源、生产公钥与精确设备名 `BCD-A0B6` 断言）：为让 2.16 真正从官方前版发起线上升级，先用官方 `0.5.11` OTA 包写入 `ota_0`（SHA-256 核对一致）并写回升级前预读的 `otadata`（SHA-256 `4dd571d9…` 核对一致，原当前 `otadata` 另存 `otadata_after_local_ota.bin`），确认 `diag` 运行于 `ota_0 / fw=0.5.11/642`；开启广播并扫描确认仅 `BCD-A0B6` 后执行线上 OTA 至 **`0.5.12/643`（`ota_1`）**：耗时 **485.914s**，线上下载包 SHA-256 `401a5268…` 与本地正式包一致、设备签名验证通过、首启 `confirm()` 通过、`state=idle`。串口复核最新启动记录 `[348] reset=3(SW) slot=ota_1 fw=0.5.12/643`（无 panic），存储 `total/free`、`settings` 各项与用药 `planVersion=17` 字段与升级前完全一致，`auto_cfg=1`（自动旋转默认开启保留）、IMU 在线。2.06 本轮**未执行线上 OTA**，仍为官方 `0.5.11/642`（未刷机）。测试结束后 2.16 留在正式发布的 `0.5.12/643`（`ota_1`）、开关默认开启、蓝牙关闭，串口守护已退出且设备在 USB 总线上稳定在线。
- 微雪项目页：**本轮未修改微雪项目页**（用户明确决定不打断当前审核）；后台仍为已提交的 `0.5.11`「待审核」，公开页仍展示已发布的 `0.5.9`，不得写成 `0.5.12` 或 `0.5.11` 已在微雪公开。

v0.5.11 固件执行记录（固件专用更新，Studio 不动）：
- 版本与源码：设备固件统一为 `0.5.11 / build 642`（`fw_version.h` 单点版本源），tag `v0.5.11` 指向提交 `ca421a24cec5901101d0f5e1ee0c54c1cb62dff9`（前置素材提交 `765adf4`）；仅 2.16 新增首页 H1、W1 贴纸卡与通用五槽卡框架／汉诺塔贴纸入口卡、汉诺塔游戏页与静音 L3 限时通关特效（`BEECORD_HAS_HANOI` 仅桌面编入），2.06 同步版本号重建、无用药／汉诺塔／桌面新代码。Beecord Studio 保持 `0.5.10 / build 18`，不生成新 Appcast，BuzzLink 协议版本保持 `v0.6` 帧格式不变。发布说明 `docs/releases/v0.5.11.md` 新增，CHANGELOG 与 `README` 配图／功能文案同步更新。
- 本地门禁：固件宿主 `make -C firmware/test_host test` 本机 clang 与 `gcc-16` 均通过（553 checks 0 失败，汉诺塔模型 49,808 checks 0 失败）；SwiftPM `swift test` 411 项通过、12 项环境跳过、0 失败；固件清单工具测试 7/7 通过、Appcast 工具 17 项通过（3 项缺 Sparkle 工具按环境跳过）。开发主线代码的 scenes/themes/flows、ASan、双板串行构建核量与 L4 实机核心项验收记录见 [TESTING.md](TESTING.md) §2.29～§2.32。
- CI 与自动工作流隔离：`firmware-build` run `51470921476`（attempt 1，`completed success`，含双板普通与 signed A/B 四任务）与 `firmware-host-test` run `51470921568`（`completed success`）均在提交 `ca421a24cec5901101d0f5e1ee0c54c1cb62dff9` 上通过。本轮 `apps/` 目录相对推送前 `origin/main`（`b9e2d16`）**零改动**（diff 文件数为 0），用户明确决定“因为没有修改 app，可以考虑跳过 mac test”——据此跳过 `mac-test` 并取消已排队 run `51470921556`（最终 `conclusion=cancelled`，`run_attempt=2`，**不记为通过**，沿用 `0.5.9` 固件专用发布口径）；本地非 UI 的 SwiftPM `swift test`（411 项通过）与双板 BLE 本地／线上 OTA 实测仍完整执行。固件专用 tag 推送触发的 `studio-release` 自动运行处理为：run `51474815717`（最终 `conclusion=cancelled`，已核查签名/DMG/Generate appcast/Create draft release 步骤均未成功执行）；确认 GitHub 上无由它创建的 Release，Appcast 未改动。
- 本地生产构建与签名：双板在全新独立目录 `firmware/build/release-0.5.11-2.06`、`release-0.5.11-2.16` 严格串行构建（2.06 IDF v5.4.4，2.16 IDF v5.5.6），均 `BEECORD_OTA=ON` 配生产 RSA-3072 密钥，`idf.py secure-verify-signature` 验证 `Signature block 0` RSA 通过；`BEECORD_DIAG_TEST_COMMANDS=OFF`、`BEECORD_UI_INJECT=OFF`，2.16 `PM_ENABLE` 关闭；`sdkconfig` 与双板依赖锁哈希构建前后不变。2.06 OTA `beecord-0.5.11-esp32-s3-touch-amoled-2.06.bin` `1,904,640 B`（SHA-256 `bb20b10e…a1e8`，4MiB 槽余量 `2,289,664 B`），2.16 OTA `3,018,752 B`（SHA-256 `6b8ab995…2275`，槽余量 `1,175,552 B`）。USB 合并镜像由 `flasher_args.json` 四段（bootloader／分区表／签名应用／初始 otadata）组包，大小均 `12,656,640 B`（2.06 `d52f4c40…b112`、2.16 `b11ae4a9…40f7`），应用段与 OTA 包逐字节一致、段外 `0xFF` 填充、分区表与官方 0.5.10 合并包逐字节一致。`firmware-manifest.json` SHA-256 `3a8ee46437119ae293361dc54f0bd5021eeafb4dfa2322d99263cf43506fd27c`、`.sig` `93b1f67d4e07189a4f8398110b174e5ca7ee35844f336071a4e22670823a406a` 经 `validate_firmware_manifest.py` 与 CryptoKit 独立 Ed25519 验签通过，`SHA256SUMS.txt`（SHA-256 `addac60aae46e430f6a7c7ebfa8be379d2cba780807058fe51ca7288d00f5bcb`）覆盖其余 6 项资产。
- 切渠道前本地候选 OTA（先验证硬件可升级、数据不丢，再公开发布）：用同一生产 RSA 签名 OTA 包与生产 Ed25519 本地清单喂 `testRealBLEFirmwareUpdate`，每次只开目标板广播。2.06 官方 `0.5.9/640`（`ota_1`）→`0.5.11/642`（`ota_0`）耗时 **340.3s**；2.16 官方 `0.5.10/641`（`ota_1`）→`0.5.11/642`（`ota_0`）耗时 **486.0s**。两板首启健康确认通过，串口核对 SD 文件零丢失（2.06 9→9、2.16 98→98）、`storageTotal`／设置／用药计划字段不变、`diag` 新增复位均为 `reset=3(SW)` 无崩溃/WDT，另一块未升级板 `diag` 序号不变。测试后写回预读的 otadata 恢复原官方前版 `ota_1`（2.06 `0.5.9/640`、2.16 `0.5.10/641`）并复核数据完好，供线上 OTA 测试。
- 零空窗 Release 与镜像：draft Release 先传齐 **7 项固件资产**（4 个 BIN＋清单／签名＋`SHA256SUMS.txt`，GitHub API 元数据 `digest`/`size` 逐项核对一致）→ 受保护镜像 `modelscope-mirror.yml` run `51474947551` 以 `firmware_only=true` 完成 GitHub 全量下载与摘要核对后直传 ModelScope `v0.5.11/` → 在 Release 仍为 draft、`stable.json` 仍为 `0.5.10` 时，从 ModelScope 直连与自有 `/dl/s/studio/ms/v0.5.11/` 分别完整下载全部 7 项，逐字节等于本地构建并通过 `SHA256SUMS.txt`、清单结构与独立 Ed25519 验签；确认 `/dl/s/studio/ms/v0.5.11/` 302 指向 ModelScope 对应版本目录。随后公开 `v0.5.11` 为非 draft、非 prerelease 的 **Latest**，切换 ModelScope `channels/stable.json`／`.sig`，4 个公开 URL（ModelScope 直连与 `/dl/firmware/stable.json*`）均逐字节等于已签名清单（SHA-256 `3a8ee464…d27c` / `93b1f67d…406a`）。切换前线上 `0.5.10` `stable.json*` 与 `0.5.10` Appcast 已备份到 `build/channel-backup-pre-v0.5.11/`；`channels/appcast.xml` 在 ModelScope 与 `/dl/appcast.xml` 均保持 `0.5.10` 原字节（SHA-256 `6b5b1de7…e589`）。GitHub 资产经 API `Accept: application/octet-stream` 下载逐字节核验一致；浏览器式 `releases/latest/download` 本机 curl 探测结果如实记录于本地证据 `release_publish_report.json`（线上 OTA 实测走生产 `productionLoader` 双源并发加载已通过）。
- 双板真实生产线上 OTA（`testRealBLEOnlineFirmwareUpdate`，生产 `stable.json` + GitHub latest 双源加载、生产公钥与精确设备名断言）：切换生产 `stable.json` 后实测，2.16 从官方 `0.5.10/641`（`ota_1`，`BCD-A0B6`）→`0.5.11/642`（`ota_0`）耗时 **488.2s**，2.06 从官方 `0.5.9/640`（`ota_1`，`BCD-343A`）→`0.5.11/642`（`ota_0`）耗时 **333.1s**；包 SHA-256 均与本地生产包一致（2.16 `6b8ab995…2275`、2.06 `bb20b10e…a1e8`），首启健康确认 `idle` 通过。串口复核两板 SD 原文件零丢失且总数不变（2.16 98→98、2.06 9→9）、`storageTotal` 不变、设置项不变、2.16 用药 `planVersion/maxSeq/ackedSeq/oldestSeq/unsaved` 等字段不变、录音 `state=0` 空闲、无 `PANIC`/`WDT`/`BROWNOUT` 型复位，另一块板在测试期间无意外重启。两板最终均停留在已发布的 `0.5.11/642`（`ota.state=idle`）、蓝牙关闭，串口会话已释放。
- 微雪项目页：更新前用真实浏览器核实 **0.5.9 已公开发布**（公开页正文为 `0.5.9（build 640）`，后台 `待审核 0`、项目状态 `approved`／`已发布`；用户告知 0.5.9 已审核通过，与实测一致），无需撤回待审修改。上传套装保存在私有仓 `docs/beecord/waveshare-upload-11/`：更新封面为 H1 暖瓷主页版封面、`gallery-05` 为 H1 首格更新六宫格；因平台 `其他图片` 硬上限为 **5 张**，将原 `gallery-04`（与 `gallery-03` 高度重叠的转写特写）替换为新合成「贴纸小组件＋汉诺塔」六宫格（排版源随套装保存），`gallery-01/03/06` 保持原内容（06 同字节重传维持第 5 位）。正文新增首页 H1／贴纸小组件／汉诺塔说明并更新 `0.5.11` 发布段与配套 Studio 链接至已发布的 `0.5.10`（`/dl/s/waveshare/ms/v0.5.10/...`），一句话简介同步更新，分类与型号保持不变；双板 `0.5.11` 合并镜像分别上传并默认绑定各自型号（别名 `Beecord 0.5.11（…）`、2.16 带 `· 硬件预览`）。保存草稿出现 `草稿已保存到服务器。` 后重载，服务端 API 与 DOM 核验正文逐字一致、封面与 5 张图顺序和 ID 一致、两默认固件 `size`／`sha256`／`product_ids` 单型号绑定与本地一致（证据 `draft-top.png`、`draft-images.png`、`draft-firmware.png`）。随后勾选授权提交审核：页面确认 `已提交审核`，API `status_counts.pending` 增至 `1`，后台显示 `待审核`；**当前状态为「已提交审核，待官方审核」（不是已公开）**，公开页实测仍展示已发布的 `0.5.9`（提交证据 `submission-status.png`、`account-after-submit.png`，均已读图检查）。

v0.5.10 联合发布执行记录（App 与固件同版本）：
- 最终发布源码提交 `cabe0c918310cfadd27c83b63e7dbc575a3e48ac`（tag `v0.5.10`；前置提交：`8c6c2e5` Studio 播放位置补偿修复、`8337982` 版本与发布说明准备、`cabe0c9` 宿主测试 gcc 初始化告警修复、`fd13dac` 用药 `dropped` 误报修复）。Studio 为 `0.5.10 / build 18`，双板固件统一为 `0.5.10 / build 641`（统一版本以满足 tag、清单三地址与 ModelScope 目录一致规则），新增 `docs/releases/v0.5.10.md` 并更新 CHANGELOG、`README` 下载链接与 `studio-tech-design.md`。
- Studio 播放进度修复：`AVAudioEngineBackend.currentPosition()` 对实时 `playerTime` 分支减去实时读取的 `playerNode.outputPresentationLatency`（涵盖 `AVAudioUnitTimePitch` 缓冲前瞻与当前输出设备呈现延迟）并做非负钳制，暂停快照不二次扣减。本地回环实测（原样 `PlayerEngine` 经虚拟声卡回环，相关系数 0.992）`Progress.position` 与送达输出设备音频的时差由修复前约 `+0.11s` 收敛到 **平均 `+0.0095s`（std 4.6 ms）**；蓝牙耳机 `ACCENTUM Open` 上实测 `playerNode.outputPresentationLatency=0.3261s`（蓝牙设备 `0.2332s` + `timePitch` `0.0929s`）。蓝牙耳机上的用户主观听感确认留给用户复核，agent 未代听。
- 本地门禁：固件宿主 `test_host` 553 checks 0 失败（另用本机 `gcc-16` `-Wall -Wextra -Werror` 全量编译运行通过；`cabe0c9` 修复了 `fd13dac` 在 CI Linux gcc 下触发的 `missing-braces` 告警导致 run `51238343122` 失败的问题）；SwiftPM `swift test` 411 项通过、12 项环境跳过、0 失败；发布校验工具单测 24 项 OK（3 项环境跳过）。
- CI 与预检：`mac-test` run `51247676673`（首次 macOS runner 排满 15 分钟无 runner 被取消，重跑后 `completed success`）、`firmware-build` run `51247676619`、`firmware-host-test` run `51247676753`、生产预检 `app-update-release-check` run `51247739038`（`verify-key` 与 `sign-notarize-check` 均审批并通过，同样经历一次排队超时后重跑通过）全部通过；`studio-release` run `51251073810` 通过并完成签名、App/DMG 公证与 staple、Appcast 生成和 draft 创建；受保护镜像 `modelscope-mirror` run `51256259420` 以默认 10 资产模式（`firmware_only=false`）完成 GitHub 元数据 digest、`SHA256SUMS.txt` 与清单校验并直传 ModelScope `v0.5.10/`。
- 固件与资产：双板在全新独立构建目录用各自 IDF（2.06 v5.4.4／2.16 v5.5.6）和 `BEECORD_OTA=ON` 生产 RSA-3072 密钥本机构建，`secure-verify-signature` 通过；USB 合并镜像按 `flasher_args.json` 四段组包（该配方对 v0.5.9 官方 `-merged.bin` 逐字节复现验证一致，应用段与 OTA 包逐字节一致）。10 项资产齐全：`SHA256SUMS.txt`（SHA-256 `d1325eb1…24fb`）、`firmware-manifest.json`（`21f00c1a…4b22`）、2.06 OTA `1,904,640 B`（`d43732f2…401d`）、2.16 OTA `2,887,680 B`（`9e4b03fa…4855`）。本机上传遇到过一次 `uploads.github.com` 连接超时，改用按包重试并核对 GitHub `digest` 的脚本完成 7 项固件资产上传。
- 零空窗验收顺序：在 Release 仍为 draft、`channels/` 未动时，从 ModelScope 匿名完整下载全部 10 项资产并通过 `SHA256SUMS.txt` 与 `validate_firmware_manifest.py`；自有 `/dl/s/github/ms/v0.5.10/` 与 `/dl/s/studio/ms/v0.5.10/` 返回正确 302 目标且完整下载逐字节等于 ModelScope，`README` 链接 `/dl/s/docs/ms/v0.5.10/` DMG 一致；DMG `codesign` 与挂载后 App `codesign --deep --strict` 通过、挂载后 App `spctl` 与 `stapler validate` 通过、`spctl` 对 DMG 与 App 均评估为 `accepted`（`source=Notarized Developer ID`）；Appcast 经 `validate_appcast.py` 结构/版本 18/URL/长度校验，并用 CryptoKit 按生产 `SUPublicEDKey` 独立验签 DMG enclosure `edSignature`、按内嵌公钥独立验签远程清单 `Ed25519` 均通过（本机后续重跑 DMG/App `stapler validate` 时出现到 `api.apple-cloudkit.com` 的网络超时，CI 内 `stapler staple`+`validate` 已成功且本地 `spctl` 公证评估通过）。随后公开 `v0.5.10` 为 Latest（非 draft、非 prerelease、10 项资产），匿名 GitHub `releases/latest` 元数据与匿名下载 `/releases/latest/download/firmware-manifest.json` 及 `.sig` 均核对一致，GitHub 固定资产 URL 返回 `302 → 200`。
- 渠道：切换前线上 0.5.4 Appcast（`7b400bfa…d8f3`）与 0.5.9 `stable.json*`（`19c31a39…561c` / `03a733cc…4f27`）已备份到 `build/channel-backup-pre-v0.5.10/`。先切 `channels/stable.json` / `.sig`（ModelScope 与 `/dl/firmware/` 共 4 个公开 URL 逐字节等于已签名清单），OTA 后再切 `channels/appcast.xml`（SHA-256 `6b5b1de7…e589`，ModelScope `channels/appcast.xml` 与 `/dl/appcast.xml` 逐字节一致；enclosure `/dl/s/sparkle/ms/v0.5.10/Beecord-Studio-0.5.10-macos-arm64.dmg` 完整下载 28,700,345 B、SHA-256 `c9cd2070…220c` 与已验签 DMG 完全一致）。
- 2.16 线上 OTA：正式生产 `stable.json` 切换后、Appcast 切换前完成真实线上 BLE OTA，从官方 `0.5.9 / build 640`（`ota_0`，`BCD-A0B6`）升到 `0.5.10 / build 641`（`ota_1`），耗时 **470.754s**（`testRealBLEOnlineFirmwareUpdate` 确认 `0.5.10 / 641 / ota_1 / idle`，重启 boot 记录 `[293] reset=3(SW)`）；`settings` 完全一致、SD 卡 **70 项文件**全部保留（差集为空）、用药计划与计数保留（`storeEpoch=1, planVersion=17, buffered=8, maxSeq=10, ackedSeq=10, oldestSeq=3, dropped=2`，存量 `meta.dropped=2` 为修复前累计值、升级后未被重写且不再误加）。**2.06 本轮未执行实机线上 OTA**（按用户决定只测 2.16；2.06 已完成生产签名构建、`secure-verify-signature`、合并镜像/清单/SHA256SUMS 与固件 CI 验证，不能写成已做 2.06 OTA）。
- 生产 Studio 升级与复验：`/Applications/Beecord Studio.app` 通过真实 `检查更新…` Sparkle 菜单流程从 `0.5.4 / build 17`（PID 10748）自动下载、验签、安装并重启为 `0.5.10 / build 18`（新 PID 13124）；`SUFeedURL` 为 `https://beecord.beeuc.com/dl/appcast.xml`。升级后 `codesign --deep --strict` 通过、`spctl` 为 `accepted / source=Notarized Developer ID`；28 个基线 Library/Medication 文件 **28/28 字节不变**（无新增、无缺失、无修改）；两个 Keychain 条目（`apikey`、`transcription-apikey`）均存在；13 项偏好设置键全部保留（仅 Sparkle 自身的 `SULastCheckTime` 与 `NSWindow Frame SUUpdateAlert2` 更新）。随后再次点击 `检查更新…` 弹出 `You’re up to date! Beecord Studio 0.5.10 is currently the newest version available.`，已正常关闭弹窗回到主界面。
- 微雪项目页：**本轮未修改微雪项目页**（按用户决定不打断当前审核）；微雪公开页继续展示已发布的 0.5.8，0.5.9 修订仍为待官方审核状态，不得写成 0.5.10 已上微雪或已公开。

v0.5.9 固件执行记录：
- 源码提交 `0610d2d975b4afb93e03816abb3234116b9729eb`（tag `v0.5.9`；发布准备提交 `8d3ee44`）。双板固件为 `0.5.9 / build 640`：停止录音幂等与提示音独立任务（双板）、音频句柄单例复用与播音堆泄漏修复（双板）、2.16 音频 BSP 硬断言关闭与开麦失败回滚限次重试、2.16 桌面卡片装饰子项点击穿透修复、DCDC 电压轨守护与共享 I²C／PMIC 容错及 3.45V 低压停录兜底、电源历史 NVS 写失败回滚重试与 `saveErrors` 计数、2.16 PWR 2.5s 警告与松手取消、2.16 录音时长间距修正；熄屏省电方面，2.16 默认 `pm mode 1` 启用熄屏 LVGL 暂停与空闲约 3s 关麦（双参数同步不误重开、I²S TX 空闲静默），双板 `keyd` 空闲改为事件唤醒；**P2 芯片级轻睡因首拍轻睡致 USB Serial/JTAG 不可恢复断链已门禁关闭**（`LPM_P2_LIGHT_SLEEP_GATE_OPEN=0`），正式版 2.16 移除了 `sdkconfig.defaults` 中的 `PM_ENABLE`／`TICKLESS_IDLE`／`PM_PROFILING`。Studio 保持 `0.5.4 / build 17`，不生成新 Appcast 或 DMG。
- 本轮仅固件／文档变更，`apps/` 零改动，按用户批准方案跳过 mac-test（自动触发 run `51225914595` 已取消）。最终 `firmware-build` run `51225914669`、`firmware-host-test` run `51225914655` 均通过；双板在全新独立构建目录用各自 IDF（2.06 v5.4.4／2.16 v5.5.6）与 `BEECORD_OTA=ON` 生产 RSA-3072 密钥构建，`espsecure verify_signature --version 2`、合并 USB 镜像逐段校验（应用段与 OTA 包逐字节一致，拼法与 v0.5.8 官方合并包逐字节同构）、独立 Ed25519 清单验签、`validate_firmware_manifest.py` 与 7 项资产 `SHA256SUMS.txt`（SHA-256 `202d60be…d7c1`）均通过。
- Release 只包含双板 OTA／USB 镜像、清单／签名与校验文件共 7 项资产，已发布为 Latest（`2026-12-23T02:24:28Z`）。流程采用零空窗顺序：先建 draft 传 7 资产，受保护镜像 run `51227128629` 使用 `firmware_only=true` 完成 GitHub 全量下载、元数据与摘要校验后直传 ModelScope `v0.5.9/`；在 Release 仍为 draft、线上 `stable.json` 仍为 0.5.8 时即完成 `/dl/` 固定路径与 ModelScope 直连的 7 项资产完整下载、逐字节一致、`SHA256SUMS.txt`、清单与独立 Ed25519 验签（本机直连 GitHub 资产 CDN 因本地网络超时未下通，GitHub 侧字节由镜像 runner 全量下载核对与 Release 元数据 `digest` 双重确认），随后再将 Release 设为 Latest 并切换 `stable.json*`，保证用户一发现新版本，固定版本下载地址已全部就绪。
- 生产 `channels/stable.json*` 已切换到本次清单（SHA-256 `19c31a39…561c` / `03a733cc…4f27`），ModelScope 直连与 `/dl/` 均返回同字节；切换前线上 0.5.8 渠道已完整备份在 `build/channel-backup-pre-v0.5.9/`；`channels/appcast.xml` 在 ModelScope 与 `/dl/` 两侧均保持 v0.5.4 原字节（SHA-256 `7b400bfa…d8f3`）。
- 切渠道前双板本地生产签名 BLE OTA（本地候选清单喂包，不碰线上渠道）已从官方 0.5.8/618 全部通过：2.06 官方 0.5.8/618（`ota_0`）→0.5.9/640（`ota_1`）用 399.281s，2.16 官方 0.5.8/618（`ota_1`）→0.5.9/640（`ota_0`）用 580.536s；两板设置、既有 SD 文件与 2.16 用药计划（`planVersion=17`）均保留，测试录音全删净。随后双板完成真实生产线上 OTA：2.16 官方 0.5.8/618（`ota_1`）→0.5.9/640（`ota_0`）线上 OTA 用 **464.383s**（包 SHA-256 `500620d5…17ee9` 验签一致），确认 `ota_0 / 0.5.9 / 640 / idle`，`storageTotal=63833325568`、SD 70 项与用药计划 `v17`（`storeEpoch=1, maxSeq=10`）保留；2.06 官方 0.5.8/618（`ota_0`）→0.5.9/640（`ota_1`）线上 OTA 用 **330.695s**，确认 `ota_1 / 0.5.9 / 640 / idle`，设置与 SD 原 0 文件保留（录音与计划在各自升级后均另经 BLE INFO_GET/LIST 核验）。
- 微雪项目页：更新前核实 0.5.8 已公开（后台 `已发布`、公开页正文为 0.5.8，`待审核 0`）；直接更新正文版本段与双板 0.5.9 合并镜像（各自卡片默认绑定本型号新包，服务端 `sha256`／`size`／`product_ids` 与本地完全一致，重载后正文与标题简介持久化一致），页面确认 **`已提交审核，待官方审核`**（不是已公开；公开页继续展示已发布的 0.5.8）。证据在 `../docs/beecord/waveshare-upload-10/`；固件专用 tag 触发的 `studio-release` run `51226932751` 已取消，未修改 Appcast。

v0.5.8 固件执行记录：
- 源码提交 `21dac9b`（tag `v0.5.8`）。双板固件为 `0.5.8 / build 618`，2.16 修复录音列表清空／存储不可用／格式化后返回桌面或切页的 LVGL 行对象 use-after-free 崩溃（`desk_list.c` 清理列表时清空 `s_rows[]` 并加空指针保护）；保留 0.5.7 的 LVGL PSRAM 堆与主页日期调整；2.06 同步版本号重建；Studio 保持 `0.5.4 / build 17`，不生成新 Appcast 或 DMG。
- 本轮仅固件/文档变更，经用户确认跳过 mac-test（自动触发 run `50633204057` 已取消）。最终 `firmware-build` run `50633204126`、`firmware-host-test` run `50633204106` 均通过；双板生产 RSA 签名、合并镜像逐段校验、独立 Ed25519 清单验签、`validate_firmware_manifest.py` 与 7 项资产 `SHA256SUMS.txt`（SHA-256 `c2887d50…bd3e`）均通过。
- Release 只包含双板 OTA／USB 镜像、清单／签名与校验文件共 7 项资产，已发布为 Latest（`2026-12-20T13:52:45Z`）。受保护镜像 run `50633794305` 使用 `firmware_only=true` 完成 GitHub 下载、元数据与摘要校验后直传 ModelScope `v0.5.8/`；自有 `/dl/` 与 ModelScope 的 7 项资产均完成匿名完整下载和逐字节复核。
- 生产 `channels/stable.json*` 已切换到本次清单（SHA-256 `cb4000cd…8cfc` / `281d0f4d…c344`），旧渠道备份在 `build/channel-backup-pre-v0.5.8/`；`channels/appcast.xml` 保持 v0.5.4（SHA-256 `7b400bfa…d8f3`）。
- 双板真实线上 OTA：2.16 修复验证构建 factory 0.5.7/617→0.5.8/618 用 462.552s，确认 `ota_0 / 618 / idle`，`storageTotal`、1 条录音、用药计划 v17／4 条事件保留；2.06 官方 0.5.7/617→0.5.8/618 用 300.891s，确认 `ota_0 / 618 / idle`，5 条录音／10 个文件保留。
- 微雪项目页先撤回审核中的 0.5.7 修改（保留已发布版本），更新正文与双板 0.5.8 合并镜像默认映射（封面与 gallery 沿用 0.5.7 最新版），服务端预览大小／SHA-256／型号绑定与本地一致，页面确认**已提交审核，待官方审核**（不是已公开）。证据在 `../docs/beecord/waveshare-upload-09/`；固件专用 tag 触发的 `studio-release` run `50633214727` 已取消，未修改 Appcast。

v0.5.7 固件执行记录：
- 源码提交 `b330d0b`（tag `v0.5.7`）。双板固件为 `0.5.7 / build 617`，2.16 修复蓝牙／同步启动时内部 RAM 耗尽崩溃（LVGL 堆迁至 PSRAM，`lv_mem_esp.c`／`CONFIG_LV_USE_CUSTOM_MALLOC`），主页暖瓷／石墨日期 16px、时间／日期间距 16px；2.06 同步重建版本号；Studio 保持 `0.5.4 / build 17`，不生成新 Appcast 或 DMG。
- 最终 mac-test run `50626644492`、双板固件构建 run `50626644495`、固件宿主 run `50626644536` 均通过。双板生产 RSA 签名、合并镜像逐段校验、独立 Ed25519 清单验签、`validate_firmware_manifest.py` 与 7 项资产 `SHA256SUMS.txt`（SHA-256 `534d19ac…6b10`）均通过。
- Release 只包含双板 OTA／USB 镜像、清单／签名与校验文件共 7 项资产，已发布为 Latest（`2026-12-20T13:09:18Z`）。受保护镜像 run `50629326695` 使用 `firmware_only=true` 完成 GitHub 下载、元数据与摘要校验后直传 ModelScope `v0.5.7/`；自有 `/dl/` 与 ModelScope 的 7 项资产均完成匿名完整下载和逐字节复核。
- 生产 `channels/stable.json*` 已切换到本次清单（SHA-256 `819b9731…805d` / `4514e01e…26b`），旧渠道备份在 `build/channel-backup-pre-v0.5.7/`；`channels/appcast.xml` 保持 v0.5.4（SHA-256 `7b400bfa…d8f3`）。
- 双板真实线上 OTA：2.06 官方 0.5.6/616→0.5.7/617 用 299.013s，确认 `ota_1 / 617 / idle`，5 条录音／10 个文件与存储总量保留；2.16 从修复验证构建 factory 0.5.6/616→0.5.7/617 用 462.136s，确认 `ota_0 / 617 / idle`，`storageTotal`、用药计划 v17／4 条事件与 1 条录音保留。
- 微雪项目页先撤回审核中的 0.5.6 修改（保留已发布版本），更新正文、封面、gallery-05 与双板 0.5.7 合并镜像默认映射，服务端预览大小／SHA-256／型号绑定与本地一致，页面确认**已提交审核，待官方审核**（不是已公开）。证据在 `../docs/beecord/waveshare-upload-08/`；固件专用 tag 触发的 `studio-release` run `50626654285` 已取消，未修改 Appcast。

v0.5.6 固件执行记录：
- 源码提交 `f24ad78`（tag `v0.5.6`）。双板固件为 `0.5.6 / build 616`，新增 2.16 暖瓷／石墨双主题、设置首行“外观”与 NVS 持久化，修复桌面换肤栈溢出与 LVGL 任务写 NVS 断言；Studio 保持 `0.5.4 / build 17`，不生成新 Appcast 或 DMG。
- 最终 mac-test run `50619358556`、双板固件构建 run `50619358578`、固件宿主测试 run `50619358561` 均通过。双板生产 RSA 签名、独立 Ed25519 清单验签、`validate_firmware_manifest.py` 和 7 项资产 `SHA256SUMS.txt`（SHA-256 `2d11f978…81da`）均通过。
- Release 只包含双板 OTA／USB 镜像、清单／签名和校验文件共 7 项资产，已发布为 Latest（`2026-12-20T11:57:36Z`）。受保护镜像 run `50622014886` 使用 `firmware_only=true` 完成 GitHub 下载、元数据与摘要校验后直传 ModelScope `v0.5.6/`；自有 `/dl/` 与 ModelScope 的 7 项资产均完成匿名完整下载和逐字节复核。
- 生产 `channels/stable.json*` 已切换到本次清单（SHA-256 `9180c3e9…a374` / `e5c3fe73…5c64`），旧渠道备份在 `build/channel-backup-pre-v0.5.6/`；`channels/appcast.xml` 保持 v0.5.4（SHA-256 `7b400bfa…d8f3`）。
- 2.06 真实线上 OTA（0.5.5→0.5.6）耗时 302.589s，确认 `0.5.6 / 616 / ota_0 / idle`，5 条录音／10 个文件与存储总量保留。2.16 首轮在保留的 P3 主题测试固件（factory 0.5.5/615）上完整传输并首次验签通过，但 FW_APPLY 阶段 `esp_ota_set_boot_partition` 二次 RSA 验签因内部 RAM 分配失败返回 4500 storage_error；恢复正式 0.5.5 到 factory（保留 NVS）后继续线上 OTA，续传至 2,887,680 字节并完成双次 RSA 验签和首启确认，耗时 13.464s，最终 `0.5.6 / 616 / ota_0 / idle`，`storageTotal` 与用药计划 v17／4 条事件保留。该二次验签内存余量问题列为 0.5.6 主题版的后续优化项。
- 微雪项目页已更新封面、gallery-05／06、正文与双板 0.5.6 合并镜像默认映射，服务端预览大小／SHA-256／型号绑定与本地一致，页面确认**已提交审核，待官方审核**（不是已公开）。证据在 `../docs/beecord/waveshare-upload-07/`；固件专用 tag 触发的 `studio-release` run `50619374457` 已取消，未修改 Appcast。

v0.5.5 固件执行记录：
- 诊断功能源码提交 `64c085c`，发布准备提交 `4837b94`（tag `v0.5.5`）。双板固件为 `0.5.5 / build 615`，新增 `docs/releases/v0.5.5.md` 并更新 CHANGELOG；Studio 保持 `0.5.4 / build 17`，不生成新 Appcast 或 DMG。
- 最终 mac-test run `50588867734` 与双板固件构建 run `50588867807` 均通过；诊断功能宿主 CI run `50588693261` 通过。双板生产 RSA 签名、独立 Ed25519 清单验签、`validate_firmware_manifest.py` 和 7 项资产 `SHA256SUMS.txt` 均通过。
- Release 只包含双板 OTA／USB 镜像、清单／签名和校验文件共 7 项资产。镜像 run `50591144954` 使用新增 `firmware_only=true` 流程完成 GitHub 下载、元数据与摘要校验后直传 ModelScope `v0.5.5/`；自有 `/dl/` 与 ModelScope 均完成匿名完整下载和逐字节复核。
- 生产 `channels/stable.json*` 已切换到本次清单（SHA-256 `49926d0c…ece9` / `685427c7…9f34`），旧渠道备份在 `build/channel-backup-pre-v0.5.5/`；`channels/appcast.xml` 保持 v0.5.4（SHA-256 `7b400bfa…d8f3`）。
- 2.16 与 2.06 的本地签名 BLE OTA 分别用 359.392s、302.680s 完成且零失败；2.16 本地首启 INFO 为 `0.5.5 / 615 / ota_1 / idle`，用药计划 v17 与 4 条事件保留。
- 固件专用 tag 触发的 `studio-release` run `50591846850` 已取消，未生成新的 App 资产或修改 Appcast。线上测试重连／首启确认逻辑修复提交为 `650154b`，完整 SwiftPM 407 项通过（12 项环境跳过），后续 mac-test run `50592954188` 全绿。
- 生产 Studio 线上更新链复验通过：2.16 从 `0.5.2 / build 614` 升到 `0.5.5 / build 615`，耗时 362.348s；最终 INFO 为 `ota_1 / idle`，存储总容量不变、用药计划 v17 与 4 条事件保留，录音保持 idle，启动诊断历史可读。证据在 `build/verify-v0.5.5/production-ota-retest-2.16.log` 与 `retest-final-*`。

v0.5.4 执行记录：
- 修复 Studio UI 设计系统硬编码并统一复用共享组件（源码提交 `a6c052d`），修复 `DSInlineProgress` 原生进度无障碍值（`bb9d68c`）；最终发布源码提交 `bb9d68c`（tag `v0.5.4`）。Studio 为 `0.5.4 / build 17`，设备固件保持 `0.5.2 / build 614`，新增 `docs/releases/v0.5.4.md` 并更新 CHANGELOG。
- 本地 SwiftPM 测试通过；本地完整 Studio UI 套件验证了设置、控制台、设备与用药用例（`AccessibilityAuditUITests` 在本机环境报 audit timeout，由 CI 复核）。最终 mac-test run `50513348092` 全绿。
- 生产预检 run `50513355757`（`verify-key` 与 `sign-notarize-check`）通过；正式签名与公证构建 run `50513796271` 通过；受保护镜像 run `50514336997` 完成 GitHub 下载、元数据与摘要校验后直传 ModelScope `v0.5.4/`。
- 本机从 `/dl/` 完整下载全部 10 项并通过 `shasum -a 256 -c SHA256SUMS.txt`（`SHA256SUMS.txt` SHA-256 `3a6fe20c…fa02`）；DMG 通过 `codesign --verify --deep --strict`、`spctl`（Notarized Developer ID，Linlin Li `6GQ38A2KSP`）、DMG/App `stapler validate`；appcast 结构、版本 17、固定 URL、长度与独立 Ed25519 验签通过；固件清单 `validate_firmware_manifest.py` 与独立 Ed25519 验签通过；固件 BIN、清单与签名与 v0.5.2 同字节。
- 生产渠道：`channels/appcast.xml` 切换为 v0.5.4（SHA-256 `7b400bfa…d8f3`）；`channels/stable.json*` 保持 0.5.2 原始字节；直连 ModelScope 与 `/dl/` 返回同字节，旧渠道备份在 `build/channel-backup-pre-v0.5.4/`。
- 生产 App：`/Applications/Beecord Studio.app` 通过 Sparkle 从 0.5.3 / build 16 实际发现 0.5.4 发布说明、下载、安装并重启为 0.5.4 / build 17（首次下载中断后重试成功）；安装后版本、签名、公证与 staple 复核通过；公开 `v0.5.4` 已发布为 Latest Release（`2026-12-19T17:16:00Z`，10 项资产）。

v0.5.3 执行记录：
- PR #33 合入设备用药事件序号回退时游标重拉修复；最终发布源码提交 `6a95cfd`（tag `v0.5.3`）。Studio 为 `0.5.3 / build 16`，设备固件保持 `0.5.2 / build 614`，新增 `docs/releases/v0.5.3.md` 并更新 CHANGELOG。
- 最终源码 mac-test run `50340846228`、生产预检 run `50340868342`（首次两任务因 macOS runner 排队超时取消，重跑后 `verify-key` 与 `sign-notarize-check` 通过）、正式签名与公证构建 run `50348461286` 均通过；本地 SwiftPM 407 项通过（12 项跳过）与 Studio 构建通过。
- 受保护镜像 run `50349621999` 在 runner 内下载并核对 GitHub Release 元数据、`SHA256SUMS.txt` 与固件清单后直传 ModelScope `v0.5.3/`；本机从 `/dl/` 完整下载全部 10 项并通过 `shasum -a 256 -c SHA256SUMS.txt`。
- 固件 BIN、`firmware-manifest.json` / `.sig` 与 v0.5.2 同字节（清单 SHA-256 `e45e15bd…8824`，签名 `94e70975…7b6`），固件保持 0.5.2 / build 614，不重复执行双板 OTA；`validate_firmware_manifest.py` 通过。
- App/DMG 验收：镜像 DMG 通过 `codesign --verify --deep --strict`、`spctl`（Notarized Developer ID，Linlin Li `6GQ38A2KSP`）、DMG/App `stapler validate`；appcast 结构、版本 16、固定 URL 与长度校验通过，enclosure Ed25519 独立验签通过。
- 生产渠道：`channels/appcast.xml` 切换为 v0.5.3（SHA-256 `b0264b06…0db3`）；`channels/stable.json*` 保持 0.5.2 原始字节未重写；直连 ModelScope 与 `/dl/` 均返回同字节，旧渠道备份在 `build/channel-backup-pre-v0.5.3/`。
- 生产 App：`/Applications/Beecord Studio.app` 通过 Sparkle 从 0.5.2 / build 15 实际发现 0.5.3 发布说明、下载、安装并重启为 0.5.3 / build 16；安装后版本、签名、公证、staple 复核通过，再次检查显示“You're up to date!”。公开 `v0.5.3` 已发布为 Latest Release（`2026-12-18T17:30:01Z`，10 项资产）。


v0.5.2 执行记录：
- PR #31 合入录音库多选与本地批量删除，PR #32 合入 2.16 用药提醒熄屏修复；最终发布源码提交 `51086f6`（tag `v0.5.2`）。Studio 为 `0.5.2 / build 15`，双板固件为 `0.5.2 / build 614`，新增 `docs/releases/v0.5.2.md` 并更新 CHANGELOG。
- 最终源码 mac-test run `50328316918`、生产预检 run `50328386293`（`verify-key` 复跑与 `sign-notarize-check`）、正式签名与公证构建 run `50333782257` 均通过；双板固件构建 run `50328316707` 全绿；本地 `test_host` 553 checks、固件清单校验 7 项与双板 `sim flows` 通过。
- `studio-release.yml` 生成 draft Release 后合并完整 10 项资产；受保护镜像 run `50336659040` 在 runner 内下载并逐项核对 GitHub Release 元数据、`SHA256SUMS.txt` 与固件清单后直传 ModelScope `v0.5.2/`。本机 GitHub 直链下载因网络过慢停止（按用户决定改走镜像验收）；从 `beecord.beeuc.com/dl/` 完整下载全部 10 项并执行 `shasum -a 256 -c SHA256SUMS.txt` 全部通过。
- 双板固件正式镜像：2.16 `beecord-0.5.2-esp32-s3-touch-amoled-2.16.bin` 2,166,784 B，SHA-256 `8cf3e262…ba3f`；2.06 `beecord-0.5.2-esp32-s3-touch-amoled-2.06.bin` 1,773,568 B，SHA-256 `24aa0ff4…c32b`；2.16/2.06 USB 合并镜像 SHA-256 分别为 `05f272fc…aa66`、`22836084…c75a`。双板镜像均通过生产 RSA-3072 签名验证；`firmware-manifest.json`（SHA-256 `e45e15bd…8824`）通过 `validate_firmware_manifest.py` 与独立 Ed25519 验签。
- App/DMG 验收：从镜像下载的 DMG 通过 `codesign --verify --deep --strict`、`spctl`（`Notarized Developer ID`，Linlin Li `6GQ38A2KSP`）与 DMG/App `stapler validate`；appcast 结构、版本 15、固定 URL 与长度校验通过，enclosure 的 Ed25519 签名独立验签通过。
- 双板真实 BLE OTA（0.5.1 → 0.5.2）：2.16 从 `ota_1 / build 613` 升到 `ota_0 / build 614 / idle`，存储容量与占用不变、用药计划 v17 与 2 条事件保留；2.06 从 `ota_1 / build 613` 升到 `ota_0 / build 614 / idle`，4 条既有录音与存储用量不变。升级前 2.06 NVS/otadata 备份在 `~/beecord-artifacts/nvs-2.06-20261218-pre-v052-206.bin`、`otadata-2.06-20261218-pre-v052-206.bin`。
- 生产渠道：`channels/appcast.xml` 切换为 v0.5.2（SHA-256 `084a458c…45c8`），`channels/stable.json` / `.sig` 更新为双板 0.5.2 / build 614 清单（`e45e15bd…8824` / `94e70975…7b6`）；直连 ModelScope 与 `/dl/appcast.xml`、`/dl/firmware/stable.json*` 返回同字节，切换前旧渠道备份在 `build/channel-backup-pre-v0.5.2/`。
- 生产 App：`/Applications/Beecord Studio.app` 通过 Sparkle 菜单发现 0.5.2 发布说明，完成下载、验签、安装并重启为 `0.5.2 / build 15`；安装后版本号、归档、公证与 staple 复核通过，再次检查显示“You're up to date!”。公开 `v0.5.2` 已发布为 Latest Release（`2026-12-18T16:25:19Z`，10 项资产）。

v0.5.1 执行记录：
- 最终发布源码 mac-test run `50092676018`、生产预检 run `50097898759`、正式签名与公证构建 run `50101636292` 均通过；双板固件构建 run `50086987986` 通过。
- 受保护镜像 run `50104316921` 已将全部 10 项资产从 GitHub 直传 ModelScope，runner 逐项核对大小和 SHA-256；本机通过 `/dl/` 与 ModelScope 完整下载全部 10 项并逐字节复核一致。匿名 GitHub 下载在本机持续超时，不记为通过；GitHub runner 已完成认证全量下载与摘要校验。
- 双板均已完成 0.5.0 → 0.5.1 的真实 BLE OTA 和首启健康确认：2.16 为 `ota_0 / idle` 且有 17 条录音，2.06 为 `ota_1 / idle` 且 4 条录音及元数据不变。
- 生产 appcast 与 stable channel 已切换到 0.5.1，直连与 `/dl/` 返回的原始字节一致。当前生产 Studio 仍为 0.5.0 / build 13；由于远程桌面无法将 App 前置，真实 Sparkle 界面升级尚未完成，不记为通过。

历史版本执行记录：
- v0.5.0 的最终 mac-test run `50052868710`、生产预检 run `50032639417`、正式构建 run `50057980223`、镜像 run `50070730020` 均通过；真实生产 0.4.7 已完成发现、下载、验签、安装和重启为 0.5.0，167 个录音库文件、4 项设置和两个 Keychain 条目保持完整。
- v0.4.6 生产预检 run `49495046498`、正式构建 run `49496057119`、完整 mac-test run `49495039052` 均通过；App 与 DMG 均为 `Accepted`。
- v0.4.7 生产预检 run `49507410469`、正式构建 run `49508818833`、完整 mac-test run `49507403165` 均通过；App 与 DMG 均为 `Accepted`。
- 两版的 10 项资产均已完成 GitHub 与 ModelScope 下载校验，远程字节与版本目录一致，独立验签通过。
- 已从公开生产 0.4.6 完成到 0.4.7 的发现、下载、验签、安装和重启；新版再次检查显示已是最新版本。
  三条录音及 10 个文件完整保留，设备页均显示已校验，详见 [TESTING.md](TESTING.md)。

## 1. 发布边界

- 本次生产 N 为 `v0.5.3 / build 16`，N+1 为 `v0.5.4 / build 17`，均已发布并完成验收。
- 本版仅更新 Studio，设备固件保持 `0.5.2 / build 614`；固件镜像、`firmware-manifest.json` / `.sig` 与 stable channel 保持上一版原始字节。
- 生产 App 使用 `com.beeuc.beecord.studio`，生产 Sparkle 公钥与受保护的 `SPARKLE_ED25519_PRIVATE_KEY` 配对。
- 0.5.0 起生产 feed 为 `https://beecord.beeuc.com/dl/appcast.xml`，固定 302 到 ModelScope
  `channels/appcast.xml`。0.4.7 继续使用原 ModelScope feed，两个入口必须读取同一份签名 XML。
- 生产密钥轮换宽限期使用 Sparkle 默认值（20 天）；staging 的 60 秒仅用于演练。
- App、DMG 必须使用受保护的生产 Apple Developer ID 身份签名，具体身份由发布环境配置提供。
  DMG 本体必须在公证前完成签名，才能支持密钥轮换时的 Developer ID 回退验证。
- 签名私钥只经 `studio-app-update-production` Environment 的 Secret 和标准输入使用。
  明文私钥、备份口令和恢复明文不得进入仓库、日志、Release、镜像或命令行参数。
- 正式发布的验收证据见 [APP_UPDATE_PLAN.md §12](APP_UPDATE_PLAN.md#12-pr4-实收与修复记录2026-12-15)
  和 [TESTING.md](TESTING.md)。

## 2. 准备版本与生产预检

1. 更新 `apps/mac/BeecordStudio.xcodeproj/project.pbxproj` 中的
   `MARKETING_VERSION=0.5.4` 和 `CURRENT_PROJECT_VERSION=17`（已准备）；设备固件保持 `0.5.2 / build 614` 不改。
2. 新增 `docs/releases/v0.5.4.md`，说明 UI 设计系统一致性修复、关于页官网地址、macOS 15+ / arm64 要求、固件保持 0.5.2 / build 614、
   数据兼容性和已知限制。提交并 push 版本、发布说明和本流程文档。
3. 执行生产预检：

   ```bash
   gh workflow run app-update-release-check.yml
   ```

4. 在 Actions 中分别批准 `verify-key` 和 `sign-notarize-check` 的
   `studio-app-update-production` 部署，确认：
   - 生产 Sparkle 私钥与 App 的 `SUPublicEDKey` 匹配，并通过独立验签；
   - Apple Developer ID、分层签名、App／DMG 公证和 staple 通过；
   - DMG 本体通过 Developer ID 验证。
5. 预检只生成短期 CI artifact，不创建 Release、不改变 feed，也不代替正式构建。

## 3. 创建 tag 与 draft Release

1. 确认版本和预检通过后，创建并推送 tag：

   ```bash
   git tag -a v0.5.4 -m 'Beecord Studio v0.5.4'
   git push origin v0.5.4
   ```

2. `studio-release.yml` 校验 tag 版本、递增 build 和发布说明，构建生产 App，完成：
   - ASR 运行时、Sparkle helper、framework 和主 App 的分层签名；
   - DMG 的 Developer ID 签名；
   - App 与 DMG 的 Apple 公证、staple 和 Gatekeeper 检查；
   - 使用生产 Sparkle 私钥生成 appcast 和内嵌 Markdown 说明。
3. 批准 `studio-app-update-production` 部署。CI 先创建 **draft Release**。
4. 最终 DMG 字节固定后，不再修改 DMG；若任何字节改变，必须重新签名、公证并生成 appcast 和摘要。

## 4. 合并完整资产

本版仅更新 Studio：Studio 为 **0.5.4 / build 17**，双板固件保持 **0.5.2 / build 614**，需要以下 **10 项资产**：

| 数量 | 资产 | 用途 |
|---|---|---|
| 1 | `Beecord-Studio-0.5.4-macos-arm64.dmg` | Apple silicon、macOS 15+ 的 Studio 安装包 |
| 1 | `appcast.xml` | Sparkle 的版本、下载地址、系统要求和 EdDSA 签名 |
| 1 | `Beecord-Studio-0.5.4-macos-arm64.md` | 内嵌到 appcast 的同 basename 发布说明 |
| 1 | `beecord-0.5.2-esp32-s3-touch-amoled-2.06.bin` | 2.06 OTA 应用程序镜像（沿用 v0.5.2） |
| 1 | `beecord-0.5.2-esp32-s3-touch-amoled-2.16.bin` | 2.16 OTA 应用程序镜像（沿用 v0.5.2） |
| 1 | `beecord-0.5.2-esp32-s3-touch-amoled-2.06-merged.bin` | 2.06 USB 合并烧录镜像（沿用 v0.5.2） |
| 1 | `beecord-0.5.2-esp32-s3-touch-amoled-2.16-merged.bin` | 2.16 USB 合并烧录镜像（沿用 v0.5.2） |
| 1 | `firmware-manifest.json` | 双板三地址固件清单（与 v0.5.2 同字节） |
| 1 | `firmware-manifest.json.sig` | 固件清单的 Ed25519 签名（与 v0.5.2 同字节） |
| 1 | `SHA256SUMS.txt` | 其余 9 项资产的 SHA-256 |

仅 Studio 更新时，App 版本与固件版本不同：固件 BIN 文件名、清单 URL 与 stable channel 继续使用固件版本 0.5.2，不得改名为 0.5.4；Release tag 与镜像目录使用 App 版本 `v0.5.4/`。

**固件清单和签名必须保留**，否则现有 Studio 的 `releases/latest` 回退入口会失效。
`channels/stable.json` 和 `.sig` 必须与本次清单原始字节一致，并经自有入口与 GitHub 回退分别复核。
双板的 OTA 应用包与 USB 合并包不能改名混用。清单 `image.urls` 必须依次为自有入口、ModelScope、GitHub，
使用 `tools/validate_firmware_manifest.py` 校验双板、固定版本路径、大小和 SHA-256。

固件发生变化时，必须完成双板独立构建、签名、硬件升级验收，再更新固件清单和 stable 渠道；
不得以 App 版本号代替固件版本号。双板分别用对应 IDF 版本、`BEECORD_OTA=ON` 与生产 RSA-3072 固件签名密钥构建 OTA 应用包；
USB 合并镜像由该版本 bootloader、分区表、签名应用和初始 `otadata` 逐段组成并校验应用段与 OTA 包逐字节一致；
固件清单由生产 Ed25519 清单密钥签名并通过 `tools/validate_firmware_manifest.py` 校验。

## 5. 验收 draft 与镜像

1. 下载 draft 的全部资产，执行 `shasum -a 256 -c SHA256SUMS.txt`，不能只检查部分文件。
2. 验证：
   - App 与 DMG 的 Developer ID、Apple `Accepted`、staple 和 Gatekeeper；
   - appcast 的 bundle id、build 17、arm64、macOS 15+、自有固定 URL 和文件长度；
   - 使用生产公钥验证 feed 和 DMG 的 EdDSA 签名，以及 DMG 的 Apple Developer ID。
3. 全新安装生产 App，检查版本与 build，复核录音库、设备列表、设置、Keychain 和下载目录书签。
4. 将同一批资产上传到 ModelScope `v0.5.4/`。默认运行 `gh workflow run modelscope-mirror.yml -f tag=v0.5.4`，
   由受保护的 GitHub runner 完整下载、核对 Release 摘要与校验文件后直传固定版本目录；工作流从 `firmware-manifest.json`
   读取固件版本与 build 校验固件资产，不使用 `--sync`，避免删除历史文件。本机随后通过 `beecord.beeuc.com/dl/` 完整下载，
   本机 CLI 镜像方式仅作为恢复路径。
5. 匿名完整下载 GitHub、ModelScope 与自有入口三侧资产，复核 302 目标、SHA-256、同字节、appcast 签名和镜像一致性。
6. 校验双板固件清单与 v0.5.2 原始字节一致、三地址顺序、大小和摘要有效；latest Release 保留清单与签名供回退。
   本版固件未变化，不重复执行双板 OTA；须复核既有 v0.5.2 固件资产与 stable channel 未受影响。

## 6. 正式发布与开启 feed

1. draft 和镜像均验收通过后，将 `v0.5.4` 发布为 Latest Release。
2. 最后把同一份 v0.5.4 appcast 写入 ModelScope `channels/appcast.xml`，这一步才开启生产自动更新；
   原 ModelScope feed 与自有 `/dl/appcast.xml` 必须返回同字节 XML。固件清单未变化，`channels/stable.json*` 保持原字节，不重新写入。
3. 从生产 0.5.3 / build 16 通过原 feed 实际发现、下载、验签、安装并重启为 0.5.4 / build 17，确认 enclosure 经过
   `/dl/s/sparkle/ms/v0.5.4/`。新版再次检查必须走 `/dl/appcast.xml` 并显示“已是最新版本”。
4. 复核录音库、设置、Keychain 项、下载目录书签和设备列表，并确认设备页仍可发现双板 0.5.2 / build 614 固件；任何一项失败都先停止推送并保留固定版本资产。

## 7. 公开 N→N+1 验收

**0.5.4 / build 17 已发布并完成生产升级验收。**

1. `v0.5.4 / build 17` 已发布为 Latest，设备固件仍为 0.5.2 / build 614；生产 appcast 已切换为本次原始字节，固件 stable 渠道保持 v0.5.2 同字节并完成直连／自有入口复核。
2. 镜像 runner 完成 GitHub 全量下载、元数据和摘要校验后直传 ModelScope；本机通过 `/dl/` 完整下载 10 项资产并逐项校验通过；固件未变化，不重跑双板 OTA，既有 2.16 / 2.06 仍为 `ota_0 / build 614 / idle`。
3. 生产 Studio 已通过 Sparkle 从 0.5.3 / build 16 实际发现、下载、验签、安装并重启为 0.5.4 / build 17；安装后版本、签名、公证与 staple 复核通过。

**0.5.3 / build 16 已发布并完成生产升级验收。**

1. `v0.5.3 / build 16` 已发布为 Latest，设备固件仍为 0.5.2 / build 614；生产 appcast 已切换为本次原始字节，固件 stable 渠道保持 v0.5.2 同字节并完成直连／自有入口复核。
2. 镜像 runner 完成 GitHub 全量下载、元数据和摘要校验后直传 ModelScope；本机通过 `/dl/` 完整下载 10 项资产并逐项校验通过；固件未变化，不重跑双板 OTA，既有 2.16 / 2.06 仍为 `ota_0 / build 614 / idle`。
3. 生产 Studio 已通过 Sparkle 从 0.5.2 / build 15 实际发现、下载、验签、安装并重启为 0.5.3 / build 16；新版再次检查显示已是最新。

**0.5.2 / build 15 与双板固件 0.5.2 / build 614 已发布并完成生产升级验收。**

1. `v0.5.2 / build 15` 已发布为 Latest，双板固件为 0.5.2 / build 614；生产 appcast 与 stable channel 已切换到本次原始字节并完成直连/自有入口复核。
2. 双板真实 BLE OTA 与首启健康通过（2.16 与 2.06 均为 `ota_0 / build 614 / idle`），存储与录音保留；本地通过 `/dl/` 完整下载 10 项资产并逐字节校验通过，GitHub 直链下载按用户决定跳过，由镜像 runner 完成认证全量下载与摘要校验。
3. 生产 Studio 已通过 Sparkle 从 0.5.1 / build 14 实际发现、下载、验签、安装并重启为 0.5.2 / build 15；新版再次检查显示已是最新。

**0.5.1 / build 14 已发布；0.5.0 → 0.5.1 生产 App 升级仍待可操作桌面复核。**

1. `v0.5.1 / build 14` 已发布为 Latest，双板固件为 0.5.1 / build 613，生产 Appcast 与 stable channel 原始字节已复核。
2. 双板真实 BLE OTA 与首启健康通过，录音保留；`/dl/` 与 ModelScope 的 10 项资产完整下载一致。
3. 生产 Studio 仍为 0.5.0 / build 13，当前远程桌面无法将 App 前置，Sparkle 界面升级待可操作桌面复核，不记为完成。

**0.4.7 → 0.5.0 已完成正式资产与生产升级验收。**

1. `v0.5.0 / build 13` 已发布为 Latest，生产构建、签名、公证、镜像和验签结果见文首。
2. 真实 0.4.7 已从原生产 feed 完成发布说明、下载、EdDSA 验签、安装和重启，升级为 0.5.0 / build 13；新版再次检查使用自有 feed 并显示已是最新。
3. 167 个录音库文件的大小与 SHA-256 全部一致，4 项设置、两个 Keychain 条目和默认下载目录配置保持一致。公开统计记录到 `sparkle` 来源的实际文件下载。

以下为上一轮已完成记录：

1. `v0.4.7 / build 12` 已发布，生产构建、签名、公证、镜像和验签结果见文首。
2. 生产 0.4.6 已实际完成发现、发布说明、下载、验签、安装和重启，升级为 0.4.7 / build 12。
3. 三条录音及 10 个文件哈希、设置、Keychain 条目存在性、bundle id 和 feed URL 保持一致。
   生产环境使用默认容器下载目录，没有自定义安全作用域书签被覆盖。
4. Issue #25 的最终 stable 验收项已完成。若后续版本验收失败，恢复上一份已验签 appcast，保留固定版本 DMG，
   再决定修复或停止推送，不把未通过版本写成已支持。

## 8. 回退与密钥管理

- 保留每个固定版本目录的 DMG、Markdown、appcast 和摘要，不使用可变的 `latest.bin`。
- 需要停止推送时，恢复上一份已验签 appcast，保留已发布 DMG 供已读 feed 的用户下载。
- 生产 Sparkle 私钥的加密备份和备份口令分开保管；定期核对恢复能力和公钥一致性。
- 私钥丢失时，用新私钥签署新版 DMG 和 appcast，新版 App 内置新公钥，并保持 Apple Developer ID 不变。
  通过 Developer ID 回退验证完成轮换；两套签名身份同时失效时，提供带新公钥的手动恢复版本。
