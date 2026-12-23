# BuzzLink 协议规范

> 版本：**v0.6（2026-12-17，随固件 0.5.0 / build 612 发布）**：新增用药提醒 `MED_*` 命令（0x60–0x6B）与 `INFO.med` 能力字段；
> 仅 2.16 构建启用（固件宏 `BEECORD_HAS_MED`）。
> **frame version 保持 0x01 不变**——新增可选命令与 JSON 可选字段均属后向兼容扩展（§10）。
> 旧固件对 `MED_*` 的实际行为是静默超时（§8.8.1）。`MED_*` 行为以 §8.8 与共享向量为准。
> 历史：v0.5 新增 Studio 辅助固件 OTA、板型／构建号与 A/B 状态；v0.4 补全 FILE_DELETE；v0.3 新增录音逻辑身份
> 与起录元数据、INFO 完整设备 ID；v0.2 新增 TIME_SET 对时命令（0x42/0x43）；v0.1 草案 → 实现基线（2026-10-14）。
> 双板 0.4.1 的 v0.5 固件更新命令及 0.5.0 的 v0.6 实机升级均已验收。
> 本文是 Beecord 设备（Peripheral）与客户端
> （Central，如 Beecord Studio）之间 BLE 文件同步协议的**唯一实现依据**；
> 协议常量（魔数/UUID/命令字/块大小）以本文为准，实现中集中于
> `BuzzLinkConstants`（Swift）/ `buzz_proto.h`（C）单点定义。
> 修改流程：先改本文与测试向量（§11），再改实现。

## 1. 概述

设计目标：简单、可靠、跨平台易实现的**批量录音文件同步**（设备离机录音数小时后一次性同步），
同时为设备信息查询等控制操作提供 JSON 通道。

- 角色：客户端 = BLE Central；设备 = BLE Peripheral。
- 传输：BLE GATT 单一私有服务（write + notify 特征对），无配对绑定要求（P0）。
- 帧：`BE EC` 魔数小头帧；应用层 CRC16；支持消息分片。
- 通道：JSON 控制通道（查询类）+ 二进制文件通道（下载流水）。
- 文件：Ogg Opus（16 kHz 单声道 ~44 kbps），整块顺序推送，整文件 CRC-16 验收。

## 2. 传输层

### 2.1 GATT 定义

| 项 | UUID | 属性 |
|---|---|---|
| BuzzLink Service | `0E242009-7EF4-4AE0-B3B0-E3A59E58D47C` | Primary |
| Cmd Write（Central→Device） | `A2268D42-7024-430F-B059-9A156436973D` | Write Without Response |
| Event Notify（Device→Central） | `C22080F5-0E96-4823-8909-1DD2CE427D2D` | Notify |

- 命令统一走 Write Without Response（吞吐优先）；大数据一律走 Notify 下行。
- MTU：Central 请求 **247**（最低接受 185）；单帧 payload 上限按 §3.3。
- 连接参数建议：interval 15–30 ms、latency 0、supervision timeout ≥ 2 s；PHY 优先 2M。
- P0 不要求加密配对；后续若加入写/删类敏感操作，再评估链路加密。

### 2.2 广播

- 可连接非定向广播，AD 含 128-bit Service UUID（§2.1）+ Complete Local Name。
- 名称格式：`BCD-XXXX`（XXXX = 设备 ID 后 4 位大写字母数字，固件从 MAC 派生）。
- 客户端发现设备**以 Service UUID 过滤为准**，名称仅作展示。

## 3. 帧格式

### 3.1 布局（多字节一律小端）

| 偏移 | 字段 | 长度 | 说明 |
|---|---|---|---|
| 0 | magic | 2 | 固定 `0xBE 0xEC` |
| 2 | version | 1 | 协议版本，当前 `0x01` |
| 3 | type | 1 | 帧类型（§5.1） |
| 4 | session | 1 | 会话号（§3.4） |
| 5 | flags | 1 | bit0 = FRAG（分片，§3.3）；其余保留置 0 |
| 6 | channel | 2 | `0x0001` 控制（JSON）/ `0x0002` 文件（二进制） |
| 8 | length | 2 | payload 字节数（**不含** CRC） |
| 10 | payload | n | |
| 10+n | crc16 | 2 | CRC-16/CCITT-FALSE，覆盖范围 = version…payload（即偏移 2 到 10+n） |

帧头固定 10 字节，整帧 = 10 + length + 2。

### 3.2 CRC16

- 算法：**CRC-16/CCITT-FALSE**（多项式 0x1021，初值 0xFFFF，无输入/输出反射，异或出 0）。
- 自测向量：`crc16("123456789") = 0x29B1`；`crc16("Beecord") = 0x5D1E`。
- 用途有二：**帧 CRC**（每帧尾部，校验单帧完整性）；**文件 CRC**（§6.3，校验整个文件内容，
  与帧 CRC 独立计算）。两者算法相同、覆盖范围不同，不可混用。

### 3.3 单帧上限与分片

- 发送方**一帧对应一次 GATT 写/notify**；接收方必须按字节流重组（magic 同步 + length 取帧），
  容忍底层任意切分或合并。
- 单帧 payload 上限 = `MTU - 3 - 12`；MTU 247 时为 **232** 字节。
- 超过上限的消息（如文件列表页）使用分片：所有分片帧置 FRAG 位，payload 改为
  `fragIndex(2) fragCount(2) data…`（data ≤ 228）；同一消息的各分片 type/session/channel 相同，
  fragIndex 从 0 递增；接收方拼齐 fragCount 片后按完整消息分发。消息总上限 **64 KB**。
- 文件下载的数据块**不使用分片**（DL_CHUNK 天生小块，见 §6.2）。

### 3.4 会话与并发

- session 由**请求方**生成（递增回绕即可），响应帧原样回显；用于匹配迟到/乱序帧。
- 设备主动推送（INFO、DL_CHUNK）：INFO 用 session `0x00`；DL_CHUNK 沿用对应 DL_BEGIN 的 session。
- 每个 channel 同一时刻最多一个未完成命令；下载进行中控制通道仍可并行（如 PING/INFO_GET）。
- 超时：普通命令响应 **5 s**；`DL_BEGIN` 因设备可能需要冷计算整文件 CRC，响应超时单独为 **30 s**；下载中相邻 DL_CHUNK 间隔 **10 s**；`MED_PLAN_SET_REQ` 含持久化单独为 **10 s**（其余 `MED_*` 与 `MED_PLAN_GET_REQ` 沿用 5 s，§8.8.1）。超时即视为失败，按 §7 恢复。

## 4. 通道

| channel | 名称 | 载荷 | 承载 |
|---|---|---|---|
| `0x0001` | 控制 | JSON（UTF-8，camelCase 字段） | INFO/LIST/FILE_INFO/DELETE/ERROR/MED_*（v0.6） |
| `0x0002` | 文件 | 二进制 | DL_BEGIN/DL_CHUNK/DL_END/DL_ABORT |
| `0x0003` | 固件（v0.5） | 二进制 | FW_CHUNK_REQ/RESP；其余 FW 命令仍走控制通道 |
| `0x0000` | 链路 | 空 | PING/PONG |

## 5. 命令集

### 5.1 帧类型表

