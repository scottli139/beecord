<p align="center">
  <img src="docs/images/hero.png" alt="Beecord — Record on your wrist. Transcribe on your Mac.">
</p>

# Beecord

Open-source AI voice recorder: watch-form firmware + a local-first macOS companion app.

- **Firmware** for the Waveshare ESP32-S3-Touch-AMOLED-2.06 board — records 16 kHz mono
  Ogg Opus or WAV to a microSD card, with watch UI, power management and BLE file sync.
- **BuzzLink** — a small, documented BLE file-sync protocol (frame magic `BE EC`) used
  between device and apps.
- **Beecord Studio** — browse and download recordings, play and export audio, transcribe
  on-device with FireRedASR2-AED INT8, or explicitly upload to an OpenAI-compatible
  cloud transcription endpoint.

> **Status: early development.** Firmware M0–M5.5 is implemented; M5.6 hardware acceptance
> and stability auditing remain. Studio sync, playback, export and local/cloud transcription
> are implemented. AI-summary generation is still a placeholder; only its settings UI exists.
> There are no tagged releases yet. See [Firmware status](docs/FIRMWARE.md) and
> [Studio technical design](docs/studio-tech-design.md) for the current source of truth.

## 简介（中文）

Beecord 是开源的 AI 录音手表项目：基于微雪 ESP32-S3-Touch-AMOLED-2.06 开发板的固件
+ 本地优先的 macOS 客户端（Beecord Studio）。设备本地录音存 TF 卡，经 BuzzLink
协议（BLE）同步到电脑。Studio 支持本地 FireRedASR2-AED INT8 转写与自动标点恢复
（按需下载约 1.31GB 模型），也支持 OpenAI 兼容云端音频转写；完整音频上传须逐次确认。
AI 纪要生成尚未实现，当前仅保留设置项和详情页占位。

## 当前界面

![Beecord Studio 当前录音库：可折叠导航、录音列表、局部波形与转写区域](docs/images/studio-sidebar-expanded.png)

交互与视觉规范：[ux-design](docs/ux-design.md) · [ux-device](docs/ux-device.md) ·
[DESIGN_SYSTEM](docs/DESIGN_SYSTEM.md) · [BRAND](docs/BRAND.md)。
Mac 与手表可点击原型位于 [`docs/prototype/`](docs/prototype/)。

## Build and test

macOS 15+ is the deployment target. CI uses macOS 26 with Xcode 26.6.

```bash
cd apps/mac/Packages/BuzzLink && swift test
cd ../.. && xcodebuild test -scheme BeecordStudio -destination 'platform=macOS' CODE_SIGNING_ALLOWED=NO
```

See [Testing](docs/TESTING.md) for the simulator workflow, firmware host tests and
hardware acceptance. Firmware build and flashing instructions are in [FIRMWARE.md](docs/FIRMWARE.md).

## Repository layout

| Path | Content |
|---|---|
| `firmware/` | ESP-IDF firmware: recording, storage, NimBLE, LVGL UI, power/RTC and host tests |
| `apps/mac/` | BeecordStudio, BuzzLinkSim and AX-driven UITests |
| `apps/mac/Packages/BuzzLink/` | SwiftPM targets: Core, Central, Sync, Audio, Transcription, SimCore and native archive support |
| `apps/mac/BuzzLinkSim/` | Virtual device for macOS + iOS/iPadOS, with BLE peripheral and loopback TCP |
| `sdk/python/`, `sdk/swift/` | Reserved placeholders; no standalone SDK releases yet. The working Swift SDK is under `apps/mac/Packages/BuzzLink/` |
| `docs/` | BuzzLink protocol, firmware, Studio, UX/design and testing documentation |
| `tools/` | Protocol/audio utilities, synthetic sample generator and the native ASR bridge |

## License

[Apache-2.0](LICENSE)

Commercial use is welcome — see [docs/COMMERCIAL.md](docs/COMMERCIAL.md) for what you must
handle yourself (certifications, privacy law, patents). This project is provided as-is;
nothing here is legal advice.
