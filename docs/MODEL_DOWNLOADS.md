# 模型下载慢、失败与离线导入

Beecord Studio 的本地转写依赖三个独立模型包。本文只讨论**模型下载**，不讨论手表录音的 BLE 同步。

## 1. 模型与空间要求

| 模型 | 下载文件 | 压缩包大小 | 解压后文件 |
|---|---|---:|---|
| FireRedASR2-AED INT8 | `sherpa-onnx-fire-red-asr2-zh_en-int8-2026-02-26.tar.bz2` | 838,589,068 字节 | encoder、decoder、tokens |
| Silero VAD | `silero_vad.onnx` | 643,854 字节 | 单个 ONNX 文件 |
| CT-Transformer 标点 INT8 | `sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12-int8.tar.bz2` | 64,717,756 字节 | `model.int8.onnx` |

三个压缩包合计约 **904 MB**，解压后的模型文件合计约 **1.31 GB**。安装同时需要压缩包、解压文件和临时空间，建议至少预留 **2.5 GB** 可用磁盘空间。本地推理峰值内存约 **1.5 GB**，本地转写目前仅支持 Apple silicon Mac。

## 2. 下载慢或中断怎么处理

1. **不要删除 `.partial` 文件。** 下载按 4 MiB Range 分块，暂停后再次点击下载会从已有进度继续；重启 App 不会清除这些文件。
2. 下载失败后可重新点击“下载模型”。单个 Range 请求超时为 30 秒，失败会尝试清单中的下一个地址。
3. 如果进度长期为零，先检查磁盘空间和当前网络是否能访问下载站点，再换用本文的离线镜像地址。
4. SHA-256 不匹配时不要使用这份文件重新打包“修复”。应重新下载；旧模型不会被不完整文件覆盖。
5. 如果已经安装成功，重复下载只会校验并返回现有安装，不会重复占用一份模型空间。
6. 本地模型下载失败**不会自动改用云端**，也不会上传录音。需要云端转写时应单独选择并逐次确认。

## 3. 可下载的镜像渠道

### 推荐：GitHub 文件加速直连

以下三个节点均已实际下载 `silero_vad.onnx`，且文件 SHA-256 与 Beecord 清单完全一致：

- `https://gh.dpik.top/`
- `https://cdn.akaere.online/`
- `https://jiashu.1win.eu.org/`

使用方法：在节点地址后拼接完整的 GitHub 文件 URL。例如：

```text
https://gh.dpik.top/https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/silero_vad.onnx
```

也可以打开 [GitHub Proxy 节点页](https://github.akams.cn)，粘贴 GitHub 文件链接，选择节点后使用 **Direct Download**。节点属于第三方公益服务，可用性会变化；**必须核对下一节的 SHA-256**，不要只凭文件名判断文件是否正确。

### 当前内置回退

应用清单还包含 `https://gh-proxy.com/` 回退地址。它可能适用于其他网络，但本次实测出现 TLS 连接失败，因此不作为当前首选。`ghfast.top` 和 `ghproxy.net` 本次分别返回 403 和 502，也不列为已验证渠道。

### ModelScope 能不能用

**不能直接把 ModelScope 上的原始模型当作 Beecord 离线包导入。**

- FireRedASR2-AED 在 ModelScope 上的原始模型不是 Beecord 所需的 sherpa-onnx 转换后归档。
- `ranger810` 的标点模型镜像虽然提供了 SHA-256 正确的 `model.int8.onnx`，但它不是 Beecord 清单所要求的原始 `.tar.bz2` 归档；重新打包会改变归档 SHA-256，无法通过导入校验。
- 不要混用 PyTorch 原始权重、非 INT8 版本或自行转换但未通过 Beecord 清单校验的文件。

## 4. 三个模型的直连地址与校验值

以下地址使用本次验证通过的 `gh.dpik.top` 节点。若该节点失效，可替换为上面另外两个节点，或使用 GitHub 原始地址。

### FireRedASR2-AED 主模型

```text
https://gh.dpik.top/https://github.com/scottli139/beecord-models/releases/download/beecord-models-2026.02.26/sherpa-onnx-fire-red-asr2-zh_en-int8-2026-02-26.tar.bz2
```

- 文件大小：`838589068` 字节
- SHA-256：`43015b3f1643a5688b4821e8ed323473d38b798c4ec291471fe00df1bcfc4f1c`

GitHub 原始备用地址：

```text
https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/sherpa-onnx-fire-red-asr2-zh_en-int8-2026-02-26.tar.bz2
```

### Silero VAD

```text
https://gh.dpik.top/https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/silero_vad.onnx
```

- 文件大小：`643854` 字节
- SHA-256：`9e2449e1087496d8d4caba907f23e0bd3f78d91fa552479bb9c23ac09cbb1fd6`

### CT-Transformer 标点模型

```text
https://gh.dpik.top/https://github.com/k2-fsa/sherpa-onnx/releases/download/punctuation-models/sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12-int8.tar.bz2
```

- 文件大小：`64717756` 字节
- SHA-256：`c0d5aa5f8eeb686032345e180bedf39319dc2e0556781c6264bcadba8328a6e1`

macOS 校验命令：

```bash
shasum -a 256 /完整路径/模型文件
```

校验输出必须与上述对应值完全一致。

## 5. 当前“导入离线包”的实际范围

**当前版本只支持通过界面导入 FireRedASR2-AED 主模型归档。导入后，App 仍会联网获取 Silero VAD 和标点模型；暂不支持三个模型全部离线导入。**

操作步骤：

1. 按上一节下载并校验 FireRed 的原始 `.tar.bz2` 文件，不要解压或重新打包。
2. 在 Beecord Studio 中打开 **设置 → 转写 → 导入离线包…**。
3. 选择 `sherpa-onnx-fire-red-asr2-zh_en-int8-2026-02-26.tar.bz2`。
4. 保持网络可用，让 App 继续获取 Silero VAD 和标点模型；这三个组件全部安装成功后，模型状态才会变为“已就绪”。

Silero VAD 和标点模型的直连地址可用于核对来源和排查下载问题，但**当前按钮不会接受它们作为独立离线导入文件**。不要手工替换 Application Support 中的模型文件来绕过归档与安装标记校验。

如果当前网络完全离线，应先恢复一次网络完成这两个组件的安装，而不是把 FireRed 主模型的离线导入误认为完整的全离线安装。

## 6. 按错误类型排查

| 现象 | 处理方式 |
|---|---|
| 下载很慢、进度暂停 | 保留 `.partial`，换网络后点击继续；也可以使用上面的直连地址手动下载 FireRed 主模型 |
| HTTP 403 / 502 | 该镜像当前不可用，换其他节点，不要反复使用同一失效地址 |
| HTTP 416 或长度不符 | 删除该损坏的 partial 文件后重新下载；不要导入该文件 |
| SHA-256 不匹配 | 文件来源或内容错误，重新下载；不要改名或重新打包绕过 |
| 磁盘空间不足 | 至少预留 2.5 GB 后重试 |
| 导入后仍显示未安装 | 检查 Silero VAD 和标点模型是否也已联网安装成功；仅 FireRed 主模型导入并不等于全部就绪 |
| 本地模型反复失败且急需转写 | 可显式选择 OpenAI 兼容云端转写；上传前会再次确认，不会自动出域 |
