<p align="center">
  <img src="docs/images/hero.png" alt="Beecord — 2.06 watch, 2.16 desktop recorder, and transcription on Mac.">
</p>

# Beecord

**An open-source, local-first AI voice recorder: watch firmware, a desktop-recorder candidate, a native macOS companion app, and a documented BLE sync protocol.**

Record without a computer, synchronize when you choose, then play, transcribe, and export from a Finder-friendly local library. This repository contains the complete device firmware, Beecord Studio, the BuzzLink protocol, and a virtual device for development without hardware.

[Capabilities](#what-works-today) · [Quick start](#quick-start) · [Privacy](#privacy-and-data-control) · [Documentation](#documentation) · [Contributing](#contributing)

[![mac-test](https://github.com/scottli139/beecord/actions/workflows/mac-test.yml/badge.svg)](https://github.com/scottli139/beecord/actions/workflows/mac-test.yml) [![firmware-build](https://github.com/scottli139/beecord/actions/workflows/firmware-build.yml/badge.svg)](https://github.com/scottli139/beecord/actions/workflows/firmware-build.yml) [![License: Apache-2.0](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE) [![macOS 15+](https://img.shields.io/badge/macOS-15%2B-007AFF.svg)](#quick-start)

<details>
<summary><strong>中文导读</strong></summary>

Beecord 是开源、本地优先的 AI 录音设备项目，覆盖手表与桌面终端，包含微雪
ESP32-S3-Touch-AMOLED-2.06／2.16 独立固件、macOS 客户端 Beecord Studio、开放的 BuzzLink BLE
文件同步协议，以及无需硬件的 BuzzLinkSim 虚拟设备和 2.16 LVGL 宿主仿真器。

当前已实现手表录音、BLE 同步与 CRC 校验、Mac 侧批量删除手表文件、录音库多选与本地批量删除、波形播放、
倍速、多格式音频与 Markdown 转写导出，以及 FireRedASR2-AED 本地转写和自动标点恢复。也可在逐次确认后使用
OpenAI 兼容云端转写。
2.16 首发用药提醒（W1）：设备端今日计划、提醒卡片、录音中静音提醒与时间护栏，Studio 侧计划编辑、
历史、补登回改与冲突处理；2.06 不含该功能与入口。用药提醒已随 0.5.0 在 2.16 上发布，
核心目标是帮助需要长期按时服药的人解决容易忘记吃药，以及忘记自己是否已经吃过药的困扰。
AI 纪要生成尚未实现，目前只有设置项和界面占位。
2.16 还支持**暖瓷／石墨双主题**，可在设置 → 外观即时切换并保存，默认暖瓷；2.06 保持原有外观。
随固件 **0.5.11** 起，2.16 新增**首页 H1**（首页实时电平微柱、明确的“已暂停”卡与电平归零静止、存储细轨与状态徽章）、**卡通贴纸小组件**（W1 用药贴纸卡＋汉诺塔贴纸入口卡，通用五槽卡组件）与**汉诺塔静音小游戏**（3～6 层、两拍移动、最优金冠／普通皇冠与约 1.2 秒静音通关特效）；这些仅 2.16 提供，2.06 保持既有手表功能与外观。固件 **0.5.12** 起 2.16 再增**自动显示方向**（重力自动在 0°／180° 间保持人眼正立，插线充电 USB 朝上或朝下均正看）与设置页**自动旋转**开关（默认开、持久保存，关闭固定默认正立方向）。
ESP32-S3-Touch-AMOLED-2.16 定位为桌面录音终端而非手表，保留**硬件预览**标识。
显示、触控、实体键、TF 卡、录音、RTC、充电状态、格式化与线上升级均已实测；共享 I²C／PMIC
间歇异常及长期稳定性仍未关闭，不将首启健康检查通过等同于长期硬件验收完成。

**项目价值**：单个仓库贯通固件、BuzzLink 协议、Beecord Studio 与本地转写，可脱离硬件用 BuzzLinkSim 与 LVGL 宿主仿真器开发测试；发布链路包含签名与公证、Ed25519 签名清单、带首启健康检查与回滚的 A/B 升级；实现状态（已实现／硬件预览／计划中）与实机验收如实记录；Apache-2.0 许可可复用。

- [无需硬件的快速体验](#try-beecord-studio-without-hardware)
- [实体设备构建与烧录](#build-and-flash-the-watch-firmware)
- [隐私与数据控制](#privacy-and-data-control)
- 详细文档以中文为主：[固件](docs/FIRMWARE.md) · [BuzzLink 协议](docs/BUZZLINK.md) · [Studio 技术设计](docs/studio-tech-design.md) · [测试](docs/TESTING.md)
- [发布镜像](docs/RELEASE_MIRRORS.md)：已校验的 DMG 与双板 BIN；支持 Studio 辅助的签名 A/B 固件更新，设备不自行联网更新。

</details>

## Why Beecord

- **Record independently** — capture 16 kHz mono Ogg Opus or WAV recordings to a microSD card, directly from the watch.
- **Local-first by design** — keep original audio, playback files, metadata, waveforms, and transcripts in a local file-based library you can inspect in Finder.
- **An open protocol, not a black box** — BuzzLink specifies framing, fragmentation, CRC checks, file downloads, cancellation, recovery, and time synchronization.
- **Develop without the board** — BuzzLinkSim supplies synthetic recordings, a same-Mac loopback transport, BLE peripheral mode, and fault injection. A separate SDL2-based simulator runs the actual 2.16 LVGL desktop pages and captures 480×480 frame buffers.
- **Choose how to transcribe** — use on-device FireRedASR2 with punctuation restoration, or explicitly opt in to an OpenAI-compatible cloud endpoint.
- **Stay on top of medication** — on the 2.16 desktop terminal, scheduled reminders and one-tap taken / skipped / snooze records help you remember a dose and confirm whether you have already taken it (2.16 only; not a medical device).
- **Make the desk terminal feel alive** — on 2.16 (released in firmware 0.5.11), Home H1 adds a live level meter and explicit paused state around the 64px clock and one-tap record button, and cartoon-sticker widget cards pair medication with a silent 3–6 level Hanoi mini game whose 1.2 s crown-and-confetti win celebration never interrupts recording.

## What makes Beecord more than a demo

Beecord is a complete, inspectable recorder stack — device firmware, BLE protocol, desktop app, and local transcription — that you can run, study, test without hardware, and fork.

- **End-to-end reference implementation** — one repository covers audio capture, Ogg Opus encoding and muxing, BuzzLink sync, the SwiftUI desktop client, and local transcription. Every layer is documented and open to inspect or reuse.
- **Engineering practice you can inspect** — signed and notarized macOS builds, Ed25519-signed appcast and firmware manifests, Studio-assisted signed A/B firmware updates with first-boot health checks and rollback, and CI gates. See [release mirrors](docs/RELEASE_MIRRORS.md), [firmware OTA](docs/FIRMWARE_OTA_PLAN.md), and [testing](docs/TESTING.md).
- **Develop and test without the board** — BuzzLink publishes frame-level test vectors with CRCs replayed by both firmware and Swift tests; BuzzLinkSim provides loopback transport and fault injection; an SDL2 host simulator renders the real 2.16 LVGL pages. See the [BuzzLink specification](docs/BUZZLINK.md) and [host simulator](firmware/sim/README.md).
- **Local-first as a design constraint** — recordings, transcripts, and medication data stay on your devices; cloud transcription requires per-upload confirmation; API keys live in the macOS Keychain; devices never fetch updates on their own. The limits are stated too: current BLE sync does not use encryption.
- **Honest status and open reuse** — implemented, hardware-preview, and planned work are tracked separately (AI summaries are not implemented yet), and acceptance records cite what was actually verified. Apache-2.0 with commercial use welcome; usable as a reference or starting point for your own local-first recorder. See [commercial use considerations](docs/COMMERCIAL.md).

## What works today

| Area | Status | Capabilities |
|---|---|---|
| Watch recording | Implemented | Ogg Opus (~44 kbps VBR) or WAV, FAT32 microSD storage, watch UI, power/RTC, crash recovery |
| Desktop UI (2.16) | Hardware preview | Display, touch, keys, recording, RTC, charging status, formatting, OTA and porcelain/graphite appearance themes are implemented (appearance flow verified on device); Home H1 (live level meter, explicit paused state, storage bar and sync badges) released in 0.5.11; gravity-based 0°/180° auto display orientation and persistent Settings auto-rotate switch released in 0.5.12; shared-I²C/PMIC and long-run reliability remain open |
| Device sync | Implemented | BLE file downloads, CRC-16 verification, cancellation and recovery, automatic time sync, on-demand Bluetooth |
| Medication reminders (2.16 only) | Implemented, released in 0.5.0 | Device-side daily plan, reminder card with taken / skip / snooze, silent reminders while recording, trusted-time guards; Studio plan editing, history, backfill and amend, and explicit conflict handling. The 2.06 watch has no medication entry point |
| Widgets and Hanoi game (2.16 only) | Implemented, released in 0.5.11 | Cartoon-sticker cards for medication and Hanoi on a reusable five-slot card view (W2 power and W3 level remain undecided drafts, not shown); two-tap Hanoi (3–6 levels), undo/restart, silent 1.2 s crown-and-confetti win FX, recording-first mute and clean interrupt handling; the 2.06 watch has no medication or Hanoi entry |
| Firmware updates | Implemented | Studio-assisted signed A/B updates, per-board images, resume, first-boot health checks and rollback; no device-initiated network updates |
| Device file management | Implemented | Mac-side multi-select and batch deletion, safe-copy counts, serial execution, and reconnect reconciliation; watch-side deletion is deferred |
| Recording library | Implemented | Local organization, multi-select and local batch deletion, rename/delete, recording metadata, Finder access |
| Playback and export | Implemented | Waveform seeking, playback speed control, Ogg/M4A/WAV audio export, and timestamped Markdown transcript export |
| Local transcription | Implemented | FireRedASR2-AED INT8, Silero VAD, punctuation restoration, resumable model downloads, offline FireRed archive import |
| Cloud transcription | Implemented | OpenAI-compatible audio transcription with a separate API key and per-upload confirmation |
| AI summaries | Planned | Settings and detail-page placeholders exist; summary generation and export are not implemented |
| Hardware acceptance | In progress | Core flows are implemented; final real-scenario, long-run stability, and power acceptance remain |

> **Early development:** interfaces can still change. Signed and notarized Beecord Studio downloads are available for Apple silicon Macs. Separate signed firmware binaries are published for 2.06 and 2.16; never cross-flash them. The Studio interface is currently Chinese, with English localization planned.
>
> Detailed status lives in [Firmware](docs/FIRMWARE.md) and [Studio technical design](docs/studio-tech-design.md), so this page does not need to track every internal milestone.

## Beecord Studio

![Beecord Studio recording library with a collapsible sidebar, local waveform, and completed example transcript](docs/images/studio-sidebar-expanded.png)

Browse synchronized recordings, inspect and edit recording time metadata, play and seek through a waveform, transcribe, and export without giving up access to the underlying files. A collapsible navigation sidebar also provides device sync and a developer-mode protocol console.

![Close-up of local waveform playback and timestamped transcript segments](docs/images/studio-transcription.png)

*Screenshots use locally synthesized speech and a matching example transcript. No personal recordings are included; the content is illustrative, not a model-accuracy benchmark.*

### Medication reminders (2.16 only)

![Beecord Studio medication reminders: plan, records and reconciliation](docs/images/studio-medication-plan.png)

Medication reminders are built for a common daily frustration: **forgetting to take a scheduled dose, or forgetting whether you already took it.** Set the schedule once in Beecord Studio for each device, and the 2.16 desktop terminal shows today's plan, reminds you when a dose is due, and lets you confirm **taken**, **skip**, or **snooze** with one tap — so the current state of every dose is always visible instead of left to memory.

- **Reminders that fit the day** — up to 6 time slots per day and up to 4 items per slot, with weekday selection, repeated prompts for unhandled doses, and automatic "missed" marking after the grace period.
- **A clear answer to "did I take it?"** — the device and Studio keep one final status per item per day; Studio shows today's plan and history, and lets you backfill or amend an earlier record while keeping an explicit conflict history.
- **Recording comes first** — if a reminder fires while recording, the device shows the card silently without interrupting the recording; late confirmation is written after recording stops.
- **Local and honest about time** — plans and dose records stay on the Mac and device and are never sent to cloud transcription or AI summaries. Reminders pause when the device clock is invalid or suspicious, rather than guessing a time.
- **Not a medical device** — it records and reminds only; it does not replace a doctor's advice or professional medical judgment.

The 2.06 watch has no medication entry point, and reminders do not wake a powered-off device. See the [medication plan and acceptance records](docs/MEDICATION_PLAN.md).

![2.16 medication reminder daily plan on the device](docs/images/2.16/med-today-live.png)

These screenshots use example medication names, and the device name is redacted.

### Home H1, sticker widgets and Hanoi (2.16)

Released in firmware **0.5.11** for the 2.16 desktop terminal (2.06 keeps its watch UI and has no medication or Hanoi entry). Home H1 keeps the 64px clock and amber one-tap record button while adding press feedback, an explicit paused card with a flat meter, a live 20-bar level meter while recording, storage and sync badges with a free-space bar, and a recent-file status pill. The widget page uses a reusable five-slot sticker card for medication and Hanoi; W2 power and W3 level directions remain undecided drafts and are not shown.

<p align="center">
  <img src="docs/images/2.16/h1-home-porcelain.png" width="270" alt="Home H1 idle in porcelain on host LVGL simulator">
  <img src="docs/images/2.16/h1-home-recording-porcelain.png" width="270" alt="Home H1 recording with live level meter on host LVGL simulator">
  <img src="docs/images/2.16/h1-home-graphite.png" width="270" alt="Home H1 idle in graphite on host LVGL simulator">
</p>

*Host-simulated 480×480 frames of real firmware C pages, fonts and LVGL 9.6; clock, battery and file names are sample data. See the [six-state Home H1 overview sheet](docs/images/h1-home-gallery-en.png) for paused and all-synced states.*

Sticker cards pair a cartoon badge illustration with a status pill, progress dots and a compact visual (Hanoi mini pegs or completion beans). The production list shows two cards without scrolling and keeps a fixed reminder that recording comes first, games stay silent, and reminder rules do not change. Both card backgrounds switch cleanly with porcelain and graphite themes.

<p align="center">
  <img src="docs/images/2.16/widgets-sticker-porcelain.png" width="270" alt="Default two sticker cards on host LVGL simulator">
  <img src="docs/images/2.16/widgets-sticker-done-porcelain.png" width="270" alt="Medication all-done and Hanoi cards on host LVGL simulator">
  <img src="docs/images/2.16/widgets-sticker-won-porcelain.png" width="270" alt="Hanoi won card with crown sticker on host LVGL simulator">
</p>

*Host-simulated frames with example schedule data (medication cards show time-slot labels only, never medication names). For mixed host-sim and on-device tiles, open the [widget card overview sheet](docs/images/widgets-sticker-gallery-en.png).*

Hanoi supports 3–6 disks with two-tap moves: tap a source peg, then a target peg; tap the source again to deselect, undo or restart with a two-tap confirm, and change levels before moving (levels lock while a game is in progress). An optimal win earns a gold crown and 20 confetti pieces, while a normal win still gets a crown and 16 pieces. The 1.2 s celebration never plays beeps, and undoing, moving a disk out, leaving the page, switching theme, screen-off, medication reminders or low battery stop the animation cleanly onto the right static crown state. While recording in the background, a timer capsule shows elapsed time and the game stays muted.

<p align="center">
  <img src="docs/images/hanoi-win-fx-porcelain.gif" width="360" alt="Hanoi perfect win celebration FX in porcelain, host LVGL simulation of real firmware">
  <img src="docs/images/hanoi-win-fx-graphite.gif" width="360" alt="Hanoi perfect win celebration FX in graphite, host LVGL simulation of real firmware">
</p>

*Win celebration sequence rendered frame-by-frame from the real firmware C page on the host LVGL simulator (not camera footage). See the [Hanoi and FX overview sheet](docs/images/hanoi-gallery-en.png) for static gameplay, on-device captures, normal-win and silent-recording states.*

## How it works

![Beecord workflow: record on the watch, synchronize with BuzzLink, play and transcribe in Studio, then export locally](docs/images/flow.png)

The same BuzzLink implementation is shared across development and testing: the firmware and macOS package replay common JSON protocol vectors, while Studio and BuzzLinkSim can run together without a physical watch.

## Quick start

### Download Beecord Studio for macOS

Download the signed and notarized **Beecord Studio 0.5.10** DMG for Apple silicon Macs from [Beecord Downloads](https://beecord.beeuc.com/dl/s/docs/ms/v0.5.10/Beecord-Studio-0.5.10-macos-arm64.dmg). macOS 15 or later is required. Open the DMG and drag Beecord Studio to Applications.

The download entry redirects to the verified ModelScope asset. [GitHub Releases](https://github.com/scottli139/beecord/releases) retains the official release history and fallback assets. Studio can verify a signed manifest and transfer firmware over BLE for A/B updates; devices do not check or download updates themselves. Beecord Studio also updates itself through the signed appcast at `https://beecord.beeuc.com/dl/appcast.xml`: it checks daily by default, and download, install and restart always require your confirmation. See [release mirrors](docs/RELEASE_MIRRORS.md) and [app update release notes](docs/APP_UPDATE_RELEASE.md).

Local transcription models are downloaded separately on demand. The source-build steps below target 2.06; 2.16 has its own image and build instructions.

### Try Beecord Studio without hardware

You need a Mac running macOS 15 or later and Xcode 26. The project is tested in CI with Xcode 26.6. Basic sync, playback, and export do not require a transcription model.

```bash
git clone https://github.com/scottli139/beecord.git
cd beecord
open apps/mac/BeecordStudio.xcodeproj
```

In Xcode:

1. Select the **BuzzLinkSim** scheme and **My Mac**, then run it. The simulator starts with bundled synthetic recordings and enables both BLE advertising and the Loopback server on `127.0.0.1:40404`.
2. Keep BuzzLinkSim running, select the **BeecordStudio** scheme and **My Mac**, then run Studio.
3. Open **设备** (Devices). Studio defaults to **Loopback** in Debug builds (Release builds default to BLE), which is the correct transport for two apps on the same Mac. It connects automatically; if necessary, choose **重新扫描** (Rescan).
4. Leave **自动同步** (Auto Sync) enabled, or select recordings and download them manually. Completed recordings appear under **录音库** (Library), ready for playback and export.

CoreBluetooth cannot discover a BLE peripheral hosted by the same Mac. Use Loopback for same-machine development, or run BuzzLinkSim on a second Mac, iPhone, or iPad to exercise a real BLE link.

For 2.16 desktop UI work, the [host simulator](firmware/sim/README.md) runs the actual C pages with LVGL 9.6 and SDL2 on macOS. Use `make -C firmware/sim` to build an interactive 480×480 window, or `make -C firmware/sim scenes` to render all 90 scenes (core recorder and appearance scenes, medication and widget-card scenes, and Hanoi scenes) to BMP/PNG without a device. This validates page behavior and layout, not the physical display, touch controller, keys, audio, or BLE hardware.

Local transcription is optional and currently requires an **Apple silicon Mac**. In **设置 → 转写** (Settings → Transcription), download the FireRedASR2 model before starting a local transcription. The ASR and punctuation models total approximately **1.31 GB**, with about **1.5 GB peak memory**; they are not bundled in the repository. Download verification and resume are supported. For slow or failed downloads, verified China-friendly mirrors, offline package URLs, SHA-256 values, and the current import scope, see [模型下载慢、失败与离线导入](docs/MODEL_DOWNLOADS.md). The current import button accepts the FireRed archive and then downloads Silero VAD and punctuation models online; it is not yet a full offline installation path for all three models.

### Build and flash the watch firmware

Hardware and tools:

- Waveshare **ESP32-S3-Touch-AMOLED-2.06** development board — the default source-build target; 2.16 uses a separate hardware-preview image and build directory
- A **FAT32-formatted microSD card** and a USB-C data cable
- **ESP-IDF 5.4.x**; the first build needs network access to fetch locked component dependencies

From the repository root, adjust the ESP-IDF path and serial port for your machine:

```bash
. ~/esp/esp-idf/export.sh
cd firmware
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/cu.usbmodemXXXX flash monitor
```

After flashing, set Studio's **设置 → 连接方式** (Settings → Connection) to **BLE**. On the watch, open the Sync page to enable the connection window, then return to Studio's Devices page.

If the board still runs its factory firmware and does not enumerate over USB, power it off, hold **BOOT** while connecting USB power, then release BOOT and flash again. See the [firmware guide](docs/FIRMWARE.md) for power controls, storage details, troubleshooting, and hardware acceptance.

**ESP32-S3-Touch-AMOLED-2.16 status:** **hardware preview**. The firmware builds with IDF 5.5.6 / BSP 2.0.1 as `beecord-amoled-2.16.bin`. Display, touch, physical keys, recording, RTC, storage formatting, charging status and a production OTA have been exercised on the device. The [desktop interaction and 480×480 prototype](docs/ux-desktop-2.16.md) and [host LVGL simulator](firmware/sim/README.md) cover the approved core states. Shared-I²C/PMIC intermittent faults and long-run reliability remain open; OTA health confirmation does not close those qualifications. Medication reminders (W1) are implemented on the device and in Studio and were released with 0.5.0 for the 2.16 desktop terminal only; the 2.06 image contains no medication code or entry point. The 2.16 desktop UI supports porcelain (default) and graphite appearance themes with persistent selection under Settings → Appearance; 2.06 keeps its existing appearance. With firmware 0.5.11 the widget page hosts the W1 sticker card and the Hanoi sticker card on a shared five-slot card component, while W2 power and W3 level remain undecided drafts and are not shown (0.5.0–0.5.10 showed only the W1 card). It is a **desktop recorder, not a watch**, and does not inherit the watch UX. Build it in a separate directory with `-DBEECORD_BOARD=esp32_s3_touch_amoled_2_16`; the two boards use separate firmware images and must never be cross-flashed. See the [firmware guide](docs/FIRMWARE.md) and [2.16 port plan](docs/HARDWARE_PORT_AMOLED_2_16.md).

## Privacy and data control

- **Local storage:** recordings and transcripts stay in the local Studio library. The original Ogg file is retained alongside playback and transcription artifacts.
- **Local transcription:** audio is processed on your Mac. A local transcription failure never triggers an automatic cloud upload.
- **Explicit cloud transfer:** cloud transcription uses your chosen OpenAI-compatible endpoint and requires confirmation before uploading the complete audio for that recording.
- **Credentials:** user-configured API keys are stored in the macOS Keychain, not in the repository or recording metadata.
- **Medication data:** plans and dose records stay local to the Mac and the 2.16 device; they are never included in cloud transcription, AI summaries, or network uploads.
- **BLE limitation:** the current BuzzLink protocol does not use pairing, binding tokens, or encrypted synchronization. Use trusted surroundings and enable the device's sync window only when needed.

Please report security issues privately through [GitHub Security Advisories](https://github.com/scottli139/beecord/security/advisories/new), not in public issues. See [SECURITY.md](SECURITY.md).

## Roadmap

- Complete the remaining hardware acceptance, long-run stability checks, and power measurements.
- Close the remaining ESP32-S3-Touch-AMOLED-2.16 shared-I²C/PMIC and long-run reliability qualifications. Core hardware interactions and production OTA have been exercised, but the target remains a hardware preview.
- Medication reminders (W1) shipped in 0.5.0 for the 2.16 desktop terminal, and Home H1, sticker widget cards and the Hanoi mini game ship in 0.5.11; the 2.06 watch has none of these entries. The remaining widget directions (power diagnostics, level tool) stay undecided drafts and are not shown. Recording remains the core product. See the [2.16 widget plan](docs/WIDGETS_AMOLED_2_16.md) and the [medication plan](docs/MEDICATION_PLAN.md).
- Implement AI-summary generation and export with the same explicit data-control model as cloud transcription.
- Add English localization to Beecord Studio.

The detailed firmware milestones and Studio design history remain in the [documentation](#documentation).

## Development

### Test gates

Select suites by change scope using [TESTING.md §2](docs/TESTING.md). Documentation- and image-only changes do not require these automated suites; use link/asset checks, render and inspect affected images, and pass `git diff --check`. CI still runs the complete workflows.

For changes that need automated coverage, run the relevant commands from the repository root. None of them requires the watch board:

```bash
# BuzzLink protocol, sync, audio, and transcription tests
(cd apps/mac/Packages/BuzzLink && swift test)

# Studio and BuzzLinkSim build plus accessibility-driven UI tests
(cd apps/mac && xcodebuild test -scheme BeecordStudio -destination 'platform=macOS' CODE_SIGNING_ALLOWED=NO)

# Hardware-independent firmware host tests
make -C firmware/test_host test
```

See [TESTING.md](docs/TESTING.md) for environment-dependent live tests, simulator workflows, protocol-vector replay, and hardware acceptance. Native ASR bridge changes have an additional validation workflow described in [CONTRIBUTING.md](CONTRIBUTING.md).

### Repository layout

| Path | Content |
|---|---|
| `firmware/` | ESP-IDF firmware, recording pipeline, NimBLE, LVGL UI, power/RTC, and host tests |
| `firmware/sim/` | SDL2/LVGL host simulator for the 2.16 desktop UI and 480×480 scene captures |
| `apps/mac/` | Beecord Studio, BuzzLinkSim, and accessibility-driven UI tests |
| `apps/mac/Packages/BuzzLink/` | Swift packages for protocol, transport, sync, audio, transcription, and simulation |
| `tools/` | Protocol/audio utilities, synthetic sample generation, and the native ASR bridge |
| `docs/` | Protocol, firmware, Studio, UX/design, and testing documentation |
| `sdk/python/`, `sdk/swift/` | Reserved placeholders; the working Swift implementation is under `apps/mac/Packages/BuzzLink/` |

## Documentation

- [Firmware build, architecture, and status](docs/FIRMWARE.md)
- [Medication reminder plan and acceptance records](docs/MEDICATION_PLAN.md)
- [Studio-assisted signed A/B firmware updates](docs/FIRMWARE_OTA_PLAN.md) · [Release mirrors](docs/RELEASE_MIRRORS.md)
- [2.16 host UI simulator](firmware/sim/README.md)
- [ESP32-S3-Touch-AMOLED-2.16 desktop port plan](docs/HARDWARE_PORT_AMOLED_2_16.md) · [2.16 widget plan](docs/WIDGETS_AMOLED_2_16.md)
- [Release changelog](CHANGELOG.md)
- [Model download troubleshooting and offline packages](docs/MODEL_DOWNLOADS.md)
- [BuzzLink protocol specification](docs/BUZZLINK.md)
- [Beecord Studio technical design](docs/studio-tech-design.md)
- [Testing requirements and workflows](docs/TESTING.md)
- [Studio UX](docs/ux-design.md) · [Watch UX](docs/ux-device.md) · [2.16 Desktop UX (approved core)](docs/ux-desktop-2.16.md) · [Design system](docs/DESIGN_SYSTEM.md)
- [Commercial use considerations](docs/COMMERCIAL.md)

## Contributing

Code, documentation, design, and issue reports are welcome. You do not need the watch board: start with BuzzLinkSim and the host test suites. Read [CONTRIBUTING.md](CONTRIBUTING.md) before submitting a pull request, follow the change-specific checks above, and sign off each commit with `git commit -s` to certify the DCO.

Please do not submit real recordings, personal data, API keys, or proprietary material. Synthetic fixtures are sufficient for protocol and audio tests.

## License and acknowledgments

Beecord is available under [Apache-2.0](LICENSE). Copyright notice: [NOTICE](NOTICE). Commercial use is welcome; certifications, privacy obligations, and patent considerations remain the deployer's responsibility. See [COMMERCIAL.md](docs/COMMERCIAL.md) and [TRADEMARK.md](TRADEMARK.md).

Built with ESP-IDF, NimBLE, LVGL, SwiftUI, sherpa-onnx, and Phosphor icons. Local transcription uses FireRedASR2-AED, Silero VAD, and CT-Transformer models. Native ASR third-party notices are listed in [tools/asr-bridge/THIRD_PARTY_NOTICES.md](tools/asr-bridge/THIRD_PARTY_NOTICES.md).
