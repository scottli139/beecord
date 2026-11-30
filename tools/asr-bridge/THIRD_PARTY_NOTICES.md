# Third-party notice

`vendor/sherpa-onnx/c-api/c-api.h` is copied unchanged from the sherpa-onnx v2.0.3 source tree:

- Source: https://github.com/k2-fsa/sherpa-onnx/blob/v2.0.3/sherpa-onnx/c-api/c-api.h
- SHA256: `1f738de63a206328253ff471edda96b011fa1bd6f2a028f82967a7761abc2edd`
- License: Apache-2.0

The build script downloads the official sherpa-onnx `v2.0.3` macOS Universal 2 shared no-TTS runtime archive and verifies SHA256 `749acfadb36f044c5bb4fb11903a7fde2f8468cb3c183a05bb881326982d3af7` before linking. ONNX Runtime is bundled in that archive and retains its own MIT license and ThirdPartyNotices.

The app optionally downloads the official sherpa-onnx INT8 punctuation model:

- Source: https://github.com/k2-fsa/sherpa-onnx/releases/download/punctuation-models/sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12-int8.tar.bz2
- Archive SHA256: `c0d5aa5f8eeb686032345e180bedf39319dc2e0556781c6264bcadba8328a6e1`
- Converted from: https://modelscope.cn/models/iic/punc_ct-transformer_zh-cn-common-vocab272727-pytorch
- License: Apache-2.0