| type | 名称 | 方向 | channel | 说明 |
|---|---|---|---|---|
| `0x01` | PING | C→D | 0x0000 | 保活，无 payload |
| `0x02` | PONG | D→C | 0x0000 | 回显收到的 PING payload（通常为空） |
| `0x03` | INFO | D→C | 0x0001 | 设备信息 JSON；连接后可主动推送（session=0x00） |
| `0x04` | INFO_GET | C→D | 0x0001 | 请求设备信息，无 payload |
| `0x10` | LIST_REQ | C→D | 0x0001 | `{"offset":0}`，可选 `"limit"`（≤16） |
| `0x11` | LIST_RESP | D→C | 0x0001 | 文件列表页 JSON（§8.2） |
| `0x20` | FILE_INFO_REQ | C→D | 0x0001 | `{"id":"REC_…"}` |
| `0x21` | FILE_INFO_RESP | D→C | 0x0001 | 文件元数据 JSON（§8.3） |
| `0x30` | DL_BEGIN_REQ | C→D | 0x0002 | `[idLen u8][id…]` |
| `0x31` | DL_BEGIN_RESP | D→C | 0x0002 | `[status u8][chunkDataLen u16][totalChunks u32][size u32][fileCrc16 u16]`（13B） |
| `0x32` | DL_CHUNK | D→C | 0x0002 | `[seq u16][data…]`；设备连续推送 totalChunks 块 |
| `0x33` | DL_END_REQ | C→D | 0x0002 | `[idLen u8][id…]`；收齐后请求结束校验 |
| `0x34` | DL_END_RESP | D→C | 0x0002 | `[status u8][fileCrc16 u16]`（3B） |
| `0x35` | DL_ABORT | C→D | 0x0002 | `[idLen u8][id…]`；设备停止推流并应回 DL_END_RESP(status=2) |
| `0x40` | FILE_DELETE_REQ | C→D | 0x0001 | （v0.4 可选写命令）`{"id":"REC_…"}`，§8.6 |
| `0x41` | FILE_DELETE_RESP | D→C | 0x0001 | `{"status":"ok"}` 或 in-payload 错误，§8.6 |
| `0x42` | TIME_SET_REQ | C→D | 0x0001 | `{"epochMs":N,"utcOffsetMin":M}` 对时（§8.4，v0.2） |
| `0x43` | TIME_SET_RESP | D→C | 0x0001 | `{"status":"ok","epochMs":N}` 或错误形态（§8.4） |
| `0x50` | FW_STATUS_REQ | C→D | 0x0001 | （v0.5 可选）空 payload；查询 OTA 能力与状态 |
| `0x51` | FW_STATUS_RESP | D→C | 0x0001 | 板型、构建号、槽位与进度 JSON（§8.7） |
| `0x52` | FW_BEGIN_REQ | C→D | 0x0001 | 目标镜像元数据 JSON（§8.7） |
| `0x53` | FW_BEGIN_RESP | D→C | 0x0001 | 目标槽、续传位置与块上限 JSON |
| `0x54` | FW_CHUNK_REQ | C→D | 0x0003 | `[offset u32][data…]`，data 1～224B |
| `0x55` | FW_CHUNK_RESP | D→C | 0x0003 | `[status u8][nextOffset u32]`（5B） |
| `0x56` | FW_END_REQ | C→D | 0x0001 | 空 payload；完整性与固件签名校验 |
| `0x57` | FW_END_RESP | D→C | 0x0001 | ready 或 in-payload 错误 JSON |
| `0x58` | FW_APPLY_REQ | C→D | 0x0001 | 空 payload；用户显式确认后切换启动槽 |
| `0x59` | FW_APPLY_RESP | D→C | 0x0001 | 接受重启的 JSON；先发响应再重启 |
| `0x5A` | FW_ABORT | C→D | 0x0001 | 空 payload；放弃传输，不改变运行槽 |
| `0x5B` | FW_ABORT_RESP | D→C | 0x0001 | 放弃结果 JSON |
| `0x60` | MED_STATE_REQ | C→D | 0x0001 | （v0.6）空 payload；查询用药同步状态（§8.8） |
| `0x61` | MED_STATE_RESP | D→C | 0x0001 | 状态快照 JSON（§8.8.3） |
| `0x62` | MED_PLAN_SET_REQ | C→D | 0x0001 | 下发完整计划规范 JSON（≤3600 B，§8.8.4） |
| `0x63` | MED_PLAN_SET_RESP | D→C | 0x0001 | 应用结果／in-payload 错误 |
| `0x64` | MED_EVENTS_REQ | C→D | 0x0001 | `{"sinceSeq":N,"limit":12}` 拉取事件（§8.8.6） |
| `0x65` | MED_EVENTS_RESP | D→C | 0x0001 | 事件页（按响应缓冲动态截断） |
| `0x66` | MED_EVENTS_ACK_REQ | C→D | 0x0001 | `{"throughSeq":N}` 确认水位 |
| `0x67` | MED_EVENTS_ACK_RESP | D→C | 0x0001 | `{"status":"ok","ackedSeq":N}` |
| `0x68` | MED_EVENT_PUT_REQ | C→D | 0x0001 | Studio 回改／补登／新建（每次 ≤ 8 条，§8.8.7） |
| `0x69` | MED_EVENT_PUT_RESP | D→C | 0x0001 | 逐条合并后的胜者记录与 `maxSeq`／`storeEpoch` |
| `0x6A` | MED_PLAN_GET_REQ | C→D | 0x0001 | 空 payload；读取设备当前计划（§8.8.5） |
| `0x6B` | MED_PLAN_GET_RESP | D→C | 0x0001 | 完整计划 JSON + 版本／摘要 |
| `0x7F` | ERROR | D→C | 0x0001 | `{"code":4004,"message":"file not found"}`（§9） |

status 字节：`0` ok / `1` not_found / `2` aborted / `3` busy / `4` bad_request / `5` storage_error / `6` internal。

### 5.2 文件 ID 与录音身份

**文件 ID**（JSON `id`、下载请求中的 id）是 UTF-8 不透明字符串，≤ 32 字节，用于定位设备上的
一个文件；客户端不得解析其语义。当前固件使用卡上文件名（含扩展名），旧记录形如
`REC_0014.OGG`，新记录形如 `REC_20261122_191221_A1B2.OGG`；排序按可推导起录时间（设备本地
挂钟域）新→旧：已对时记录由 UTC 时刻与原始偏移还原起录本地时间，未对时或缺少 sidecar 的
记录回退文件名内时间戳，两者皆不可推导的记录按文件名字典序排在最后。每页最多 16 条
（超出用 offset 翻页）。

**录音身份**（v0.3 可选 `recordingID`）是录音会话的逻辑身份，与卡、文件名和设备文件 ID 分离：
新固件在起录时生成 UUIDv4，编码为 32 个小写 hex 字符。同一录音重传保持不变；不同会话即使
换卡后文件名相同，也必须有不同 recordingID。客户端入库和跨卡/跨设备去重应优先使用
recordingID，不得再单独用文件 ID 做全局去重。旧记录没有该字段，按 §8.5 的兼容来源键处理。

新固件在 RTC 有效时使用时间戳加 UUID 派生后缀的文件名，RTC 无效时使用无日期的 UUID 派生名；
文件名只便于浏览，不承担唯一身份或时间元数据语义。任何文件名冲突都不得覆盖已有录音。

## 6. 会话流程

### 6.1 连接初始化

1. Central 按 Service UUID 扫描 → 连接 → 发现服务/特征 → 请求 MTU 247 → 订阅 Notify；
2. 设备可在订阅后 1 s 内主动推 INFO（session=0x00）；客户端也可随时 INFO_GET；
3. **自动对时（v0.2）**：客户端获取 INFO 成功后、LIST 前，应自动 TIME_SET
   （Mac 时间 + 本机时区，见 §8.4）；首连/刷新/自动重连共用此路径。
   旧设备（v0.1，未实现 0x42）会忽略未知 type（§10）→ 客户端超时降级：
   记 warning 并继续列表/下载，**不得阻断同步**；
