# Beecord Studio 正式发布流程

> 状态：**v0.4.6 / build 11 与 v0.4.7 / build 12 已发布，生产 appcast 指向 v0.4.7；公开 N→N+1 验收完成，Issue #25 已完成**。
> 本文是生产发布操作清单；staging 版本、密钥和 feed 仅用于验证，不进入正式发布。

本次执行记录：
- v0.4.6 生产预检 run `49495046498`、正式构建 run `49496057119`、完整 mac-test run `49495039052` 均通过；App 与 DMG 均为 `Accepted`。
- v0.4.7 生产预检 run `49507410469`、正式构建 run `49508818833`、完整 mac-test run `49507403165` 均通过；App 与 DMG 均为 `Accepted`。
- 两版的 10 项资产均已完成 GitHub 与 ModelScope 下载校验，生产 feed 指向 v0.4.7，远程字节与版本目录一致，独立验签通过。
- 已从公开生产 0.4.6 完成到 0.4.7 的发现、下载、验签、安装和重启；新版再次检查显示已是最新版本。
  三条录音及 10 个文件完整保留，设备页均显示已校验，详见 [TESTING.md](TESTING.md)。

## 1. 发布边界

- 本次首个生产 N 为 `v0.4.6 / build 11`，N+1 为 `v0.4.7 / build 12`，均由受保护的正式构建生成。
- 生产 App 使用 `com.beeuc.beecord.studio`，生产 Sparkle 公钥与受保护的 `SPARKLE_ED25519_PRIVATE_KEY` 配对。
- 生产 feed 为
  `https://www.modelscope.cn/models/zhongmou/beecord-releases/resolve/master/channels/appcast.xml`。
- 生产密钥轮换宽限期使用 Sparkle 默认值（20 天）；staging 的 60 秒仅用于演练。
- App、DMG 的 Apple 签名身份为 `Developer ID Application: Linlin Li (6GQ38A2KSP)`。
  DMG 本体必须在公证前完成签名，才能支持密钥轮换时的 Developer ID 回退验证。
- 签名私钥只经 `studio-app-update-production` Environment 的 Secret 和标准输入使用。
  明文私钥、备份口令和恢复明文不得进入仓库、日志、Release、镜像或命令行参数。
- 正式发布的验收证据见 [APP_UPDATE_PLAN.md §12](APP_UPDATE_PLAN.md#12-pr4-实收与修复记录2026-12-15)
  和 [TESTING.md](TESTING.md)。

## 2. 准备版本与生产预检

1. 更新 `apps/mac/BeecordStudio.xcodeproj/project.pbxproj` 中的
   `MARKETING_VERSION=0.4.6` 和 `CURRENT_PROJECT_VERSION=11`。
2. 新增 `docs/releases/v0.4.6.md`，说明更新内容、macOS 15+ / arm64 要求、固件版本、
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
   git tag -a v0.4.6 -m 'Beecord Studio v0.4.6'
   git push origin v0.4.6
   ```

2. `studio-release.yml` 校验 tag 版本、递增 build 和发布说明，构建生产 App，完成：
   - ASR 运行时、Sparkle helper、framework 和主 App 的分层签名；
   - DMG 的 Developer ID 签名；
   - App 与 DMG 的 Apple 公证、staple 和 Gatekeeper 检查；
   - 使用生产 Sparkle 私钥生成 appcast 和内嵌 Markdown 说明。
3. 批准 `studio-app-update-production` 部署。CI 先创建 **draft Release**。
4. 最终 DMG 字节固定后，不再修改 DMG；若任何字节改变，必须重新签名、公证并生成 appcast 和摘要。

## 4. 合并完整资产

固件没有更新时，沿用现有固件 `0.4.1 / build 611` 的清单、签名和双板镜像，原始字节不变。
本版需要以下 **10 项资产**：

| 数量 | 资产 | 用途 |
|---|---|---|
| 1 | `Beecord-Studio-0.4.6-macos-arm64.dmg` | Apple silicon、macOS 15+ 的 Studio 安装包 |
| 1 | `appcast.xml` | Sparkle 的版本、下载地址、系统要求和 EdDSA 签名 |
| 1 | `Beecord-Studio-0.4.6-macos-arm64.md` | 内嵌到 appcast 的同 basename 发布说明 |
| 1 | `beecord-0.4.1-esp32-s3-touch-amoled-2.06.bin` | 2.06 OTA 应用程序镜像 |
| 1 | `beecord-0.4.1-esp32-s3-touch-amoled-2.16.bin` | 2.16 OTA 应用程序镜像 |
| 1 | `beecord-0.4.1-esp32-s3-touch-amoled-2.06-merged.bin` | 2.06 USB 合并烧录镜像 |
| 1 | `beecord-0.4.1-esp32-s3-touch-amoled-2.16-merged.bin` | 2.16 USB 合并烧录镜像 |
| 1 | `firmware-manifest.json` | Studio 固件检查入口，继续指向固定 v0.4.1 固件 |
| 1 | `firmware-manifest.json.sig` | 固件清单的 Ed25519 签名 |
| 1 | `SHA256SUMS.txt` | 其余 9 项资产的 SHA-256 |

**固件清单和签名必须保留**，否则现有 Studio 的 `releases/latest` 固件检查入口会失效。
`channels/stable.json` 和 `.sig` 继续与既有清单原始字节一致，不因 App 新版本而改变。
双板的 OTA 应用包与 USB 合并包不能改名混用。

若固件发生变化，必须另行完成双板独立构建、签名、硬件升级验收，再更新固件清单和 stable 渠道；
不得以 App 版本号代替固件版本号。

## 5. 验收 draft 与镜像

1. 下载 draft 的全部资产，执行 `shasum -a 256 -c SHA256SUMS.txt`，不能只检查部分文件。
2. 验证：
   - App 与 DMG 的 Developer ID、Apple `Accepted`、staple 和 Gatekeeper；
   - appcast 的 bundle id、build 11、arm64、macOS 15+、固定 URL 和文件长度；
   - 使用生产公钥验证 feed 和 DMG 的 EdDSA 签名，以及 DMG 的 Apple Developer ID。
3. 全新安装生产 App，检查版本与 build，复核录音库、设备列表、设置、Keychain 和下载目录书签。
4. 将同一批资产上传到 ModelScope `v0.4.6/`。上传不使用 `--sync`，避免删除历史文件。
5. 匿名完整下载 GitHub 和 ModelScope 两侧资产，复核 SHA-256、同字节、appcast 签名和镜像一致性。
6. 固件没有更新时，不重复写固件或改变 stable 渠道；仅复核既有清单和签名仍可读取。

## 6. 正式发布与开启 feed

1. draft 和镜像均验收通过后，将 `v0.4.6` 发布为 Latest Release。
2. 最后把同一份 appcast 写入 ModelScope `channels/appcast.xml`，这一步才开启生产自动更新。
3. 安装生产 0.4.6，再次检查应显示“已是最新版本”。
4. 当前版本为 N 的用户需要手动安装一次 N，后续 N+1 才能通过 Sparkle 更新。

## 7. 公开 N→N+1 验收

本次生产验收已完成：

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
