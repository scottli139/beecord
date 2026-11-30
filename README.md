<p align="center">
  <img src="docs/images/hero.png" alt="Beecord — Record on your wrist. Transcribe on your Mac.">
</p>

# Beecord

Open-source AI voice recorder: watch-form firmware + local-first companion apps.

- **Firmware** for the Waveshare ESP32-S3-Touch-AMOLED-2.06 board — records 16 kHz mono
  Ogg Opus to a microSD card, syncs files to a computer over BLE.
- **BuzzLink** — a small, documented BLE file-sync protocol (frame magic `BE EC`) used
  between device and apps.
- **Beecord Studio** — macOS companion app: browse & download recordings, playback,
  on-device transcription with FireRedASR2-AED INT8, optional OpenAI-compatible cloud
  transcription, and cloud-AI summaries (Kimi, DeepSeek, ...).

> Status: early development (firmware M0 skeleton done). Docs: [BuzzLink protocol spec](docs/BUZZLINK.md) ·
> [Firmware](docs/FIRMWARE.md) · [Studio tech design](docs/studio-tech-design.md) ·
> [Coding standards](docs/CODING_STANDARDS.md) · [Testing](docs/TESTING.md)

## 简介（中文）

Beecord 是开源的 AI 录音手表项目：基于微雪 ESP32-S3-Touch-AMOLED-2.06 开发板的固件
+ 本地优先的 macOS 客户端（Beecord Studio）。设备本地录音存 TF 卡，经 BuzzLink
协议（BLE）同步到电脑；支持 provider 中立的本地转写（FireRedASR2-AED INT8 + 自动标点恢复，按需下载约 1.31GB 模型）、
OpenAI 兼容云端音频转写，以及可选的云端 AI 摘要/纪要（内容出域需逐次显式确认）。项目处于早期开发阶段。

## Design previews

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/mac-app-dark.png">
  <img src="docs/images/mac-app-light.png" width="900" alt="Beecord Studio for macOS — recording library, player, on-device transcript">
</picture>

<img src="docs/images/watch-screens.png" width="1100" alt="Watch UI — watch face, recording, BLE sync, recordings">

<img src="docs/images/flow.png" width="1200" alt="Pipeline — record on watch, BuzzLink BLE sync, local FireRed transcription, optional cloud AI summary">

> 交互与视觉定稿：[ux-design](docs/ux-design.md) · [ux-device](docs/ux-device.md) ·
> [DESIGN_SYSTEM](docs/DESIGN_SYSTEM.md) · [BRAND](docs/BRAND.md) ·
> 渲染图源（HTML，无头截图生成）：[`docs/images/src/`](docs/images/src/)

## Repository layout

| Path | Content |
|---|---|
| `firmware/` | ESP-IDF project (ESP32-S3). M0 done: protocol layer + Ogg writer, host-tested; audio/storage/BLE/UI land in later milestones. See [FIRMWARE.md](docs/FIRMWARE.md) |
| `apps/mac/` | BeecordStudio Xcode project (Studio + BuzzLinkSim + UITests) and `Packages/BuzzLink` (`BuzzLinkCore` + `BuzzLinkSimCore` SwiftPM targets) |
| `apps/mac/BuzzLinkSim/` | BuzzLinkSim virtual device app (macOS + iOS/iPadOS, BLE peripheral + loopback TCP for same-machine development) |
| `sdk/python/`, `sdk/swift/` | BuzzLink client SDKs |
| `docs/` | BuzzLink protocol spec, guides |
| `tools/` | Development utilities (`make_sim_samples.sh` synthesizes Sim's sample audio) |

## License

[Apache-2.0](LICENSE)

Commercial use is welcome — see [docs/COMMERCIAL.md](docs/COMMERCIAL.md) for what you must
handle yourself (certifications, privacy law, patents). This project is provided as-is;
nothing here is legal advice.