4. 空闲保活与休眠：下载/同步流量和控制/文件命令属于业务活动；空闲时客户端可每 15 s 发 PING，
   但 **PING 不重置业务空闲计时**。按需设备连续 60 s 无业务活动可主动断连并完整关闭 BLE；
   客户端在 ready/failed 空闲态被断开时回 idle、等待用户在手表重新开启，不自动重连；
   活动同步异常断线仍自动重连，设备提供 60 s 重连窗口。常开设备空闲超时可仅断连并恢复广播。
   固件检查、发布包下载、写入及首启确认属于活动业务，即使同步引擎处于 ready，也应每 15 s 发送
   INFO_GET 续期；已有命令等待响应时跳过该拍，不得产生控制通道并发。异常断连后自动重连；
   检查终态、失败或取消后恢复普通空闲计时。

### 6.2 文件下载

![下载时序](images/buzzlink-sequence.png)

1. `DL_BEGIN_REQ(id)` → `DL_BEGIN_RESP`：客户端记录 `chunkDataLen`（设备声明，≤ 230，
   **默认 224**；客户端必须按声明值处理，不得假设）、`totalChunks`、`size`、`fileCrc16`；
2. 设备顺序推送 `DL_CHUNK`（逻辑块号从 0 递增；线格式 `seq` 为 u16，逻辑块号超过 65535 后按
   65536 取模回绕，`totalChunks` 仍使用完整 u32；接收端按顺序流累计逻辑块号并校验其低 16 位。
   末块 data 长度 = `size - (totalChunks-1)*chunkDataLen`，可能为 0–chunkDataLen 之间任意值；
   **除末块外每块恰好 chunkDataLen 字节**）；
3. 客户端收齐 `totalChunks` 块 → 按 seq 重组为 size 字节 → 计算文件 CRC16；
4. `DL_END_REQ(id)` → `DL_END_RESP`：比对三处 CRC（本地计算 / BEGIN 携带 / END 返回），
   全等则验收通过；不等按 §7 重试。

### 6.3 完整性验收

- 文件 CRC16 覆盖**整个文件内容**（重组后的 size 字节），算法同 §3.2；
- 帧 CRC 仅保证传输单帧无损，不能替代文件 CRC（防重组逻辑错误、防设备端读取错误）。

## 7. 可靠性与恢复

| 异常 | 处理 |
|---|---|
| seq 跳号/重复 | 记录并继续接收；重复块忽略；最终以文件 CRC 裁决。超过一个 u16 回绕周期后，任意跨周期乱序无法仅凭线序号消歧，接收端按 §6.2 的顺序流恢复逻辑块号；异常流最终超时或由 CRC 拒绝 |
| chunk 间隔超时（10 s） | 本次下载失败；可 `DL_ABORT` 清理设备侧状态后重试 |
| 文件 CRC 不等 | 整文件重新下载，最多 2 次；仍失败上报错误 |
| 命令响应超时（普通命令 5 s；DL_BEGIN 30 s） | 该命令失败，可重发（新 session）；FILE_DELETE 另受 §8.6 的批量恢复约束 |
| 连接中断 | 全部未完成命令作废；重连后从 LIST 重新对账（幂等，按 id 去重） |
| 批量删除中断连 | 当前项结果先视为未知，停止发送剩余项；重连只做 INFO/TIME_SET/LIST 对账，不自动续删 |

预留演进：块位图选择性重传（`0x36 DL_NACK`）、断点续传（BEGIN 携带起始 seq）——
P0 不实现，type 已预留。

## 8. JSON 数据模型

### 8.1 INFO（type 0x03）

```json
{
  "model": "beecord-watch",
  "fwVersion": "0.6.0-m6",
  "fwBuild": 600,
  "boardId": "esp32_s3_touch_amoled_2_06",
  "partitionSchema": "ab-v1",
  "protocol": 1,
  "deviceName": "BCD-1A2B",
  "deviceID": "A1B2C3D4E5F6",
  "battery": 87,
  "charging": false,
  "storageTotal": 31000000,
  "storageFree": 12345678,
  "ota": {
    "supported": true,
    "state": "idle",
    "activeSlot": "factory",
    "targetSlot": null,
    "nextOffset": 0,
    "lastError": null
  }
}
```

`storageTotal/Free` 单位字节；`protocol` = 协议版本号（对应 frame version）。
`deviceID`（v0.3 可选）是完整 BT MAC 的 12 位大写 hex，不带分隔符，供旧格式来源键消歧；
`deviceName` 只是广播短名，不得当作全局唯一设备身份。
`boardId`／`fwBuild`／`partitionSchema`／`ota` 为 v0.5 可选字段，旧固件可以全部省略；客户端不得把
旧 `model` 当成双板固件选择依据。`fwBuild` 单调递增，`partitionSchema` 当前为 `factory-v1` 或
`ab-v1`。`ota.state` 为 `unsupported`、`idle`、`receiving`、`paused`、`verifying`、`ready`、
`pendingVerify`、`rolledBack` 或 `error`；`lastError` 为可空的短机器原因，不包含隐私数据。
`med`（v0.6 可选对象）为 `{"supported":true}` 时表示设备支持用药提醒 `MED_*`（仅 2.16 新固件携带，
追加在 `ota` 之后）；2.06 与旧固件省略。字段缺失或 `supported=false` 时客户端**不得发送任何 `MED_*`**
（§8.8.1）。

> 实现注记（2026-10-30，M5.4 固件）：`battery` 取 AXP2101 平滑百分比，-1 表示"未知"
> （尚未取得有效样本或读取不可用）；`charging` 取同时刻充电状态。客户端应按未知态展示。

### 8.2 LIST_RESP（type 0x11）

```json
{
  "status": "ok",
  "total": 42,
  "offset": 0,
  "files": [
    { "id": "REC_20261122_191221_A1B2.OGG",
      "recordingID": "0123456789abcdef0123456789abcdef",
      "startedAtEpochMs": 1795345941000, "startedAtUtcOffsetMin": 480,
      "timeQuality": "synced", "durationMs": 58213, "size": 320012 }
  ]
}
```

错误时：`{"status":"error","code":4000,"message":"bad offset"}`。

v0.3 元数据字段均为可选；旧文件或无有效 sidecar 的文件省略这些字段。`timeQuality` 取值：
`synced`（对时后 RTC 有效）、`unsynced`（本地日历有效但无完整 UTC 上下文）、`unknown`。
`startedAtEpochMs` 为 UTC Unix 毫秒，`startedAtUtcOffsetMin` 为**起录时**固定 UTC 偏移；
只有二者均有值时，客户端才可构造可信的绝对起录时刻。录音中对时不回改已冻结值。

### 8.3 FILE_INFO_RESP（type 0x21）

```json
{ "status": "ok", "id": "REC_20261122_191221_A1B2.OGG",
  "recordingID": "0123456789abcdef0123456789abcdef",
  "startedAtEpochMs": 1795345941000, "startedAtUtcOffsetMin": 480,
  "timeQuality": "synced", "size": 1011372, "crc16": 28474,
  "durationMs": 58213, "format": "ogg-opus", "sampleRate": 16000, "channels": 1 }
```

`crc16` 为十进制整数（0–65535）。

### 8.4 TIME_SET（type 0x42/0x43，v0.2）

REQ（C→D）：

```json
{ "epochMs": 1704067200000, "utcOffsetMin": 480 }
```

- `epochMs`：UTC Unix 毫秒（int64）。**有效范围 2024-01-01T00:00:00.000Z
  （1704067200000）～2099-12-31T23:59:59.999Z（4102444799999）**——覆盖
  PCF85063 年份能力与产品寿命；
- `utcOffsetMin`：本地 = UTC + 偏移（分钟，int）。**范围 -720～+840**
  （-12h～+14h，覆盖全部现行时区；不带 DST——用固定当前偏移即可）；
