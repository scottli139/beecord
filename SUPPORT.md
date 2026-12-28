# Getting Support

Beecord is a pre-1.0 open-source project maintained on a best-effort basis.

## Read first

- [README](README.md) — features, quick start, release downloads, and known limitations
- [Documentation index](README.md#documentation) — firmware, BuzzLink protocol, Studio design, testing
- [CONTRIBUTING](CONTRIBUTING.md) — development setup, test gates, and PR process
- [CHANGELOG](CHANGELOG.md) — what changed in each release
- [Troubleshooting](docs/FIRMWARE.md) and [model download help](docs/MODEL_DOWNLOADS.md)

## Asking a question or reporting a bug

- **Questions and usage help** (setup, flashing, pairing, download issues that are not
  confirmed bugs): ask in [Discussions → Q&A](https://github.com/scottli139/beecord/discussions/categories/q-a).
- **Bugs and feature ideas**: open a [GitHub issue](https://github.com/scottli139/beecord/issues/new/choose)
  and choose the bug report or feature request form. Blank issues are disabled so
  reports keep the fields we need; the Q&A link above is also shown on that page.

Issues and Discussions are welcome in **English or Chinese (中文)**. For bug reports, include:

- The affected component and version or commit
- Steps to reproduce and what you expected instead
- Relevant logs or console output (select "Not device-related / N/A" for the device field if no device was involved)

Never include API keys, personal data, real recordings, or medication details. Use
synthetic samples or redacted examples.

## Security issues

Do **not** open a public issue for vulnerabilities. Report them privately through
[GitHub Security Advisories](https://github.com/scottli139/beecord/security/advisories/new).
See [SECURITY.md](SECURITY.md) for details.

## Supported versions

Fixes land on `main` and in the latest tagged release. Older releases, commits, and
local builds are not backported. See [SECURITY.md](SECURITY.md#supported-versions).

## Medication reminders

Medication reminders are a recording and reminder aid, **not a medical device**, and
do not replace advice from a doctor or pharmacist. Do not rely on Beecord alone for
critical dosing, and do not use it for emergencies. If you notice a reminder or dose
record discrepancy, report it as a bug with dates and times (without real medication
names if you prefer).
