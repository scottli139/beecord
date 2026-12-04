# Changelog

## [0.1.0] - 2026-12-04

### Added

- First Beecord Studio release for macOS on Apple silicon, signed with Developer ID, hardened runtime enabled, and notarized by Apple.
- BuzzLink BLE device connection, automatic time synchronization, automatic or manual recording downloads, CRC-16 verification, cancellation, and reconnect recovery.
- Local recording library with renaming, recording-time editing, Finder access, waveform playback, seeking, playback speed, and Ogg, M4A, or WAV export.
- FireRedASR2-AED local transcription with punctuation restoration, resumable model downloads, and offline import of the main FireRed model archive.
- Optional OpenAI-compatible cloud transcription with explicit confirmation before each recording upload.
- BuzzLinkSim virtual device and developer protocol console for development without watch hardware.

### Known limitations

- AI-summary generation is not implemented; the settings and detail-page elements are placeholders.
- Local transcription models are downloaded separately on demand and are not bundled with the app.

[0.1.0]: https://github.com/scottli139/beecord/releases/tag/v0.1.0