- 语义：设备按 `epochMs + utcOffsetMin` 换算**本地日历时间**写入 RTC。
  RTC 存本地时间，因此设备重启后无需另存时区即可正确显示（D2 决策补充）；
  v0.3 起，成功对时还应持久化 UTC 偏移和已对时标志，供后续录音生成 UTC 起录元数据；
- **本地落点窗口**：换算结果的日历年份也须落在 2000..2099（PCF85063 能力窗口）——
  如 2024-01-01T00:00Z 配 -720min，本地落点为 2023-12-31，属非法请求（4000）。

RESP（D→C）成功：`{ "status": "ok", "epochMs": 1704067200000 }`（回显接受值）。

失败统一错误形态（§8.2 同款）：非法 JSON / 缺字段 / 类型错 /
`epochMs` 越界或 `utcOffsetMin` 越界 → `{"status":"error","code":4000,"message":"…"}`；
RTC 写入失败 → `{"status":"error","code":4999,"message":"rtc write failed"}`。

设备侧对时前的垃圾态防御：RTC 振荡器停止标志（OS）未清或从未对过时，
设备应报"时间无效"而不把 2000/1970 之类默认值当真时间（实现见固件 rtc 模块）。

### 8.5 录音 sidecar 与客户端来源键（v0.3）

新固件在起录时、采集音频前写入与音频同主文件名的 `.json` sidecar，schema 为
`beecord-recording/1`。字段与 LIST/FILE_INFO 的可选元数据一致：

```json
{
  "schema": "beecord-recording/1",
  "recordingID": "0123456789abcdef0123456789abcdef",
  "startedAtEpochMs": 1795345941000,
  "startedAtUtcOffsetMin": 480,
  "timeQuality": "synced"
}
```

sidecar 必须在起录时创建并 flush，不能等正常停止才生成；写入失败优先保全录音，并把该文件
按旧格式降级。缺失、损坏或未知 schema 的 sidecar 不得导致音频消失，也不得产生伪造元数据。
录音 journal 负责异常断电后的音频恢复，sidecar 提供恢复后不变的身份与起录时间。

正常封尾后，固件还会写入成对可选字段 `audioSize`（字节）和 `audioCrc16`（十进制 0–65535）。
OGG 在每页封出时、WAV 在 PCM 写入时增量累计 CRC，WAV 关闭时再把最终文件头与 PCM 段拼接，
因此长文件首次 `FILE_INFO` 和 `DL_BEGIN` 无需再次同步预读整文件。schema 与 BuzzLink 帧版本均不变。

查询按 RAM 缓存、同尺寸 sidecar CRC、原文件扫描依次回退；旧文件、字段缺失／损坏、尺寸变化和
异常恢复截断后的文件仍走原扫描路径。sidecar CRC 只是避免重复 IO 的索引，**不替代** §6.3 的
客户端本地计算与 BEGIN／END 三方验收。诊断命令 `fileinfo <id> persist` 可显式迁移已有有效
sidecar；没有录音身份的旧文件不补造身份。

客户端来源键规则：

| 记录 | 来源键 | 说明 |
|---|---|---|
| 有 recordingID | `rid:<recordingID>` | 跨卡、跨设备去重；不随文件名变化 |
| 旧记录 | `legacy:<deviceID>:<fileID>` | 新固件完整设备 ID + 旧文件 ID |
| 已保存的旧 meta | `legacy:<deviceName>:<fileID>` | 无 deviceID 时的读取兼容别名 |

客户端可同时识别两种 legacy 键，避免升级后重复下载；旧固件没有完整 deviceID，其历史记录跨设备
绝对消歧无法事后补足，不得猜测合并。`importedAt` 只表示入库时间，不能代替 `startedAtEpochMs`。

### 8.6 FILE_DELETE（type 0x40/0x41，v0.4）

REQ（C→D）：

```json
{ "id": "REC_20261122_191221_A1B2.OGG" }
```

成功 RESP（D→C）：

```json
{ "status": "ok" }
```

失败 RESP 使用同一 type 的 in-payload 错误：

```json
{ "status": "error", "code": 4009, "message": "busy" }
```

设备端语义：

- **幂等删除**：目标是让该 ID 的音频、对应 sidecar 和同步标记失效。音频已经不存在时也返回
  `status:"ok"`，并继续尝试清理 sidecar／同步标记；`4004 not_found` 不用于本命令。
  客户端因此可以安全处理重复请求，但批量任务不得在响应超时后盲目自动重发。
- **白名单**：当前固件只接受 `REC_*.OGG/.WAV` 裸文件 ID，拒绝路径分隔符、空串、超长和非法
  JSON，返回 4000。客户端仍按 §5.2 把 ID 当不透明字符串，不自行解析录音身份。
- **互斥**：录音非 idle、活动下载（含 WAIT_END）、格式化或存储写保护期间返回 4009，且不得
  产生任何删除写入。无卡、挂载失效或底层 IO 错返回 4500。
- **主提交点**：音频 `unlink` 成功或确认不存在即满足响应 ok 的主条件。音频 unlink 的其他
  失败返回 4500，并且不得先删 sidecar 或同步标记。
- **次要清理**：音频已不存在后，sidecar 和同步标记清理失败须记录并保持可重入，但仍返回 ok；
  不得用次要清理失败否认音频已经删除。CRC 缓存必须在音频删除／确认不存在时同步失效。
- **业务活动**：每条 FILE_DELETE 都重置设备业务空闲计时。批量删除由客户端在控制通道串行
  发送，同一时刻只保留一个未完成命令。

旧固件可能以 ERROR 帧返回 4003（而非 FILE_DELETE_RESP）；客户端须识别为“不支持删除”，
停止整批并保留文件选择。4003 不得计入删除成功数。

### 8.7 固件更新（FW_*，v0.5，实施中）

仅由 Studio 下载并检查发布清单，再经 BLE 请求设备更新。设备不主动联网下载固件；本命令组不承载
HTTP URL 或更新清单。App 验证清单签名与固件大小／SHA-256，设备最终验证 ESP32-S3 的
RSA-PSS／RSA-3072 应用签名。当前运行应用的第一个签名块公钥用于验证后续应用，首次 USB 过渡
镜像必须已签名。设备不得仅因 SHA-256 匹配就宣称固件验签通过。

#### 8.7.1 能力与前置条件

FW_STATUS_RESP：

```json
{
  "status": "ok",
  "boardId": "esp32_s3_touch_amoled_2_06",
  "fwVersion": "0.6.0-m6",
  "fwBuild": 600,
  "partitionSchema": "ab-v1",
  "ota": {
    "supported": true,
    "state": "idle",
    "activeSlot": "factory",
    "targetSlot": null,
    "nextOffset": 0,
    "lastError": null
  }
}
```

- `boardId` 使用构建期 `BEECORD_BOARD` 全名；`model` 不再承担双板选择。设备还须读取新镜像头，
  核对 `esp_app_desc_t.project_name` 与当前构建目标，不能仅相信客户端传入的 `boardId`。
- `fwVersion` 是展示版本，`fwBuild` 是更新比较使用的整数。新 `build` 必须大于当前值，除非请求显式
  `allowSameBuild:true`；该选项仅供恢复／开发重装，Studio 正常更新不主动提供同版重装。
- `partitionSchema=ab-v1` 必须同时具有 `otadata`、`ota_0`、`ota_1`。当前 factory-only 设备返回
  `supported=false`，不接受 BEGIN；不允许把新固件覆盖到正在运行的 factory。
- 录音、文件下载／删除、格式化或其他 OTA 阶段冲突时返回 busy。未接电时需要可信电量 ≥50%；
  电量／充电状态不可信时拒绝 BEGIN。升级命令属于业务活动，禁止 BLE 空闲关闭和熄屏吞错。
