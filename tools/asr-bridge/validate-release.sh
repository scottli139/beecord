#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "$0")" && pwd)"
repo_root="$(cd "${root}/../.." && pwd)"
work_dir="${root}/.build/release-validation"
model_archive="${work_dir}/sherpa-onnx-fire-red-asr2-zh_en-int8-2026-02-26.tar.bz2"
model_dir="${work_dir}/sherpa-onnx-fire-red-asr2-zh_en-int8-2026-02-26"
model_url="https://github.com/scottli139/beecord-models/releases/download/beecord-models-2026.02.26/sherpa-onnx-fire-red-asr2-zh_en-int8-2026-02-26.tar.bz2"
model_sha256="43015b3f1643a5688b4821e8ed323473d38b798c4ec291471fe00df1bcfc4f1c"
silero_url="https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/silero_vad.onnx"
silero_sha256="9e2449e1087496d8d4caba907f23e0bd3f78d91fa552479bb9c23ac09cbb1fd6"
expected_text="昨天是 MONDAY TODAY IS礼拜二 THE DAY AFTER TOMORROW是星期三"

mkdir -p "${work_dir}"
curl -fL --retry 3 --retry-delay 2 -o "${model_archive}" "${model_url}"
echo "${model_sha256}  ${model_archive}" | shasum -a 256 --check -
curl -fL --retry 3 --retry-delay 2 -o "${work_dir}/silero_vad.onnx" "${silero_url}"
echo "${silero_sha256}  ${work_dir}/silero_vad.onnx" | shasum -a 256 --check -

clang -std=c11 -O2 -Wall -Wextra -Werror \
  -I "${repo_root}/apps/mac/Packages/BuzzLink/Sources/CArchive/include" \
  "${repo_root}/apps/mac/Packages/BuzzLink/Sources/CArchive/archive_extract.c" \
  "${root}/src/archive_extract_cli.c" \
  -lbz2 -o "${work_dir}/archive-extract"
"${work_dir}/archive-extract" "${model_archive}" "${work_dir}/extracted"
test -f "${work_dir}/extracted/${model_dir##*/}/encoder.int8.onnx"

SHERPA_RUNTIME_DIR="${SHERPA_RUNTIME_DIR:-}" "${root}/build.sh"
runtime_dir="${SHERPA_RUNTIME_DIR:-${root}/.build/runtime}"
if [ -f "${runtime_dir}/lib/libsherpa-onnx-c-api.dylib" ]; then
  lib_dir="${runtime_dir}/lib"
elif [ -f "${runtime_dir}/libsherpa-onnx-c-api.dylib" ]; then
  lib_dir="${runtime_dir}"
else
  lib="$(find "${runtime_dir}" -type f -name libsherpa-onnx-c-api.dylib -print -quit)"
  lib_dir="$(dirname "${lib}")"
fi

python3 - "${work_dir}/extracted/${model_dir##*/}/test_wavs/0.wav" "${work_dir}/sample-0.pcm" <<'PY'
import sys
import wave

with wave.open(sys.argv[1], "rb") as source:
    if source.getnchannels() != 1 or source.getsampwidth() != 2 or source.getframerate() != 16000:
        raise SystemExit("official sample must be 16 kHz mono PCM16")
    payload = source.readframes(source.getnframes())
with open(sys.argv[2], "wb") as destination:
    destination.write(payload)
PY
DYLD_LIBRARY_PATH="${lib_dir}${DYLD_LIBRARY_PATH:+:${DYLD_LIBRARY_PATH}}" \
  "${root}/build/beecord-asr" \
  "${work_dir}/extracted/${model_dir##*/}/encoder.int8.onnx" \
  "${work_dir}/extracted/${model_dir##*/}/decoder.int8.onnx" \
  "${work_dir}/extracted/${model_dir##*/}/tokens.txt" \
  2 "${work_dir}/sample-0.pcm" > "${work_dir}/recognized.txt"

grep -F "${expected_text}" "${work_dir}/recognized.txt"

clang -std=c11 -O2 -Wall -Wextra -Werror \
  -I "${root}/include" \
  "${root}/src/beecord_vad_cli.c" \
  -L "${root}/build" -lbeecord_asr \
  -Wl,-rpath,"${root}/build" \
  -o "${work_dir}/beecord-vad"
DYLD_LIBRARY_PATH="${root}/build" \
  "${work_dir}/beecord-vad" "${work_dir}/silero_vad.onnx" "${work_dir}/sample-0.pcm"

echo "OK: real model archive extraction, bridge inference, and Silero VAD passed"
