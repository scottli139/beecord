#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "$0")" && pwd)"
build_dir="${root}/build"
runtime_dir="${SHERPA_RUNTIME_DIR:-${root}/.build/runtime}"
archive="${root}/.build/downloads/sherpa-onnx-v2.0.3-osx-universal2-shared-no-tts-lib.tar.bz2"
sha256="749acfadb36f044c5bb4fb11903a7fde2f8468cb3c183a05bb881326982d3af7"
url="https://github.com/k2-fsa/sherpa-onnx/releases/download/v2.0.3/sherpa-onnx-v2.0.3-osx-universal2-shared-no-tts-lib.tar.bz2"

if [ -f "${runtime_dir}/lib/libsherpa-onnx-c-api.dylib" ]; then
  lib_dir="${runtime_dir}/lib"
elif [ -f "${runtime_dir}/libsherpa-onnx-c-api.dylib" ]; then
  lib_dir="${runtime_dir}"
else
  lib="$(find "${runtime_dir}" -type f -name libsherpa-onnx-c-api.dylib -print -quit 2>/dev/null || true)"
  if [ -n "${lib}" ]; then
    lib_dir="$(dirname "${lib}")"
  fi
fi

if [ -z "${lib_dir:-}" ]; then
  mkdir -p "${root}/.build/downloads" "${root}/.build/runtime"
  curl -fL --retry 3 --retry-delay 2 -o "${archive}" "${url}"
  echo "${sha256}  ${archive}" | shasum -a 256 --check -
  tar -xjf "${archive}" -C "${root}/.build/runtime"
  lib="$(find "${root}/.build/runtime" -type f -name libsherpa-onnx-c-api.dylib -print -quit)"
  lib_dir="$(dirname "${lib}")"
fi

mkdir -p "${build_dir}"
clang++ -std=c++17 -O2 -Wall -Wextra -Werror \
  -arch arm64 -arch x86_64 \
  -I "${root}/include" -I "${root}/vendor" \
  "${root}/src/beecord_asr.cpp" "${root}/src/beecord_asr_cli.cpp" \
  -L "${lib_dir}" -lsherpa-onnx-c-api \
  -Wl,-rpath,@loader_path -Wl,-rpath,@executable_path/../Frameworks \
  -o "${build_dir}/beecord-asr"

clang++ -std=c++17 -O2 -Wall -Wextra -Werror \
  -arch arm64 -arch x86_64 \
  -I "${root}/include" -I "${root}/vendor" \
  -dynamiclib \
  "${root}/src/beecord_asr.cpp" \
  -L "${lib_dir}" -lsherpa-onnx-c-api \
  -Wl,-rpath,@loader_path -Wl,-rpath,@executable_path/../Frameworks \
  -o "${build_dir}/libbeecord_asr.dylib"

install_name_tool -id @rpath/libbeecord_asr.dylib "${build_dir}/libbeecord_asr.dylib"
cp "${lib_dir}/libsherpa-onnx-c-api.dylib" "${build_dir}/"
cp "${lib_dir}/libonnxruntime.dylib" "${build_dir}/"
file "${build_dir}/beecord-asr" "${build_dir}/libbeecord_asr.dylib"