- 老固件可能静默忽略 FW_* 或返回 ERROR 4003。Studio 应将“无 OTA 字段、未知命令超时或 4003”
  统一显示为需要 USB 过渡，不得反复发送写命令。

#### 8.7.2 BEGIN 与幂等块传输

FW_BEGIN_REQ：

```json
{
  "boardId": "esp32_s3_touch_amoled_2_06",
  "version": "0.6.0-m6",
  "build": 601,
  "partitionSchema": "ab-v1",
  "size": 1804656,
  "sha256": "0000000000000000000000000000000000000000000000000000000000000000",
  "allowSameBuild": false
}
```

`sha256` 是完整签名应用包的 64 位小写 hex；示例中的全零仅用于协议测试，不是有效发布摘要。
`size` 含安全填充与签名块，最大不得超过目标槽容量。`allowSameBuild` 省略等同 false。

成功 FW_BEGIN_RESP：

```json
{
  "status": "ok",
  "state": "receiving",
  "targetSlot": "ota_0",
  "nextOffset": 0,
  "chunkSize": 224
}
```

固件通道请求 `[offset u32][data…]`，offset 为小端字节位置，data 1～224B；响应固定 5B
`[status u8][nextOffset u32]`。status 复用 §5.1 的 `0 ok / 3 busy / 4 bad_request /
5 storage_error / 6 internal`，具体机器原因可从 FW_STATUS 的 `lastError` 读取。

- offset 必须等于连续接收的 `nextOffset`；超界、越过文件尾、重叠到未确认区和空数据均拒绝。
- 对已经完全接收的重复块，设备直接返回 ok 和当前 `nextOffset`，不得再次擦写 Flash。
- 断连后可保留非活动槽会话。只有设备身份、板型、镜像摘要、目标槽和已确认偏移一致才可继续；
  状态不一致时从头重写非活动槽，不得从猜测的位置续写。
- 重启后可使用带校验的持久化记录和 `esp_ota_resume()` 恢复；无法验证记录或后端不支持恢复时，
  同样从头重写非活动槽。运行中的固件永远不因下载中断而被覆盖。

#### 8.7.3 END、APPLY、ABORT 与首启

- END 无 payload。只有 `nextOffset == size` 才允许进入 `verifying`；依次完成长度、SHA-256、镜像
  项目标识与 ESP-IDF 应用签名验证。成功 FW_END_RESP 为
  `{"status":"ok","state":"ready","size":1804656,"sha256":"<64 hex>"}`。
- APPLY 无 payload，只能在 ready 后由 Studio 根据用户显式操作发送。设备选择已验证槽位，先发送
  `{"status":"ok","state":"pendingVerify","bootSlot":"ota_0"}`，再延迟重启；不得收到 APPLY 后
  无响应立即复位。首启健康检查通过才调用 `esp_ota_mark_app_valid_cancel_rollback()`。
- ABORT 无 payload，响应 `{"status":"ok","state":"idle"}`。它只取消本次接收，不切换启动槽、
  不删除录音和设置；之后再次 BEGIN 必须按上述恢复规则处理。
- 首启异常、看门狗或健康检查失败时不得确认新应用，由 bootloader 回滚到上一可用 OTA 槽。重连后的
  FW_STATUS 以 `rolledBack` 与 `lastError` 报告结果，不能把回滚显示成升级成功。

命令响应中的失败采用**同 type 的 in-payload 错误**，例如：

```json
{"status":"error","code":4401,"message":"wrong_board","state":"idle","nextOffset":0}
```

建议超时：STATUS／ABORT 5s、BEGIN 15s、CHUNK 10s、END 30s、APPLY 5s。设备端验证不得依赖
Studio 的等待；超时只取消客户端等待，不自动假装设备已经失败或成功。

### 8.8 用药提醒（MED_*，v0.6）

仅 2.16 构建启用（固件编译宏 `BEECORD_HAS_MED`）；所有命令走控制通道，与 INFO/LIST/FILE_DELETE 串行
（同一时刻一个未完成命令，§3.4），不得与另一条分片消息交错。计划与事件只存设备本地与 Studio 本机。

#### 8.8.1 能力、超时与错误

- 能力宣告：`INFO.med.supported=true`（§8.1）。字段缺失或 `false` 时客户端**不得发送任何 `MED_*`**。
  旧固件解析层丢弃未知 type（§10），实际表现为**静默超时**（不是 ERROR 帧）。
- 超时：`MED_PLAN_SET_REQ` **10 s**（含持久化）；其余 `MED_*` 与 `MED_PLAN_GET_REQ` 沿用普通命令 **5 s**。
- 错误统一为**同 type 的 in-payload 错误**：`{"status":"error","code":<code>,"message":"<short>"}`。
  例外：入向消息超过设备 med 专用重组缓冲（4096 B）时，设备回 `ERROR` 帧（0x7F）`code=4130`。
- 错误码（§9）：4000 bad_request、4009 busy（OTA 接收／校验期间拒绝写命令 PLAN_SET／EVENTS_ACK／
  EVENT_PUT）、4500 storage_error、4601 plan_version_conflict、4603 event_invalid、4999 internal。
- 限制：计划规范 JSON ≤ **3600 字节**（设备侧超限回 `4000 plan_too_large`）；事件页 ≤ **12** 条；单次
  PUT ≤ **8** 条；`localDate` 晚于设备当前本地日期的记录被拒绝（`4603 future_date`）。
- 设备时间无效或可疑时：`MED_STATE_RESP` 的 `timeValid=false`／`timeSuspect=true`，`localDate`／
  `localTime` 为空串；此时设备拒绝 `MED_EVENT_PUT_REQ`（`4603 time_untrusted`），Studio 暂缓下发脏事件。
  状态／计划读写与事件拉取仍可用。

#### 8.8.2 计划、事件与共享规则

计划（`MED_PLAN_SET_REQ` 与 `MED_PLAN_GET_RESP` 的 `slots`）：

```json
{
  "planVersion": 3,
  "slots": [
    {
      "slotId": "0123456789abcdef0123456789abcdef",
      "label": "早餐后",
      "localTime": "08:00",
      "daysMask": 127,
      "enabled": true,
      "items": [
        { "itemId": "fedcba9876543210fedcba9876543210", "name": "维生素 D3", "dose": "1 粒" }
      ]
    }
  ]
}
```

- `planVersion`：u32 ≥ 1（0 表示设备无计划），Studio 每次修改递增；`slotId`／`itemId` 为 32 位小写 hex
  UUIDv4，计划内唯一；`label` UTF-8 1..24 字节（去首尾空白后非空）；`localTime` `HH:MM`（00:00..23:59）；
  `daysMask` u8，bit0=周一..bit6=周日（`0x7F`=每天，0 非法，高位必须为 0）；`enabled` bool；
  1..6 个时段，每时段 1..4 项；`name` UTF-8 1..32 字节；`dose` UTF-8 0..16 字节（可空，缺省等同空串）。
  字符串拒绝 NUL、控制字符与非法 UTF-8。
- **规范 JSON**：UTF-8、非 ASCII 字符不得用 `\uXXXX` 转义、无多余空白、字段顺序固定如上例
  （`dose` 始终输出；`enabled` 输出 `true`/`false`）。摘要向量 1 的规范 JSON 为 212 字节。
  设备解析容忍任意字段顺序与未知字段，输出始终为规范格式。
- **planDigest**：32 位 FNV-1a（offset basis `0x811c9dc5`，prime `0x01000193`）覆盖下列规范二进制串，
  输出 8 位小写 hex；不计入 `planVersion`：`时段数 u8`，随后每时段依次 `slotId 16 字节原值`、
  `label 长度 u8 + UTF-8 字节`、`本地时间分钟 u16 LE`、`daysMask u8`、`enabled u8(0/1)`、`条目数 u8`，
  随后每条目依次 `itemId 16 字节原值`、`name 长度 u8 + 字节`、`dose 长度 u8 + 字节`。
  长度前缀一律 u8、多字节小端。摘要仅用于发现"同版本内容不同"的冲突，不代替版本号。

