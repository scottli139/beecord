# Contributing to Beecord

Thanks for your interest in Beecord! Contributions of code, docs, design, and
issue reports are all welcome. **English and Chinese (中文) are both fine** in
issues, Discussions, and PR discussions.

> **Project stage**: pre-1.0 with regular tagged releases (see [Releases](https://github.com/scottli139/beecord/releases)
> and [CHANGELOG.md](CHANGELOG.md) for current Studio and firmware versions — they
> release on independent cadences). The 2.06 watch
> firmware, the 2.16 desktop terminal (hardware preview), Beecord Studio, BLE sync, playback,
> export, local/cloud transcription, and 2.16 medication reminders are implemented.
> AI-summary generation, final hardware/long-run acceptance, and English Studio localization
> remain. Interfaces can still change. Check the dated status in
> `docs/FIRMWARE.md` and `docs/studio-tech-design.md` rather than assuming every planned
> feature exists. Small, focused PRs are much easier to merge — when in doubt, open an issue first.

## Ground rules

- Be kind and constructive. See [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).
- Follow [docs/CODING_STANDARDS.md](docs/CODING_STANDARDS.md) — it applies to
  human and AI contributors equally.
- Follow [docs/TESTING.md](docs/TESTING.md) for what tests a change needs.
- Never commit secrets, API keys, certificates, personal data, or real
  recordings (synthetic test samples only — see CODING_STANDARDS §1.5).
- Never commit third-party trademarks, proprietary protocol constants, or
  binary material you have no right to distribute. This repository must stay
  self-contained and independently implementable.

## Getting oriented

| Path | Content |
|---|---|
| [docs/BUZZLINK.md](docs/BUZZLINK.md) | BuzzLink BLE file-sync protocol spec — the protocol behavior source of truth |
| [docs/CODING_STANDARDS.md](docs/CODING_STANDARDS.md) | Language, style, and compliance rules |
| [docs/TESTING.md](docs/TESTING.md) | Test layers, gates, and the no-hardware workflow |
| [apps/mac/BuzzLinkSim/](apps/mac/BuzzLinkSim/) | Virtual device app used as the development peer |
| [firmware/main/proto/](firmware/main/proto/) | Hardware-independent protocol layer (C) |

## Toolchain prerequisites and no-hardware development

You do **not** need the ESP32-S3 board to contribute — see the BuzzLinkSim notes
below for virtual-device development. Toolchains depend on which part you touch:

- **Beecord Studio / BuzzLinkSim / Swift packages**: **macOS** with **Xcode 26.6**
  (CI runs `macos-26` and explicitly selects `/Applications/Xcode_26.6.app`;
  deployment target is macOS 15+, Swift 6).
- **Firmware host unit tests (Gate 3)**: C compiler (`clang` or real `gcc`) and
  `make`. These run on **Linux as well as macOS** — CI runs them on Ubuntu + gcc.
  On macOS `gcc` is an alias for clang; see `docs/TESTING.md` §1 if you want to
  test real gcc locally too.
- **Firmware target builds (`idf.py build`)**: ESP-IDF **v5.4.4** for the 2.06
  board and **v5.5.6** for the 2.16 board (they use separate build directories and
  dependency locks — do not mix them). `TESTING.md` §2 requires target
  `idf.py build` alongside host tests for firmware C/CMake/sdkconfig changes.
  Contributors on Linux without ESP-IDF can still contribute Mac-side code, docs,
  protocol specs, or host-only C logic and rely on CI's `firmware-build` matrix.
- **Python tool checks**: Python 3 standard library only, offline (plus the
  Sparkle tool download noted in `mac-test` for appcast signature tests).

### BuzzLinkSim virtual device (no hardware needed)

The BuzzLinkSim virtual device app (macOS + iOS/iPadOS) implements the device side
of the protocol, with fault injection for error paths:

- **Loopback TCP** (`127.0.0.1:40404`, enabled by default in Sim) — same-machine
  development and UITests. CoreBluetooth cannot discover a peripheral
  advertising from the same Mac, so Sim provides a local byte stream that is
  isomorphic to the BLE link (same frame protocol).
- **BLE** — run Sim on a second Mac or an iPhone/iPad as a real over-the-air
  peer for Beecord Studio.

Firmware protocol-layer code (`firmware/main/proto/`) is deliberately free of
ESP-IDF dependencies and builds/runs as host unit tests.

## Local setup (fork workflow)

External contributors do not have push access to `scottli139/beecord` — **fork on
GitHub first**, then clone your fork and add `upstream`:

```bash
git clone https://github.com/<your-username>/beecord.git
cd beecord
git remote add upstream https://github.com/scottli139/beecord.git

git fetch upstream
git checkout -b add-xyz upstream/main
# ... edit, then commit with DCO sign-off:
git commit -s -m "Add frame reassembly"
git push -u origin add-xyz
```

Open the PR against `scottli139/beecord` branch `main` (base repository) from your
fork branch. Maintainer-created branches already in this repo also work.

## Test gates (selected by change scope)

Select the required checks using [docs/TESTING.md](docs/TESTING.md) §2. **Documentation- and image-only
changes do not require the automated suites below**: run the relative-link/asset checks, render and
inspect affected images, and pass `git diff --check`. Changes to product-facing README copy or poster
`COPY` strings must also run `python3 tools/check_product_copy.py` and
`python3 -m unittest discover -s tools -p 'test_product_copy.py' -v` so internal design codes,
component names and release notes do not leak into product copy. Code, test code, protocol vectors, and mixed
changes still need their relevant suites. CI runs its workflows on PRs regardless of which checks were
needed locally.

For changes that need automated coverage, these three core commands run without hardware:

```bash
# Gate 1 — all BuzzLink SwiftPM tests (macOS + Xcode; independent of the Xcode project)
cd apps/mac/Packages/BuzzLink && swift test

# Gate 2 — Studio / BuzzLinkSim build + AX-driven UI tests (macOS + Xcode)
cd apps/mac && xcodebuild test -scheme BeecordStudio -destination 'platform=macOS' CODE_SIGNING_ALLOWED=NO

# Gate 3 — firmware hardware-independent host tests (C, gcc/clang; macOS and Linux)
cd firmware/test_host && make test
```

Protocol-layer changes without tests are not merged (TESTING.md §6). If your
change affects protocol behavior, update `docs/BUZZLINK.md` and the JSON test
vectors **first**, then the implementation (TESTING.md §3). Changes to the native
ASR bridge, archive support or model storage/catalog must also run
`tools/asr-bridge/validate-release.sh`; CI runs this in the `asr-bridge` workflow.

## Pull request process

1. **Fork**, create a topic branch from `upstream/main`, and keep the diff focused — one concern per PR.
2. **Sign off every commit** with `git commit -s` (DCO — enforced by CI on PRs).
3. Run the scope-required checks locally (`docs/TESTING.md` §2), then open a PR
   against `main` and fill in the PR template with honest evidence (or N/A reasons).
4. Make sure **required branch-protection checks** pass:
   - `dco` — checks every non-merge commit in the PR has a matching `Signed-off-by` trailer.
   - `repo-check` — runs `git diff --check` against the PR base plus the product-copy gate
     and its unit tests (`check_product_copy.py`, `test_product_copy.py`).
5. **Other CI checks that run on PRs** (report results; reviewed by the maintainer
   according to your change scope rather than blocking every small PR on them):
   - `mac-test` — full SwiftPM + Xcode UI suites on `macos-26`. Runs on every PR
     (about 25 minutes of job time, plus macOS runner queue time that can occasionally be longer).
     It is intentionally not a required check for every PR so docs-only or non-Mac PRs do not
     wait on macOS queues; for Mac/protocol code changes, the maintainer checks it before merging.
   - `firmware-host-test` and `firmware-build` (matrix per board) —
     run when their `paths` filters match. Because GitHub skips path-filtered jobs entirely
     (which would leave a required check "Expected" forever), they are not required gates.
   - `asr-bridge` — runs on native ASR bridge / archive / model catalog PRs.
6. Respond to review feedback. Branch protection allows merging once required checks pass;
   the **Update branch** button is enabled if you want to sync `main` into your PR branch on GitHub.
   (With auto-merge enabled, maintainers can run `gh pr merge --auto --merge` to merge automatically
   once required checks pass instead of merging while checks are still running.)

### CI behavior for fork contributors

- **First-time contributor approval**: on a first-time external contributor's PR,
  GitHub holds workflow runs until a maintainer clicks **Approve and run**
  (`first_time_contributors` policy). Leave a comment if it sits for a while.
- **Re-runs and platform hiccups**: fork contributors cannot click **Re-run jobs**
  on upstream workflow runs. If a run fails due to runner infrastructure or needs
  a retry, comment on the PR and ask the maintainer to re-run instead of pushing empty commits.

## Developer Certificate of Origin (DCO)

Every non-merge commit must carry a `Signed-off-by` line certifying the DCO 1.1
(developercertificate.org). Use `git commit -s` (configure `user.name` and
`user.email` first so they match your real authorship identity):

```bash
git commit -s -m "Add frame reassembly"
```

If you forgot `-s` on one or more commits, add missing sign-offs without rewriting messages by hand:

```bash
# Single latest commit:
git commit --amend -s --no-edit

# All commits on your branch since upstream/main:
git rebase --signoff upstream/main
git push --force-with-lease origin <your-branch>
```

If multiple people author a commit, add their sign-offs too. The DCO is a
lightweight declaration that you have the right to submit the contribution —
no CLA is required. By submitting a contribution, you agree to license it under
the same terms as the project: [Apache-2.0](LICENSE).

Full text of DCO 1.1 (<https://developercertificate.org/>):

> Developer's Certificate of Origin 1.1
>
> By making a contribution to this project, I certify that:
>
> (a) The contribution was created in whole or in part by me and I
>     have the right to submit it under the open source license
>     indicated in the file; or
>
> (b) The contribution is based upon previous work that, to the best
>     of my knowledge, is covered under an appropriate open source
>     license and I have the right under that license to submit that
>     work with modifications, whether created in whole or in part
>     by me, under the same open source license (unless I am
>     permitted to submit under a different license), as indicated
>     in the file; or
>
> (c) The contribution was provided directly to me by some other
>     person who certified (a), (b) or (c) and I have not modified
>     it.
>
> (d) I understand and agree that this project and the contribution
>     are public and that a record of the contribution (including all
>     personal information I submit with it, including my sign-off) is
>     maintained indefinitely and may be redistributed consistent with
>     this project or the open source license(s) involved.
