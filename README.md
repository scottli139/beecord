<p align="center">
  <img src="docs/images/hero.png" alt="Beecord — 2.06 watch, 2.16 desktop recorder, and transcription on Mac.">
</p>

# Beecord

**An open-source, local-first AI voice recorder: a watch recorder, a desktop voice recorder, a native macOS companion app, and a documented BLE sync protocol.**

Record without a computer, synchronize when you choose, then play, transcribe, and export from a Finder-friendly local library. This repository contains the complete device firmware, Beecord Studio, the BuzzLink protocol, and a virtual device for development without hardware.

[Official Website](https://beecord.beeuc.com/) · [Capabilities](#what-works-today) · [Quick start](#quick-start) · [Privacy](#privacy-and-data-control) · [Documentation](#documentation) · [Contributing](#contributing)

[![mac-test](https://github.com/scottli139/beecord/actions/workflows/mac-test.yml/badge.svg)](https://github.com/scottli139/beecord/actions/workflows/mac-test.yml) [![firmware-build](https://github.com/scottli139/beecord/actions/workflows/firmware-build.yml/badge.svg)](https://github.com/scottli139/beecord/actions/workflows/firmware-build.yml) [![License: Apache-2.0](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE) [![macOS 15+](https://img.shields.io/badge/macOS-15%2B-007AFF.svg)](#quick-start)

<details>
<summary><strong>中文导读</strong></summary>

Beecord 是开源、本地优先的 AI 录音设备项目，包含微雪 ESP32-S3-Touch-AMOLED-2.06（手表）与
2.16（桌面录音终端）独立固件、macOS 客户端 Beecord Studio、开放的 BuzzLink 蓝牙同步协议，
以及无需硬件即可联调的 BuzzLinkSim 虚拟设备与 2.16 界面仿真器。

**核心功能**：在设备上按键独立录音到 TF 卡（支持暂停、重点标记与断电恢复），通过蓝牙把录音同步到 Mac，
在本地资料库中波形播放、倍速、重命名与批量管理，导出 Ogg／M4A／WAV 音频或带时间戳的 Markdown 文稿；
语音转写可选 Mac 本地离线模型（FireRedASR2，自动恢复标点）或经逐次确认的 OpenAI 兼容云端接口。
Studio 也支持在 Mac 上查看并批量删除设备内的录音文件。

**2.16 桌面终端的扩展能力**：
- **用药提醒与记录**：按计划到点提醒，一键记录已服用／跳过／稍后，支持补登修改与历史查询；录音时静默提醒不污染录音，数据只保存在本地（非医疗建议；2.06 不含此功能）。
- **一眼可辨的桌面状态**：大时钟与一键开录之外，首页直接显示录音音量电平、明确的暂停提示、存储余量与同步状态。
- **自动显示方向与双主题**：重力感应让屏幕随摆放保持正向，插线充电摆放时也能正看屏幕；可在「设置 → 自动旋转」关闭固定方向（默认开启并保存）。暖瓷（浅色）／石墨（深色）双主题可随时切换并记忆。
- **机械风节拍器**：机械发条与摆杆风格界面，拖动刻度牌配重滑块即可调速（40～208 BPM，也可 ±1／±10 微调），发条圆钮一键启停，五档铃拉杆可选无铃或每 2／3／4／6 拍敲一次首拍铃，音量分低／中／高三档。节拍声独立发声，不受系统提示音总开关影响；录音绝对优先（开录先停净节拍器，录音／暂停中拒绝启动），离页、熄屏、换肤、用药提醒或系统提示音打断后均不自动恢复，参数自动保存。2.06 不含节拍器。
- **电源状态与诊断导出**：小组件包含吃药打卡、节拍器、电源状态和汉诺塔四张卡。电源页用直白文案解释正在 USB 充电、满充由 USB 供电还是纯电池供电及持续时长；只有意外断电、低电压关机和固件异常中止才亮复盘卡，电脑串口连接或刷写导致的复位不弹误报、只进列表供点看说明。待机体检支持 5／10／20 分钟熄屏纯电池电压变化率自测（测电压变化率而非电流 mA；用药提醒照常响铃，插回 USB、开录或低电自动结束并保留原始 CSV），还能把启动历史、电源窗口、本次启动运行日志、系统与任务状态、用药记录与崩溃转储打包导出到存储卡独立目录（药名与剂量默认脱敏，清单文件最后落盘，取消或开录中止不写清单）。2.06 不含上述电源与导出页面。
- **静音汉诺塔小游戏**：3～6 层可选，支持撤销与重开确认，通关有金冠鼓励；全程静音不干扰录音。2.06 保持既有手表界面，不含上述桌面扩展功能。

AI 自动会议纪要尚未实现。ESP32-S3-Touch-AMOLED-2.16 定位为桌面录音终端而非手表，当前保留**硬件预览**标识：
共享 I²C／PMIC 间歇异常及长期稳定性仍未关闭，不建议在稳定性验收完成前把它作为重要录音的唯一存储。

**项目价值（面向开发者）**：单个仓库贯通固件、BuzzLink 协议、Beecord Studio 与本地转写，可脱离硬件开发测试；包含签名与公证、签名 A/B 固件升级与首启回滚；实现状态与验收记录如实公开，Apache-2.0 许可可复用。版本演进记录见 [Releases](https://github.com/scottli139/beecord/releases) 与 [CHANGELOG](CHANGELOG.md)。

- [官方网站](https://beecord.beeuc.com/)（中文／English）
- [无需硬件的快速体验](#try-beecord-studio-without-hardware)
- [实体设备构建与烧录](#build-and-flash-the-watch-firmware)
- [隐私与数据控制](#privacy-and-data-control)
- 详细文档以中文为主：[固件](docs/FIRMWARE.md) · [BuzzLink 协议](docs/BUZZLINK.md) · [Studio 技术设计](docs/studio-tech-design.md) · [测试](docs/TESTING.md)
- [发布镜像](docs/RELEASE_MIRRORS.md)：已校验的 DMG 与双板 BIN；支持 Studio 辅助的签名 A/B 固件更新，设备不自行联网更新。

</details>

## Why Beecord

- **Record independently** — capture 16 kHz mono Ogg Opus or WAV recordings to a microSD card, directly from the watch or the desktop terminal.
- **Local-first by design** — keep original audio, playback files, metadata, waveforms, and transcripts in a local file-based library you can inspect in Finder.
- **An open protocol, not a black box** — BuzzLink specifies framing, fragmentation, CRC checks, file downloads, cancellation, recovery, and time synchronization.
- **Develop without the board** — BuzzLinkSim supplies synthetic recordings, a same-Mac loopback transport, BLE peripheral mode, and fault injection. A separate SDL2-based simulator runs the actual 2.16 LVGL desktop pages and captures 480×480 frame buffers.
- **Choose how to transcribe** — use on-device FireRedASR2 with punctuation restoration, or explicitly opt in to an OpenAI-compatible cloud endpoint.
- **Stay on top of medication** — on the 2.16 desktop terminal, scheduled reminders and one-tap taken / skipped / snooze records help you remember a dose and confirm whether you have already taken it (2.16 only; not a medical device).
- **A home screen that tells you what's happening** — on 2.16, the home view pairs a large clock and one-tap recording with a live input-level meter while recording, an explicit paused state, free-storage and pending-sync indicators, and the latest recording's status.
- **Built for how a desktop unit is placed** — on 2.16, the screen automatically flips between upright and inverted based on gravity so it reads correctly even when plugged in or placed at another angle, with a persistent Settings auto-rotate switch (default on). Porcelain (light) and Graphite (dark) themes switch immediately and are remembered.
- **A mechanical-style metronome on your desk** — on 2.16, a mechanical-inspired pendulum, 39-mark tempo scale and draggable weight slider (40–208 BPM, with ±1/±10 buttons) and a crown button provide rhythm practice and pre-recording tempo reference, with a five-position bell lever (off, or chime every 2, 3, 4, or 6 beats) and three volume levels. It sounds independently of the system beep switch and keeps the screen awake while running. Recording always wins: recording start stops it before opening the mic, starting during recording or pause is refused, and leaving the page, turning the screen off or an interrupt stops it without auto-resuming (2.16 only; no metronome on 2.06).
- **Power status, calm review and microSD diagnostics** — on 2.16, a power card explains in plain terms whether USB charging, full-battery USB supply, paused charging or the battery is running the unit and for how long. Only unexpected power loss, low-voltage shutdown or a firmware crash raise a review card; a host USB serial reset never raises an alarm and opens a dedicated explanation page instead. Run a 5/10/20 minute screen-off standby check (battery voltage drop rate in mV/min, not current draw; due medication reminders still ring and recording always wins) or export boot history, power windows, current-boot logs, system and task snapshots, medication records and any valid crash dump into one folder on the microSD card (medicine names and doses are redacted by default and a manifest file marks a finished run; 2.16 only).
- **A quiet desk break that respects recordings** — on 2.16, a silent 3–6 level Hanoi puzzle with undo and restart confirmation gives you a small offline distraction that never opens the speaker or interferes with an ongoing recording (2.16 only).

## What makes Beecord more than a demo

Beecord is a complete, inspectable recorder stack — device firmware, BLE protocol, desktop app, and local transcription — that you can run, study, test without hardware, and fork.

- **End-to-end reference implementation** — one repository covers audio capture, Ogg Opus encoding and muxing, BuzzLink sync, the SwiftUI desktop client, and local transcription. Every layer is documented and open to inspect or reuse.
- **Engineering practice you can inspect** — signed and notarized macOS builds, Ed25519-signed appcast and firmware manifests, Studio-assisted signed A/B firmware updates with first-boot health checks and rollback, and CI gates. See [release mirrors](docs/RELEASE_MIRRORS.md), [firmware OTA](docs/FIRMWARE_OTA_PLAN.md), and [testing](docs/TESTING.md).
- **Develop and test without the board** — BuzzLink publishes frame-level test vectors with CRCs replayed by both firmware and Swift tests; BuzzLinkSim provides loopback transport and fault injection; an SDL2 host simulator renders the real 2.16 LVGL pages. See the [BuzzLink specification](docs/BUZZLINK.md) and [host simulator](firmware/sim/README.md).
- **Local-first as a design constraint** — recordings, transcripts, and medication data stay on your devices; cloud transcription requires per-upload confirmation; API keys live in the macOS Keychain; devices never fetch updates on their own. The limits are stated too: current BLE sync does not use encryption.
- **Honest status and open reuse** — implemented, hardware-preview, and planned work are tracked separately (AI summaries are not implemented yet), and acceptance records cite what was actually verified. Apache-2.0 with commercial use welcome; usable as a reference or starting point for your own local-first recorder. See [commercial use considerations](docs/COMMERCIAL.md).

## What works today

| Area | Availability | What it does for you |
|---|---|---|
| Watch recording (2.06) | Available | One-button Ogg Opus (~44 kbps) or WAV recording to FAT32 microSD, pause/resume and markers, power/RTC support, and crash recovery |
| Desktop recorder (2.16) | Hardware preview | Touch and key recording, automatic time sync, charging and battery status, FAT32 formatting, Ogg/WAV recording, and a glanceable home screen (live input level, clear paused state, storage and sync indicators) |
| Screen orientation & themes (2.16 only) | Available | Gravity-based automatic display rotation so the screen stays readable when placed or plugged in differently (with a persistent Settings auto-rotate switch, default on), plus Porcelain (light) and Graphite (dark) themes |
| BLE device sync | Available | Bluetooth file downloads with CRC-16 integrity checks, cancel and resume after disconnection, automatic time sync, and on-demand or always-on Bluetooth |
| Medication reminders (2.16 only) | Available | Device reminders with taken / skip / snooze, backfill and record edits, silent display during recording, and time-validity safeguards; plan editing, history, and conflict resolution in Studio (no medication entry on 2.06; not medical advice) |
| Metronome (2.16 only) | Available | Mechanical-style tempo scale and weight slider (40–208 BPM), crown start/stop, bell lever (off or every 2/3/4/6 beats), 3 volume levels, independent sound not governed by the system beep switch; hard mutual exclusion with recording (recording wins, never auto-resumes) and screen kept awake during runs; no metronome on 2.06 |
| Power status & diagnostics (2.16 only) | Available | Plain-language power source and interval duration, restrained loss/low-voltage/crash review cards (USB serial resets never pop an unread card), four-grade power health with self-heal counts, 5/10/20 min screen-off standby voltage-drop checks that never silence medication reminders, and one-click troubleshooting bundle export to microSD with default medicine redaction and a final manifest file; no power widget or export page on 2.06 |
| Desktop mini game (2.16 only) | Available | Built-in silent Hanoi puzzle (3–6 levels, two-tap moves, undo, two-step restart confirmation, move count vs. minimum, and crown rewards) that never plays sounds or interferes with recording; no game entry on 2.06 |
| Playback, library & file management | Available | Waveform seeking, playback speed, recording metadata editing, local multi-select and batch deletion, multi-format export (Ogg/M4A/WAV and timestamped Markdown), and viewing or batch-deleting device files from Studio (playback and file deletion on the device itself are not provided) |
| Local transcription | Available | Offline FireRedASR2 with VAD and punctuation restoration on Apple silicon, resumable model downloads, and archive import (model download required on first use) |
| Cloud transcription | Available | Optional OpenAI-compatible cloud transcription with user-supplied key stored in macOS Keychain and explicit confirmation before each upload |
| Firmware updates | Available | Studio-assisted signed A/B updates with integrity checks, first-boot health checks and automatic rollback; recordings and settings preserved in normal updates; devices never download updates over the network themselves |
| AI summaries | Planned | Not yet implemented (settings and detail-page placeholders only) |

> Real-world meeting validation, long-run stability checks and power measurements are still in progress; hardware status for each board is stated honestly above and detailed in [Firmware](docs/FIRMWARE.md) and [Testing](docs/TESTING.md).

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

### 2.16 desktop experience and Hanoi

On the 2.16 desktop recorder, the home screen is built around a glanceable clock and a one-tap record button. While recording, a live level meter shows that audio is coming in; when paused, it switches to an explicit "paused" state with a prompt for double-clicking the record key to resume and still meter bars. Storage free space and pending-sync badges, plus a recent-recording status pill, keep daily state visible without opening menus.

Gravity-based auto-rotation keeps the screen upright for how the unit sits on the desk or is plugged in (for example, USB cable pointing up or down), with a persistent **自动旋转** switch in Settings (on by default; turn off to lock to the default orientation). The animation below illustrates how the screen flips its UI back to face the viewer when the body is turned 180°:

<p align="center">
  <img src="docs/images/auto-rotate-demo-porcelain.gif" width="380" alt="2.16 auto display orientation demo: device flips 180 degrees while on-screen UI flips back upright (simulator UI)">
</p>

*Illustrative animation using simulator-rendered 2.16 firmware UI; switch timing is slowed down to show the correction step clearly.*

<p align="center">
  <img src="docs/images/2.16/h1-home-porcelain.png" width="270" alt="2.16 desktop home screen in Porcelain theme (simulator)">
  <img src="docs/images/2.16/h1-home-recording-porcelain.png" width="270" alt="2.16 desktop home screen showing live input level while recording (simulator)">
  <img src="docs/images/2.16/h1-home-graphite.png" width="270" alt="2.16 desktop home screen in Graphite theme (simulator)">
</p>

*Simulator-rendered firmware UI with sample data (clock, battery and file names). See the [desktop overview sheet](docs/images/h1-home-gallery-en.png) for paused and all-synced states.*

The **小组件** (Widgets) page uses visual cards that show real status at a glance, in order: today's medication progress, the current metronome tempo and bell setting, power supply status, and the current Hanoi state (four cards in total; scroll down past the third card to reach Hanoi). Tap anywhere on a card to open its page, and switch freely between Porcelain and Graphite themes. Tools that are not available are not shown as placeholder cards.

<p align="center">
  <img src="docs/images/pwr-widgets-porcelain.png" width="270" alt="Four-card widgets view showing medication and metronome cards with the power status card peeking below (simulator)">
  <img src="docs/images/metro-detail-porcelain.png" width="270" alt="Mechanical-style metronome detail page in Porcelain (simulator)">
  <img src="docs/images/metro-detail-graphite.png" width="270" alt="Mechanical-style metronome detail page in Graphite (simulator)">
</p>

*Simulator-rendered firmware UI with example schedule data (medication cards show time-slot labels only, never drug names). See the [widget overview sheet](docs/images/widgets-sticker-gallery-en.png).*

The 2.16 **metronome** brings a mechanical tempo instrument to the desk: drag the scale window up to slow down or down to speed up (40–208 BPM), or use the ±1/±10 buttons; tap the crown button to start and stop, pull the bell lever between off and every 2, 3, 4, or 6 beats (turning the first beat into a bell chime and the rest into ticks), and tap the volume capsule to cycle low, medium and high. Tuning settings are remembered across stops and reboots. It never competes with recording or your ears' priorities: a medication reminder, system beep, theme switch, screen-off, page switch or recording start stops playback cleanly with no auto-resume, and the page explains why.

<p align="center">
  <img src="docs/images/metronome-demo-sim.gif" width="380" alt="2.16 mechanical-style metronome UI demo: pendulum swing and beat dot progression at 120 BPM (simulator UI)">
</p>

*Animation rendered from the 2.16 firmware UI in the host simulator (not camera footage; 120 BPM visual loop over 4 beats). Metronome audio itself is produced on the device speaker.*

The 2.16 **power status** card opens a plain-language power page that separates USB charging, full-battery USB supply, paused USB charging and battery power, and tracks how long the current interval has lasted. Review cards appear only for unexpected power loss, low-voltage shutdown or a firmware crash; USB host resets are listed without raising an alarm and open a dedicated explanation page. The **standby check** measures battery voltage drop rate over 5, 10 or 20 minutes with the screen off on battery power (a relative mV/min indicator, not a current-meter reading); it runs in the background, never turns the screen on when finished, never mutes a due medication reminder, and stops on its own for a reminder, USB plug-in, recording start or low battery while keeping the raw CSV. The **diagnostic export** page (from Settings or from the power page) saves current-boot logs, boot and power history, system and task stack snapshots, module counters, medication records and any valid crash dump into a fresh dated folder on the microSD card; medicine names and doses are redacted by default, and export yields immediately when recording starts. Copy the folder after powering off or with a card reader rather than pulling the card while running.

The built-in **Hanoi** mini game is a quiet desk distraction for breaks between tasks: 3 to 6 levels, two-tap moves (tap a peg to select, tap another to move, tap again to cancel), undo, a two-tap restart confirmation, and levels locked mid-game. Finishing in the minimum number of moves earns a special gold crown, and every completion shows a crown and step summary. It is completely silent and never opens the speaker; while recording in the background, a timer capsule shows recording status and the game stays silent. Interrupts such as undoing, leaving the page, turning the screen off, or a reminder simply stop the celebration and show the correct static result.

<p align="center">
  <img src="docs/images/hanoi-win-fx-porcelain.gif" width="360" alt="Hanoi crown-and-confetti win celebration in Porcelain (simulator)">
  <img src="docs/images/hanoi-win-fx-graphite.gif" width="360" alt="Hanoi crown-and-confetti win celebration in Graphite (simulator)">
</p>

*Win celebration captured from the firmware UI in the host simulator (not camera footage). See the [Hanoi overview sheet](docs/images/hanoi-gallery-en.png) for gameplay and recording-safe states.*

## How it works

![Beecord workflow: record on the watch, synchronize with BuzzLink, play and transcribe in Studio, then export locally](docs/images/flow.png)

The same BuzzLink implementation is shared across development and testing: the firmware and macOS package replay common JSON protocol vectors, while Studio and BuzzLinkSim can run together without a physical device.

## Quick start

### Download Beecord Studio for macOS

Download the signed and notarized **Beecord Studio 0.5.13** DMG for Apple silicon Macs from [Beecord Downloads](https://beecord.beeuc.com/dl/s/docs/ms/v0.5.13/Beecord-Studio-0.5.13-macos-arm64.dmg). macOS 15 or later is required. Open the DMG and drag Beecord Studio to Applications.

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

For 2.16 desktop UI work, the [host simulator](firmware/sim/README.md) runs the actual C pages with LVGL 9.6 and SDL2 on macOS. Use `make -C firmware/sim` to build an interactive 480×480 window, or `make -C firmware/sim scenes` to render all 140 scenes (core recorder and appearance scenes, medication, metronome, power/diagnostics and widget-card scenes, and Hanoi scenes) to BMP/PNG without a device. This validates page behavior and layout, not the physical display, touch controller, keys, audio, or BLE hardware.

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

**ESP32-S3-Touch-AMOLED-2.16 notes:** **hardware preview**. It builds with ESP-IDF 5.5.6 / BSP 2.0.1 as `beecord-amoled-2.16.bin` in a separate build directory (`-DBEECORD_BOARD=esp32_s3_touch_amoled_2_16`).

- It is a **desktop recorder, not a watch**: it uses desktop navigation and does not share the watch UI. The 2.16 image includes desktop features (medication reminders, widget cards, Hanoi, appearance themes and auto display rotation); the 2.06 watch image does not contain these features. Never cross-flash the two boards' firmware.
- Core hardware paths (display, touch, keys, recording, TF storage, charging status, themes, auto-rotation and BLE firmware update) have been exercised on device. Shared-I²C/PMIC intermittent faults and long-run stability remain open; do not treat OTA health confirmation as proof of long-term stability.
- See the [firmware guide](docs/FIRMWARE.md) and [2.16 port notes](docs/HARDWARE_PORT_AMOLED_2_16.md) for build, power-on and recovery details.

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
- Explore additional desktop widget ideas (such as environmental or level tools) only after individual review and implementation; unshipped tools are not shown in the UI. Recording remains the core product. See the [2.16 widget plan](docs/WIDGETS_AMOLED_2_16.md).
- Implement AI-summary generation and export with the same explicit data-control model as cloud transcription.
- Add English localization to Beecord Studio.

The detailed firmware milestones and Studio design history remain in the [documentation](#documentation).

## Development

### Test gates

Select suites by change scope using [TESTING.md §2](docs/TESTING.md). Documentation- and image-only changes do not require these automated suites; use link/asset checks, render and inspect affected images, and pass `git diff --check`. Product-facing README copy and gallery poster `COPY` text changes must also pass `python3 tools/check_product_copy.py` and `python3 -m unittest discover -s tools -p 'test_product_copy.py' -v`. CI still runs the complete workflows.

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

Please do not submit real recordings, personal data, API keys, or proprietary material. Synthetic fixtures are sufficient for protocol and audio tests. Questions and setup help are welcome in [GitHub Discussions → Q&A](https://github.com/scottli139/beecord/discussions/categories/q-a) (English or 中文).

## License and acknowledgments

Beecord is available under [Apache-2.0](LICENSE). Copyright notice: [NOTICE](NOTICE). Commercial use is welcome; certifications, privacy obligations, and patent considerations remain the deployer's responsibility. See [COMMERCIAL.md](docs/COMMERCIAL.md) and [TRADEMARK.md](TRADEMARK.md).

Built with ESP-IDF, NimBLE, LVGL, SwiftUI, sherpa-onnx, and Phosphor icons. Local transcription uses FireRedASR2-AED, Silero VAD, and CT-Transformer models. Native ASR third-party notices are listed in [tools/asr-bridge/THIRD_PARTY_NOTICES.md](tools/asr-bridge/THIRD_PARTY_NOTICES.md).