事件（`MED_EVENTS_RESP` 与 `MED_EVENT_PUT_REQ` 元素）：

```json
{
  "eventId": "11111111111111111111111111111111",
  "slotId": "0123456789abcdef0123456789abcdef",
  "itemId": "fedcba9876543210fedcba9876543210",
  "localDate": "2026-12-16",
  "status": "taken",
  "auto": false,
  "revision": 1,
  "updatedAtEpochMs": 1797350700000,
  "updatedUtcOffsetMin": 480,
  "origin": "device",
  "seq": 9
}
```

- 逻辑唯一键 `(slotId, itemId, localDate)`；事件是最终状态记录，每次修改分配新 `seq`（u32，从 1 递增）。
  `localDate` 为合法公历日期 `YYYY-MM-DD`（2024-01-01..2099-12-31）；`status` ∈ `taken`／`skipped`／`missed`；
  `auto=true` 只由设备自动 missed 生成（`updatedAtEpochMs` 固定为错过边界 `due+60min`）；
  `revision` u32 ≥ 1；`updatedAtEpochMs` 为 UTC 毫秒，范围 1704067200000..4102444799999；
  `updatedUtcOffsetMin` ∈ [-720, 840]；`origin` ∈ `device`／`studio`；`seq` 仅设备响应携带。
- **合并全序**（设备与 Studio 共用、对称）：同一逻辑键冲突时按
  `(updatedAtEpochMs, revision, originRank, eventId)` 字典序取较大者，`originRank` 取 `studio=1`、`device=0`，
  `eventId` 按小写 hex 字典序（等价 16 字节原值无符号比较）。元组完全相等为幂等（不消耗 seq、不写存储）。
- Studio 经 `MED_EVENT_PUT_REQ` 写入时 `origin` 必须为 `"studio"`（否则 `4603 origin_invalid`）；
  设备对 `origin="studio"` 的记录强制按 `auto=false` 落库与合并；`seq` 字段忽略。
- **共享向量**：帧级 V17–V24、摘要／合并向量在本节与 §11；会话与模型 fixture 见
  [`TESTING.md`](TESTING.md) §3（`med-session.json`、`med-model-vectors.json`，C 与 Swift 共同消费）。

#### 8.8.3 MED_STATE（0x60／0x61）

REQ 空 payload。RESP：

```json
{
  "status": "ok",
  "storeEpoch": 1,
  "planVersion": 3,
  "planDigest": "e3aaa135",
  "timeValid": true,
  "timeSuspect": false,
  "localDate": "2026-12-16",
  "localTime": "08:05",
  "slotCount": 1,
  "bufferedCount": 1,
  "todayCount": 1,
  "unsavedCount": 0,
  "maxSeq": 12,
  "ackedSeq": 10,
  "oldestSeq": 1,
  "dropped": 0
}
```

- 输出字段顺序固定如上。`storeEpoch` 为事件存储代数（每次事件存储被损坏／清除重置时 +1）；无计划时
  `planVersion=0`、`planDigest="00000000"`；时间无效时 `localDate`／`localTime` 为空串。
- `slotCount` = 计划时段总数；`bufferedCount` = 设备事件缓冲总条数；`todayCount` = 当前本地日分片条数；
  `unsavedCount` = 录音期未落盘条数；`maxSeq` = 已分配最大 seq（0=无记录）；`ackedSeq` = 已确认水位；
  `oldestSeq` = 仍保留的最小 seq（0=无记录）；`dropped` = 累计被容量淘汰的未确认记录数（已全确认分片轮换不计）。

#### 8.8.4 MED_PLAN_SET（0x62／0x63）

REQ 规范 JSON（§8.8.2）。设备整包校验（结构、字段类型、上限、ID 唯一、字符串字节与 UTF-8），任一非法
整包拒绝（`4000 invalid_plan`），不部分应用；payload > 3600 字节回 `4000 plan_too_large`。

应用规则：

- `planVersion > 当前`：校验 → 持久化新计划（成功后才应答）→ 切换运行态 → 按当前本地日重新推导提醒。
- `planVersion == 当前` 且摘要相同：幂等返回 ok（不写存储）。
- `planVersion == 当前` 且摘要不同，或 `planVersion < 当前`：`4601 plan_version_conflict`，不写入。
- 持久化失败：`4500 storage_error`，运行态保持旧计划。

RESP 成功：`{"status":"ok","planVersion":3,"planDigest":"e3aaa135"}`。

#### 8.8.5 MED_PLAN_GET（0x6A／0x6B）

REQ 空 payload。RESP：设备有计划时
`{"status":"ok","planVersion":3,"planDigest":"e3aaa135","slots":[...]}`（结构同 §8.8.2 请求）；
无计划或计划损坏：`{"status":"ok","planVersion":0,"planDigest":"00000000","slots":[]}`。
读取不改变任何状态，仅用于冲突处理（"采用设备计划"）与诊断。

#### 8.8.6 MED_EVENTS 与 MED_EVENTS_ACK（0x64–0x67）

`MED_EVENTS_REQ`：`{"sinceSeq": 0, "limit": 12}`。`sinceSeq` 缺省 0；`limit` 缺省 12，允许 1..12，
越界回 `4000 bad_request`。

`MED_EVENTS_RESP`：

```json
{
  "status": "ok",
  "storeEpoch": 1,
  "maxSeq": 12,
  "oldestSeq": 1,
  "nextSinceSeq": 9,
  "dropped": 0,
  "events": [ ... ]
}
```

- 只返回 `seq > sinceSeq` 的**当前记录**，按 `seq` 升序；同一条记录多次修改且尚未同步只返回最新状态
  （旧 seq 成为空洞）。`nextSinceSeq` 为本页最后一条的 seq（空页回显请求值）。
- 设备按响应缓冲（4096 B）**动态截断**本页（宁少不多），`nextSinceSeq` 反映实际最后一条；客户端不得假设
  "请求 12 条必返 12 条"。输出字段顺序固定如上，事件元素字段顺序同 §8.8.2。

`MED_EVENTS_ACK_REQ`：`{"throughSeq": 12}`（必填 u32）。设备执行
`ackedSeq = max(ackedSeq, min(throughSeq, maxSeq))`，**只在收到显式 ACK 时前进**，PUT／计划下发不隐式推进；
响应 `{"status":"ok","ackedSeq":12}`。Studio 必须"先拉空、再 ACK"：任何 PUT 或计划下发后都要重新拉取到
空页，才能把水位推到已持久化的最大 seq。

**容量与淘汰**：事件按本地日期分片，保留 **3 个历史日分片 + 当前本地日分片**（今日分片永不淘汰，共 4 片）。
超限淘汰顺序：① 已全确认（分片内所有 `seq ≤ ackedSeq`）且日期最早的分片；② 仍超限时淘汰日期最早的
未确认分片，并把该分片记录数累加进持久化 `dropped`。被淘汰分片的 seq 之后由 `oldestSeq` 反映。
`storeEpoch` 在事件存储被重置（meta 损坏／清除）时 +1；Studio 发现 `storeEpoch` 变化，或
`maxSeq < sinceSeq`，或 `oldestSeq > sinceSeq + 1` 时，把游标归到 `oldestSeq - 1` 重拉并告警。

#### 8.8.7 MED_EVENT_PUT（0x68／0x69）

`MED_EVENT_PUT_REQ`：`{"events":[ ... 1..8 条事件，字段同 §8.8.2 但无需 seq ... ]}`。

