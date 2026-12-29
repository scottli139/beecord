# Changelog

## [0.6.0] - 2026-12-29

### Fixed

- Fix WAV export failing inside App Sandbox with `The file “.audio-export-…” doesn’t exist.` (`AudioExporter.swift`): Studio 0.5.13 wrote its streaming temporary file into `destination.deletingLastPathComponent()` (`.audio-export-<UUID>.tmp`) before moving it over `destination`. Under `com.apple.security.files.user-selected.read-write`, `NSSavePanel` grants write access to the selected file itself, not write access to its containing directory, so `FileManager.createFile` for a sibling temporary file was denied (and its return value was unchecked), and `FileHandle(forWritingTo:)` then threw `NSFileNoSuchFileError` outside the inner `do/catch` block. Keep all temporary export files inside a per-export subdirectory of the app container's `FileManager.default.temporaryDirectory` (removed in `defer`), check `createFile` success, and commit only after decoding/writing and RIFF header finalization succeed, with `destination.startAccessingSecurityScopedResource()` / `stopAccessingSecurityScopedResource()` pairing.
- Fix cross-volume overwrite failure when committing temporary exports (`AudioExporter.swift`): `replaceItemAt` can fail when `destination` is on a different filesystem from the temporary directory (for example when `~/Downloads` is a symlink to an external volume). `commitTempFile` uses `moveItem` for new files and `replaceItemAt` for existing files, falling back to `removeItem` + `moveItem` when replacement fails; both WAV export and `m4a`/`ogg` direct-copy exports now share this non-destructive commit path.

### Added

- Add `AudioExporterTests` coverage for zero sibling temporary files in the destination directory, container temp directory cleanup, and missing-source `m4a` failure preserving an existing destination.
- Add `DeviceSyncUITests.testAudioExportViaSavePanel` and a dedicated parallel `sandbox-export-test` CI job in `mac-test.yml` (`CODE_SIGNING_ALLOWED=YES CODE_SIGN_IDENTITY="-" CODE_SIGN_STYLE=Automatic DEVELOPMENT_TEAM=""`, with an explicit `codesign` `com.apple.security.app-sandbox` entitlement check on the built app) that drives a real `NSSavePanel` through Powerbox to export WAV (new file and overwrite confirmation) and `m4a`, verifying RIFF/WAVE header, ASBD sample rate and byte-identical copy. Existing `mac-test` runs with `CODE_SIGNING_ALLOWED=NO`, which builds an unsigned entitlements-free linker-signed app where App Sandbox is not enabled and cannot catch sandbox-only file permission bugs.

### Changed

