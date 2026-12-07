# Changelog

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