- 整包先做结构校验（ID 格式、日期合法、状态枚举、数值范围、数量、请求内逻辑键不重复），任一非法整包
  拒绝，不写入任何记录：结构／字段非法 → `4000 bad_request`；字段值或枚举非法 → `4603 event_invalid`
  （`message` 取值如 `invalid_event`、`duplicate_key`、`origin_invalid`、`future_date`、`time_untrusted`）。
- 设备拒绝 `localDate` 晚于设备当前本地日期的记录（`4603 future_date`）；更早日期接受并按合并全序处理。
- 设备时间无效或可疑时拒绝整包（`4603 time_untrusted`）。
- 按逻辑键定位记录并按 §8.8.2 合并：新建或输入更新则覆盖并分配新 seq；本地记录胜出或完全相等则不改动、
  不消耗 seq。合法请求逐条合并，持久化成功后回复：
  `{"status":"ok","events":[<与请求顺序一一对应的当前胜者记录，含 seq>],"maxSeq":N,"storeEpoch":K}`。
- 写入失败 `4500 storage_error`，运行态与持久态保持原记录（整包原子：任一条保存失败全部回滚）。
- 设备处理 PUT 时自身产生的记录同样分配新 seq；Studio 持久化响应胜者后必须再拉取到空页才能 ACK。

## 9. 错误码

| code | 含义 | code | 含义 |
|---|---|---|---|
| 4000 | bad_request（帧/参数非法） | 4130 | 消息超上限 |
| 4003 | forbidden | 4500 | 存储错误 |
| 4004 | not_found | 4999 | internal |
| 4009 | busy（如下载进行中又收 BEGIN） | | |
| 4401 | wrong_board | 4402 | bad_layout |
| 4403 | invalid_image | 4404 | low_battery |
| 4405 | invalid_state | 4406 | hash_mismatch |
| 4407 | signature_invalid | 4408 | not_ready |
| 4409 | version_rejected | | |
| 4601 | plan_version_conflict（v0.6，用药计划版本冲突） | 4603 | event_invalid（v0.6，用药事件字段非法） |

无法归入命令响应的异步错误统一走 `ERROR` 帧（JSON，带原 session 若能确定）。

## 10. 版本与兼容

- version 字节单调递增；接收方遇未知 version/type/flags 位：**忽略该帧**（不报错断连）；
- 新增命令只增 type，不改既有语义；JSON 只增字段，解析方忽略未知字段；
- 不兼容变更只能升 version，且设备须同时保留 v1 行为至少一个大版本。
- v0.6 的 `MED_*` 为可选扩展：旧固件解析层丢弃未知 type（实际表现为静默超时），旧客户端忽略 `INFO.med`；
  客户端必须先看 `INFO.med.supported` 才能发送任何 `MED_*`（§8.8.1）。2.06 与 2.16 旧构建均不带该字段。

## 11. 测试向量（帧级，含 CRC）

以下 hex 可直接用于编解码单测（接收方应解析出对应字段并验 CRC 通过）：

```
# V1 PING（type=0x01, sess=0x2A, chan=0x0000, 空载荷）
be ec 01 01 2a 00 00 00 00 00 86 7d

# V2 LIST_REQ {"offset":0}
be ec 01 10 2b 00 01 00 0c 00 7b 22 6f 66 66 73 65 74 22 3a 30 7d df cd

# V3 DL_BEGIN_REQ id="REC_20261014_091533"
be ec 01 30 31 00 02 00 14 00 13 52 45 43 5f 32 30 32 36 31 30 31 34 5f 30 39 31 35 33 33 d5 0c

# V4 DL_BEGIN_RESP（ok, chunkDataLen=224, totalChunks=4518, size=1011372, fileCrc16=0x6F3A）
be ec 01 31 31 00 02 00 0d 00 00 e0 00 a6 11 00 00 ac 6e 0f 00 3a 6f 02 47

# V5 TIME_SET_REQ（v0.2；epochMs=1704067200000=2024-01-01T00:00:00Z，utcOffsetMin=480=UTC+8）
be ec 01 42 2c 00 01 00 2c 00 7b 22 65 70 6f 63 68 4d 73 22 3a 31 37 30 34 30 36 37 32 30 30 30 30 30 2c 22 75 74 63 4f 66 66 73 65 74 4d 69 6e 22 3a 34 38 30 7d b3 69

# V6 TIME_SET_RESP（ok，回显 epochMs）
be ec 01 43 2c 00 01 00 27 00 7b 22 73 74 61 74 75 73 22 3a 22 6f 6b 22 2c 22 65 70 6f 63 68 4d 73 22 3a 31 37 30 34 30 36 37 32 30 30 30 30 30 7d ef ab

# V7 TIME_SET_REQ（epochMs=9999999999999 越界 → 设备回 4000；帧本身可解析）
be ec 01 42 2c 00 01 00 2c 00 7b 22 65 70 6f 63 68 4d 73 22 3a 39 39 39 39 39 39 39 39 39 39 39 39 39 2c 22 75 74 63 4f 66 66 73 65 74 4d 69 6e 22 3a 34 38 30 7d de fc

# V8 FILE_INFO_RESP（v0.3；recordingID + 起录 UTC 毫秒/偏移 + timeQuality）
be ec 01 21 2d 00 01 00 ce 00 7b 22 73 74 61 74 75 73 22 3a 22 6f 6b 22 2c 22 69 64 22 3a 22 52 45 43 5f 30 30 30 31 2e 4f 47 47 22 2c 22 72 65 63 6f 72 64 69 6e 67 49 44 22 3a 22 30 31 32 33 34 35 36 37 38 39 61 62 63 64 65 66 30 31 32 33 34 35 36 37 38 39 61 62 63 64 65 66 22 2c 22 73 74 61 72 74 65 64 41 74 45 70 6f 63 68 4d 73 22 3a 31 37 30 34 30 36 37 32 30 30 30 30 30 2c 22 73 74 61 72 74 65 64 41 74 55 74 63 4f 66 66 73 65 74 4d 69 6e 22 3a 34 38 30 2c 22 74 69 6d 65 51 75 61 6c 69 74 79 22 3a 22 73 79 6e 63 65 64 22 2c 22 73 69 7a 65 22 3a 31 2c 22 63 72 63 31 36 22 3a 36 35 35 33 35 2c 22 64 75 72 61 74 69 6f 6e 4d 73 22 3a 30 7d cb 25

# V9 FILE_DELETE_REQ（v0.4；id="REC_20261122_191221_A1B2.OGG"）
be ec 01 40 30 00 01 00 25 00 7b 22 69 64 22 3a 22 52 45 43 5f 32 30 32 36 31 31 32 32 5f 31 39 31 32 32 31 5f 41 31 42 32 2e 4f 47 47 22 7d 46 d9

# V10 FILE_DELETE_RESP（v0.4；status="ok"）
be ec 01 41 30 00 01 00 0f 00 7b 22 73 74 61 74 75 73 22 3a 22 6f 6b 22 7d b7 e0

# V11 FILE_DELETE_RESP（v0.4；busy 错误，code=4009）
be ec 01 41 31 00 01 00 2f 00 7b 22 73 74 61 74 75 73 22 3a 22 65 72 72 6f 72 22 2c 22 63 6f 64 65 22 3a 34 30 30 39 2c 22 6d 65 73 73 61 67 65 22 3a 22 62 75 73 79 22 7d e3 48

# V12 FW_STATUS_REQ（v0.5；空 payload）
be ec 01 50 40 00 01 00 00 00 de 80

# V13 FW_BEGIN_REQ（v0.5；213B JSON，sha256 为合成全零值）
be ec 01 52 41 00 01 00 d5 00 7b 22 62 6f 61 72 64 49 64 22 3a 22 65 73 70 33 32 5f 73 33 5f 74 6f 75 63 68 5f 61 6d 6f 6c 65 64 5f 32 5f 30 36 22 2c 22 76 65 72 73 69 6f 6e 22 3a 22 30 2e 36 2e 30 2d 6d 36 22 2c 22 62 75 69 6c 64 22 3a 36 30 31 2c 22 70 61 72 74 69 74 69 6f 6e 53 63 68 65 6d 61 22 3a 22 61 62 2d 76 31 22 2c 22 73 69 7a 65 22 3a 31 38 30 34 36 35 36 2c 22 73 68 61 32 35 36 22 3a 22 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 30 22 2c 22 61 6c 6c 6f 77 53 61 6d 65 42 75 69 6c 64 22 3a 66 61 6c 73 65 7d 68 a5

# V14 FW_CHUNK_REQ（v0.5；offset=0，data=00..07）
be ec 01 54 42 00 03 00 0c 00 00 00 00 00 00 01 02 03 04 05 06 07 d1 a9

# V15 FW_CHUNK_RESP（v0.5；ok，nextOffset=8）
be ec 01 55 42 00 03 00 05 00 00 08 00 00 00 98 bc

# V16 FW_BEGIN_RESP（v0.5；wrong_board，code=4401）
be ec 01 53 41 00 01 00 54 00 7b 22 73 74 61 74 75 73 22 3a 22 65 72 72 6f 72 22 2c 22 63 6f 64 65 22 3a 34 34 30 31 2c 22 6d 65 73 73 61 67 65 22 3a 22 77 72 6f 6e 67 5f 62 6f 61 72 64 22 2c 22 73 74 61 74 65 22 3a 22 69 64 6c 65 22 2c 22 6e 65 78 74 4f 66 66 73 65 74 22 3a 30 7d e8 b3

# V17 MED_STATE_REQ（v0.6；0x60，空 payload）
be ec 01 60 50 00 01 00 00 00 d7 c3

# V18 MED_PLAN_GET_REQ（v0.6；0x6A，空 payload）
be ec 01 6a 51 00 01 00 00 00 39 75

# V19 MED_EVENTS_ACK_REQ（v0.6；0x66，throughSeq=12）
be ec 01 66 52 00 01 00 11 00 7b 22 74 68 72 6f 75 67 68 53 65 71 22 3a 31 32 7d 15 35

# V20 MED_EVENTS_ACK_RESP（v0.6；0x67，ok）
be ec 01 67 52 00 01 00 1d 00 7b 22 73 74 61 74 75 73 22 3a 22 6f 6b 22 2c 22 61 63 6b 65 64 53 65 71 22 3a 31 32 7d 91 e1

# V21 MED_PLAN_SET_RESP（v0.6；0x63，版本冲突 4601）
be ec 01 63 53 00 01 00 40 00 7b 22 73 74 61 74 75 73 22 3a 22 65 72 72 6f 72 22 2c 22 63 6f 64 65 22 3a 34 36 30 31 2c 22 6d 65 73 73 61 67 65 22 3a 22 70 6c 61 6e 5f 76 65 72 73 69 6f 6e 5f 63 6f 6e 66 6c 69 63 74 22 7d 74 ee

# V22 MED_EVENT_PUT_RESP（v0.6；0x69，未来日期拒绝 4603）
be ec 01 69 54 00 01 00 36 00 7b 22 73 74 61 74 75 73 22 3a 22 65 72 72 6f 72 22 2c 22 63 6f 64 65 22 3a 34 36 30 33 2c 22 6d 65 73 73 61 67 65 22 3a 22 66 75 74 75 72 65 5f 64 61 74 65 22 7d e8 c0

# V23 MED_EVENTS_REQ（v0.6；0x64，sinceSeq=0，limit=12）
be ec 01 64 55 00 01 00 19 00 7b 22 73 69 6e 63 65 53 65 71 22 3a 30 2c 22 6c 69 6d 69 74 22 3a 31 32 7d 9f 69

# V24 MED_PLAN_SET_RESP（v0.6；0x63，ok，摘要为摘要向量 1 的 e3aaa135）
be ec 01 63 56 00 01 00 37 00 7b 22 73 74 61 74 75 73 22 3a 22 6f 6b 22 2c 22 70 6c 61 6e 56 65 72 73 69 6f 6e 22 3a 33 2c 22 70 6c 61 6e 44 69 67 65 73 74 22 3a 22 65 33 61 61 61 31 33 35 22 7d c4 79
```