- Move Beecord Studio to the `0.6` version line (`0.6.0` / build `20`; `MARKETING_VERSION` 0.5.13 → 0.6.0, `CURRENT_PROJECT_VERSION` 19 → 20, keeping Studio's own monotonic build counter for Sparkle). Device firmware remains 0.6.6 / build 649 (`channels/stable.json*` and `firmware-manifest.json` unchanged), BuzzLink protocol unchanged.

[0.6.0]: https://github.com/scottli139/beecord/releases/tag/v0.6.0

## [0.5.13] - 2026-12-28

### Fixed

- Fix Beecord Studio crash with no output file when exporting WAV (`AudioExporter.swift`): `writeWAV` passed `track.load(.nominalFrameRate)` as `AVSampleRateKey`, which for AAC audio is the compressed frame rate per second (`46.875` for 48 kHz AAC) rather than the sample rate (`48000`). The resulting `Int(46.875) = 46` Hz value is outside the `AVAssetReaderTrackOutput` valid range (`8000...192000` Hz), so `-[AVAssetReaderTrackOutput initWithTrack:outputSettings:]` threw an uncaught `NSInvalidArgumentException` (Objective-C exception cannot be caught by Swift `try/catch`) and terminated the app (`SIGABRT`) before any file was written. Read both `mSampleRate` and `mChannelsPerFrame` from `CMAudioFormatDescriptionGetStreamBasicDescription` (the format description stream description) instead, and pre-validate the sample rate against `8000...192000` Hz and channel count against `1...32` so invalid values throw `ExportError.decodeFailed` instead of reaching `AVAssetReaderTrackOutput`.
- Make WAV export resilient and bounded in memory (`AudioExporter.swift`): stream decoded 16-bit little-endian PCM chunks (explicit `AVLinearPCMIsBigEndianKey: false`) into a same-directory temporary file with a placeholder RIFF header, then seek back to fill in the final 44-byte header only after decoding completes without `reader.status == .failed`, close the handle once, and move the finished file over `destination`. Failures clean up the temporary file and no longer delete or partially overwrite an existing export at the destination; avoids accumulating the full PCM buffer plus a second copy in RAM for long recordings.
- Add `AudioExporterTests` (`BuzzLinkAudioTests`) covering WAV export from `Transcoder`-produced AAC `.m4a` fixtures (`sample-05s.ogg`), RIFF/WAV header field consistency and duration match against the source asset, overwriting an existing destination on success, corrupted-source failure throwing a Swift `Error` without crashing and preserving the existing destination, missing-source `sourceUnreadable` preservation, and `m4a`/`ogg` copy and unsupported-format branches.

### Changed

- Bump Beecord Studio to 0.5.13 / build 19 (`MARKETING_VERSION` 0.5.10 → 0.5.13, `CURRENT_PROJECT_VERSION` 18 → 19). Studio jumps from 0.5.10 to 0.5.13 because tags `v0.5.11` and `v0.5.12` were already used by firmware releases sharing the `v*` tag namespace. Device firmware remains 0.6.6 / build 649 (`channels/stable.json*` and `firmware-manifest.json` unchanged), BuzzLink protocol unchanged.

[0.5.13]: https://github.com/scottli139/beecord/releases/tag/v0.5.13

## [0.6.6] - 2026-12-28

### Fixed

- Refresh cached relative boot time labels on the 2.16 power page when the calendar day or RTC validity changes (`pwrw_model.h/.c`, `pwrw_bridge_esp.c`): `time_label` strings such as `今天 HH:MM` / `昨天 HH:MM` were formatted once inside `refresh_review_cache()` and only refreshed while `!s_review_ready`, on boot history `next_seq` changes, or during 5 s retries within the first 60 s after boot. A device left running across midnight without a new boot (for example after short-press PWR screen-off rather than a full power cycle) therefore kept showing `今天 HH:MM` the next day for boots that actually happened yesterday or earlier. Add pure gate `pwrw_review_cache_refresh_due` (`pwrw_review_refresh_input_t`) that keeps the original three conditions and also triggers a single cache refresh when RTC validity flips or the local calendar day (`epoch / 86400`) differs from the last refresh (midnight crossing or RTC/time-sync day jumps in either direction); same-day time-of-day adjustments do not trigger. Track `s_cache_rtc_valid` / `s_cache_rtc_epoch_s` in the ESP snapshot bridge and evaluate the gate in `pwrw_bridge_tick_1hz` (1 Hz from `power_poll_task`, still running while LVGL is paused at screen-off) without adding per-second `diag_lock` history copies. The 100 ms UI model pump updates visible labels via its `strcmp` guard, and the review detail `time_label` and serial `pwrw` snapshot read the same refreshed cache.

### Changed

- Increment device firmware to 0.6.6 / build 649 for both boards. 2.06 is rebuilt at the shared version with unchanged watch features and zero `pwrw_` / desktop power symbols; Beecord Studio remains 0.5.10 / build 18, Appcast and BuzzLink frame/medication protocols are unchanged, and release builds keep `BEECORD_UI_INJECT` and `BEECORD_DIAG_TEST_COMMANDS` off.

[0.6.6]: https://github.com/scottli139/beecord/releases/tag/v0.6.6

## [0.6.5] - 2026-12-26

### Fixed

- Restore reliable 2.16 bottom dock button taps (`touch.c`, `touch_hold.h`, `desk_task.c`): `board_touch_new` now sets `int_gpio_num = GPIO_NUM_NC` so `esp_lvgl_adapter` 0.6.4 runs in pure-polling mode (`with_irq=false`) and invokes `custom_touch_read` on every 16 ms LVGL indev timer tick instead of gating reads behind a binary IRQ semaphore. With IRQ gating, the GPIO ISR only released `touch_sem` (merging multiple touch reports) and `esp_lv_adapter_request_wake_from_isr` only flags auto-sleep without waking `lvgl_worker`, while non-IRQ ticks re-reported cached coordinates/state; real touch sessions on 0.6.4 recorded `maxStep=233` px jumps and `revF=8` reversals over 73 presses (`samples=828`), and merged presses landed on scrollable containers so LVGL 9.6 skipped `LV_EVENT_CLICKED` when `indev->pointer.scroll_obj != NULL` (dock buttons act on `LV_EVENT_CLICKED`). With `GPIO_NUM_NC` the adapter creates no `touch_sem` and reads every tick (~50 Hz measured). The redundant 20 ms `touch_hold_poll_timer_cb` (`esp_lv_adapter_touch_notify_interrupt` nudge) is removed.
- Shorten the `touch_hold` failure-hold budget from 120 ms to 32 ms (`TOUCH_HOLD_FAIL_BUDGET_MS`): CST9220 `data[6] != 0xAB` (`ESP_ERR_INVALID_RESPONSE`, report/ACK not ready) also occurs in the brief window before the release report is written, and 120 ms of coordinate hold stretched releases and merged fast consecutive taps into one long press. Valid `count=0` reads still release immediately; failure hold bridges only short gaps without inventing motion.
- Cut idle model-pump render storms on 2.16 secondary pages (`desk_home.c`, `desk_list.c`, `desk_sync.c`, `desk_settings.c`, `desk_shell.c`): LVGL 9.6 `lv_label_set_text` always frees/reallocates the label buffer and invalidates layout, and style setters invalidate locally without equality checks. Add value-equality guards for label text, text/bg colors, visibility, `LV_STATE_DISABLED`, bar value and page-head meta text so unchanged labels/styles are not rewritten on each 100 ms model pump.
- Avoid full 16-page theme restyle on every page switch (`desk_shell.c`): `desk_shell_navigate` now runs `desk_theme_sync_page()`, signature-cached `nav_update()` (per-item style signature `on_flag | (theme << 1)` plus existing icon guards) and `page_apply_theme_for(page)` for the target page only (all four power pages map to `desk_pwr_apply_theme()`), followed by `render_secondary_now`. Full theme changes still call `desk_shell_refresh_theme()` across all pages and overlays; `desk_shell_create` calls `desk_shell_refresh_theme()` once after `nav_create` so `s_screen`/`s_container` backgrounds (`D_BG`) and all initial page theme styles are applied before the first targeted navigation.

### Changed

- Increment device firmware to 0.6.5 / build 648 for both boards. 2.06 is rebuilt at the shared version with unchanged watch features and zero `touch_hold` / `pwrw_` / desktop power symbols; Beecord Studio remains 0.5.10 / build 18, Appcast and BuzzLink frame/medication protocols are unchanged, and release builds keep `BEECORD_UI_INJECT` and `BEECORD_DIAG_TEST_COMMANDS` off.

[0.6.5]: https://github.com/scottli139/beecord/releases/tag/v0.6.5

## [0.6.4] - 2026-12-25

### Fixed

- Fix 2.16 power and diagnostics sub-page scrolling from non-button areas (`desk_pwr.c`): the scroll body built by `clear_obj` had `clickable=false` while the outer page container had default `clickable=true`, `scrollable=false` and `press_lock=1`. `lv_indev_search_obj` therefore skipped the scroll body and returned the outer page on card and text regions (hero, health, voltage/temperature panels and gaps), so `lv_indev_find_scroll_obj` walking up the ancestor chain never reached the child scroll body and vertical swipes produced zero displacement. On-device measurement before the fix confirmed 12/12 card-origin swipes produced `dScroll=0`. The scroll body is now a clickable hit-test background itself (`lv_obj_set_clickable(b, true)`), so non-button cards resolve to the scroll body while child buttons still take priority.
- Fix 2.16 touch sample integrity on `esp_lv_adapter` 0.6.4 (`desk_task.c`, `touch_hold.c`): the adapter's default IRQ read callback ignores the return value of `esp_lcd_touch_read_data()` and then calls `esp_lcd_touch_get_data()`, which always returns `ESP_OK` and exposes the driver-cached `points`/coordinates even when `0xD000` reading returned `ESP_ERR_INVALID_RESPONSE` (no fresh CST9220 report / ACK byte not `0xAB`) or failed I2C transfers. Stale coordinates and stale point counts could be injected as fresh samples (backward vectors canceling `scroll_sum`, polluted throw history, missed initial press travel, phantom release or stuck press). Touch input now registers an adapter `custom_touch_read` callback that checks `read_data` status itself and drives a pure C `touch_hold` state machine: only successful reads update point/count; failed reads during a press hold the last reported coordinate and `PRESSED` state for at most 120 ms (identical repeated coordinate yields zero LVGL vector, never backward drift or fake release), emit one clean release after the budget expires, and never turn read failures into press edges. Release on a valid `count=0` sample is immediate. The indev read timer period is set to 16 ms and a 20 ms LVGL timer nudges `esp_lv_adapter_touch_notify_interrupt` only while pressed (zero idle I2C reads when released and no IRQ) so a missed release IRQ cannot latch press indefinitely. Official 100 ms single-transfer touch I2C timing is preserved unchanged (a 25 ms timeout was A/B tested and reverted because it broke CST9220 boot config writes); `touch_io.c` only gains passive atomic counters. Adds 23 host unit assertions for the hold state machine including tick wraparound and budget boundaries.
- Make 2.16 touch boot initialization resilient (`desk_task.c`, `screen_pwr_set_indev`): boot `board_touch_new` / adapter registration now runs up to 3 bounded attempts 100 ms apart and, if still unavailable, schedules a background LVGL timer retry every 2 s up to 30 attempts that stops on first success and syncs the indev with `screen_pwr` for correct screen-off enable state. Previously one CST9220 init failure during a shared-I2C glitch left touch unavailable for the entire boot (observed on a real boot, `ui touch` = `touch not init`).
- Cut 100 ms power page and hidden page render churn (`desk_pwr.c`, `desk_shell.c`): label font/color/long-mode, badge, button, margin, padding, min-height and progress-bar width setters now run only when the value or theme changes (theme switches still force full application); `desk_shell_render` renders only the currently visible secondary page in the 100 ms model pump and refreshes the target page once on navigation. On-device 8 s idle power page A/B: rendered frames 81 to 7, invalidated pixels 104,722,080 to 114,520 (-99.89%), model pump setter time 9,123 us to 1,168 us; 4 s touch read probe (`tprobe`) samples rose from 44 (~11 Hz) to 201 (~50 Hz) with zero stale samples injected. Full-viewport scrolling A/B on 12 alternating card-origin swipes reached symmetric signed displacement (+199.33 px / -199.33 px mean, finger travel 170 px plus throw) with zero button actions (`acts` delta 0 on all 12) and page unchanged; a 64-stroke mixed-zone stress run (hero, health, record-button column and `hint` row origins, both directions) recorded 0 actions, 0 page changes, 0 watchdog/panic text in serial output and zero spontaneous resets.

### Changed

- Increment device firmware to 0.6.4 / build 647 for both boards. 2.06 is rebuilt at the shared version with unchanged watch features and zero `touch_hold` / `pwrw_` / desktop power symbols; Beecord Studio remains 0.5.10 / build 18, Appcast and BuzzLink frame/medication protocols are unchanged, and release builds keep `BEECORD_UI_INJECT` and `BEECORD_DIAG_TEST_COMMANDS` off.

[0.6.4]: https://github.com/scottli139/beecord/releases/tag/v0.6.4

## [0.6.3] - 2026-12-25

### Fixed

- Fix a medication snapshot reader livelock on 2.16 that could freeze the UI (`lvgl_worker` spinning on an odd sequence counter at priority 3), starve the priority-2 `med` writer task, the priority-2 serial console task and `IDLE0` on CPU 0 (task watchdog repeatedly reporting `IDLE0` without rebooting), while touch input and display updates stopped responding. `device_model_med_*` now uses one shared PSRAM buffer guarded by a priority-inheriting kernel mutex on writers (`xSemaphoreCreateMutex` / host `pthread_mutex_t`) and a non-blocking try-lock on readers (`xSemaphoreTake(..., 0)` / `pthread_mutex_trylock`): writers serialize with priority inheritance between the `med` and BLE publisher tasks, and readers never spin or block on a busy writer, keeping the caller's previous complete snapshot on contention. Adds a multi-thread byte-pattern stress test with a timeout watchdog plus ASan/UBSan and ThreadSanitizer clean runs.

### Changed

- Refine 2.16 power health classification: an earlier I2C resync/probe failure (`i2c_resync_fail > 0`) no longer latches `需检查` with the amber top banner for the rest of the boot after sampling has recovered (`consec_sample_errs == 0`). Strong `需检查` is now reserved for voltage-rail fix failures (`rail_fix_fail > 0`), three or more consecutive sample errors, or an `i2c_resync_fail` history whose latest sample is still failing; recovered bus resync failures display `已自愈` without a top banner (`总线曾波动已恢复 · 当前采样正常` plus recovered history count). The power page amber failure banner itself remains non-clickable, with the `导出诊断` button directly below.
- Increment device firmware to 0.6.3 / build 646 for both boards. 2.06 is rebuilt at the shared version with unchanged watch features and zero `pwrw_` / desktop power / metronome symbols; Beecord Studio remains 0.5.10 / build 18, Appcast and BuzzLink frame/medication protocols are unchanged, and release builds keep `BEECORD_UI_INJECT` and `BEECORD_DIAG_TEST_COMMANDS` off.

[0.6.3]: https://github.com/scottli139/beecord/releases/tag/v0.6.3

## [0.6.2] - 2026-12-25

### Added

- Add the 2.16 power and diagnostics widget on the desktop `小组件` page (2.16 only; production order `medication -> metronome -> power status -> Hanoi`, four scrollable cards with header `4 项` and third-card title peek): three-state USB/battery supply explanation (`USB 充电中` / `USB 供电 · 电池已满` / `USB 供电 · 暂未充电` / `电池供电中`) with current supply interval duration, four-grade power health badge (`正常` with self-heal count / `已自愈` / `需检查` / `待确认`), and recent power-up history. Reuses the power task's 1 Hz cached PMIC/ADC snapshot without adding steady-state I2C polling.
- Add power-on review classification and detail pages for 2.16: unread amber review banner/card only for unexpected power loss (`loss`), low-voltage poweroff (`lowvolt`) and firmware panic (`panic`), with NVS-persisted `pwr_rev_ack` acknowledgement watermark; software reset (`SW`, including OTA slot switch) is labeled `软件重启` without an unread card; host USB serial reset (`USB`) is listed separately with a clickable `USB 复位` explanation page (`detail_available`) and never raises an amber card; expected manual poweroff flag `pwroff_exp` is written at 4.5 s hold and consumed once on next boot so normal power-on is `normal` instead of `loss`. Incident pre-power VBAT/PCT values align to the last persisted power window with explicit ~30 s lag note or `--` fallback when unaligned/stale (>24 h).
- Add 2.16 standby battery health test (`pwrw_test` pure logic, `pwrw_test_esp` 1 Hz state machine on `power_poll_task`, shared `desk_pwr` UI and host simulator backend): 5/10/20 min pure-battery screen-off VBAT decline-rate measurement (mV/min voltage slope, not current mA), two-pass streaming fixed-effects OLS over CSV excluding first 60 s settle and non-effective screen-on/gap segments, atomic `.tmp`+rename `.json` sidecar with read-back memcmp verification, badge rules (`完整测量`/`参考有效`/`参考结果`/`样本不足`), last-report review row from sidecar scan on FAT root (`PL_W2T_NNNN.CSV`/`.json`), orphan/incomplete CSV notice without blocking new runs. Test pslog uses `suppress_med=false` so medication reminders are never muted: reminder prompt-count edge, VBUS reconnect (2-sample streak), recording start, low battery, FW update, metronome start or SD I/O error abort cleanly with CSV kept and sidecar written; early-finish keeps CSV (`early`/`user_early`), cancel waits for pslog `fclose` then deletes CSV on `diag_worker` with no sidecar and `cancel_event_seq` only after delete success. Completion never wakes screen, never holds screen awake, and never touches user screen-off settings or RTC/mic I2C. Start gates require VBUS absent (even full-charge stop-charge with VBUS is rejected), battery >=20% known and no low-battery flag, TF mounted with >=4 MB free, and no rec/FW/export/pslog/format/metronome busy.
- Add 2.16 full diagnostics export to FAT32 TF card (`pwrw_export` pure logic and `pwrw_export_esp` background backend on a persistent internal-SRAM 8 KB `diag_worker` sleeping on a length-1/4 queue) with dual entry into one shared page: Settings `诊断与导出` row (between time-sync status and About, `< 设置`, Settings nav highlight) and Power home/review `导出诊断` button (`< 电源`, Widgets nav highlight). Writes an independent `/sdcard/DIAG_YYYYMMDD_HHMMSS/` directory containing `boot_history.jsonl`, `power_windows.jsonl`, `runtime_logs.txt` (64 KB PSRAM log ring), `system_snapshot.json` (power, rails/I2C counters, low-power/LVGL/screen diagnostics, memory and task stack HWM), `module_counters.json`, `medical_events.json` (drug name/dose `"<redacted>"` by default with a toggle), optional pure-ELF `core_dump.elf` slice (validated header/CRC, trailing/leading flash headers stripped, compatible with `readelf`/`gdb`/IDF loader), and `manifest.json` last. Data files use 4 KB streaming writes with `fflush/fsync/fclose` then full read-back byte-count and CRC32 verification; `manifest.json` is written only after the flow finishes (`ok` or `partial` with explicit error codes/warnings), never on user cancel or recording preemption. Gates reject no-SD/<4 MB free/rec/OTA/BLE download/format/pslog (including standby test)/export running; OTA `fw_business_idle` and local format are mutually blocked during export; recording start sets an atomic preempt flag without waiting for export exit. Export progress, done and partial pages render real backend counters and no-manifest guidance.

### Fixed

- Guard review detail navigation (`desk_pwr_open_review_current`) and `render_review` so classes without a detail view (`SW_RESET`/`NORMAL`) cannot produce a blank or stale-label review page; show a toast on entry refusal and explicit non-empty fallback text in rendering.

### Changed

- Increment device firmware to 0.6.2 / build 645 for both boards. The 2.06 image is rebuilt at the shared version with regenerated shared `cjk*` font tables (regenerated after `charset.txt` additions; `check_font_charset.py` scans `pwrw_test_esp.c` and `fontcheck` passes 614 non-ASCII glyphs) and zero `pwrw_`/`desk_pwr`/`wicon_st_power_40`/`ui_font_num36`/`metronome` symbols, no W2 code/UI/entry and unchanged watch behavior. `pwrw_test_esp` reset hook `pwrw_test_esp_reset_for_test` is host-test-only (`#ifndef ESP_PLATFORM`, zero target ELF symbols). Beecord Studio remains at 0.5.10 / build 18, Appcast and BuzzLink frame format/medication protocol are unchanged, and release builds keep `BEECORD_UI_INJECT` and `BEECORD_DIAG_TEST_COMMANDS` off.

[0.6.2]: https://github.com/scottli139/beecord/releases/tag/v0.6.2

## [0.6.1] - 2026-12-25

### Added

- Add a 2.16 mechanical-style metronome widget (W5, 2.16 only): 39-mark tempo scale with a draggable weight slider (push up to slow down, pull down to speed up, 40–208 BPM with tempo term labels), ±1/±10 buttons with native disabled state at limits, crown-style start/stop button, five-position bell lever (`无铃 / 2 拍 / 3 拍 / 4 拍 / 6 拍`), bell-off mode keeping bar beat count while every beat sounds a plain tick, and 3 volume levels (`低 / 中 / 高` mapped to codec volume 35/60/85, cycled in `中 → 高 → 低` order). Parameters persist in a single packed `u32` (`bee_cfg/metro_cfg`) written once on stop or page leave (kept in RAM and retried on write failure, no toast).
- Add continuous pre-synthesized PCM metronome playback on the singleton speaker session (`beep_play` stream task): tick is 20 ms (1950/3150/780 Hz metallic plus short wood-body and transient components), bell is 80 ms (2450/3699/6443 Hz brass partials, -40 dB tail); sample-exact `960000/bpm` remainder-accumulator period with zero `sin`/allocation in the streaming loop, DMA backpressure pacing, and pendulum/beat-dot phase anchored to the speaker enable timestamp and DMA ring lead-in so visual beat dots and bell chimes switch on the same beat boundary. Entry is the third production widget card in order `medication -> metronome -> Hanoi` (scrollable 3-card branch with page header `3 项` and third-card peek); W2/W3 remain excluded.

### Fixed

- Enforce hard recording-first mutual exclusion across UI keys, KEY3, medication paths and direct `buzz_recorder_start` calls: atomic start guard set before cue beep or mic acquire, synchronous bounded metronome stop and speaker close confirmation (`300 ms`) before recording prompt/mic acquire, bottom-layer guard inside `buzz_recorder_start`, and per-slice recheck inside the speaker mutex so no PCM is written once recording is busy. Starting metronome during recording or pause is refused with inline feedback and zero speaker open calls; recording end never auto-resumes it.
- Keep metronome sound independent of the system beep switch (5B): metronome ignores `beep_is_enabled`, toggling the global switch mid-run does not interrupt it, and silent system beeps do not preempt it; only actually sounding `beep_play` tones preempt the stream cleanly (`BEEP_PREEMPT`, bounded idle wait, no overlapping sound, no auto-resume).
- Add screen wake hold during metronome runs (`screen_pwr` atomic hold mask without touching persistent `SETTINGS_SCREEN_OFF_S` or resetting activity), stopping cleanly on screen-off with close confirmation and leaving parameters on the page without auto-resume on wake. Reject `metro start` while the screen is off at the service entry (`METRONOME_START_BLOCKED_SCREEN`, `reason=SCREEN_OFF`, no speaker open, no store write) and recheck screen state before each PCM write.
- Fix a lock-convoy stall on audio speaker mutex `s_spk_mux`: `beep_play_get_diag()` previously took `s_spk_mux` with `portMAX_DELAY` from `console_repl` (`metro status` / `metro start` printout) and from `lpm_service` background tick (`power` task), so under stream slice contention both the serial REPL and the power/LPM task blocked indefinitely once the stream stalled on `s_spk_mux`. Convert speaker counters to C11 atomics and make `beep_play_get_diag()` completely lock-free; add an anomaly-only slow I2S write warning (>=200 ms) and a stream session end log.
- Fix 2.16 LVGL worker zero-tick spin starving `IDLE0`: at `CONFIG_FREERTOS_HZ=100` `pdMS_TO_TICKS(1)` truncates to 0 ticks, so `esp_lv_adapter` 0.6.4 `lvgl_worker` with default `task_min_delay_ms=1` called `ulTaskNotifyTake(..., 0)` (never blocks) whenever `lv_timer_handler()` returned `<10 ms`, letting `lvgl` spin on CPU0 during label layout/drawing until screen-off paused it. Clamp `task_min_delay_ms` in 2.16 `board/display.c` to at least one RTOS tick.

### Changed

- Increment device firmware to 0.6.1 / build 644 for both boards. The 2.06 image is rebuilt at the shared version with zero `metronome` symbols, no metronome UI or setting and unchanged watch behavior. Beecord Studio remains at 0.5.10 / build 18, the Appcast and BuzzLink frame format are unchanged, and release builds keep `BEECORD_UI_INJECT` and `BEECORD_DIAG_TEST_COMMANDS` off.

[0.6.1]: https://github.com/scottli139/beecord/releases/tag/v0.6.1

## [0.5.12] - 2026-12-24

### Added

- Add 2.16 gravity-based automatic display orientation between 0° and 180° using the onboard QMI8658 accelerometer, so the screen stays upright when plugged in with USB facing down or facing up. Flat-on-desk poses keep the current orientation, screen wake restores orientation before the first frame, and CO5300 `MADCTL` plus touch mirror mapping switch together with a full-frame LVGL redraw on the LVGL worker.
- Add a persistent `自动旋转` (auto-rotate) switch in 2.16 Settings (below screen-off timeout), defaulting to on (`NVS bee_cfg/autorot`). Turning it off locks to the default upright baseline orientation. Toggling runs on the local service queue so NVS writes do not happen inside the LVGL task, and it does not change the BuzzLink protocol.

### Changed

- Increment device firmware to 0.5.12 / build 643 for both boards. The 2.06 image is rebuilt at the shared version without auto-rotation code or a Settings switch and keeps its watch behavior unchanged. Beecord Studio remains at 0.5.10 / build 18, the Appcast and BuzzLink frame format are unchanged, and release builds keep `BEECORD_UI_INJECT` and `BEECORD_DIAG_TEST_COMMANDS` off.

[0.5.12]: https://github.com/scottli139/beecord/releases/tag/v0.5.12

## [0.5.11] - 2026-12-24

### Added

- Add 2.16 Home H1: explicit press colors on the main button, an explicit paused card (`已暂停 · mm:ss`) with flat gray meter bars (fixing non-idle states all reading as recording), a live 20-bar level meter while recording on Home (sampled every 200 ms from `buzz_recorder_level_peak`, refreshed only while the screen is on and Home is visible, with no new task or timer), linear-icon badges on storage and pending-sync cards with a 4 px storage free-space bar, and a waveform badge plus status pill on the recent file row. Outer home geometry is unchanged and decorative children do not intercept touches.
- Add 2.16 five-slot sticker widget cards (`desk_wcard`) backed by RGB565A8 sticker assets (`st-med`, `st-med-done`, `st-hanoi`, `st-hanoi-won`), badge pills, progress beans and compact visuals, with zero-dead-zone full-card hit testing and a generic scrollable list layout for three or more cards. Production shows the medication and Hanoi cards without scrolling; W2 power and W3 level cards remain undecided and are not shown.
- Add 2.16 Hanoi mini game (`hanoi_model` plus `desk_hanoi`): 3–6 levels, two-tap source/target moves, re-tap source to deselect, inline feedback bar without toasts or sounds, undo, two-step restart confirm, mid-game level lock, and state preservation across page switches. Add the silent 1.2 s L3 win celebration (C-peg disk settle bounce, 20 confetti pieces for an optimal win or 16 for a normal win, 40→28→18 px crown flight with 500 ms handoff to the banner crown, safe-bounds clamping, and byte-identical settled frame versus direct static render) and cover the interrupt matrix (undo, move out, navigation away/back, theme switch, screen off/on, medication reminder with click-through guard, power overlay, KEY3, low battery). Keep the game and FX beep-free and show a recording timer capsule during background recording.

### Changed

- Increment device firmware to 0.5.11 / build 642 for both boards. The 2.06 image is rebuilt at the shared version without medication or Hanoi code. Beecord Studio remains at 0.5.10 / build 18, the Appcast and BuzzLink frame format are unchanged, and release builds keep `BEECORD_UI_INJECT` and `BEECORD_DIAG_TEST_COMMANDS` off.

[0.5.11]: https://github.com/scottli139/beecord/releases/tag/v0.5.11

## [0.5.10] - 2026-12-23

### Fixed

- Studio playback position now subtracts `playerNode.outputPresentationLatency` from the live `playerNode` time base and keeps paused snapshots from subtracting twice. The waveform playhead tracks audio actually presented at the output device instead of running ahead by the `AVAudioUnitTimePitch` lookahead plus output device latency (most noticeable over Bluetooth headsets).
- Count only evicted unacknowledged medication records in firmware and simulator `dropped` (fully acknowledged day-shard rotation no longer increments it), and display the per-round `droppedDelta` in Studio's dropped banner instead of the cumulative counter.

### Changed

- Increment device firmware to 0.5.10 / build 641 for both boards and Beecord Studio to 0.5.10 / build 18. BuzzLink frame format is unchanged.

[0.5.10]: https://github.com/scottli139/beecord/releases/tag/v0.5.10

## [0.5.9] - 2026-12-23

### Added

- Add 2.16 screen-off low-power policy (`lpm_policy` plus RAM-only `pm` debug command, default `pm mode 1`): pause the LVGL worker on screen-off via `esp_lv_adapter_pause(0)` with gate protection and event-driven resume; power down the idle microphone after 3 s on screen-off with acquire/release guard in `buzz_recorder_start`, pre-open before the start beep, fuse protection and gain retention; quiesce idle I2S TX to release its `APB_FREQ_MAX` PM lock. Chip-level light sleep (P2 bit2) is gated off (`cap=0x03`, `cfgLS=0`), and `CONFIG_PM_ENABLE`, `CONFIG_FREERTOS_USE_TICKLESS_IDLE`, `CONFIG_PM_PROFILING` are removed from the 2.16 release `sdkconfig.defaults`.
- Add event-driven GPIO `keyd` idle (`keyd_is_quiescent`, `ulTaskNotifyTake` with 200 ms fallback poll and `GPIO_INTR_ANYEDGE` wake) once keys are debounced idle, instead of continuous 10 ms polling.
- Add DCDC rail baseline guard (`power_guard`), PMIC ADC debug-mux guard, VBAT/pct plausibility filtering before EMA/low-battery logic, 3.45 V low-voltage recording stop fallback, and a one-shot expected-poweroff flag so abnormal power loss still captures incident snapshots.
- Add rotating power-history windows and diagnostics (`pwr reg`, `pwr mon`, `pwr rails`, `pwr slog` 1 Hz SD logger, RAM-only `pwr medmute` switch, `saveErrors` counter, and expanded `diag export`).

### Fixed

- Make recording stop idempotent via a `rec_intent` FSM with a post-stop cooldown, and move prompt beeps to a dedicated `beep_task` so stop no longer blocks behind tone playback or triggers an unintended new recording on rapid follow-up presses.
- Cache mic and speaker handles as process-lifetime singletons (fixing per-beep leaks of multiple heap blocks), serialize `beep_play` with `s_spk_mux` and close handles on every exit path; set `CONFIG_BSP_ERROR_CHECK=n` on 2.16 so transient ES7210/ES8311 I2C NACKs return errors instead of assert-resetting, with close-rollback and bounded retries on open/gain failure and remembered gain.
- Pass clicks through decorative child containers on 2.16 desktop home record button, widget cards and medication cards/rows; keep touch I2C at 400 kHz after 100 kHz caused CST9217 read failures.
- Track 2.16 PWR via 100 ms 0x49 status polling with 2.5 s shutdown warning and release-to-cancel, running async pre-shutdown flush on the power task's internal SRAM stack.
- Roll back power-history save metadata on NVS write failure and retry on the next sample interval.
- Widen the 2.16 recording timer-to-format label gap to about 14 px to match the prototype.

### Changed

- Increment device firmware to 0.5.9 / build 640 for both boards. Beecord Studio remains at 0.5.4 / build 17, and the BuzzLink frame format and Appcast are unchanged.

[0.5.9]: https://github.com/scottli139/beecord/releases/tag/v0.5.9

## [0.5.8] - 2026-12-20

### Fixed

- Clear cached desktop list row pointers (`s_rows`) whenever `lv_obj_clean(s_box)` destroys the rows (empty list, storage unavailable, formatting) and guard the theme/visibility paths against null rows. This fixes a 2.16 use-after-free crash in `desk_list_apply_theme()` when navigating back to Home after the list had been emptied or the storage state changed.

### Changed

- Increment device firmware to 0.5.8 / build 618 for both boards. Beecord Studio remains at 0.5.4 / build 17, and the BuzzLink frame format and Appcast are unchanged.
- 2.06 is rebuilt at 0.5.8 / build 618 with no functional changes beyond the shared version.

[0.5.8]: https://github.com/scottli139/beecord/releases/tag/v0.5.8

## [0.5.7] - 2026-12-20

### Fixed

- Fix the 2.16 Bluetooth/sync startup crash: move the LVGL object, text and style heap (about 90 KB) from internal RAM to PSRAM via a 2.16-only custom allocator (`ui/desktop/lv_mem_esp.c`, `CONFIG_LV_USE_CUSTOM_MALLOC`), leaving enough internal DMA memory for the BLE controller even when recordings are present. `0.5.6` could hit `BLE_INIT: Malloc failed` and NimBLE/heap corruption when enabling Bluetooth.
- Increase the 2.16 porcelain/graphite home date text from 14 px to 16 px and the gap between time and date from 4 px to 16 px for better readability.

### Changed

- Increment device firmware to 0.5.7 / build 617 for both boards. Beecord Studio remains at 0.5.4 / build 17, and the BuzzLink frame format and Appcast are unchanged.
- 2.06 is rebuilt at 0.5.7 / build 617 with no functional changes beyond the shared version.

[0.5.7]: https://github.com/scottli139/beecord/releases/tag/v0.5.7

## [0.5.6] - 2026-12-20

### Added

- Add 2.16 appearance themes with porcelain (default) and graphite palettes across all pages, the dedicated recording screen, dynamic medication content, system/OTA overlays and font subsets; `classic` remains available for development only.
- Add the Settings first-row Appearance page with LVGL-drawn porcelain/graphite cards, selection markers, immediate theme switching and NVS persistence (`bee_cfg/theme`); successful saves show `已应用 暖瓷/石墨`, while save failures show `已应用，保存失败，重启后可能恢复` and keep the previous persisted value.
- Restore the saved appearance theme on boot before UI creation, falling back to porcelain when missing or invalid; keep the 2.16 appearance page and settings entry desktop-only.

### Fixed

- Replace large stack copies of `device_snapshot_t` / `med_snapshot_t` in desktop `*_apply_theme()` paths with shared PSRAM snapshot buffers and raise the 2.16 main task stack to 8192 bytes, fixing a real-device stack overflow exposed by the appearance page.
- Persist appearance themes through the `buzz_cmds` service task and device notices because the LVGL task stack lives in PSRAM and cannot write NVS directly; fix the real-device assertion on theme selection.

### Changed

- Increment device firmware to 0.5.6 / build 616 for both boards. Beecord Studio remains at 0.5.4 / build 17, and the BuzzLink frame format and Appcast are unchanged.
- 2.06 is rebuilt with the shared font, settings and notice changes but has no appearance entry point.

[0.5.6]: https://github.com/scottli139/beecord/releases/tag/v0.5.6

## [0.5.5] - 2026-12-20

### Added

- Add a 16-entry persistent boot and power history with sequence numbers and per-record CRC32: ESP reset reason, AXP2101 power-on/off source, RTC/OS state, firmware/slot identity, battery state and read errors.
- Add `diag history`, `diag export`, `diag coredump`, and `firmware/tools/diag_export.py` for JSONL and ELF diagnostics export after a failure.
- Enable Flash core dumps in the existing 64 KB partition while keeping the task watchdog in report-only mode; destructive fault-injection commands require an explicit development build.

### Changed

- Increment device firmware to 0.5.5 / build 615 for both boards. Beecord Studio remains at 0.5.4 / build 17, and the BuzzLink frame format and Appcast are unchanged.

[0.5.5]: https://github.com/scottli139/beecord/releases/tag/v0.5.5

## [0.5.4] - 2026-12-20

### Fixed

- Replace hardcoded colors, fonts, opacity and geometry across the Studio UI with design tokens: the protocol console terminal palette, waveform drawing, player play button, toast, empty state, selected rows and shared DS components now use `DesignTokens`.
- Migrate the device delete dialog, delete result banner and delete progress to the shared `DSConfirmDialog`, `DSResultBanner` and `DSInlineProgress` components, and replace the sync cancel button with `DSButton`.
- Refactor medication backfill/amend, conflict and clear-data confirmation dialogs onto `DSConfirmDialog` while preserving accessibility identifiers and user-facing copy.

### Added

- Show the official website `https://beecord.beeuc.com` in the Settings About section and the macOS About panel.

### Changed

- Increment the Studio build to 17. Device firmware remains at 0.5.2 / build 614, and the signed firmware manifest and BuzzLink frame format are unchanged.

[0.5.4]: https://github.com/scottli139/beecord/releases/tag/v0.5.4

## [0.5.3] - 2026-12-19

### Fixed

- Rewind the per-device medication pull cursor when the device event sequence rolls back (`maxSeq < sinceSeq`) without a `storeEpoch` change, so records already on the device are pulled and ACKed again; preserve local event history and show the existing device-record-reset notice.
- Rebase pulls and warnings from `oldestSeq - 1` when the local cursor falls into the evicted event range.
- Add a regression test covering refresh from an older device event snapshot with the same store epoch.

### Changed

- Increment the Studio build to 16. Device firmware remains at 0.5.2 / build 614, and the signed firmware manifest and BuzzLink frame format are unchanged.

[0.5.3]: https://github.com/scottli139/beecord/releases/tag/v0.5.3

## [0.5.2] - 2026-12-18

### Added

- Add multi-select and local batch deletion to the Beecord Studio recording library: explicit selection mode, row checkboxes, select all / clear / done, batch confirmation, inline progress, partial-failure details and retry failed items; device-side file deletion remains unchanged.
- Add shared design-system components `DSSelectableRow`, `DSInlineProgress`, `DSResultBanner`, and `DSConfirmDialog`, with supporting selection, typography, and inline-progress tokens.

### Fixed

- Surface local library deletion failures instead of removing the affected recording as if deletion succeeded; failed records remain in the library with their transcode state restored.
- Prevent in-flight transcoding or transcription updates from re-adding a recording deleted concurrently, and batch catalog manifest removal so a batch persists it once.
- Fix 2.16 medication reminders remaining visible with unresponsive buttons after screen-off: raise the screen-off layer above top-layer overlays, wake the panel and re-enable touch on new reminder prompt events, and keep snoozed reminders out of active prompt selection.
- Keep 2.06 firmware free of medication business code and entry points; rebuild both board images at 0.5.2 with updated signed firmware manifest.

### Changed

- Increment the Studio build to 15 and device firmware to 0.5.2 / build 614; update the signed dual-board firmware manifest and stable update channel. BuzzLink frame format is unchanged.

[0.5.2]: https://github.com/scottli139/beecord/releases/tag/v0.5.2

## [0.5.1] - 2026-12-17

### Fixed

- Map 2.16 bottom-navigation indices through their page definitions instead of treating them as page enum values. This fixes Settings opening Sync and Sync opening Medication after the medication page was added, and restores access to the sync toggle.
- Add real LVGL pointer regression coverage for all five navigation destinations, and verify Settings, Sync and BLE enablement on physical 2.16 hardware.

[0.5.1]: https://github.com/scottli139/beecord/releases/tag/v0.5.1

## [0.5.0] - 2026-12-17

### Added

- Add BuzzLink v0.6 medication reminder protocol for the 2.16 desktop terminal: optional `INFO.med` capability, control commands `0x60`–`0x6B` for plan push/read, paged event pull with explicit ACK, event PUT merge, plan-version conflict handling, `storeEpoch` reset detection, and a dedicated 4096-byte reassembly buffer.
- Add the 2.16 medication reminder device UI: five-item navigation with Widgets and Medication pages, the W1 medication card, reminder overlay kept below system/OTA overlays, silent reminders while recording, deferred persistence during recording with a single post-stop notice, dedicated two-tone prompt sound, and trusted-time/suspicious-time guards.
- Add the Beecord Studio medication page: per-device local plan editing with UTF-8 byte limits and version history, three-level history with single-day/7-day/30-day views, backfill/amend with confirmation, explicit conflict actions ("adopt device plan" / "overwrite with local"), device-record-reset warnings, medical disclaimer, local-only data clearing, and MED frame redaction/export exclusion in the protocol console.
- Add REPL `med status|taken|skipped|snooze` commands and `tools/buzzlink_cli.py med state|plan-get|plan-set|events|ack|put` tooling.
- Add host, simulator and Studio tests for the medication feature, including the fault-injection matrix and opt-in real-BLE `MedicationLiveTests`.

### Changed

- Lower the firmware `sync_marks` cap from 256 to 96 with load-time migration of older blobs after NVS capacity testing.
- Commit the 1 Hz RTC snapshot cache on `rtc_pcf_write` with write-generation protection, so TIME_SET is reflected immediately and the medication time guard cannot re-flag a stale clock read as a suspicious jump.
- Keep separate board images: 2.16 gains the five-item navigation and medication feature, while 2.06 contains no medication business code or entry point.
- Mark this release as device firmware 0.5.0 / build 612 and Beecord Studio 0.5.0 / build 13. Both boards are rebuilt from the same commit at that version; 2.06 stays free of medication code and entry points.
- Route Studio automatic updates, firmware manifests and public downloads through `beecord.beeuc.com/dl/`, retaining fixed-version ModelScope and GitHub firmware fallbacks.

### Fixed

- Prevent the medication time guard from re-marking time as suspicious after TIME_SET when the 1 Hz RTC cache is refreshed slightly later (reproduced on 2.16, verified with repeated boot-rollback/TIME_SET recovery runs).
- Re-acknowledge a persisted medication pull cursor after an ACK response loss even when a retry returns no new events, so the device ACK watermark cannot stay behind.

### Limitations

- Medication reminders are available on 2.16 only; 2.06 has no medication business code or entry point.
- The 2.16 shared I²C/PMIC/RTC intermittent errors and long-term reliability limitations remain open; reminders pause when time is invalid or suspicious.
- Medication data stays local to the Mac and the device and is never sent to cloud transcription, AI summaries or network services. AI summary generation is still not implemented.
- The two-tone medication prompt sound still awaits listening confirmation; long-term NVS rewrite wear and fragmentation are not yet measured.

[0.5.0]: https://github.com/scottli139/beecord/releases/tag/v0.5.0

## [0.4.7] - 2026-12-15

### Changed

- Increment the Studio build to 12 for validating the production automatic-upgrade chain; it carries the v0.4.6 signed auto-update, critical-activity protection, and pending-install quit protection.
- Device firmware remains at 0.4.1 / build 611; the signed firmware manifest and BuzzLink frame format are unchanged.
- Completed the public production N→N+1 acceptance from 0.4.6 to 0.4.7 (release notes, download, EdDSA verification, install and restart) with recordings, settings and Keychain entries preserved.

[0.4.7]: https://github.com/scottli139/beecord/releases/tag/v0.4.7

## [0.4.6] - 2026-12-15

### Added

- Add signed Sparkle app updates: signed appcast, embedded release notes, download, verification, install and restart.
- Check for updates daily by default; download, install and restart always require explicit confirmation, and automatic checks can be turned off.
- Defer installation while device sync, firmware update, transcription, model management, export or transcoding is running; a pending update is not installed on ordinary quit.

### Changed

- Sign the DMG with Developer ID before notarization so future Sparkle key rotation keeps passing Gatekeeper.
- Increment the Studio build to 11. Device firmware remains at 0.4.1 / build 611; the signed firmware manifest and BuzzLink frame format are unchanged.

[0.4.6]: https://github.com/scottli139/beecord/releases/tag/v0.4.6

## [0.4.5] - 2026-12-14

### Changed

- Fetch the signed firmware manifest and signature from GitHub and ModelScope concurrently, use the first fully verified response, and cancel the slower request instead of waiting for the primary source to time out.
- Increment the Studio build to 10. Device firmware remains at 0.4.1 / build 611, and the signed firmware manifest and BuzzLink frame format are unchanged.

[0.4.5]: https://github.com/scottli139/beecord/releases/tag/v0.4.5

## [0.4.4] - 2026-12-14

### Fixed

- Keep the device connection active with periodic INFO requests throughout firmware checks and updates, reconnect interrupted firmware operations, and bound network stalls so a slow manifest download no longer lets the device close an idle BLE connection.
- Add stage-specific firmware-check diagnostics and stop manifest mirror fallback when the operation is cancelled.

### Changed

- Increment the Studio build to 9. Device firmware remains at 0.4.1 / build 611, and the signed firmware manifest and BuzzLink frame format are unchanged.

[0.4.4]: https://github.com/scottli139/beecord/releases/tag/v0.4.4

## [0.4.3] - 2026-12-14

### Added

- Export a completed transcript as a UTF-8 Markdown file with the recording title, original recording time and UTC offset, duration, model revision, and timestamped transcript segments.
- Use a sanitized `<recording title>-转写.md` default filename, validate the persisted transcript's recording identity before export, and keep the action disabled until a completed transcript is available.

### Changed

- Increment the Studio build to 8. Device firmware remains at 0.4.1 / build 611, and the signed firmware manifest and BuzzLink protocol are unchanged.

[0.4.3]: https://github.com/scottli139/beecord/releases/tag/v0.4.3

## [0.4.2] - 2026-12-14

### Fixed

- Reconnect Studio after the device reboots into a pending firmware update, including when the ordinary sync engine treats the previous connection as idle.
- Isolate BLE and loopback connection callbacks and scan timeouts by connection, preventing stale events from interrupting a new connection attempt.
- Handle both disconnected and not-yet-connected states during first-boot confirmation, with regression coverage for real BLE reconnection and a disconnected UI update scenario.

### Changed

- Keep device firmware at 0.4.1 / build 611; this is a Studio-only correction and does not change BuzzLink or the signed firmware manifest.
- Both boards completed a production update from factory build 610 to `ota_0` build 611 with signature verification and first-boot health confirmation. The 2.16 final INFO is confirmed; the 2.06 also passed in the production Studio 0.4.2 UI, preserved all 12 recordings and their listed metadata, and passed a three-way CRC check of a 26,157-byte sample.

[0.4.2]: https://github.com/scottli139/beecord/releases/tag/v0.4.2

## [0.4.1] - 2026-12-14

### Changed

- Increment the Studio build to 6 and firmware build to 611 for validating the production Studio-assisted upgrade path from 0.4.0. No new feature scope is added.

[0.4.1]: https://github.com/scottli139/beecord/releases/tag/v0.4.1

## [0.4.0] - 2026-12-14

### Added

- Add Studio-assisted signed A/B firmware updates for the 2.06 watch and 2.16 desktop terminal, with separate board images, Ed25519-signed update manifests, SHA-256 checks, and on-device RSA-PSS verification.
- Add BuzzLink v0.5 firmware commands for status, begin, chunked transfer, end, apply, and abort, including resume from a confirmed offset after disconnection.
- Add device update progress and rollback overlays, bounded first-boot health checks, automatic BLE reconnection for confirmation, and Studio update, confirmation, delayed-success, and rollback interfaces.

### Changed

- Keep factory as the USB migration and rescue path; OTA writes only the inactive application slot and does not replace the bootloader or partition table.
- Preserve recordings and settings during updates, reject wrong boards and partition layouts before writing, and require three consecutive healthy startup samples before confirming a new image.
- Allow an explicitly acknowledged rollback to be retried with a freshly validated image instead of retaining a permanent failure state.

### Fixed

- Validate ESP application metadata against the real `esp_app_desc_t` layout, initialize OTA callbacks before validation, and reserve sufficient stack for first-boot signature handling.
- Poll first-boot confirmation in Studio instead of leaving the update indefinitely waiting after a delayed health check or reconnect.

### Known limitations

- Existing single-factory installations must migrate once over USB before OTA becomes available. Hardware Secure Boot, flash encryption, and eFuse anti-rollback are not enabled in this release.
- The 2.16 shared-I²C, RTC, and long-run power-reliability limitations from 0.3.0 remain under observation; successful OTA health checks do not close those separate hardware qualifications.
- AI-summary generation is not implemented; the settings and detail-page elements are placeholders.
- Watch-side deletion remains unavailable; batch deletion is performed from the Mac.
- Local transcription models are downloaded separately on demand and are not bundled with the app.

[0.4.0]: https://github.com/scottli139/beecord/releases/tag/v0.4.0

## [0.3.0] - 2026-12-11

### Added

- ESP32-S3-Touch-AMOLED-2.16 desktop hardware preview with an independent firmware image, 480×480 LVGL interface, local Ogg Opus/WAV recording, BuzzLink synchronization, hardware keys, RTC, storage formatting, and charging indicator.
- Incremental whole-file CRC-16 for new Ogg and WAV recordings, persisted as paired optional `audioSize` and `audioCrc16` sidecar fields without changing the BuzzLink frame version.

### Changed

- Beecord Studio now tries ModelScope first for local transcription-model downloads, falls back to GitHub, and distinguishes downloading and ready states by color.
- Sequential firmware file reads avoid redundant seeks; 2.16 uses an internal-RAM CRC buffer while 2.06 retains its PSRAM memory budget.

### Fixed

- Correct 2.16 formatting progress lifecycle, file-size indexing, touch/header layout, and BLE memory allocation.
- Avoid an IDF 5.5 shared-I²C recovery path that could reset the bus while its mutex was held; IDF 5.4 recovery remains unchanged for 2.06.
- Correct AXP2101 battery-voltage high/low byte decoding and align the raw diagnostic output with the vendor library.
- Keep battery sampling and PWR polling alive after a transient power-key initialization failure, with readback validation and spaced configuration retries instead of permanently disabling the power task.

### Known limitations

- The 2.16 image is a hardware preview, not a stability-qualified release. A 69-minute recording passed audio, download, CRC, and decode checks, but the run also recorded watchdog and shared-I²C errors. RTC wall-clock data can be wrong even with OS=0; long-run PMIC/PWR reliability remains unqualified despite the startup-recovery fix and successful physical wake confirmation.
- AI-summary generation is not implemented; the settings and detail-page elements are placeholders.
- Watch-side deletion remains unavailable; batch deletion is performed from the Mac.
- Local transcription models are downloaded separately on demand and are not bundled with the app.

[0.3.0]: https://github.com/scottli139/beecord/releases/tag/v0.3.0

## [0.2.1] - 2026-12-10

### Added

- Touch pause/resume and mark controls on the watch recording screen, with an 800 ms hold-to-stop confirmation.
- A 2.06 host LVGL simulator with recording, pause, marks, storage-error states, and scripted key/pointer interaction checks.

### Changed

- Beecord Studio Release builds now default to BLE on a fresh installation; Debug and UITest builds retain loopback, and saved transport choices are preserved.
- The 2.06 recording screen now follows the reviewed prototype with a separate REC/PAUSED status row, compact level meter, textual marks, and equal-height controls.
- Accompanying watch firmware is version 0.5.3-m5 and retains BuzzLink v0.4 compatibility.

### Fixed

- Keep newly recorded files at the front of watch and BLE file lists when synchronized metadata is unavailable, using valid filename timestamps as a stable fallback.
- Stop and dim the recording-status pulse while paused, clear the level history, and preserve short-press cancellation during hold-to-stop.
- Make transport-default UI tests recover reliably when macOS restores only the settings window.

### Known limitations

- AI-summary generation is not implemented; the settings and detail-page elements are placeholders.
- Watch-side deletion remains unavailable; batch deletion is performed from the Mac.
- Local transcription models are downloaded separately on demand and are not bundled with the app.

[0.2.1]: https://github.com/scottli139/beecord/releases/tag/v0.2.1

## [0.2.0] - 2026-12-07

### Added

- Batch-delete recordings from the watch in Beecord Studio with mixed-status selection, verified-copy counts, a single confirmation, and per-file progress.
- Reconcile interrupted deletions against the actual device list after reconnecting; remaining files are only retried after explicit selection and confirmation.
- BuzzLink v0.4 idempotent single-file deletion, firmware sidecar and sync-mark cleanup, storage and busy errors, and simulator fault injection for unsupported firmware, storage failures, silence, and disconnection.

### Changed

- Mac verified-copy reconciliation now requires the original local audio file to exist, be nonempty, and match the recorded size; an M4A transcoding alone is not treated as an original.
- BuzzLinkSim bundled recording IDs now use the `.OGG` suffix accepted by the firmware deletion whitelist.

### Known limitations

- AI-summary generation is not implemented; the settings and detail-page elements are placeholders.
- Watch-side deletion remains unavailable; batch deletion is performed from the Mac.
- Local transcription models are downloaded separately on demand and are not bundled with the app.

[0.2.0]: https://github.com/scottli139/beecord/releases/tag/v0.2.0

## [0.1.0] - 2026-12-04

### Added

- First Beecord Studio release for macOS on Apple silicon.
- BuzzLink BLE device connection, automatic time synchronization, automatic or manual recording downloads, CRC-16 verification, cancellation, and reconnect recovery.
- Local recording library with renaming, recording-time editing, Finder access, waveform playback, seeking, playback speed, and Ogg, M4A, or WAV export.
- FireRedASR2-AED local transcription with punctuation restoration, resumable model downloads, and offline import of the main FireRed model archive.
- Optional OpenAI-compatible cloud transcription with explicit confirmation before each recording upload.
- BuzzLinkSim virtual device and developer protocol console for development without watch hardware.

### Known limitations

- AI-summary generation is not implemented; the settings and detail-page elements are placeholders.
- Local transcription models are downloaded separately on demand and are not bundled with the app.

[0.1.0]: https://github.com/scottli139/beecord/releases/tag/v0.1.0
