# 模型下载与离线导入

Beecord Studio 的本地转写依赖三个模型包。应用默认从国内 ModelScope 镜像下载，失败后自动回退到 GitHub。

## 1. 模型与空间要求

| 模型 | 下载文件 | 大小 |
|---|---|---:|
| FireRedASR2-AED INT8 | `sherpa-onnx-fire-red-asr2-zh_en-int8-2026-02-26.tar.bz2` | 838,589,068 字节 |
| Silero VAD | `silero_vad.onnx` | 643,854 字节 |
| CT-Transformer 标点 INT8 | `sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12-int8.tar.bz2` | 64,717,756 字节 |

三个下载文件合计约 **904 MB**，解压后的模型文件合计约 **1.31 GB**。建议至少预留 **2.5 GB** 可用磁盘空间。本地推理峰值内存约 **1.5 GB**，目前仅支持 Apple silicon Mac。

## 2. 在应用中下载

在 **设置 → 转写** 中点击“下载模型”。三个组件全部安装成功后，状态才会变为“已就绪”。

- 首选源为 [zhongmou/beecord-models](https://www.modelscope.cn/models/zhongmou/beecord-models)，固定版本为 `beecord-models-2026.02.26`。
- 下载使用 4 MiB Range 分块。暂停或失败后再次点击下载，会从已有的 `.partial` 文件继续；重启 App 不会清除续传进度。
- 单个 Range 请求超时为 30 秒。当前地址失败后，应用会尝试清单中的下一个地址。
- 不要删除 `.partial` 文件，除非它已损坏并反复导致 HTTP 416 或长度错误。
- 已安装的模型不会重复下载；安装前会校验归档和解压后文件的大小及 SHA-256。
- 下载失败不会自动改用云端，也不会上传录音。云端转写需要单独选择并逐次确认。

## 3. 手动下载并导入 FireRed 主模型

如果 FireRed 主模型在应用中下载仍然失败，可以手动下载原始归档：

```text
https://www.modelscope.cn/models/zhongmou/beecord-models/resolve/beecord-models-2026.02.26/sherpa-onnx-fire-red-asr2-zh_en-int8-2026-02-26.tar.bz2
```

下载后不要解压或重新打包。macOS 可使用以下命令校验：

```bash
shasum -a 256 sherpa-onnx-fire-red-asr2-zh_en-int8-2026-02-26.tar.bz2
```

正确结果应为：

```text
43015b3f1643a5688b4821e8ed323473d38b798c4ec291471fe00df1bcfc4f1c
```

然后：

1. 打开 **设置 → 转写 → 导入离线包…**。
2. 选择上述 `.tar.bz2` 文件。
3. 保持网络可用，让应用继续下载 Silero VAD 和标点模型。

**当前版本只支持导入 FireRed 主模型，不支持三个模型全部离线安装。**不要手工替换 Application Support 中的模型文件，也不要使用 PyTorch 原始权重、非 INT8 版本或自行重新打包的归档。

## 4. 故障排查

| 现象 | 处理方式 |
|---|---|
| 下载缓慢或中断 | 保留 `.partial`，点击继续；FireRed 主模型也可按上一节手动导入 |
| HTTP 403 / 404 / 502 | 当前下载源不可用，应用会尝试回退地址；反复失败可稍后重试 |
| HTTP 416 或长度不符 | 删除对应的损坏 `.partial` 文件后重新下载，不要导入该文件 |
| SHA-256 不匹配 | 文件来源或内容错误，应重新下载，不要改名或重新打包绕过校验 |
| 磁盘空间不足 | 至少预留 2.5 GB 后重试 |
| 导入后仍显示未安装 | 确认 Silero VAD 和标点模型也已下载成功；仅导入 FireRed 不等于全部就绪 |
| 本地模型反复失败且急需转写 | 可显式选择 OpenAI 兼容云端转写；上传前会再次确认 |