分片示例（500 字节 JSON 消息分 3 片）：片 0/1 各 228 字节数据，片 2 为 44 字节；
三片 FRAG=1、type/session/channel 相同，fragIndex/fragCount 分别为 `(0,3) (1,3) (2,3)`。
超过 232 字节的 MED_* 消息在会话向量中**逐片列出**（条目可选 `flags:"0x01"`，payload 含 4 字节分片头）。

**用药共享向量（v0.6）**：`med-session.json`（22 帧 → 14 条消息）与 `med-model-vectors.json`
（schema `med-vectors/1`）位于 BuzzLinkCoreTests/Fixtures，C 侧经 `tools/vector2c.py` /
`tools/med_vectors2c.py` 转表，Swift 侧直读 JSON。

- 摘要向量 1（单时段单条目，规范 JSON 212 B）：规范二进制 43 B —
  `010123456789abcdef0123456789abcdef0141e0017f0101fedcba9876543210fedcba9876543210014200`
  → `planDigest = e3aaa135`。
- 摘要向量 2（2 时段／3 条目／中文 UTF-8，规范 JSON 529 B）：规范二进制 169 B → `planDigest = 63275d26`
  （完整 `canonicalHex` 见 fixture）。
- 合并向量 5 条（fixture `merge`）：`updatedAtEpochMs` 大者胜；同时间戳 `revision` 大者胜；同时间戳与
  revision 时 `origin=studio` 胜 `device`；前序全同 `eventId` 字典序大者胜；完全相同为幂等相等。

会话级 JSON 向量（完整列表→下载→校验会话）随实现维护，路径见
[`TESTING.md`](TESTING.md) §3。

## 12. 实现指引

| 端 | 要点 |
|---|---|
| 固件（C） | 协议层硬件无关（见 [`CODING_STANDARDS.md`](CODING_STANDARDS.md) §3）；常量集中在 `buzz_proto.h`；推流节奏与连接参数联调。M0 已落地帧编解码、分片重组、CRC16、Ogg 封装与共享 JSON 向量回放；M4 已完成 NimBLE GATT、全命令与下载流，v0.2/v0.3 的 TIME_SET、录音身份和起录元数据也已实现（见 [`FIRMWARE.md`](FIRMWARE.md)）。v0.6 用药提醒仅在 2.16 构建（`BEECORD_HAS_MED`）启用：med 专用入向重组器（4096 B 缓冲 + ≥24 位位图，与共享 512 B 路径分离）、控制 handler 直接把 `(payload,length)` 交长度感知的嵌套 JSON 扫描器（不经 8 KB 栈上拷贝）、硬件无关模型/存储/编解码在 `main/med/` 与 `main/proto/med_json.*`；2.06 不编译也不包含该宏 |
| Mac SDK（Swift） | 常量集中在 `BuzzLinkConstants`；notify 按字节流重组；chunkDataLen 以 BEGIN 声明为准；出向分片经 `BuzzLinkFragmenter`（`runFragmentedCommand` 先注册 session 等待方再顺序发帧）；`MED_*` 客户端集中在 `BuzzLinkClient+Medication.swift`，`INFO.med` 为可选字段 |
| BuzzLinkSim | 严格按本规范应答；故障注入不改变合法路径行为（见 [`TESTING.md`](TESTING.md) §5）；同机联调走 loopback TCP（见 TESTING.md §4，字节流与空口同构） |
