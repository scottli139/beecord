# 2.16 吃药打卡／用药提醒专项设计与实施计划

> 状态：**设计 v0.2（2026-12-16 修订）已评审通过并实施；W1 P1–P4 已完成；P5 端到端验收与文档已完成（T5.1–T5.4，2026-12-17）；
> 功能已随 2.16 固件 0.5.0 / build 612 与 Studio 0.5.0 / build 13 发布（2026-12-17）**。
> 公开生产升级与镜像验收结果见 [APP_UPDATE_RELEASE.md](APP_UPDATE_RELEASE.md)。
> v0.2 修订：修正 v0.1 中会导致丢数据／无法实现的协议与存储设计（ACK 水位、序号回退、缺计划读取、
> 自动 missed 时间戳、旧固件探测、入向缓冲与 2.06 隔离），补齐稍后/重提计数、多项粒度、时段聚合、
> 历史版本选择、范围视图返回、设备绑定与控制台脱敏等规则；新增默认值集中列在 §9.2（后经用户确认）。
> 需求基线：[Issue #30](https://github.com/scottli139/beecord/issues/30)、
> [`WIDGETS_AMOLED_2_16.md`](WIDGETS_AMOLED_2_16.md) §3、
> [`ux-desktop-2.16.md`](ux-desktop-2.16.md) §4.6/§6.2/§8。
> 任务分解、关键实现决策（代码级）、PR 门禁与实现前需拍板项见 §11（2026-12-16 补充）；
> **P1 协议与共享模型（T1.1–T1.8，含 T1.7 容量门禁）与 P2 固件后端（T2.1–T2.8，仅 2.16）已完成（2026-12-16）；
> P3 设备 UI（T3.1–T3.6）与 P4 Studio（T4.1–T4.5）已完成（2026-12-16/17）；P5 见 §12.8（2026-12-17）**。
> 2.16 具备 med NVS 适配、med 服务/tick/时间护栏、BLE `MED_*`（含 `MED_PLAN_GET`）、独立快照子通道、
> 五项导航与吃药打卡页/提醒层、REPL/CLI 工具和 Studio 用药页；2.06 无 med 业务代码、无入口与行为变化。
> 功能已随 0.5.0 发布；AI 纪要仍未实现。
> 本文件记录专项设计、实施顺序与验收证据；专项评审已通过并落地，未实现/待办项在各状态栏与 §12.8 明示，不得写成已支持。

## 1. 目标、边界与不变量

### 1.1 目标

在 Beecord Studio 管理用药计划与历史，在 2.16 桌面终端上完成到点提醒与打卡，经 BuzzLink 做计划下发、
事件回传与版本对账。首版只覆盖 **2.16 桌面设备**，2.06 手表不排期、不增加入口，也不做通用双板镜像。

### 1.2 不可违背的约束

1. **录音优先**：录音或暂停期间提醒可亮屏、可显示卡片，但不播放任何提示音；打卡写盘与协议同步不得
   阻塞采集、编码或 TF 卡写入。录音期间的打卡**只写内存并标记"未落盘"**，录音停止后补写（§4.2）。
2. **系统浮层优先**：用药提醒的显示层级低于停止录音确认、录音异常、格式化确认／执行／失败、
   低电与关机警告、OTA 浮层；任何时刻不得替换或遮挡这些浮层。
3. **时间诚实**：提醒仅在设备时间有效且**未处于"时间可疑"**时触发；RTC 无效、未对时或检测到
   不合理跳变时显示"时间未确认／时间可疑，提醒已暂停"，不推算、不补造时间（§2.4）。
4. **数据不静默丢失**：计划、事件与回改有稳定 ID、版本和本地时间语义；重复下发、断连重连、
   重启、断电、跨时区／夏令时变化不得产生重复打卡；写入失败、容量溢出、**未落盘**与**设备记录重置**
   必须可见。确认水位只能覆盖 Studio 已实际收到的记录（§3.3）。
5. **隐私与医疗边界**：计划、打卡事件默认只存本机与设备本地，不进入云端转写、AI 纪要或网络服务；
   页面明确"仅用于记录与提醒，不替代医嘱或专业医疗判断"；开发者控制台与导出默认脱敏（§5.5）。

### 1.3 首版不做

补药库存、连续打卡 streak、亲属通知、药物相互作用检查、医疗建议、关机态唤醒提醒、
任意周期／疗程结束日规则（如"每 2 天""服用 7 天"）、设备端播放／导出、
任务级用户账号或跨设备同步、App 内浅色/深色切换开关（原型仅提供评审用外观切换，见 §6.2）、
竞品候选（按药筛选历史、周/月依从摘要、回改撤销、多档延后/可配置错过边界，见 §9.3）。

## 2. 数据模型与容量边界

### 2.1 计划聚合（Studio 为唯一写入方）

设备不生成计划，只保存 Studio 下发的最近一份完整计划快照。一份计划包含按显示顺序排列的时段：

| 字段 | 类型 | 说明 |
|---|---|---|
| `planVersion` | u32 | Studio 每次修改计划递增；设备只接受更高版本，同版本同摘要幂等 |
| `slotId` | 32 位小写 hex UUIDv4 | 时段稳定 ID，修改时间／文案不改 ID |
| `label` | UTF-8 ≤ 24 字节 | 时段名，如"早餐后"；去除首尾空白后非空 |
| `localTime` | `HH:MM` | 本地挂钟时间，精确到分钟 |
| `daysMask` | u8 | bit0=周一 … bit6=周日；`0x7F`=每天；0 非法 |
| `enabled` | bool | 停用时段保留在计划中，不提醒、不进入今日列表（但今日已有事件仍展示，见 §2.3） |
| `items[]` | 数组 | 药品条目，至少 1 项、至多 4 项 |
| `itemId` | 32 位小写 hex UUIDv4 | 药品稳定 ID，改名不改 ID |
| `name` | UTF-8 ≤ 32 字节 | 药品名 |
| `dose` | UTF-8 ≤ 16 字节，可空 | 剂量文案，如"1 粒" |

**容量上限（2026-12-16 已确认，§9.1）**：最多 6 个时段、每时段最多 4 项（全局最多 24 项）。

- 展示顺序即数组顺序；`slotId` 与 `itemId` 在计划内唯一。
- 设备/Studio 对字符串做 UTF-8 字节长度校验；拒绝 NUL、控制字符、非法 UTF-8；引号与反斜杠按 JSON 转义。
- 计划摘要 `planDigest` 为 32 位 FNV-1a，输入是双方共用的规范序列化（按数组顺序：
  时段数 u8、各时段 ID 的 16 字节原值、label 长度 u8 + 字节、时间分钟 u16 LE、daysMask u8、enabled u8、
  item 数 u8、各 item ID 16 字节、name/dose 长度 u8 + 字节）；不把 `planVersion` 计入摘要。
  **长度前缀一律 u8、多字节一律小端**，C 与 Swift 实现共享 hex 向量（写入 `BUZZLINK.md` §11 与
  `TESTING.md` §3），用于发现"同版本但内容不同"的冲突，不代替版本号。32 位摘要不是安全哈希，
  只用于一致性校验。

### 2.2 打卡事件（每条 item 每天至多一条有效记录）

事件是**最终状态记录**，不是操作日志；每次回改更新同一条记录并保留新的修改时间。

| 字段 | 类型 | 说明 |
|---|---|---|
| `eventId` | 32 位小写 hex UUIDv4 | 记录稳定 ID；首次创建时由写入方生成，合并时保留胜者 ID |
| `slotId` / `itemId` | UUID hex | 指向计划项；计划删除后历史事件仍可存在 |
| `localDate` | `YYYY-MM-DD` | 该次用药归属的**设备本地日历日期** |
| `status` | `taken` / `skipped` / `missed` | 最终状态；未到时、待打卡、稍后不写事件 |
| `auto` | bool | `true` = 设备按错过规则自动生成；用户或 Studio 的任何写入都是 `false` |
| `revision` | u32 | 记录每次修改递增；新建为 1 |
| `updatedAtEpochMs` | i64 | 修改时刻（UTC 毫秒）。**自动 missed 固定写错过边界时刻 `due+60min`**，不写检测时刻（§2.3） |
| `updatedUtcOffsetMin` | i16 | 修改时的本地 UTC 偏移（设备侧取 `settings_get_time_context()`） |
| `origin` | `device` / `studio` | 最后一次修改来源 |
| `seq` | u32 | 仅设备响应携带：设备侧变更序号 |

逻辑唯一键是 `(slotId, itemId, localDate)`，因此"重复打卡／重复回改／重复下发"不会产生第二条记录。

**合并规则（设备与 Studio 共用、对称）**：同一逻辑键冲突时按全序
`(updatedAtEpochMs, revision, originRank, eventId)` 取较大者；`originRank` 取 `studio=1`、`device=0`，
`eventId` 按字典序比较，保证两端收敛到唯一结果。用户编辑时以本机已知记录的 `revision+1` 写入新记录；
合并结果被替换的一方不产生副本，但保留胜者 `updatedAtEpochMs` 作为修改时间。若两端口径不同以测试向量为准，
不依赖系统时区换算比较。

**自动 missed 的时间戳规则（v0.2 修正）**：设备自动生成的 `missed` 事件 `updatedAt` 必须是
**该 occurrence 的错过边界时刻（`due + 60min`）**，不能写"检测时刻"。原因：设备事件丢失（存储损坏、
清除、淘汰）后重新推导时，若写检测时刻，会以"更新的时间"覆盖 Studio 里更早的真实打卡记录；
写边界时刻后，边界之前的真实操作与边界之后的补登都能正确胜出。`auto=true` 的记录在 Studio 历史里
标注"自动记为错过"，用户回改后 `auto` 置 false。

### 2.3 提醒状态与今日列表（设备本地，不作为同步事件）

**提示节奏（每 occurrence：`(slotId, localDate)`）**

- 提示次数上限 **4 次**（到点首次 + 最多 3 次重提）。`promptCount` 记录已提示次数。
- 无稍后时，下一次提示时间 = `due + 10min × promptCount`（即 T+10／T+20／T+30）。
- **稍后 10 分钟**：把下一次提示改到 `now + 10min`，**不增加提示次数、不重置 `promptCount`**；
  仅当 `promptCount < 4` 且 `now + 10min ≤ due + 60min` 时可用，否则按钮禁用并说明原因
  （"已达提醒上限"／"即将记为错过"）。稍后不顺延 `due + 60min` 的错过边界。
- 到达 `due + 60min` 仍有未处理的 item：为这些 item 写 `status=missed`、`auto=true`、
  `updatedAt = due + 60min`、`revision=1`、`origin=device`，并停止该 occurrence 的一切提示。
- 一个 tick 内多个 occurrence 到点：按最早到点依次处理，**只播一次提示音**；提醒层一次只显示一个，
  其余排队。
- 跨午夜：occurrence 归属开始日期，宽限可跨过午夜；日期切换不重置状态、计数或稍后时间。
- 时间无效或时间可疑：不提示、不写 missed、禁用打卡与稍后；恢复后对当前本地日重新推导
  （宽限内显示提醒，已过宽限补写 missed），**不补播历史提示音**。

**多项粒度**

- 卡片上的"已服用／跳过"作用于该时段**所有尚无最终事件的 item**（剩余 >1 时主按钮文案"全部已服用"）。
- "稍后"作用于整个 occurrence（所有尚无最终事件的 item）；已有最终事件的 item 不受影响。
- **补登与回改按 item 进行**：从时段进入逐项列表，每项独立"回改／补登"；不提供整时段覆盖，
  避免把已记录项一起改写。
- 未到时的 item 不能提前打卡（按钮禁用并说明"未到时间"）；已终态的 item 只能"回改"，重复点击同一
  状态不产生新 revision、不新增待同步计数。

**时段聚合状态（唯一口径，设备与 Studio 共用）**

| 条件（按 item 状态） | 聚合显示 |
|---|---|
| 全部 `taken` | 已服用 |
| 全部 `skipped` | 已跳过 |
| 全部 `missed` | 错过 |
| 全部终态且含 `missed`（混合） | 含错过（n/m） |
| 全部终态且仅 `taken`/`skipped` 混合 | 部分记录（n/m） |
| 存在终态且存在未处理 | 部分记录（n/m） |
| 无终态、已到时间、未稍后 | 待打卡 |
| 无终态、已到时间、已稍后 | 稍后中（显示再次提醒时间） |
| 无终态、未到时间 | 未到时 |
| 无 item | 不展示 |

`n/m` 中 n = 已终态 item 数。"错过"与"部分记录"是两个不同状态，**不得把含 missed 的时段显示为"已记录 n/m"**。

**今日列表**

- 展示设备当前本地日期内、匹配 `daysMask` 且 `enabled` 的时段及其 item。
- **补充展示**：今日已有事件、但当前计划已停用或已移除的 slot/item（标注"计划已停用／已移除"，
  可回改、不可新打卡），避免已打的卡在列表里消失。
- item 状态 = 事件记录 ∪ 提醒簿记（`rem`）；事件被淘汰不影响今日显示（今日分片不淘汰，§4.2）。
- 未落盘标记：录音期间产生的记录在列表与提醒层显示"未落盘"，直到补写完成（§4.2）。

### 2.4 时间、时区与夏令时语义

- 计划按**设备本地挂钟日历**触发（`localDate + localTime + weekday`）；设备 RTC 存本地日历，
  Studio 每次连接对时下发当前瞬间的真实 UTC 偏移（含 DST 偏移），并持久化到现有 `time_context`
  （`settings_time_context_t`）。
- 同一 occurrence 的身份是 `(slotId, itemId, localDate)`。时间变化只重新推导同一批 occurrence 的显示与
  提醒状态，绝不新建重复 occurrence、不改写已存在的事件及其修改时间、不重置提醒次数。
- **向前跳时**（夏令时开始／向东跨时区／手动调快）跳过计划时间：
  若当前时间仍落在 `due..due+60min` 内按待处理提醒（不重复补播多次提示音）；已超过宽限则直接写 missed。
- **向后跳时**（夏令时结束／向西跨时区／手动调慢）同一本地时间经过两次：
  只按 `(slotId,itemId,localDate)` 生成一个 occurrence；已处理／已错过状态不回退；提醒计数不回零。
- **跨日界**：本地日期变化后，新日期按星期掩码生成新 occurrence；前一天尚未超过宽限的提醒保持可处理，
  处理事件仍记录原 `localDate`；前一天已同步／已错过事件保留，不迁移到新日期。
- **未对时／RTC 无效**：不生成提醒、不写 missed、禁用打卡操作；已保存的计划与事件完整保留。
- **时间可疑护栏（v0.2 新增）**：`rtc_pcf_clock_snapshot` 的 `valid` 只覆盖"振荡器停过／读失败"，
  覆盖不了"看起来合法但错"的寄存器跳变（2.16 已知存在日寄存器跳变且通过合法性检查）。
  规则：
  - 启动时：若 RTC 时刻早于持久化的 `lastTrustedEpochMs`（回退）→ 标记**时间可疑**；
  - 运行中：相邻两次快照的 `ΔRTC` 与 `Δuptime` 相差超过 10 分钟（前进或后退）→ 标记时间可疑；
  - 时间可疑期间与时间无效同样处理（暂停提醒、禁用操作、UI 明示"时间可疑，连接 Studio 重新对时"）；
  - 成功 TIME_SET 后清除标记并重新推导当前本地日；`lastTrustedEpochMs` 只在可信时刻更新并持久化。
  - `settings_time_context_t` 扩展 `lastTrustedEpochMs`（i64）字段（2026-12-16 确认，§9.4）；因
    `settings_esp.c` 读写都要求 blob 长度精确等于 `sizeof`，装载必须**容忍旧 4 字节 blob**（按默认值补齐），
    否则升级后既有对时上下文会被判无效。事件可选携带 `timeQuality`（`synced`／`suspect`），Studio 历史对
    `suspect` 记录加注"时间可能不准"。
- Studio 展示历史时以事件自带的 `localDate` 与 `updatedUtcOffsetMin` 为准，不按查看时所在时区重新推算计划日期。

## 3. BuzzLink 协议扩展草案（目标 v0.6）

- **frame version 保持 `0x01`**；只新增可选控制通道命令与 JSON 字段，遵循 `BUZZLINK.md` §10：旧固件忽略未知 type，
  旧客户端忽略未知字段。新固件不支持时旧客户端行为不变。
- 新增命令集中于空闲控制类型区段 `0x60..0x6B`（`BUZZLINK.md` §5.1 现占用到 `0x5B`），先写入 `BUZZLINK.md`
  与共享测试向量，再改 C／Swift 实现。
- 默认超时沿用普通命令 5 s；`MED_PLAN_SET_REQ` 允许 10 s（含持久化）、`MED_PLAN_GET_REQ` 5 s。
  新超时必须写入 `BUZZLINK.md` §3.4 与 Studio 超时表。

### 3.1 能力宣告与帧类型

**能力宣告（v0.2 新增）**：`INFO` 增加可选对象 `med`：

```json
"med": { "supported": true }
```

- 2.16 新固件带 `med.supported=true`；2.06 与旧固件**不带该字段**。
- Studio 判定顺序：① `INFO.med.supported=true` → 支持；② 字段缺失/`false` → **不支持，不发送任何 `MED_*`**
  （避免每次连接白等 5 s）；③ 极端兜底（INFO 未到手就发起）：`MED_STATE_REQ` 超时或 ERROR 4003/4000 → 不支持。
- 固件实现注意：`buzz_proto.c` 的 `buzz_type_is_known()` 在**解析层**丢弃未知 type，
  `buzz_server.c` 的 `response_type()` 对无映射 type 静默忽略——因此旧固件对 `MED_*` 的实际行为是
  **静默超时**，不会返回 ERROR 帧；不要把"旧固件回 4003"当作主路径。

| type | 名称 | 方向 | channel | 说明 |
|---|---|---|---|---|
| `0x60` | `MED_STATE_REQ` | C→D | 0x0001 | 空 payload；查询设备用药同步元数据 |
| `0x61` | `MED_STATE_RESP` | D→C | 0x0001 | 计划版本、时间状态、事件序号、容量溢出与未落盘计数 |
| `0x62` | `MED_PLAN_SET_REQ` | C→D | 0x0001 | Studio 下发完整计划快照 |
| `0x63` | `MED_PLAN_SET_RESP` | D→C | 0x0001 | 应用结果与当前计划版本／摘要 |
| `0x64` | `MED_EVENTS_REQ` | C→D | 0x0001 | `{"sinceSeq":N,"limit":12}` 拉取设备事件 |
| `0x65` | `MED_EVENTS_RESP` | D→C | 0x0001 | 事件页、`nextSinceSeq`、`maxSeq`、`oldestSeq`、`dropped`、`storeEpoch` |
| `0x66` | `MED_EVENTS_ACK_REQ` | C→D | 0x0001 | `{"throughSeq":N}` Studio 已**实际收到并持久化**的最大序号 |
| `0x67` | `MED_EVENTS_ACK_RESP` | D→C | 0x0001 | 当前 `ackedSeq` |
| `0x68` | `MED_EVENT_PUT_REQ` | C→D | 0x0001 | Studio 回改／补登／新建事件（每次 ≤ 8 条） |
| `0x69` | `MED_EVENT_PUT_RESP` | D→C | 0x0001 | 逐条合并后的胜者记录与 `maxSeq`、`storeEpoch` |
| `0x6A` | `MED_PLAN_GET_REQ` | C→D | 0x0001 | 空 payload；读取设备当前计划（**仅用于冲突处理与诊断**） |
| `0x6B` | `MED_PLAN_GET_RESP` | D→C | 0x0001 | 完整计划 JSON（与 `MED_PLAN_SET_REQ` 同结构）+ 版本／摘要 |

### 3.2 状态、计划下发与读取

`MED_STATE_RESP` 示例：

```json
{
  "status": "ok",
  "storeEpoch": 1,
  "planVersion": 3,
  "planDigest": "1a2b3c4d",
  "timeValid": true,
  "timeSuspect": false,
  "localDate": "2026-12-16",
  "localTime": "08:05",
  "slotCount": 3,
  "bufferedCount": 7,
  "todayCount": 3,
  "unsavedCount": 0,
  "maxSeq": 12,
  "ackedSeq": 10,
  "oldestSeq": 1,
  "dropped": 0
}
```

- `storeEpoch`：设备事件存储代数，**每次事件存储被重置（损坏／清除）时 +1**；Studio 用它可靠识别
  "设备记录已重置"，不靠 `maxSeq` 猜测。
- `oldestSeq`：设备仍保留的最小 `seq`（无记录时为 0）；Studio 用它判断游标是否已落到被淘汰区间。
- `bufferedCount` = 设备事件缓冲条数；`todayCount` = 当前本地日条数；`unsavedCount` = 尚未落盘条数。

`MED_PLAN_SET_REQ` 示例：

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

- **规范 JSON**：UTF-8、非 ASCII 字符**不得**用 `\uXXXX` 转义、无多余空白、字段顺序固定为上例顺序；
  按 §2.1 上限估算最大报文约 3.6 KB。Studio 发送前校验序列化长度 **≤ 3600 字节**，超限内联报错不发；
  设备侧 `> BUZZ_SERVER_REQ_CAP(med 专用缓冲)` 时返回 `4130`（消息超上限，复用既有错误码）。
- 设备校验容量、字段类型、ID 唯一、`daysMask != 0`、`localTime` 合法、字符串字节上限与 JSON 完整性；
  任一非法整包拒绝，不部分应用。
- 应用规则：
  - `planVersion > 当前`：校验 → 持久化新计划（成功后才回复 ok）→ 切换运行态 → 按当前本地日重新推导提醒。
  - `planVersion == 当前` 且摘要相同：幂等返回 ok；摘要不同：错误 `4601 plan_version_conflict`，不写入。
  - `planVersion < 当前`：错误 `4601`，不写入。
- 计划写入失败（NVS 错误）返回 `4500 storage_error`，运行态保持旧计划；设备 UI/通知必须可见。
- 写入成功后 `MED_PLAN_SET_RESP` 返回 `{"status":"ok","planVersion":3,"planDigest":"..."}`；
  错误统一为 in-payload `{"status":"error","code":4601,"message":"plan_version_conflict"}`（与 §8.6/§8.7 同款）。

`MED_PLAN_GET_RESP`：

- 设备有计划：`{"status":"ok","planVersion":3,"planDigest":"1a2b3c4d","slots":[...]}`（结构同请求）。
- 设备无计划或计划 blob 损坏：`{"status":"ok","planVersion":0,"planDigest":"00000000","slots":[]}`。
- 响应同样受 4096 字节响应缓冲约束（计划 ≤ 3.6 KB，在缓冲内）；读取不改变任何状态、不算业务写操作。
- **用途限制**：只用于冲突处理（"采用设备计划"）与诊断；Studio 不得用它覆盖本机计划而不经用户确认。
  采用设备计划时，Studio 以设备 `planVersion` 与内容生成新的本机版本（写入 `planHistory`），并提示
  "已采用设备计划 vN，本机原计划已替换"。

### 3.3 事件拉取、确认与下发

`MED_EVENTS_REQ`：`{"sinceSeq": 0, "limit": 12}`（`limit` 缺省 12，**最大 12**，最小 1）。

`MED_EVENTS_RESP`：

```json
{
  "status": "ok",
  "storeEpoch": 1,
  "maxSeq": 12,
  "oldestSeq": 1,
  "nextSinceSeq": 12,
  "dropped": 0,
  "events": [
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
  ]
}
```

- 设备只返回 `seq > sinceSeq` 的**当前记录**，按 `seq` 升序；每条记录一次修改分配新的 `seq`。
  同一条记录多次修改且尚未同步时只返回最新状态即可（状态型记录），旧 seq 成为空洞，游标不受影响。
- `nextSinceSeq` 为本页最后一条的 `seq`（空页时回显请求值）；`maxSeq` 为设备当前最大序号。
- **页大小**：单条事件 JSON 约 230–260 字节，12 条约 3 KB，贴合 `BUZZ_SERVER_RESP_CAP`(4096)；
  设备按响应缓冲**动态截断**本页（宁少不多），并让 `nextSinceSeq` 反映实际最后一条，Studio 不得假设
  "请求 12 条就一定返回 12 条"。
- `dropped` 是设备累计被容量淘汰且未确认的记录数；Studio 发现比上次增大时显示明确警告，不静默忽略。
- **容量与淘汰（v0.2 改为按日分片）**：设备事件按 `localDate` 分片保存（§4.2），保留预算内最近若干天；
  **当前本地日分片永不淘汰**（今日 ≤ 24 条）。淘汰顺序：
  1. 已确认（该分片内所有 `seq ≤ ackedSeq`）且日期最早的分片；
  2. 仍超限时淘汰最早未确认分片，并把该分片记录数累加进持久化 `dropped`。
  被淘汰分片的最小 `seq` 之后由 `oldestSeq` 反映，Studio 可确定性判断"游标落在淘汰区间"。
- **确认水位纪律（v0.2 修正）**：`MED_EVENTS_ACK_REQ` 的 `throughSeq` 只能覆盖 **Studio 已实际收到并
  持久化**的记录。设备 `ackedSeq = max(ackedSeq, min(throughSeq, maxSeq))`，**只在收到显式 ACK 时前进**，
  PUT 不得隐式推进。Studio 必须"先拉空、再 ACK"：任何 PUT 或计划下发之后都要重新拉取到空页，
  才能把水位推到 `maxSeq`。否则 PUT 产生的 seq 空洞之间的设备记录会被标记已确认并被淘汰，造成静默丢失。
- **序号回退与重置检测（v0.2 新增）**：Studio 每次对账比较 `storeEpoch`；变化即视为设备事件存储重置 →
  游标归零、重新拉取全部可拉记录，并提示"设备记录已重置，本机历史未受影响"。同时若
  `maxSeq < sinceSeq` 或 `oldestSeq > sinceSeq + 1`（游标落在淘汰区间）→ 同样从 `oldestSeq - 1` 重拉并告警。
  设备侧 `nextSeq/ackedSeq/dropped/storeEpoch` 存放在**独立 meta blob**，不与事件数据同生共死。

`MED_EVENTS_ACK_REQ`：`{"throughSeq": 12}`；响应 `{"status":"ok","ackedSeq":12}`。
Studio 只在本地持久化成功后发送 ACK。

`MED_EVENT_PUT_REQ`：`{"events":[ ... ≤ 8 条事件，字段同响应但无需 seq ... ]}`。

- 设备按 `(slotId,itemId,localDate)` 定位记录，使用 §2.2 合并规则；输入可创建新记录或覆盖本地较旧记录；
  若本地记录更新，本地胜出。
- 整包先做结构校验（ID 格式、日期、状态枚举、时间范围、数量），非法整包拒绝返回 `4000 bad_request` 或
  `4603 event_invalid`，不写入任何记录。
- **日期校验（v0.2 新增）**：设备拒绝 `localDate > 设备当前 localDate` 的记录（`4603 event_invalid`，
  message `future_date`）；`localDate` 更早的记录接受并按合并规则处理（可能落在已淘汰日期，仅影响设备侧）。
- **auto 约束（v0.2 补充）**：Studio 经 `MED_EVENT_PUT` 写入必须 `auto=false`；设备对 `origin=studio`
  的记录强制 `auto=false`，仅设备按 §2.3 自动生成 missed 时置 `true`，防止 Studio 误标"自动错过"。
- 合法请求逐条合并，持久化成功后回复 `{"status":"ok","events":[<每条对应的当前胜者记录，含 seq>],"maxSeq":N,"storeEpoch":K}`；
  写入失败 `4500 storage_error`，运行态保持原记录。
- 设备处理 PUT 时自身产生的记录也会分配新的 `seq`；Studio 持久化响应中的胜者记录后**必须再拉取到空页**
  才能 ACK（见确认水位纪律）。

### 3.4 会话流程（Studio 侧）

前置：设备蓝牙处于可连接窗口（按需模式下需用户在设备「同步」页开启；`BUZZLINK.md` §6.1.4 规定
空闲被断开后客户端不自动重连）。连接并成功完成现有自动 TIME_SET 后执行用药对账
（**即使自动录音同步关闭也执行**；`SyncEngine` 的 TIME_SET 在连接流程中早于 auto-sync 门禁）。

1. **能力判定**：读 `INFO.med.supported`；不支持则标记该设备不支持用药提醒、**不发送任何 `MED_*`**，
   页面显示不支持并允许编辑本机计划。
2. `MED_STATE_REQ` 获取 `storeEpoch/planVersion/planDigest/timeValid/timeSuspect/maxSeq/ackedSeq/oldestSeq/dropped`。
   - `timeValid=false` 或 `timeSuspect=true`：仍读取状态并提示"设备时间未确认／可疑，提醒已暂停"；
     计划与事件同步继续，设备恢复对时后由 SyncEngine 重新触发。
   - `storeEpoch` 变化 / `maxSeq < sinceSeq` / `oldestSeq > sinceSeq+1`：按 §3.3 重置游标并告警。
3. **事件拉取**：从本机每设备游标 `sinceSeq` 开始循环 `MED_EVENTS_REQ` 直到空页；每页合并进本地
   `MedicationStore` 并原子持久化后更新游标；全部拉空后发送 `MED_EVENTS_ACK`（`throughSeq` = 已持久化的
   最大 `seq`，不是 `maxSeq` 的猜测值）。`dropped` 增加时显示可见警告。
4. **计划对账**：
   - 本机版本 == 设备版本且摘要一致 → 跳过；
   - 本机版本 > 设备版本 → 下发 `MED_PLAN_SET_REQ`（先校验序列化 ≤ 3600 字节）；
   - 设备版本 > 本机版本，或同版本摘要不同 → **冲突**，不自动覆盖；UI 明确提示并提供两个显式动作：
     a) `MED_PLAN_GET_REQ` 读取设备计划 → 用户确认后"采用设备计划"（本机以设备版本与内容生成新版本，
        写入 `planHistory`，提示本机原计划被替换）；
     b) "以本机计划覆盖设备"：以 `max(本机, 设备)+1` 重新下发本机计划（提示设备计划将被丢弃）。
     未选择前不发送任何计划写命令。
5. **本地下发脏事件**（Studio 回改／补登／新建，≤ 8 条一批 `MED_EVENT_PUT_REQ`）：**仅下发
   `localDate == 设备当前 localDate`（来自本次 `MED_STATE_RESP`）的记录**；更早日期（以及设备日期已越过
   该日期）的补登／回改只保存在 Studio 本机历史，不下发设备，避免占满设备缓冲或挤掉今日仍未同步的记录。
   用响应胜者更新本地并持久化；若本地记录被设备胜者替换，标记一次可见的"已采用设备记录"提示而非静默丢弃。
   `localDate` 晚于设备当前日期的补登在 Studio 中不允许（UI 禁用，设备侧也会拒绝）。
   **PUT 之后回到第 3 步拉空再 ACK。**
6. 计划变更或 PUT 之后再次拉取设备事件（同样分页、合并、ACK），捕获设备重新推导产生的 missed 或并发操作。
7. 断连恢复：未完成的拉取/下发作废，已落盘的游标与脏标记保留；下次连接从头重复上述幂等流程。
   任何步骤失败不得清空本地计划或未确认事件。
8. **通道纪律**：`MED_*` 全部走控制通道，与 `INFO_GET`／`LIST_REQ`／`FILE_DELETE` 串行（同一时刻一个未完成
   命令，`BUZZLINK.md` §3.4）；不得与另一条分片消息交错（`buzz_reasm` 同一时刻只处理一条分片消息）；
   下载走文件通道可并行。`MED_*` 属于业务活动，重置设备业务空闲计时。

### 3.5 传输与兼容影响

- **出向分片**：当前 Swift `BuzzLinkClient.runCommand` 只发单帧且无长度校验，超过 232 字节的报文会被设备
  解析层静默丢弃（`buzz_proto.c` length 校验）→ 表现为 5 s 超时。计划消息可达约 3.6 KB，必须先接入
  现有 `BuzzLinkFragmenter`（`BuzzLinkMessageReassembler.swift`）做多帧发送，并补向量与 Sim 测试。
  固件端 `buzz_server` 已支持 FRAG 重组，响应侧已自动分片（`buzz_server.c emit`）。
- **入向缓冲（v0.2 修正，2026-12-16 确认方案 1）**：**不要**直接把共享 `BUZZ_SERVER_REQ_CAP`（512）改成 4096——
  `buzz_cmds.c` 的 `control_handler` 与 `ota/buzz_fw.c` 的 FW_BEGIN 处理都在**栈上**开
  `char json[BUZZ_SERVER_REQ_CAP + 1]`，而 `BUZZ_CMDS_TASK_STACK` 只有 8192，直接改常量等于在 8 KB 栈里
  放 4 KB 局部数组。**采用方案 1**：为 med 增加**专用入向重组缓冲**（独立 `buzz_reasm_t` + 4096 缓冲 +
  ≥24 位分片位图，仅 2.16 构建存在；4096÷228 ≈ 18 片，计划 ≤3600 字节为 16 片），**先放内部 RAM**，
  超预算再改 PSRAM 并单独复测 BLE 稳定性。
  方案 2（板型宏放大共享 `BUZZ_SERVER_REQ_CAP` 并改造两处栈上拷贝）**不采用**。
  采用后需记录内部 RAM／最大连续块基线对比（§4.3）。
- **2.06 隔离（v0.2 修正）**：`proto/buzz_proto.c`（已知 type 表）、`ble/buzz_server.{h,c}`、
  `ble/buzz_cmds.c` 都是两板共享源，仅靠"源列表不含 med"不足以保证 2.06 不变。需要在
  `main/CMakeLists.txt` 的 2.16 分支新增布尔编译宏（如 `BEECORD_HAS_MED=1`；现有 `BEECORD_BOARD_ID`
  是字符串宏，C 预处理无法比较），用它包住：新增 type 的已知表项、`response_type()` 映射、
  缓冲容量、handler 注册与 `INFO.med` 字段。P1 退出条件增加"2.06 构建产物与行为 diff 仅限预期"。
- 控制通道响应仍由 `buzz_server` 自动分片；单页事件 ≤ 12 条以保证拟合 4096 字节响应缓冲。
- 设备在 OTA 接收／校验期间对 med 写命令返回 `4009 busy`；录音与下载期间允许 med 命令（不访问 TF 卡）。

## 4. 固件设计（仅 2.16 构建启用）

### 4.1 模块划分与目录建议

| 层 | 新增/改动 | 职责 |
|---|---|---|
| 硬件无关模型 | `main/med/med_model.{h,c}` | 计划/事件类型、校验、occurrence 推导、合并全序、提醒状态机（§2.3）、聚合状态、规范摘要；禁 `esp_*`、可宿主测试 |
| 硬件无关存储编码 | `main/med/med_store.{h,c}` | 计划/meta/日分片/rem 的二进制序列化、magic/format/CRC、版本与容量常量、淘汰顺序；存储回调注入 |
| 硬件无关协议编解码 | `main/med/med_proto.{h,c}` | `MED_*` JSON 解析/生成（含 `MED_PLAN_GET`）；配一个零 malloc 的最小嵌套 JSON 扫描器（放 `main/proto/`，与现有扁平助手 `buzz_json_get_*` 并存，不改后者） |
| ESP 存储适配 | `main/med/med_store_esp.c` | NVS 命名空间 `bee_med` 的 load/save（键名 ≤ 15 字符）；写失败可见；容量统计诊断 |
| 服务与调度 | `main/med/med_service.{h,c}` | 拥有状态机、命令处理、1Hz tick、持久化（含录音期延迟落盘）与 UI 快照；不访问 LVGL、不做 I2C |
| BLE 接入 | `ble/buzz_server.{h,c}`、`ble/buzz_cmds.c`、`proto/buzz_proto.h`、`proto/buzz_proto.c` | 新 type/映射（板型宏包住）、med 专用重组缓冲、控制 handler 路由、兼容错误、`INFO.med` |
| 桌面 UI | `ui/desktop/desk_med.{h,c}`、`desk_widgets.{h,c}`、`desk_shell.*`、`desk_overlay.*`、`desk_model.c`、`desk_console.c`、`ui/device_model.h` | 第五导航、小组件页、吃药打卡页、提醒层与优先级、时间无效/可疑/未落盘/空计划/待同步状态 |
| 系统联动 | `sys/beep.{h,c}`、`sys/settings`（只读提示音开关 + 扩展 `lastTrustedEpochMs`）、`ui/screen_pwr`、`ui/desk_rec` | 新增提示音事件、熄屏唤醒、录音状态静音与停止后单次提示、时间护栏 |

- 2.16 的 `main/CMakeLists.txt` 仅当 `BEECORD_BOARD == esp32_s3_touch_amoled_2_16` 时把 `med/` 与桌面 UI 编入，
  并定义 `BEECORD_HAS_MED=1`；2.06 的源列表不包含 med 实现，共享协议文件的改动由该宏隔离
  （双板回归门禁）。

### 4.2 存储与容量

- **介质**：内部 NVS，命名空间 `bee_med`，不依赖 TF 卡；格式化 TF 卡不删除用药计划。
  2.16 的 NVS 分区仍为 24 KB（`partitions*.csv` 的 `nvs 0x6000`）；不修改分区表。
- **键划分**（NVS 键名 ≤ 15 字符）：
  - `plan`：规范二进制计划（含 magic/format/CRC16），上限按 6×4、字段上限估算约 1.9 KB；
  - `meta`：`storeEpoch`、`nextSeq`、`ackedSeq`、`dropped`、`oldestSeq`、格式版本与 CRC（约 32 B）；
    **与事件数据分离**，事件分片损坏不丢计数（§3.3）；
  - `d<YYYYMMDD>`：按本地日期分片的事件记录（每条约 72 B，单日 ≤ 24 条 → ≤ 1.8 KB）；
  - `rem`：当前本地日的提醒簿记（`promptCount`、`nextPromptAt`、`snoozeUntil`、上次提示时间），≤ 256 B，
    日期切换时重置。
- **保留策略**：当前本地日分片永不淘汰；其余按日期保留到总预算（目标 ≤ 6 KB，约 3 个历史日分片），
  超限时按 §3.3 顺序淘汰整片，仅未确认分片被淘汰时累加 `dropped`。
- **容量核算（2026-12-16 实测口径，§12）**：NVS 24 KB = 6 页 × 4096 B，entry 32 B，页头占 1 slot，
  GC 需保留 1 个空页 → 可用于 live 数据约 **630 slots（20,160 B）**。实测占用：`phy` 校准约 62 slots
  （BLE／RF 启动后写入）、med 固定部分（plan + meta + rem + 命名空间 + timectx）约 252 slots、
  每个历史日分片约 56–57 slots（3 日约 171 slots）。**`sync_marks` 是瓶颈**：整表重写时新旧 blob 并存，
  256 条（8,450 B ≈ 269 slots）时峰值超出容量、实测写入失败；**已确认回退为 `SYNC_MARKS_MAX` 256 → 96**
  （峰值余量 112 slots），med 保留 3 个历史日分片不变。后续若再增加 NVS 消费者（固件更新 journal、
  新设置键、BLE 绑定数据），须重新核算并复测；仍不足时的回退顺序：
  1. 减少保留的历史日分片（3 → 2 → 1）；
  2. 降低单日记录上限或压缩记录（需改文档与评审，不静默降级）；
  3. 仍不足才评估迁移到现有 `storage` FAT 分区（1 MB，不改分区表），单独补充实现与验收。
- **原子性**：每次修改先在内存构造新 blob 并校验，`nvs_set_blob + nvs_commit` 成功后才切换运行态并响应 ok；
  失败时保留旧态、返回 `4500`，UI 弹出可见失败提示（打卡动作不显示成功）。
- **录音期延迟落盘（v0.2 新增）**：`buzz_recorder_state() != IDLE`（含暂停）期间，打卡／回改／稍后／自动 missed
  只改内存状态并累加 `unsavedCount`，UI 显示"未落盘 N 条"；录音停止回到 idle 后立即补写，
  空闲期每次状态变化立即写。理由：NVS 擦写会挂起 flash cache，音频任务可能掉帧。
  代价与可见性：掉电可能丢失未落盘记录，因此**未落盘必须可见**（列表徽标 + 提醒层说明 + `MED_STATE_RESP.unsavedCount`），
  并在 §7 增加"录音中打卡 → 断电 → 重启后未落盘记录丢失但界面不谎报已保存"的验收项。
- **数据损坏（CRC 不符）**：`plan` 损坏 → 视为无计划（`planVersion=0`，Studio 会重新下发）；
  某日分片损坏 → 视为该日无记录并在 `meta` 记诊断计数；`meta` 损坏 → 计数归零并 **递增 `storeEpoch`**，
  让 Studio 明确知道设备计数已重置（§3.3）。任何损坏都不得把坏内容当有效数据，也不阻断开机。

### 4.3 服务任务、线程与资源预算

- 新增单个低优先级 `med` 任务：优先级 **2**（低于 LVGL 3、BLE 服务 4、音频采集 5），栈 **6 KB**（原定 4 KB；
  T3.6 实机在 plan-set v2＋录音协同后测得 4 KB 栈余量仅 500 B、低于 ≥1 KB 门禁，2026-12-16 调至 6 KB，单次 +2 KB），
  1 秒超时轮询 + 任务通知唤醒；静态缓冲、热路径零 malloc。
- **命令处理不跨任务阻塞等待（v0.2 修正）**：BLE 控制 handler 直接在 `buzz_cmds` 任务内调用 med 服务接口，
  由一把互斥锁保护状态（读命令只取快照，写命令在锁内完成内存合并，**落盘按 §4.2 可能延迟**）。
  不采用"BLE 任务投递命令后阻塞等待 prio 2 任务"的方案——录音（prio 5）繁忙时 med 任务可能被饿死，
  导致 5 s 命令超时并拖慢下载流控。
- **快照发布（2026-12-16 确认，§9.4）**：`device_model` 主通道是**单写者 seqlock**（`device_model_write_begin/
  commit/publish` 的写者只有 `buzz_cmds` 任务，`desk_model.c` 的 100 ms `lv_timer` 按值拷贝快照），med 任务
  **不得**直接写它。med 使用**独立子通道**：自有 PSRAM 结构 + `device_model_med_snapshot()`，
  100 ms 泵额外取一次；med 快照控制在 ≤ 2 KB，避免放大 LVGL 任务里的整块拷贝。（**2026-12-25 并发死锁修复更新**：
  原实现为自有序号 seqlock，读方在奇数序号执行无界 `for(;;)` 自旋；而 `publish_locked()` 的调用者可来自低优先级 `med`
  任务（优先级 2）与 BLE `buzz_cmds` 任务（优先级 4），写方在两次原子加号之间做约 1.98 KB PSRAM `memcpy` 窗口内可被抢占，
  一旦 `med`（优先级 2）在序号奇数处被 LVGL 读者（优先级 3）压住自旋，`med` 无法再写回偶数序号，`IDLE0` 与默认优先级同为 2 的
  串口 REPL 一并饿死，实机表现为画面卡死、触控无反应、看门狗报 `IDLE0 (CPU 0)` 但不重启（区别于主通道写者 `buzz_cmds`
  优先级 4 高于读者 UI 3、写者总能抢占完成写）。现已改为**单缓冲＋写方内核互斥锁（FreeRTOS 带优先级继承）＋读方非阻塞
  试取锁（`xSemaphoreTake(..., 0)`／宿主 `pthread_mutex_trylock`）**，读写全程互斥无撕裂，读方在锁占用时立即返回且不修改
  `*out`（保留调用方上一拍完整快照），彻底消除自旋死锁；下文历史完成记录中的「自有序号／seqlock」均为当次实施快照。
  验证与实机定位证据见 `TESTING.md` §2.42 与 `FIRMWARE.md`。）备选方案（med 经 `buzz_cmds`
  队列投递刷新项、由既有唯一写者合并）不采用。时间字段仍直接用快照里已有的 `time_set_valid` 与本地日历，
  med 不额外读 I²C。
- 线程边界：
  - 触摸／按键回调只投递动作消息（taken/skipped/snooze/amend），不碰 NVS、不等待长操作；
  - `med_service` 串行处理动作与 tick，必要时写 NVS；生成提醒变化并发布快照；
  - LVGL 侧只读快照，不直接查询 I²C、不直接写 med 状态；
  - `buzz_cmds` 控制 handler 在锁内读写，不持有音频或 TF 锁。
- 与录音的互斥关系：
  - med 任务不访问 TF 卡、不调用 `buzz_recorder_*` 控制接口（只读 `buzz_recorder_state()`）；
  - 提醒前的提示音判定 `buzz_recorder_state() == BUZZ_REC_STATE_IDLE` 且设置提示音开启，才允许 `beep_play`；
    暂停视为录音活动；
  - 录音期间不写 NVS（§4.2），因此不会因 med 写盘阻塞或重启录音流程。
- 资源门禁：2.16 构建在 BLE 初始化后记录内部 RAM／最大连续块基线；med 相关新增**内部静态占用目标 ≤ 6 KB**
  （入向缓冲 4096 B + 分片位图 + 服务静态状态；med 快照放 PSRAM，参考 `desk_model.c` 的 `DESK_MODEL_EXT_RAM`
  用法），任务栈高水位余量 ≥ 1 KB；记录到硬体验收记录并对比 2.06 无变化。入向缓冲若超预算，改为 PSRAM
  缓冲并单独测 BLE 稳定性（§3.5）。

### 4.4 桌面 UI 与优先级

- **导航扩展**：`desk_page_t` 增加 `DESK_PAGE_WIDGETS`（主导航页）与 `DESK_PAGE_MED`（小组件二级页，
  返回小组件页，底部"小组件"保持选中）；底部导航由四项变 **五项**（桌面／录音／小组件／同步／设置）。
  落地时须同步修改 `desk_shell.c` 的 `s_nav_items[4]`（定长数组）、`s_nav_defs`、高亮映射
  （现有 `ABOUT → SETTINGS`，新增 `MED → WIDGETS`）与 `desk_console.c` 的 `ui page`
  （现为 `home|list|sync|settings|about|rec`，新增 `widgets|med`）。
  宽度核算：导航内容宽 `480 − 2×16 − 2×4 = 440`，五项等分 ≈ **88 px** ≥ `DESK_TOUCH_MIN 48` ✓，
  触控高度保持 `DESK_NAV_H 64`。
- **小组件页（W1 生产）**：仅显示已交付的吃药打卡通栏卡；不显示 W2 电源与 W3 水平仪占位卡，
  也不显示"敬请期待"或 mock 数值。卡片状态必须区分三种空态：
  - 无计划 → "还没有用药计划 / 请在 Studio 中设置"；
  - 计划存在但今日无匹配时段（如周末不排药）→ "今日没有安排 / 下一次：周X HH:MM"（下一次按计划推算，
    推算不出就只显示"今日没有安排"）；原型以 mock 当前时刻按 `daysMask` 逐日推算下一次（`medNextOccurrence`）；
  - 今日全部已处理 → "今日已处理 n/m 时段"（**错过不计入"已记录"**，另行显示"含 k 个错过"）。
- **吃药打卡页**：
  - 状态横条（可同时出现）：时间未确认、时间可疑、未落盘 N 条、N 条待同步、计划刚更新；
  - 当前/下一时段卡：时段名、时间、药品分组、聚合状态；操作区按 §2.3 规则给出
    "全部已服用／已服用"、"跳过"、"稍后 10 分钟"（稍后不可用时禁用并说明原因）；
  - 逐项列表：每项显示名称、剂量、状态、修改时间；终态项提供"回改"，未处理项提供"已服用／跳过"，
    未到时项禁用并说明"未到时间"；
  - 今日列表：各时段聚合状态 + "计划已停用／已移除"补充行；支持进入逐项列表；
  - 无计划空态；医疗声明页脚；
  - 触控目标 ≥ 48×48，样式沿用 DESIGN_SYSTEM §3A 与 `desk_metrics.h` 令牌。
- **到点提醒层**：
  - 位于 `layer_top`，**z 序低于系统浮层与 OTA 浮层**。阻塞判定按**现有模型状态**实现：
    `desk_overlay` 当前是否可见（停止确认／录音异常／手动格式化确认／关机警告）+
    `device_snapshot_t.storage_state` 处于 `FORMAT_CONFIRM`／`FORMATTING`／`FORMAT_FAILED`／`UNAVAILABLE`
    + OTA 浮层可见 + 低电告警；被阻塞时只记待处理，不叠层、不抢焦点；阻塞解除后若仍在宽限内再显示，
    不补播多次提示音。（注：v0.1 写的 `STOP/REC_ERROR/MANUAL/CARD/FORMATTING/FAILED/POWER` 枚举在固件里
    并不存在，实现时按上述状态判定。）
  - 显示时调用 `screen_pwr_set_on(true)` 唤醒并刷新活动计时（该函数内部已 `lv_display_trigger_activity`）；
    自动熄屏沿用现有设置，下次重提再次唤醒。
  - 内容：时段名／药品分组／聚合状态／"第 n/4 次提醒"／录音中静音标识
    （仅录音或暂停态显示"录音中 · 仅显示提醒，不播放提示音"）／未落盘标识／三枚操作／医疗声明；多项时可展开逐项列表。
  - 提示音：新增 `BEEP_EVT_MEDICATION`（2026-12-16 确认为**两声轻提示**，实机试听后可调频／时长），
    遵守 `beep_set_enabled`；
    录音或暂停期间绝不调用；同一 tick 多个待处理时段只响一次，不连播。
  - 录音停止／异常停止转为 idle 后，若存在未处理提醒，仅弹一次"有待处理的用药提醒"（不播提示音、
    不自动打卡、不重放历史提醒）；用户点击可打开 med 页或提醒层。
- **优先级表（高→低）**：关机警告／OTA 浮层／格式化执行与确认／停止确认／录音异常／低电与系统告警／
  用药提醒层／录音会话与普通页面／熄屏黑层可被上层穿透点亮。
- **状态栏与页面刷新**：med 页面沿用桌面页头（标题/返回、右侧 meta 保留电量与 BLE），并显示今日日期与星期；
  日期切换时刷新今日列表并清除前一天已结束提醒。

### 4.5 调试与仿真接口

- REPL 增加只读 `med status`（`storeEpoch`、计划版本、时间有效/可疑、缓冲条数、`maxSeq/ackedSeq/oldestSeq`、
  `dropped`、`unsavedCount`、各 occurrence 的 `promptCount`，默认不打印药品名）与测试用 `med` 动作入口，
  用于 L4 验收；不把它当作 Studio 之外的正式配置路径。
- `firmware/sim` 的假后端镜像 `med_service` 状态，支持场景与操作流断言（见 §6）；仿真结果不代表实机通过。
- 驱动无 RTC 的宿主环境通过注入时间回调测试 tick（含时间护栏的跳变注入）；真实设备只用现有 1Hz RTC 快照。

## 5. Studio 设计

### 5.1 信息架构与导航

- `AppModel.Page` 增加 `.medication`（现有 `device`／`library`／`console`，`CaseIterable`），侧栏在"录音库"与
  开发者"控制台"之间增加"用药提醒"（名称 2026-12-16 确认，§9.4），使用独立图标与 AX 标识
  `sidebar.navItem.medication`
  （沿用 `sidebar.navItem.{devices,library,console}` 命名）；控制台仍受开发者模式门控，用药提醒**不受**门控。
- 页面结构（单一布局，所有状态共用）：顶部页头与当前设备状态／同步状态 → 计划管理卡（时段列表：时间、名称、
  重复星期、启停、药品条目增删改）→ 记录卡（日期/范围导航 + 按日分组的历史，见 §5.4）→ 隐私与医疗声明。
- 仅 2.16 可用：`INFO.med.supported` 缺失或为 false（2.06／旧固件）时页面显示"当前设备不支持用药提醒
  （需 2.16 桌面设备与新固件）"，禁用同步但仍允许编辑本机计划、查看本机历史；未连接设备时允许编辑并显式显示
  "待连接设备同步（在设备「同步」页开启蓝牙后自动对账）"。
- 计划保存前完整校验（上限、重名 ID、空名称、时间、daysMask、UTF-8 字节长度、序列化 ≤ 3600 字节），
  校验失败内联显示，不写 store。
- 编辑器**实时**显示 UTF-8 字节计数（TextEncoder：时段名 24 / 药品名 32 / 剂量 16），超限即内联标红；
  提供时段上移／下移调序（显示顺序即提醒与列表顺序），调序立即反映到顺序条。

### 5.2 本地存储、设备绑定与计划版本历史

- 新 `MedicationStore`（actor）位于 `Application Support/Beecord/Medication/state.json`
  （与 `LibraryRootResolver` 同模式，支持测试注入路径），采用临时文件 + 原子替换写入。
- **Schema 以设备 ID（`INFO.deviceID`）为键**，每台设备一份：当前计划（含版本、摘要、更新时间）、
  **计划版本历史 `planHistory[]`**、事件记录（同 §2.2、保留完整历史，带本机 `pendingPush` 标记）、
  同步元数据（`sinceSeq`、`lastAckedSeq`、`lastStoreEpoch`、`lastSyncedAt`、`lastDropped`、`boundAt`）。
- **设备绑定规则（v0.2 新增）**：
  - 未连接时编辑的是"待绑定草稿"（`draft`），首次成功连接 2.16 并完成能力判定后绑定到该 `deviceID`
    （写入 `boundAt`），草稿成为该设备的计划；
  - 连接第二台 2.16 时创建该设备自己的空计划，**不覆盖**第一台的数据；页面显示当前设备名与
    "本机共有 N 台设备的用药数据"；
  - 连接 2.06／旧固件时不创建用药条目，只显示不支持；
  - 清除本机数据时按设备分别清除（当前设备 / 全部设备）。
- **计划版本历史规则（v0.2 新增）**：
  - 仅当 `planDigest` 变化时新增快照（每次保存内容不变则不新增版本）；
  - 每个快照含完整时段/条目、`planVersion`、`savedAtEpochMs`、`savedUtcOffsetMin`、`planDigest`；
  - 保留上限 500 个版本；超出时淘汰最早版本并记录 `planHistoryTruncatedFromDate`，该日期之前的历史
    只按事件展示（不伪造"未记录"行），并在页面提示"更早的计划版本已清理"；
  - `clear` 清除本机数据时一并删除。
- Store 不写 `meta.json`、不进入录音库目录、不参与转写／AI 数据流。

### 5.3 同步服务接入

- 在 `BuzzLinkCore`/`BuzzLink` 增加帧类型与 `BuzzLinkClient` 方法：`medState()`、`setMedPlan(_:)`、
  `getMedPlan()`、`listMedEvents(sinceSeq:limit:)`、`ackMedEvents(throughSeq:)`、`putMedEvents(_:)`；
  统一解析 in-payload 错误码；`MED_PLAN_SET` 使用 10 s 超时（`firmwareCommand(timeout:)` 已支持按命令超时）。
- 出向分片在 `BuzzLinkClient` 统一处理（复用 `BuzzLinkFragmenter`），并确保 session 匹配与超时语义不变。
- **控制通道串行（v0.2 新增）**：用药对账必须与 `SyncEngine` 的 `INFO_GET`／`LIST`／`FILE_DELETE` 共用同一
  控制通道串行队列（同一时刻一个未完成命令），不得与另一条分片消息交错；下载（文件通道）可并行；
  固件 OTA 活跃或切换存储时跳过并稍后重试；不因自动同步关闭而跳过药物对账。
  合并/持久化逻辑放 BuzzLinkSync/SwiftPM 层，便于 `swift test`。
- **能力门禁（v0.2 新增）**：以 `INFO.med.supported` 为准，未确认支持前不发送任何 `MED_*`。
- `BuzzLinkSim` 的 `SimEngine` 增加 MED_* 命令与状态：计划版本冲突、`MED_PLAN_GET`、时间无效/可疑、
  事件合并/分页/ACK 纪律、`storeEpoch` 重置、`oldestSeq` 缺口、dropped 溢出、未落盘、断连/超时/
  旧固件静默超时等故障注入开关；`BuzzLinkSim` app 可显示/编辑简易测试数据。

### 5.4 历史查看与补登／回改

- **层级结构（v0.2 重排，解决"层次不清"）**：**日期 → 时段组 → 药品行**三层。
  - 日期头：`MM-DD · 周X`（今天/昨天标注）+ 当日汇总（已服用 a · 已跳过 b · 错过 c · 未记录 d）；可点击 → 单日视图。
  - 时段组头：`HH:MM` + 时段名 + 聚合徽标（按 §2.3 聚合表，含"含错过（n/m）""部分记录（n/m）"）+ 计划版本提示。
  - 药品行：`名称 · 剂量` | 状态徽标（已服用／已跳过／错过（自动）／未记录／未到时）| `修改于 … · 来源 设备/Studio`
    | 动作（回改／补登；未到时与未来日期禁用）。
  - 每个 item 一行，与"每项独立记录"的数据模型一致；不再把多项压成一行。
- **入口与默认**：记录卡位于计划管理下方；默认选中设备本地"今天"。顶部工具条：
  - **视图分段控件（原生分段样式，DS §2：h32 灰底 r6、选项 104×28、active 为 controlBackground 白底）**：
    `单日` / `近 7 天` / `近 30 天`。**这就是返回单日／重选范围的入口**——范围模式下点 `单日` 回到单日视图，
    点任意日期头也回到该日单日视图，`今天` 回到今天单日视图。
  - 单日模式才启用：原生 DatePicker（`max` = 设备当前本地日期，未连接时为本机今天）、前一天／后一天
    （到今天为止，"后一天"在今天处禁用）、`今天`。
  - 范围模式：按日倒序分组，**遍历区间内每一天**（没有计划也没有事件的日期显示"当日没有计划"，
    有计划无事件的日期显示各行"未记录"），不只显示有数据的日期。
  - 无设备连接时按本机本地日期展示并标明"未连接设备"。
- **单日视图语义**：
  - 有事件：`已服用`／`已跳过`／`错过`（`auto=true` 标注"自动记为错过"），显示 `updatedAt` 本地时间与
    `origin`（设备／Studio）；
  - 计划应有但没有事件：显示 `未记录`，**不自动标记为错过**；可点击"补登"；
  - 未到时间：显示 `未到时`，补登按钮禁用；
  - 当日无计划且无事件：空态"当日没有计划"，不编造占位。
- **历史计划还原（v0.2 明确版本选择规则）**：
  - 有事件的行：使用**事件 `updatedAtEpochMs`（按事件 `updatedUtcOffsetMin` 换算到本地）时刻生效的计划版本**
    解析时段名、时间与剂量；
  - 无事件的行（未记录）：使用**该本地日最后一次保存的版本**（当天 23:59 之前最后版本；当天没有保存过则用
    该日期之前最近的版本），并在行上标注"计划于 MM-DD HH:MM 修改"（当所选版本不是当前版本时）；
  - 事件存在但对应 `slotId`/`itemId` 在任何版本都找不到 → 显示事件本身 + 短 ID，不伪造名称；
  - 快照缺失或被清理（`planHistoryTruncatedFromDate` 之前）→ 只按事件展示，并对无事件的时段不生成"未记录"行；
  - 后续修改计划不重写过去日期的历史解释。
- **过去日期补登／回改**：允许对 `localDate <= 设备当前 localDate` 的任意过去日期补登或回改（未知设备日期时
  以本机今天为上限）；**未来日期不可选**（DatePicker 上限 + "后一天"禁用 + 行内无动作按钮）。弹窗展示
  原状态 → 新状态（**可选择"已服用"或"已跳过"**）与"修改时间将更新"，确认后写入本地事件并递增 `revision`。
  本机编辑置 `pendingPush=true`：仅在连接且该事件 `localDate == 设备当前 localDate` 时经 `MED_EVENT_PUT` 下发；
  若连接时该日期已经被设备越过（更早），清除 `pendingPush` 并在记录上显示"仅保存在本机历史"，
  不占用设备事件缓冲。未连接时的编辑保留 `pendingPush`，待连接后按此规则处理。
- **数据来源**：历史以 Studio `MedicationStore` 为准；设备拉取事件合并进来，设备保留天数（3 个历史日分片，
  §9.4）与容量限制只影响设备侧缓冲，不影响 Studio 永久历史。更换／清除本机数据后重新连接会从设备重新导入设备仍保留的事件
  （并按 `storeEpoch` 判断是否需要全量重拉）。
- **测试要点**：三层层级渲染与聚合徽标、视图分段切换（单日↔7 天↔30 天互切）、范围模式遍历空日、
  点击日期头回单日、前后日期与 DatePicker 上限、未来日期无动作、`未记录` 与 `错过` 区分、
  计划修改后回看历史（`planHistory` 快照与版本选择规则）、过去日期补登仅本机提示、空日期与未连接状态。

### 5.5 界面状态、AX 与隐私

- 状态至少覆盖：未连接（含"在设备同步页开启蓝牙"指引）、已连接待同步、同步中、同步完成、
  冲突（设备版本较新/同版本摘要不同，含"采用设备计划"与"以本机覆盖"两个动作）、不支持设备、
  时间未确认、时间可疑、写入失败、设备 dropped 警告、**设备记录已重置（`storeEpoch` 变化）**、
  计划校验失败、绑定/换设备、空计划、今日无安排；所有状态有可读文本与稳定 AX 标识。
- 计划编辑器与历史补登/回改遵循 DESIGN_SYSTEM Mac 组件与现有 AX 规范；回改弹窗明确"将覆盖设备与 Studio
  中该条记录"并显示原状态、新状态与修改时间；过去日期回改弹窗明确"仅更新本机历史，不下发设备"。
- **隐私（v0.2 修正）**：不调用任何网络 API 传输用药数据；不进入云转写、AI 纪要、导出 Markdown；
  日志只记计数/错误码，不记录药品名称与打卡内容；**开发者模式协议控制台的 MED_* 帧默认脱敏**
  （列表与展开只显示 type、方向、长度与计数摘要，payload 以 `<med payload redacted, N bytes>` 呈现），
  **导出默认排除 MED_* 帧**（现有控制台 `export()` 会把完整 payload hex 写入磁盘，必须处理）；
  仅在开发者显式勾选"显示用药帧原文"时在内存中显示原文，且该选项不写入导出文件。
- 医疗声明在计划页、历史页及设备端页面同时存在，文案固定并在原型评审确认。
- **文案分层（DESIGN_SYSTEM §2.6）**：用户界面不出现字节/序列化/seq/ACK/storeEpoch/dropped/落盘/聚合表等内部术语；
  长度计数仅 `n / 上限`、超限提示"过长，请缩短"；同步态用"待同步/已同步/保存失败/记录被重置"；录音期暂存用"待保存"；
  时间异常/跨天等用户语言。开发/评审注记（门控、脱敏、字节 enforcement、协议纪律）只放原型评审备注区。
- **同行控件同高（DESIGN_SYSTEM §2.7）**：历史日期导航条的前一天/后一天/今天/日期输入/分段控件统一 h32；
  其余工具行仍 h24。

## 6. 原型与文档补齐清单（实现前置门禁）

### 6.1 2.16 设备原型 `prototype/desktop-2.16.html`

已按已确认规则补入 W1 场景（2026-12-16 通过评审；原有 `widgets`／`power`／`level` 等旧草案保留存档）。
v0.2 场景清单：

| 场景参数 | 覆盖内容 |
|---|---|
| `widgets-med` | 仅吃药打卡通栏卡；下一项／稍后／时间未确认／空计划／今日无安排文案；无电源与水平仪占位 |
| `med-today` | 当前时段三选操作、今日列表聚合状态、日期与星期、医疗声明、返回小组件 |
| `med-multi-item` | 多项逐项处理、部分记录（n/m）、一键全部已服用与跳过、逐项回改入口 |
| `med-snoozed` | 稍后 10 分钟状态与再次提醒时间、提示次数显示 |
| `med-snooze-limit` | 稍后不可用（已达 4 次上限／即将错过）时的禁用与原因说明 |
| `med-reprompt` | 第 3 次重提与"第 n/4 次提醒"标识 |
| `med-missed` | 超过 60 分钟记为错过（含"自动记为错过"标识）、修改时间、补登入口 |
| `med-backfill` | 单项补登确认页（补登为已服用／记录为跳过），不覆盖同组其他项 |
| `med-amend` | 单项回改与修改时间；重复点击同一状态不新增待同步计数 |
| `med-reminder-idle` | 空闲态到点提醒（提示音允许、唤醒亮屏） |
| `med-reminder-recording` | 录音中静默提醒（亮屏卡片、无提示音标识） |
| `med-reminder-paused` | 录音暂停中静默提醒 |
| `med-reminder-blocked` | 停止确认等系统浮层在前，提醒等待不遮挡；关闭后恢复 |
| `med-reminder-blocked-power` | 低电／格式化／关机警告在前时的阻塞 |
| `med-reminder-screen-off` | 熄屏态到点唤醒 |
| `med-multi-due` | 多个时段同时到点：最早优先、一次只显示一个、只响一次 |
| `med-midnight` | 跨午夜宽限（归属开始日期、计数不重置） |
| `med-unset` | 时间未确认暂停提醒、禁用操作、已存数据保留、列表只读可看 |
| `med-time-suspect` | 时间可疑（寄存器跳变）暂停提醒与重新对时指引 |
| `med-empty` | 无计划空态与 Studio 引导 |
| `med-no-schedule` | 计划存在但今日无匹配时段（星期掩码／停用） |
| `med-disabled-slot` | 今日有事件但时段已停用／已移除的补充行（可回改不可新打卡） |
| `med-plan-updated` | 计划更新后今日列表重新推导、已记录状态保留 |
| `med-disconnected` | 待同步记录提示与断连后本地记录保留 |
| `med-unsaved` | 录音期间打卡未落盘标识与停止后补写 |
| `med-synced` | 同步完成后待同步计数清零 |
| `med-time-changed` | 本地时间变化后今日计划重新核对、已记录状态不被改写 |

已用无头 Chrome 逐场景渲染并读图检查；同步更新 `ux-desktop-2.16.md` §4.6/§8 与
`WIDGETS_AMOLED_2_16.md` 的草案说明。以上场景已于 2026-12-16 通过评审，并已随固件 0.5.0 上线（生产固定显示第五项“小组件”导航与用药卡）。

### 6.2 Studio 原型

独立评审原型：[`prototype/medication.html`](prototype/medication.html)。

- **外观（v0.2 修正）**：默认**浅色**（对齐 app 实际观感：app 运行时跟随系统外观、无内建切换开关，
  `DesignTokens` 已有 light/dark 成对令牌）；头部提供"外观"下拉（浅色／深色，URL 参数 `?theme=dark`），
  两套主题都走 CSS 变量、遵循 DESIGN_SYSTEM §1.1 语义色（琥珀在浅底上的文字用 `#D9820B`、
  琥珀填充上的文字用墨黑 `#101014`、正文对比度 ≥ 4.5:1），`color-scheme` 同步以便原生日期控件跟随。
  设备端原型保持纯黑（AMOLED `surface.bg #000000`），不改。
- 覆盖场景（v0.2）：
  `empty`（未连接可编辑空态 + 开启蓝牙指引）、`plan`（计划已同步与今日概要）、`edit`（时段/星期/启停/药品编辑 + 时段调序 + 实时字节计数）、
  `validation`（计划校验失败内联提示）、`history`（历史 · 过去日期，三层层级 + 日期导航）、
  `history-range`（历史 · 最近 7 天分组，含空日）、`history-empty`（历史 · 当日无计划）、
  `history-plan-changed`（同一天计划被改过，按 `planHistory` 还原）、`backfill`（补登确认，可选目标状态）、
  `amend`（回改确认，可选目标状态）、`pending`（本机待同步）、`syncing`（同步中）、`failed`（写入失败 4500）、
  `conflict`（计划版本冲突：读取设备计划 → 采用设备计划／以本机覆盖）、`unsupported`（2.06／旧固件）、
  `unset`（设备时间未确认）、`suspect`（设备时间可疑）、`reset`（设备记录已重置 `storeEpoch` 变化）、
  `dropped`（设备记录溢出警告）、`binding`（首次绑定／换设备）、`clear`（清除本机用药数据确认）。
- 页面包含医疗声明、隐私说明（含控制台脱敏）、计划上限与冲突/失败可见状态；历史区提供
  单日／近 7 天／近 30 天分段控件、日期输入、前后一天、今天快捷；已用无头 Chrome 渲染读图检查。
- 实现时在 `ux-design.md` 增加 Studio 用药管理章节，经评审后再实现 SwiftUI。

### 6.3 设计系统合规（v0.2 修订，对照 DESIGN_SYSTEM §1/§2/§3A/§4）

- **设备端（§3A/§3）**：所有可点区域 ≥48×48（逐项 mini 按钮、回改/查看 link 按钮、返回、今日列表行、
  卡片三选统一 48，删除把三选降为 44 的覆盖）；同排按钮等高等宽（mini 改 grid 两等分）；
  说明性文字用 caption 11（不再用 tiny 10 承载正文/副标题），按钮文字 12，卡内标题 13/600、页级 15/600；
  补 `:active` 按压反馈（缩放 .96）；badge 保留 tiny 10（状态小件标签，允许）。
- **Studio（§2/§1/§4，2026-12-17 统一后）**：页头与设备／控制台一致（标题 `detailTitle` 17/600 置于 h52 标题栏、
  副标题 `control` 12 在 52pt 贯通横线下方、页头固定在滚动区之外、内容 padding `s5` / `s4`）；
  按钮与徽标改用 DS 组件（按钮 12px regular、徽标 10px）；分组标题 `sectionTitle` 14/600；卡片 `DSPanel` r12；
  空态用 `EmptyStateView` + `Layout.emptyCardMinHeight`；弹窗遮罩用 `ColorToken.scrim`、`DSPanel` r12；
  **页面级危险动作改红字次按钮**（红填充仅留在确认弹窗内）；确认框 w420、标题 14/600、
  **取消默认聚焦 + accent 3px 聚焦环**；信息性辅助文字（字节计数/项数/汇总）用 secondary 而非 tertiary（R10②）；
  关键控件预置 `data-ax`（`medication.*` / `sidebar.navItem.medication`）。
- **文案分层（§2.6）**：两原型用户可见文案已去除字节/序列化/协议/内部结构术语（计数仅 `n / 上限`、
  "过长请缩短"、"待保存/暂存"、"时间异常"、"跨天/属于"、"按天查看每种药的记录"）；门控/脱敏/字节 enforcement/
  协议纪律移入 Studio 原型"评审备注（不会出现在产品界面）"区。
- **同行同高（§2.7）**：历史日期导航条按钮/日期输入/分段控件统一 h32（`.hist-nav .btn{height:32px}`），
  消除 24px 按钮与 32px 日期输入混排。
- 以上为评审原型的合规基线；落地 SwiftUI/LVGL 时以 DESIGN_SYSTEM 令牌与 `desk_metrics.h` 为准，逐页截图对照。

## 7. 测试与验收矩阵

### 7.1 分层测试

| 层 | 新增覆盖 |
|---|---|
| 固件 L1 宿主 (`make -C firmware/test_host test`) | `med_model`：计划校验、occurrence 推导、聚合状态表、合并全序、提示节奏/稍后/上限/错过、向前/向后跳时、跨日界、未对时、时间可疑、按日淘汰与 dropped；`med_store` 分片编解码/CRC/损坏回退/`storeEpoch` 递增；`med_proto` 全部命令（含 `MED_PLAN_GET`）、畸形 JSON、上限、摘要向量；`buzz_server` 大消息分片重组与新 type 映射（含板型宏隔离）；`beep` 新事件；`device_model` 不回归 |
| SwiftPM L1/L2 (`swift test`) | BuzzLinkCore/Client 新类型、出向分片、按命令超时、错误码；MedicationStore 原子持久化/schema/绑定/`planHistory` 去重与上限；MedicationSync 流程（首次、修改计划、拉/推/ACK 纪律、分页、冲突 + 采用设备计划、`storeEpoch` 重置、`oldestSeq` 缺口、dropped 警告、重启恢复、旧固件不支持、能力门禁）；SimEngine 全命令与写入幂等；协议共享向量两端回放 |
| Xcode L3/AX (`xcodebuild test`) | Studio 用药页导航、计划 CRUD 校验（含字节长度与序列化上限）、同步状态、三层历史层级与聚合徽标、视图分段切换（单日↔7↔30）、范围模式遍历空日、点击日期头回单日、日期选择与未来日期禁用、`未记录` 与 `错过` 区分、历史计划快照还原、过去日期补登回改（仅本机提示）、不支持设备、绑定/换设备、空态、医疗/隐私文案、控制台 MED 脱敏与导出排除、Accessibility Audit；AX 标识稳定 |
| 固件仿真 (`firmware/sim`) | 新增场景截图读图；操作流断言：到点三选、多项逐项、稍后与上限、错过、单项补登/回改、录音中静音、停止确认优先、时间无效/可疑、空计划、今日无安排、五导航、跨日/跳时模型、未落盘补写；`make flows` 更新 |
| 2.16 实机 L4 | NVS 容量与最坏 sync_marks 测试（含碎片与重写余量）；重启/断电恢复；录音中打卡 → 断电 → 未落盘可见且不谎报；到点亮屏、提示音与静音；录音/暂停中打卡不破坏录音连续性；高优先级浮层不被覆盖；TIME_SET 跳时、时间护栏与跨时区/DST 行为；Studio↔2.16 BLE 全链路（含 `MED_PLAN_GET`、ACK 纪律、`storeEpoch` 重置）；长录与资源/栈水位；2.06 双板回归（含构建产物 diff） |

### 7.2 必测异常与验收场景

- 重复下发同一 `planVersion`（幂等）与旧版本（拒绝 4601）；中断后重发计划；计划写失败保留旧计划；
  `MED_PLAN_GET` 在无计划/损坏时返回空计划。
- 重复拉取事件、重复 PUT、同键不同 `eventId`/`updatedAt` 冲突、ACK 丢失、拉取分页中新增事件、断连重连；
  **PUT 后未拉空就 ACK 的场景必须被测试覆盖并证明不会丢记录**；设备按日淘汰后 `oldestSeq`/`dropped` 可见且
  Studio 有警告；`storeEpoch` 变化后 Studio 全量重拉并提示。
- 断连期间设备打卡与 Studio 回改同一 occurrence：合并收敛到唯一胜者，无重复记录、修改时间正确；
  设备事件丢失后自动 missed（边界时间戳）不会覆盖更早的真实打卡。
- 历史查看：三层层级与聚合徽标；单日/7 天/30 天互切与返回单日；范围模式遍历空日；过去计划修改后历史仍按
  旧版本还原；无事件日期显示"未记录"而非"错过"；过去日期补登/回改仅保存在 Studio 并显示提示，不下发设备；
  未来日期不可选。
- 时间无效 → 对时恢复；时间可疑（跳变）→ 暂停 → 重新对时恢复；跨越提醒窗口；夏令时向前跳过、向后重复；
  跨时区后计划按新本地时间触发；23:xx 提醒跨午夜宽限。
- 录音中与暂停中：提醒无提示音、亮屏可见、打卡不写 NVS（未落盘可见）、录音停止后补写且只提示一次；
  停止确认/格式化/低电/关机浮层可见时提醒不打断。
- 隐私验收：抓取 Studio 网络请求与日志，确认无药品名/事件外传；云转写与 AI 纪要输入不包含药物数据；
  控制台与导出不含 MED 原文；医疗声明存在于所有指定页面。

### 7.3 门禁与记录

- 按 `TESTING.md` §2 变更范围执行：纯文档变更只做链接/差异检查；改协议/向量先过两端向量测试；
  固件变更跑 `make -C firmware/test_host test` + 2.16 目标构建；Swift/Studio 变更跑 `swift test` 与完整 Xcode；
  实机项按 `TESTING.md` §7 记录证据，未做项不写成通过。
- 2.16 共享 I²C/PMIC/RTC 长期稳定性问题尚未关闭；用药提醒依赖 RTC 可信时间，
  L4 必须单独记录未对时/时间可疑/时间跳变处理，不能把 OTA 既有通过当作本专项稳定性通过。

## 8. 实施顺序与任务拆解

| 阶段 | 内容 | 退出条件 |
|---|---|---|
| P0 评审与原型 | 本设计评审；补齐设备与 Studio 原型、UX/隐私文案；更新 `BUZZLINK.md` 前先冻结命令字与数据模型 | UX、Studio、协议、隐私评审通过；原型已通过评审（2026-12-16）；§9.2 默认值已确认（2026-12-16） |
| P1 协议与共享模型 | 更新 `BUZZLINK.md` v0.6 草案与向量（含 `MED_PLAN_GET`、`storeEpoch`、`oldestSeq`、能力字段）；`buzz_json` 最小嵌套解析；`med_model`/`med_store`/`med_proto` + 宿主测试；`BEECORD_HAS_MED` 板型宏与 med 专用入向缓冲；BuzzLinkCore types/Client outbound 分片 + SimEngine med + Swift 测试（无 UI）；**NVS 容量门禁实测** | 两端向量回放通过；`swift test`、`test_host` 全绿；2.06 构建产物与行为 diff 仅限预期；容量门禁有实测结论，**门禁前置：不通过不进 P2**（2026-12-16 确认），不通过时按 §4.2 回退顺序先定方案 |
| P2 固件后端 | `med_store_esp`（按日分片 + meta）、`med_service` 任务、1Hz tick、提醒/稍后/上限/错过、TIME_SET 钩子与时间护栏、录音期延迟落盘、BLE handler（含 `MED_PLAN_GET`）、REPL `med status`；仿真后端 | 前置 P1 容量门禁通过；宿主全量 + 2.16 目标构建；NVS 容量/重启/断电预验收；后端无 UI 状态机测试通过 |
| P3 2.16 UI | 五导航与小组件页、吃药打卡页（三层聚合与逐项操作）、提醒层、优先级仲裁、录音静音/停止单次提示、未落盘与时间可疑状态、新场景截图与操作流 | 仿真截图读图 + 实机页面/提醒/录音互斥验收；资源审计记录 |
| P4 Studio | `MedicationStore`（绑定 + `planHistory`）、同步服务接入（串行、能力门禁、ACK 纪律）、用药管理页、三层历史与范围视图、补登/回改、控制台脱敏、AX 标识、单元/UI 测试与截图自检 | SwiftPM + Xcode 全绿；截图自检与 UI 原型一致（含浅色与深色）；隐私检查通过 |
| P5 端到端验收 | Sim 故障矩阵、Studio↔2.16 实机全链路、双板回归、文档/发布说明更新 | 本文件 §7 验收项全部有记录；未完成项明确列为待办 |

参考 PR 拆分（每步可独立评审、不把半成品伪装成已交付）：P1 协议/模型与客户端 → P2 固件后端与测试 →
P3 设备 UI/仿真 → P4 Studio（store/同步/页面与测试）→ P5 端到端验收与文档。每个 PR 保持 2.06 构建与测试通过。

**细化任务、关键实现决策（代码级）、PR 门禁与实现前需拍板项见 §11（2026-12-16 补充）。**

## 9. 拍板记录

### 9.1 已确认（2026-12-16 用户确认）

以下为原型开工前确认的产品交互与边界规则；原型已于 2026-12-16 通过评审，但仍不改变"本期不实现、生产入口隐藏"的状态：

1. **导航与入口**：2.16 增加第五项"小组件"导航；小组件页首版只显示吃药打卡通栏卡，
   不显示电源／水平仪占位卡；五项导航按"桌面／录音／小组件／同步／设置"排列。
2. **提醒节奏**：到点首次 + T+10／T+20／T+30 最多 3 次重提，T+60 记为错过；稍后 10 分钟
   不顺延错过边界；多个时段同时到点按最早到点依次处理，同一拍只响一次提示音。
3. **多项时段**：每项药品独立记录，允许"部分记录（n/m）"；卡片"全部已服用"只处理剩余未记录项，
   "跳过"作用于全部未处理项，也可进入列表逐项处理。
4. **设备端回改**：今日列表直接支持补登与回改（点击已服用／跳过／错过的时段修改），
   保留并展示修改时间；未到时时段不能提前打卡。
5. **重复规则与容量**：重复规则采用每天／指定星期掩码，不含按天间隔或疗程起止日；
   上限为 6 个时段 × 每时段 4 项，时段名 ≤24 字节、药品名 ≤32 字节、剂量 ≤16 字节。
6. **Studio 入口与离线编辑**：侧栏新增"用药提醒"，位于"录音库"之后；未连接时允许先编辑本机计划，
   首次连接 2.16 时绑定设备并同步；连接 2.06 或旧固件时显示不支持并禁用同步。
7. **提示音**：新增专用用药提示音 `BEEP_EVT_MEDICATION`（音序 2026-12-16 确认为两声轻提示），遵守现有"提示音"总开关；
   录音／暂停中完全静音；录音停止后只弹一次静默 toast"有待处理的用药提醒"，不播声音、不自动打卡。
8. **隐私与清除**：Studio 提供"清除本机用药数据"入口（仅清除本机，带确认）；设备与 Studio 页面固定显示
   "仅用于记录与提醒，不替代医嘱或专业医疗判断"；药物数据只存本地，不进入云端转写／AI 纪要；
   开发者模式协议控制台可查看内存中的用药帧（不落盘）可接受。
9. **稍后与错过**：确认稍后 10 分钟不顺延 T+60 错过边界的默认规则。
10. **设备事件保留与容量门禁（2026-12-16 确认，§9.4）**：事件按本地日期分片保留 **3 个历史日分片**
    （今日分片永不淘汰），淘汰／`dropped` 可见警告不变；NVS 容量门禁**前置到 P1，不通过不进 P2**，
    不通过时按 §4.2 回退顺序处理并在实现前再次确认。

### 9.2 本轮修订新增的默认值（2026-12-16 用户已确认）

以下 19 项为 v0.2 为修正 v0.1 缺陷或补齐规则而引入的默认值；**已于 2026-12-16 经用户选择整体采纳**
（协议/存储 7 项、设备行为 4 项、Studio/历史 7 项 + 文案分层与日期条 h32 例外），可作为实现依据：

1. **ACK 纪律**：确认水位只覆盖已实际拉取并持久化的记录；PUT/计划下发后必须拉空再 ACK；设备 `ackedSeq`
   只在显式 ACK 时前进（§3.3）。
2. **`MED_PLAN_GET`（0x6A/0x6B）**：仅用于冲突处理与诊断，冲突提供"采用设备计划／以本机覆盖"两个动作（§3.2/§3.4）。
3. **自动 missed 时间戳**：固定写错过边界时刻并带 `auto=true`，避免设备记录丢失后覆盖真实打卡（§2.2）。
4. **能力宣告**：`INFO.med.supported`；不支持时不发送任何 `MED_*`（§3.1）。
5. **入向缓冲与 2.06 隔离**：med 专用重组缓冲（或板型宏 + 去掉栈上拷贝），`BEECORD_HAS_MED` 宏隔离共享协议文件（§3.5）。
6. **存储结构**：事件按本地日期分片 + 独立 `meta`（`storeEpoch/nextSeq/ackedSeq/dropped/oldestSeq`）；
   当前日分片永不淘汰；容量门禁前置于 P1（§4.2）。
7. **录音期延迟落盘**：录音/暂停期间只写内存并显示"未落盘"，停止后补写；掉电可能丢失未落盘记录（§4.2）。
8. **时间可疑护栏**：启动回退与运行中 `ΔRTC`/`Δuptime` 偏差 > 10 分钟即暂停提醒，需重新对时（§2.4）。
9. **提示次数与稍后上限**：每 occurrence 最多 4 次提示；稍后不增次数，超过 `due+60` 或达上限时禁用（§2.3）。
10. **多项粒度**：稍后作用于整个 occurrence；补登/回改按 item，不提供整时段覆盖（§2.3）。
11. **聚合状态表**：含 missed 的混合终态显示"含错过（n/m）"，不显示为"已记录"（§2.3）。
12. **历史层级与范围返回**：日期 → 时段组 → 药品行三层；单日／近 7 天／近 30 天分段控件作为返回入口；
    范围模式遍历区间内每一天（§5.4）。
13. **历史版本选择**：有事件按事件时刻生效版本，无事件按当日最后保存版本；`planHistory` 仅在摘要变化时新增、
    上限 500 版（§5.2/§5.4）。
14. **设备绑定**：按 `deviceID` 分键、草稿首次绑定、第二台设备独立计划、2.06 不建条目（§5.2）。
15. **控制台脱敏**：MED_* 帧默认脱敏、导出默认排除（§5.5）。
16. **事件页大小**：`limit` 上限 12，设备按响应缓冲动态截断（§3.3）。
17. **原型外观**：Studio 原型默认浅色 + 深色预览开关（§6.2）。
18. **文案分层**：用户界面去除内部术语、改用用户语言（DESIGN_SYSTEM §2.6，2026-12-16 已确认）。
19. **日期导航条 h32 例外**：含原生日期输入/分段的导航条统一 h32，其余工具行 h24（DESIGN_SYSTEM §2.7，2026-12-16 已确认）。

### 9.3 竞品候选：首版不纳入（2026-12-16 用户确认）

经用户选择，以下竞品候选**首版都不做**，保持范围不膨胀；留待后续专项评审再排期（若纳入须先更新本文档与原型）：

- 历史按药品筛选；
- 周/月依从率摘要（Taken/Skipped/Not logged/Upcoming 计数与趋势）；
- 回改加"撤销／回到未记录"；
- 多档延后（10/30 可选）与可配置错过边界（30/60）。

对标来源（仅调研、未纳入）：Apple Health/Watch 用药（30min 跟进提醒、Taken/Skipped 二态、Log All）、
MyTherapy（多延后、月历、库存通知、家庭档案、跟随设备深色）、Medisafe 系 iPills/Dosis（按药过滤、
周月依从、undo 误记、PDF 报告）。

### 9.4 实现细化阶段的拍板（2026-12-16 用户逐项确认）

以下 7 项来自 §11.5 的"实现前需拍板"，用户已逐项选择并全部采纳推荐默认，可作为实现依据：

1. **快照发布**：med 使用**独立子通道**（自有 PSRAM 结构 + 自有序号 + `device_model_med_snapshot()`），
   不写 `device_model` 主快照通道（该通道是单写者 seqlock，写者仅 `buzz_cmds` 任务）；`desk_model.c`
   100 ms 泵额外取一次 med 快照。§4.3 已同步。
2. **容量门禁与 P2 的关系**：**门禁前置**——T1.7 实测不通过则不进 P2，先按 §4.2 回退顺序定方案。
3. **设备事件保留**：**3 个历史日分片**（今日分片永不淘汰，约 5.4 KB）；按条数上限的旧口径作废。
4. **med 入向缓冲**：**专用第二重组器**（4096 字节 + ≥24 位分片位图），**先放内部 RAM**，超预算再改
   PSRAM 并单独复测 BLE 稳定性；不采用"板型宏放大共享 `BUZZ_SERVER_REQ_CAP`"方案。
5. **`lastTrustedEpochMs`**：**扩展 `settings_time_context_t`**，装载容忍旧 4 字节 blob。
6. **提醒提示音**：**两声轻提示**（`BEEP_EVT_MEDICATION`），实机试听后可调频／时长；录音／暂停中不播、
   遵守提示音总开关的规则不变。
7. **Studio 侧栏入口名称**：**"用药提醒"**（位于"录音库"之后，不受开发者模式门控）。
8. **`sync_marks` 上限**：256 → **96**（T1.7 实测后于 2026-12-16 确认，§12）；med 保留 3 个历史日分片不变。

NVS 容量门禁实测已完成（§12）并据此确认第 8 项；仍未决的只有提示音试听结论（T2.6），
在拿到实测结果前不得写成已通过。

## 10. 风险与回退

- **确认水位丢数据（v0.1 缺陷，已改设计）**：ACK 水位若覆盖未拉取的 seq 会导致设备淘汰未同步记录；
  现行设计靠"拉空再 ACK + 设备只在显式 ACK 前进 + `oldestSeq` 缺口检测"兜底，测试必须覆盖。
- **序号回退／存储重置**：`storeEpoch` + 独立 meta + Studio 重拉与告警；损坏不得静默归零。
- **NVS 容量／磨损／碎片**：容量门禁已实测（§12）——最坏场景（`sync_marks` 满 256 + med 3 个历史日 + phy 校准）
  的整表重写峰值超出容量、实测写入失败；已确认回退为 `SYNC_MARKS_MAX` 256 → 96（T1.8），med 保留 3 个历史日不变。
  写入失败必须显式可见（`4500`／`sync_marks_last_save_ok()`），禁止静默丢弃；长期反复重写的磨损与碎片尚未实测，
  需在 L4 记录。后续回退顺序：减少历史日分片 → 压缩／降上限（需评审）→ 再评审 `storage` 分区方案。
- **协议缓冲与分片**：med 专用入向缓冲与出向分片是新链路风险；按 P1 独立测试向量与 Sim 验证，
  超内部 RAM 预算则改 PSRAM 缓冲（需单独测 BLE 稳定性）。
- **录音协同**：录音期不写 NVS（未落盘可见）避免 flash cache 挂起影响采集；补写时机与掉电丢失边界必须在
  L4 记录。若实测仍影响录音，优先进一步延后落盘或关闭提醒提示音，绝不削弱录音验收标准。
- **时间源可靠性**：2.16 RTC 仍有共享 I²C 间歇异常与寄存器跳变；所有提醒以 `time_valid` + 时间护栏为门禁，
  异常时暂停并显示，不将"已对时"误当成永久可信；时间跳变边界用注入时间覆盖。
- **范围膨胀**：不在首版加入多计划/疗程/库存/关机唤醒/跨设备同步、App 内外观切换、竞品候选（§9.3）；若评审增加需求，
  单独更新本文档与原型再排期。
- **2.06 回归**：med 实现仅在 2.16 构建编译，共享协议文件改动由 `BEECORD_HAS_MED` 宏隔离；
  仍需双板构建、2.06 冒烟与构建产物 diff 复核。

## 11. 任务分解与实现细化（2026-12-16 补充）

> 本节把 §8 的阶段细化为可独立评审、可独立回滚的任务；文件与符号均按 2026-12-16 的代码核对。
> 任务编号 `T<阶段>.<序号>`；未完成的任务不得在文档、发布说明或微雪页面中写成已支持。
> §11.5 的 7 项已于 2026-12-16 经用户逐项选择确认（全部采纳推荐默认），记录在 §9.4；
> 仅 NVS 容量实测（T1.7）与提示音试听（T2.6）仍需实机结论。

### 11.1 分解原则

- **协议先行**：任何 `MED_*` 行为先改 `BUZZLINK.md` 与共享向量，再改 C／Swift 实现（`TESTING.md` §3）。
- **硬件无关优先**：`med_model`／`med_store`／`med_proto`／`med_json` 禁 `esp_*`，全部进 `test_host`；
  ESP 适配与 UI 各自成任务，便于宿主全量回归。
- **2.06 零行为变化**：共享协议文件的每一处改动都由 `BEECORD_HAS_MED` 包住，P1 退出前给出 2.06
  构建产物与行为 diff 复核。
- **每任务可独立评审**：一个任务 = 一组文件 + 一条门禁命令，不把半成品伪装成已交付。
- **门禁按范围**（`TESTING.md` §2）：固件 C／CMake 跑 `make -C firmware/test_host test` + 目标 `idf.py build`；
  SwiftPM 跑 `swift test`；Studio／Sim UI 跑完整 `xcodebuild test`；协议向量改动必须跑两端回放。

### 11.2 关键实现决策（代码级）

| # | 决策 | 结论与代码依据 |
|---|---|---|
| 1 | med 入向重组 | `buzz_server` 只有一条共享重组路径（`buzz_server_t.reasm` + `req_buf[BUZZ_SERVER_REQ_CAP=512]` + `frag_bitmap[16/8]`），`frame_cb()` 把所有帧喂给同一 `buzz_reasm`。新增**按 type 路由的第二重组器**（仅 `BEECORD_HAS_MED` 编译）：med 缓冲 4096 字节 + 位图 ≥ 24 位（4096÷228 ≈ 18 片；计划 ≤3600 字节为 16 片）。不改共享 `BUZZ_SERVER_REQ_CAP`——`buzz_cmds.c` 与 `ota/buzz_fw.c` 都在 8 KB 任务栈上开 `char json[BUZZ_SERVER_REQ_CAP+1]` |
| 2 | med 请求不走栈上拷贝 | `control_handler()` 把 payload 拷进栈上 `json[513]` 并 NUL 结尾；med 分支改为把 `(req->payload, req->length)` 直接交给长度感知的 `med_json` 扫描器，不拷贝、不要求 NUL 结尾 |
| 3 | 快照通道 | `device_model.c` 是"单写者 + 序号 seqlock"（`write_begin/commit/publish/snapshot`，写者只有 `buzz_cmds` 任务；`desk_model.c` 100 ms 按值拷贝到 PSRAM 快照）。med 任务**不得**直接写这条通道。新增独立 med 子通道（自有 PSRAM 结构 + 自有序号 + `device_model_med_snapshot()`），100 ms 泵额外取一次；med 快照控制在 ≤ 2 KB，避免放大 LVGL 任务里的整块拷贝。备选：med 经 `buzz_cmds` 队列投递刷新项、由既有唯一写者合并（改动更小，但把 med 刷新绑到 BLE 服务任务） |
| 4 | 录音事件不新增回调 | `buzz_recorder_set_event_cb()` 已被 `ui_rec.c` 的 `on_recorder_event` 占用，再注册会替换它。med 任务在 1 Hz tick 轮询 `buzz_recorder_state()`，检测 `RECORDING/PAUSED → IDLE` 迁移后补写暂存记录并置一次性"待处理提醒"标志 |
| 5 | settings 扩展兼容 | `settings_time_context_t` 现为 4 字节（`int16 utc_offset_min; uint8 synced; uint8 reserved`），`settings_esp.c` 读写都要求长度精确等于 `sizeof`。新增 `lastTrustedEpochMs` 时装载必须**容忍旧长度**（读到旧 blob 按默认值补齐），否则升级后既有对时上下文会被判无效 |
| 6 | 星期映射 | `rtc_weekday()` 返回 0=周日…6=周六，`daysMask` 定义 bit0=周一。`med_model` 统一用 `bit = (rtc_weekday(dt) + 6) % 7`，并写进共享向量用例，避免两端各写一套 |
| 7 | 提示音枚举 | `beep_event_t` 末尾是 `BEEP_EVT_COUNT`，`beep_get_sequence()` 为静态表；`BEEP_EVT_MEDICATION` 必须插在 `BEEP_EVT_COUNT` 之前并同步更新 `test_host/test_beep.c` 期望 |
| 8 | 浮层可见性与 z 序 | `desk_overlay` 只有 `show_*` 与 `render()`、`ui_ota_overlay` 同理，均无对外可见性查询。新增 `desk_overlay_is_blocking()` 与 `ui_ota_overlay_is_visible()`；提醒层阻塞判定 = 两者 + `storage_state ∈ {FORMAT_CONFIRM, FORMATTING, FORMAT_FAILED, UNAVAILABLE}` + 低电告警；提醒层须在 `desk_overlay_create()`／`ui_ota_overlay_create()` **之前**创建（或创建后 `lv_obj_move_to_index(..., 0)`）以保证 z 序更低 |
| 9 | BLE 忙与续期 | med 控制命令走既有 `control_handler`（入口已 `s_idle_sec = 0`，算业务活动）；OTA 接收／校验期间（`buzz_fw_busy()`）对 med 写命令回 `4009 busy`；录音与下载期间允许 med（不访问 TF 卡） |
| 10 | Studio 出向分片 | `BuzzLinkClient.runCommand(timeout:build:)` 只发单帧且无长度校验（>232 字节会被设备解析层丢弃 → 5 s 超时）。新增 `runFragmentedCommand(timeout:type:channel:payload:)`：用 `BuzzLinkFragmenter.fragment(...)` 生成帧序列，**先注册 session 等待方再顺序发送**，任一帧发送失败即移除等待方并按既有断连收敛处理；`MED_PLAN_SET` 用 10 s 超时，其余 5 s |
| 11 | 能力门禁落点 | `INFO` 由 `build_info_json()` 拼装，`med` 对象用宏包住追加在 `ota` 之后；`BuzzLinkDeviceInfo` 解码必须用可选字段（缺失即不支持），不得因旧固件缺字段而解析失败 |

### 11.3 任务清单

**P1 协议与共享模型（无 UI）**

| 任务 | 内容 | 主要落点 | 前置 | 验收 |
|---|---|---|---|---|
| T1.1 | 协议文档与共享向量：`BUZZLINK.md` 升 v0.6（§3.4 超时、§5.1 类型表 0x60–0x6B、§8.8 `MED_*` JSON 含 `MED_PLAN_GET`、§9 错误码 4601/4603、§10 兼容、§11 向量、§12 实现指引）；`TESTING.md` §3/§5 增补；新增 med 会话向量与 C 表生成规则 | `docs/BUZZLINK.md`、`docs/TESTING.md`、`Tests/BuzzLinkCoreTests/Fixtures/`、`tools/vector2c.py`、`firmware/test_host/Makefile` | — | **已完成（2026-12-16）**：`BUZZLINK.md` v0.6（§3.4/§5.1/§8.8/§9/§10/V17–V24/§12）、`TESTING.md` §3/§5；新增 `med-session.json`（22 帧 → 14 条消息，可选 `flags` 表达 FRAG 帧）、`med-model-vectors.json`（2 摘要 + 5 合并向量）；`vector2c.py` 支持 `flags`；C `test_vector_replay` 379 checks 与 Swift `TestVectorTests` 12 项回放通过 |
| T1.2 | 板型宏与共享文件隔离：2.16 分支定义 `BEECORD_HAS_MED=1`、加入 `med/` 源与 include；宏包住类型常量、`buzz_type_is_known()`、`response_type()`、handler 注册、`INFO.med` | `main/CMakeLists.txt`、`main/proto/buzz_proto.{h,c}`、`main/ble/buzz_server.c`、`main/ble/buzz_cmds.c` | T1.1 | **已完成（2026-12-16）**：CMake 仅 2.16 分支定义 `BEECORD_HAS_MED=1` 并编入 `med/`+`med_json`；类型常量/已知表/`response_type`/`INFO.med` 均在宏内；2.06 构建产物无 med 符号（nm 核对；2.06 bin 0x19faf0、2.16 0x1b1b60），宿主测试全绿 |
| T1.3 | med 专用入向重组与路由：第二重组器 + 4096 缓冲 + ≥24 位位图；`control_handler` med 分支按 `(payload,length)` 直送；超缓冲回 `4130` | `main/ble/buzz_server.{h,c}`、`main/ble/buzz_cmds.c` | T1.2 | **已完成（2026-12-16）**：`buzz_server_t` 增 `med_reasm`（独立 `buzz_reasm_t` + 4096 B 缓冲 + 24 位位图），`frame_cb` 按 type 路由，超缓冲/超片数回 ERROR 4130；`control_handler` med 分支按 `(payload,length)` 直送（P1 占位回 in-payload 4999，**T2.4 接入 med_service 时替换**）；`test_server` 新增 5 用例（16 片 3600 B、18 片 4104 B 超缓冲、25 片超位图、与普通分片/PING 交错、单帧分发/错误帧/非控制忽略）；内部 RAM 增量 4,403 B（304+4096+3，`buzz_server_t` 合计 9,920 B），2.16 `idf.py size` DIRAM .bss 63,848 B（54.44%），2.06 无变化 |
| T1.4 | 硬件无关模型与编解码：`med_model`（校验、occurrence 推导、聚合表、合并全序、提醒状态机、`planDigest`）、`med_store`（plan/meta/日分片/rem + CRC + 淘汰顺序 + 存储回调注入）、`med_json`（零 malloc 嵌套扫描器）、`med_proto`（全部命令） | `main/med/`、`main/proto/med_json.{h,c}` | T1.1 | **已完成（2026-12-16）**：新增 `med_json`、`med_model`、`med_store`、`med_proto`；`test_med_model` 370 / `test_med_store` 287 / `test_med_proto` 287 checks 全绿（ASan/UBSan 亦通过）；与 Swift 共享摘要（`e3aaa135`/`63275d26`）与 5 条合并向量逐字节一致；`med_store_t` 18,264 B（P2 放 PSRAM），`med_plan_t` 1,928 B / `med_event_t` 88 B |
| T1.5 | Swift 协议层：帧类型与 10 s 超时常量、出向分片命令、`BuzzLinkClient+Medication`、`INFO.med` 可选解码、摘要实现 | `Sources/BuzzLinkCore/BuzzLinkConstants.swift`、`Sources/BuzzLink/BuzzLinkClient.swift`、`Sources/BuzzLink/BuzzLinkClient+Medication.swift`、`Sources/BuzzLink/BuzzLinkModels.swift`、`Sources/BuzzLinkCore/MedicationPlanDigest.swift` | T1.1 | **已完成（2026-12-16）**：新增 `MedicationModels.swift` / `MedicationPlanDigest.swift` / `BuzzLinkClient+Medication.swift`、`runFragmentedCommand`（先注册等待方再顺序发帧）、`medicationPlanSetTimeout=10 s`、`BuzzLinkDeviceInfo.med` 可选解码、4601/4603 错误映射；`MedicationModelTests` 7 + `ClientMedicationTests` 13 通过（分片/专用超时/in-payload 错误/未知字段/旧固件静默超时） |
| T1.6 | Sim 引擎：`SimEngine` 实现 `MED_*` 全命令与合并／分页／ACK 纪律；`SimFaults` 增 med 注入开关 | `Sources/BuzzLinkSimCore/SimEngine*.swift`、`SimFaults.swift` | T1.5 | **已完成（2026-12-16）**：新增 `SimEngine+Medication.swift`（全命令、合并全序、分页、ACK 水位、按日保留淘汰、storeEpoch 重置、4096 响应截断）；`SimFaults` 增 ignoreMedication/storageError/busy/timeValid/timeSuspect/currentDate/currentTime/unsavedCount；`SimDeviceProfile.medicationSupported` 控制 `INFO.med`；`SimMedicationTests` 8 项通过，全量 `swift test` 377 项（8 环境 skip）0 失败 |
| T1.7 | NVS 容量门禁实测：最坏 `sync_marks`（≈8.4 KB）+ `bee_cfg` + 固件更新 journal + 模拟 med ≈7.6 KB，读 `nvs_get_stats` 并做反复写入／重启／碎片测试 | 2.16 实机 + 临时诊断命令 | T1.2（可与 T1.3–T1.6 并行） | **已完成（2026-12-16，§12）**：最坏场景不通过；回退确认为 `SYNC_MARKS_MAX` 下调到 96（见 T1.8）；未覆盖长期磨损与 2.06 |
| T1.8 | 下调 `SYNC_MARKS_MAX` 256 → 96；新增装载迁移（>96 项旧 blob 保留最新 96 项并回写，scratch 缓冲按旧上限保留）；更新 `test_host/test_sync_marks` 期望并补 5 项迁移用例；复核两端语义（Studio 不消费设备标记）；更新 `FIRMWARE.md` | `main/sys/sync_marks.{h,c}`、`firmware/test_host/test_sync_marks.c`、`docs/FIRMWARE.md` | T1.7 | **已完成（2026-12-16）**：宿主全量 27 个程序 0 失败（含 5 项迁移用例）；2.06（IDF 5.4.4）与 2.16（IDF 5.5.6）目标构建均 0 error；**实机复测通过（§12.5）**：新固件 `0/96`、旧 256 项 blob 迁移为 `96/96`、满容量整表重写成功且 Invalid=0 |

**P2 固件后端（仅 2.16 构建）**

| 任务 | 内容 | 主要落点 | 前置 | 验收 |
|---|---|---|---|---|
| T2.1 | NVS 适配：`bee_med` 命名空间、键名 ≤15 字符（`plan`／`meta`／`rem`／`d<YYYYMMDD>`）、损坏回退、`storeEpoch` 递增、容量诊断 | `main/med/med_store_esp.{h,c}` | T1.4、T1.7 | **已完成（2026-12-16）**：新增 `med_store_esp.{h,c}`（`bee_med` 命名空间、键白名单 `plan`/`meta`/`rem`/`dYYYYMMDD` ≤15 字符、commit 失败传播、`nvs_get_stats` 容量日志）；`test_med_store_esp` 76 checks（假 NVS 注入 load/save/erase 失败、损坏回退、重启重载）；2.16 实机 `ns=bee_med ready used=82 free=674 total=756`，写入计划/事件/ACK 后重启 `used=98` 且状态完整；实机损坏注入留 T5.2 |
| T2.2 | 服务与调度：状态机、1 Hz tick（`rtc_pcf_clock_snapshot` + 快照时间字段）、动作队列 + 任务（prio 2／4 KB）、互斥锁、录音期延迟落盘与 `unsavedCount`、IDLE 迁移补写、时间护栏、`TIME_SET` 钩子 | `main/med/med_service.{h,c}`、`main/main.c`、`main/ble/buzz_cmds.c`（`handle_time_set`） | T1.4、T2.1 | **已完成（2026-12-16）**：新增 `med_service.{h,c}`（硬件无关核心 + ESP 目标端：任务 prio 2/栈 4 KB（T3.6 实测后调至 6 KB）、动作队列、互斥锁、延迟落盘 IO 包装、1 Hz tick、时间护栏、TIME_SET 钩子、跨午夜 carry）；`test_med_service` 261 checks（注入时钟/存储）；实机 `med service up`、`tasks` 显示 med prio 2 栈高水位余 2,160 B（余量 1,936 B ≥1 KB）、到点提示计数 `promptCount=1`；`med_store_t` 18,264 B + 服务状态 21,600 B + 快照 1,912 B 均放 PSRAM，内部 DIRAM `.bss` 63,848→63,960 B（+112 B）；录音期延迟落盘/补写/失败重试由宿主用例覆盖，实机录音协同留 T3/T5.2 |
| T2.3 | settings 扩展：`lastTrustedEpochMs` + 旧长度 blob 兼容装载 | `main/sys/settings.{h,c}`、`main/sys/settings_esp.c`、`test_host/test_settings.c` | T2.2 | **已完成（2026-12-16）**：`settings_time_context_t` 增 `last_trusted_epoch_ms`（结构 16 B），装载容忍旧 4 B blob 并按 0 补齐、拒绝非法长度/值；新增 `settings_set_time_sync` / `settings_set_last_trusted_epoch_ms`（单次持久化）；`test_settings` 76 checks；实机旧 4 B blob 升级启动日志 `time_synced=1 utc_offset=480 last_trusted=…`，TIME_SET 后 `last_trusted` 更新且对时上下文不丢 |
| T2.4 | BLE 接入：med 控制分支、`INFO.med`、OTA 忙 `4009`、业务空闲续期、`MED_PLAN_GET` | `main/ble/buzz_cmds.c`、`main/ble/buzz_server.c` | T1.3、T2.2 | **已完成（2026-12-16）**：`handle_med_command` 接入 `med_service_handle_command`（按 `(type,payload,length)` 直送，占位 4999 已移除）；`control_handler` 入口续期空闲计时；`env.write_busy=buzz_fw_busy()` 使 OTA 写命令回 `4009 busy`；`handle_time_set` 调 `settings_set_time_sync` + `med_service_notify_time_set`；`tools/buzzlink_cli.py` 新增 `med state`／`plan-get`／`plan-set`／`events`／`ack`／`put`（自动分片、10 s 计划超时、`--expect-error`）；2.16 实机验证 310 B 分片计划下发/读取（digest `d7cf5fd3`）、到点提示、Studio PUT/events/ACK、冲突 4601、多次断连重连后状态保持、重启持久；OTA busy 由 `test_med_service` 覆盖（当前非 OTA 镜像无 OTA 槽） |
| T2.5 | 快照子通道：med 快照结构（定长、PSRAM）+ 独立序号 + `device_model_med_snapshot()`；100 ms 泵取快照 | `main/ui/device_model.{h,c}`、`main/ui/desktop/desk_model.c`、`test_host/test_device_model.c` | T2.2 | **已完成（2026-12-16）**：新增 `med_snapshot.h`（1,912 B，`_Static_assert ≤2048`）、`device_model_med_publish/_snapshot` 独立 seqlock 子通道、`desk_model.c` 100 ms 泵按值拷贝；`test_device_model` 53 checks（与主通道互不干扰、独立序号、空指针安全）；2.16 静态 PSRAM：`s_pub` 1,912 B + `s_med_snapshot` 1,912 B；宿主 O2 循环拷贝 20 万次约 26 ns/次（1.9 KB 量级参考）；实机 `internal free=45,800 B`、med 栈余量 1,936 B |
| T2.6 | 提示音：`BEEP_EVT_MEDICATION` 音序 + 录音／暂停静音判定 + 遵守设置开关 | `main/sys/beep.{h,c}`、`test_host/test_beep.c` | T2.2 | **已完成（2026-12-16，实机听辨待确认）**：`BEEP_EVT_MEDICATION` 为两声 60 ms/880 Hz 轻提示（同族短音，略短于普通短音 80 ms），新增 `beep_medication_playable()`（录音/暂停静音 + 全局开关）；`test_beep` 37 checks、`test_med_service` 覆盖录音/暂停不播提示音；实机到点已触发提示，听辨结论待用户确认（音序/时长可调） |
| T2.7 | REPL：只读 `med status`（默认不打印药品名）+ 测试动作入口；`ui page` 增 `widgets`／`med` | `main/console_cmd.c`、`main/ui/desktop/desk_console.c` | T2.2 | **已完成（2026-12-16，`ui page` 部分随 T3.1）**：REPL 新增 `med status`（只读、不打印药品名，含 storeEpoch/planVersion/时间状态/计数/maxSeq/ackedSeq/oldestSeq/dropped/unsaved 与 promptCount）及 `med taken`／`med skipped <slot> [item]`／`med snooze <slot>` 测试动作（走动作队列）；2.16 实机 `med status` 与 BLE/动作状态一致（跳过→回改 rev2、seq3）；`ui page` 的 `widgets`／`med` 依赖 T3.1 新增页面枚举，届时一并加入 |
| T2.8 | 仿真后端：`sim_backend` 镜像 med 状态与时间／录音注入 | `firmware/sim/sim_backend.{h,c}`、`firmware/sim/Makefile` | T2.5 | **已完成（2026-12-16）**：`sim_backend` 新增 `sim_backend_med_*`（独立快照镜像、`sim_backend_set_med_plan/time/prompt/unsaved`，`set_rec`/`invalidate_rtc`/`mac_connect` 同步注入时间/录音状态）；desk sim 编译开启 `BEECORD_HAS_MED=1`；`make -C firmware/sim BOARD=desk` 构建通过 |

**P3 2.16 设备 UI**

| 任务 | 内容 | 主要落点 | 前置 | 验收 |
|---|---|---|---|---|
| T3.1 | 五导航与小组件页：`desk_page_t` 增 `WIDGETS`／`MED`；`s_nav_items`／`s_nav_defs` 4→5、高亮映射、宽度 440÷5=88 ≥ `DESK_TOUCH_MIN`；小组件页只显示 W1 卡 + 三种空态 + 下一次推算 | `main/ui/desktop/desk_shell.{h,c}`、`desk_widgets.{h,c}`、`desk_metrics.h`、`desk_console.c` | T2.5 | **已完成（2026-12-16）**：`desk_page_t` 增 `DESK_PAGE_WIDGETS`／`DESK_PAGE_MED`，导航 5 项（桌面／录音／小组件／同步／设置），高亮 `MED→WIDGETS`、`ABOUT→SETTINGS`；`ui page` 增 `widgets`／`med`；按反馈把 5 个导航图标统一为 24×24、2 px 线框自定义路径（有界线框缓存，像素与 draw_buf 放 PSRAM），移除混用的 `LV_SYMBOL_*`；小组件页只显示 W1 吃药卡＋无计划／无安排／已停用空态＋下一次推算；仿真场景与操作流 PASS，2.16 实机连续切页稳定并截图核对五图标风格一致 |
| T3.2 | 吃药打卡页：状态横条、当前／下一时段卡、逐项列表、今日列表（含停用／已移除补充行）、补登／回改确认、医疗声明 | `main/ui/desktop/desk_med.{h,c}`、`desk_metrics.h` | T3.1 | **已完成（2026-12-16）**：`desk_med.{h,c}` 落地主／逐项／回改三视图、状态横条、时段卡、今日列表（含停用／已移除补充行）、补登／回改确认、无计划／无安排空态与医疗声明；药品名等动态文案用 13 px 2 bpp 的 `ui_font_med13`（GB2312 一级 3755 字＋UI 词表，仅 2.16／desk sim 编入）；27 个 med 仿真场景渲染并抽查读图，2.16 实机页面截图核对通过 |
| T3.3 | 提醒层：`layer_top` 挂载且 z 序低于系统／OTA 浮层；阻塞判定（含新增可见性查询）；`screen_pwr_set_on(true)` 唤醒；录音静音与待保存标识；一次只显示一个 + 排队 | `main/ui/desktop/desk_med.{h,c}`、`desk_overlay.{h,c}`、`ui/ota_overlay.{h,c}`、`ui/screen_pwr.h` | T3.2 | **已完成（2026-12-16）**：提醒层挂 `layer_top` 且在系统／OTA 浮层之前创建；阻塞条件含 `desk_overlay_is_blocking()`、`ui_ota_overlay_is_visible()`、存储 `FORMAT_*`／UNAVAILABLE 与低电；显示时 `screen_pwr_set_on(true)` 刷新活动计时；录音静默 badge、待保存 badge、多时段到点 extra 提示由 sim 场景（reminder-idle／recording／paused／blocked／blocked-power／screen-off／multi-due）覆盖；2.16 实机 plan-set 后 `promptCount=1` 且两声提示音触发 |
| T3.4 | 录音协同：停止后补写 + 仅一次静默“有待处理的用药提醒”；不自动打卡、不重放历史提醒 | `main/med/med_service.c`、`main/ui/desktop/desk_med.c`、`main/ui/ui_toast.h` | T2.2、T3.3 | **已完成（2026-12-16）**：宿主用例覆盖录音期延迟落盘／停录补写／仅一次提醒；2.16 实机两轮验证：录音中 `med skipped`／`med taken` → `unsaved=1`、`maxSeq` 递增，`rec stop` 后 `unsaved=0` 且补写落库，日志出现一次 `已保存录音 · 有待处理的用药提醒`；随后 `med taken` 清掉剩余提示项，未自动打卡、未重放历史提醒 |
| T3.5 | 仿真场景与操作流：新增 med 场景与 `--expect-*` 断言，`make flows` 扩展 | `firmware/sim/sim_scene.c`、`sim_main.c`、`sim/Makefile` | T2.8、T3.3 | **已完成（2026-12-16）**：`sim_scene.c` 新增 27 个 med 场景（共 62 场景），`sim_main` 增 `--expect-med-overlay`／`--expect-med-unsaved`／`--expect-med-sync`／`--expect-med-agg`／`--expect-med-page`；`sim/Makefile` 增 9 条 med 操作流（小组件页、整时段打卡、提醒层跳过／稍后、录音静默打卡、停录一次性提示、被停录确认阻挡、补登、逐项回改），`make scenes` 与 `make flows` 均 PASS |
| T3.6 | 资源审计：内部 RAM／最大连续块／任务栈高水位对比 2.06 基线 | 2.16 实机 | T3.5 | **已完成（2026-12-16，§12.6）**：med 入向重组器 +4,403 B（`buzz_server` 合计 9,920 B），服务状态／存储／快照全部 PSRAM；2.16 DIRAM 174,963 B（51.19%），`.bss` 52,752 B。审计处置：`sync_marks` 的 `s_names`＋`s_blob_buf`（11,618 B）移至 PSRAM，`heap` 增加最大连续块输出，`med` 任务栈 4 KB→6 KB（峰值余量 500 B→2,548 B）。实机启动 `heap` 49,856 B／最大连续块 31,744 B；BLE 广播中（4 KB 栈版本）10,028 B／8,192 B（`tasks` 17,456 B）；BLE＋双时段提醒浮层最差 4,356 B／6,656 B（`tasks` 11,684 B、min 5,252 B）；BLE 关闭恢复并稳定。2.06 构建通过、DIRAM 146,727 B（42.93%）、ELF 无 med 符号；2.06 实机冒烟留给 T5.3 |

**P4 Beecord Studio**

| 任务 | 内容 | 主要落点 | 前置 | 验收 |
|---|---|---|---|---|
| T4.1 | 存储层：`MedicationModels` + `MedicationStore`（actor、临时文件 + 原子替换、按 `deviceID` 分键、草稿绑定、`planHistory` 去重／上限 500／`planHistoryTruncatedFromDate`、`pendingPush`） | `Sources/BuzzLinkSync/Medication*.swift`、`Package.swift` | T1.5 | **已完成（2026-12-16）**：新增 `MedicationStore.swift`（actor，JSON 存 `Application Support/Beecord/Medication/state.json`，临时文件 + `replaceItemAt` 原子替换、按 `deviceID` 分桶、草稿首次绑定、`planHistory` 去重／上限 500／`truncatedFromDate`、事件 `pendingPush`／`localOnly`、覆盖前版本 bump、损坏回退空库并暴露 `loadErrorDescription`）；`MedicationStoreTests` 7 用例通过 |
| T4.2 | 同步服务：能力门禁 → 状态 → 拉空 → ACK → 计划对账（冲突两动作）→ PUT → 再拉空；`storeEpoch`／`oldestSeq`／`dropped` 处理；控制通道串行、固件活跃跳过；与 `SyncEngine` 会话流程挂钩（TIME_SET 之后、不受自动同步开关影响、沿用 epoch 守卫） | `Sources/BuzzLinkSync/MedicationSync.swift`、`SyncEngine.swift` | T4.1、T1.6 | **已完成（2026-12-16）**：新增 `MedicationSync.swift`（能力门禁 → `MED_STATE` → 逐页拉取合并→持久化→显式 ACK → 计划对账/冲突不自动覆盖 → 仅设备当前本地日 PUT → 再拉空 ACK；处理 storeEpoch 重置、oldestSeq 缺口与 dropped 告警）；`SyncEngine` 在 `TIME_SET` 后网关内调用（失败不阻断文件同步、不受自动同步开关影响），结果写 `SyncSnapshot.medicationOutcome`；`MedicationSyncTests` 8 用例通过 |
| T4.3 | 用药页：侧栏项 + `AppModel.Page.medication` + 页面（计划编辑器含实时字节计数与调序、记录卡三层历史 + 单日／近 7 天／近 30 天分段 + 日期导航、补登／回改弹窗、状态横幅、隐私与医疗声明） | `BeecordStudio/App/{AppModel,SidebarView,MainWindow}.swift`、`BeecordStudio/Features/Medication/`、`Common/{DesignTokens,DSComponents}.swift` | T4.2 | **已完成（2026-12-17）**：侧栏“用药提醒”与 `AppModel.Page.medication` 接入；`MedicationView`／`MedicationEditorView`／`MedicationHistoryView`／`MedicationDialogs`／`MedicationComponents`／`MedicationViewModel` 落地计划编辑（实时 UTF-8 字节计数与调序、校验失败不写库、保存并同步）、三层历史、补登／回改确认、冲突两动作与清除确认、横幅与隐私／医疗声明；按高度一致性复核统一同行控件：历史分段改 `DSTabs`（h32／选项 h28，替代实际 24px 的原生 segmented）、日期／时间改 `DSDateField`（h32，`NSDatePicker` 自绘外框，替代原生 24px DatePicker）、工具行改用 `DSToolTextField`／`DSSegmentedControl`（h24）、编辑条目删除钮与输入同 h32、复选框行高 24；浅色／深色应用截图与原型对照核对 |
| T4.4 | 控制台脱敏：`typeName` 增 MED 名称；列表与展开默认脱敏；`export()` 默认排除 `MED_*`；显式"显示原文"仅内存、不写入导出 | `Sources/BuzzLinkCore/FrameLogBuffer.swift`、`BeecordStudio/Features/Console/ConsoleViewModel.swift` | T1.5 | **已完成（2026-12-16）**：`FrameLogBuffer` 增 0x60–0x6B `typeName`、`isMedication`、脱敏摘要与 `Filter.showMedicationPayload`（默认 false，文本过滤不扫 med payload）；`exportVector(comment:includeMedicationFrames:)` 默认排除 MED 帧；`ConsoleViewModel/View` 增“显示用药帧原文”开关（AX `console.showMedicationPayload`），摘要与展开默认脱敏；`FrameLogBufferTests.testMedicationRedactionFilterAndExportExclusion` 通过 |
| T4.5 | AX 与 UI 测试：`MedicationUITests` + `UITestSimServer` med 支持 + AX 标识 | `BeecordStudioUITests/` | T4.3 | **已完成（2026-12-17）**：`MedicationUITests` 9 用例（连接同步/历史模式与导航/编辑器字节计数与超长拦截/补登回改/冲突采用/非支持设备本地编辑/控制台脱敏与导出排除）与 `UITestSimServer` med 帧注入落地；本地 `swift test` 393 项（8 skip、0 fail）、`xcodebuild build`（BeecordStudio＋BuzzLinkSim）通过；**mac-test CI run 49873542267（提交 `fa73d9c`）61 项 UI 测试全部通过**，firmware-build（run 49860039482）与 firmware-host-test（run 49860039371）通过；本机菜单/键注入与无障碍审计类用例受本机环境限制，已以 CI 全量结果复核 |

**P5 端到端验收与文档**

| 任务 | 内容 | 主要落点 | 前置 | 验收 |
|---|---|---|---|---|
| T5.1 | Sim 故障矩阵：`TESTING.md` §5 增补 med 故障并全跑 | `docs/TESTING.md`、Sim | P1–P4 | **已完成（2026-12-17）**：`TESTING.md` §5 增故障矩阵逐行映射；补齐 `MedicationSyncTests` 写忙/存储失败保留脏状态、时间可疑拉取/计划继续、设备事件+本机回改合并、ACK 响应丢失补确认用例与 `SimMedicationTests` 读命令可用/不隐式 ACK 断言；`SimFaults` 增 `medicationDropAckOnce`；完整 `swift test` 401 项（12 项按环境跳过）0 失败 |
| T5.2 | 实机全链路：计划下发／读取、提醒、打卡、回改、ACK 纪律、`storeEpoch` 重置、冲突两动作、断连重连、长录打卡、掉电未落盘、时间异常与跳变 | 2.16 + Studio | P3、P4 | **已完成（2026-12-17，§12.8.2）**：2.16 实机 `MedicationLiveTests` 四阶段（primary/conflict-adopt/conflict-overwrite/epoch-reset，含 NVS `bee_med:meta` 损坏注入）全部通过；REPL/CLI 完成提醒、稍后、打卡、逐项回改与显式 ACK；运行中 RTC +1h 与启动回退触发可疑、PUT 4603、TIME_SET 恢复（修复并压测 RTC 快照缓存竞态）；§7.2 逐项证据索引已写入 §12.8.2 |
| T5.3 | 双板回归：2.06 构建／冒烟／产物 diff | 2.06 | P1–P3 | **已完成（2026-12-17，§12.8.3）**：2.06 目标构建通过（BIN 1,741,232 B、DIRAM 146,743 B／42.94%，较 §12.6 仅 +16 B 来自共享 `rtc_pcf.c` 快照缓存修复；无 med 业务符号/字符串），宿主 32 程序 clang/gcc-16 全绿；2.06 实机刷机冒烟通过（启动/设置与既有录音保留/新录 23,245 B/`INFO` 无 `med`/`LIST`/下载三方 CRC 46809/`ogg_check` 9 页/BLE 60s 自动关闭），记录见 §12.8.3 |
| T5.4 | 文档与发布说明：`FIRMWARE.md`、`ux-design.md` 用药章节、`CHANGELOG.md`、发布说明与限制（RTC／共享 I²C 风险保留） | `docs/` | T5.2 | **已完成（2026-12-17，§12.8.4）**：更新 `FIRMWARE.md`（用药提醒与限制）、`ux-design.md`（§2 侧栏与 §3.7 用药章节）、`ux-desktop-2.16.md`（五导航与 W1 实现状态）、`TESTING.md`（规模/故障矩阵/活体与串口纪律）、`CHANGELOG.md` `[Unreleased]`（Added/Changed/Fixed/Limitations）；未发布状态与 RTC／共享 I²C 风险明确保留 |

### 11.4 PR 拆分与门禁

| PR | 范围 | 任务 | 门禁 |
|---|---|---|---|
| PR1 | 协议文档 + 向量 + 共享模型（无设备行为） | T1.1、T1.2、T1.4 | `make -C firmware/test_host test`；两端向量回放 |
| PR2 | 客户端协议层 + Sim | T1.5、T1.6 | `swift test` |
| PR3 | 固件后端（2.16） | T1.3、T2.1–T2.8 | `test_host` + 2.16 `idf.py build` + 容量／重启预验收 |
| PR4 | 设备 UI + 仿真 | T3.1–T3.6 | `make scenes`／`make flows` + 实机页面验收 |
| PR5 | Studio 存储与同步 | T4.1、T4.2、T4.4 | `swift test` |
| PR6 | Studio 页面与 UI 测试 | T4.3、T4.5 | `swift test` + 完整 `xcodebuild test` + 截图自检 |
| PR7 | 端到端验收与文档 | T5.1–T5.4 | §7 全量记录 |

每个 PR 都必须保持 2.06 构建与测试通过；PR3 起需在 2.16 实机留证。

### 11.5 实现前需拍板的开放项（2026-12-16 已全部确认，见 §9.4）

表中"推荐默认"即最终选择；仅"实测结论"（NVS 容量、提示音试听）需实机回写。

| 项 | 触发任务 | 推荐默认 | 备注 |
|---|---|---|---|
| NVS 容量是否够用 | T1.7 | **已实测（§12）**：最坏场景不通过，回退为 `SYNC_MARKS_MAX` 下调到 96 | 门禁前置已执行；med 保留 3 个历史日不变；128 为可行上限但余量仅 44 slots |
| med 入向缓冲放内部 RAM 还是 PSRAM | T1.3、T3.6 | 先内部 RAM，超预算改 PSRAM 并单独复测 BLE 稳定性 | 记录基线对比 |
| 提醒提示音音序 | T2.6 | 两声轻提示（已确认，与现有短音同族），实机试听后可调频／时长 | 不影响录音静音规则 |
| 设备事件保留天数 | T2.1 | 3 个历史日分片（今日永不淘汰） | 与容量门禁结论绑定 |
| `lastTrustedEpochMs` 存放方式 | T2.3 | 扩展 `settings_time_context_t` 并容忍旧长度 | 备选：独立 NVS 键，完全不动既有 blob |
| 快照方案 | T2.5 | 独立 med 子通道 | 委派方案改动更小但把 med 刷新绑到 BLE 服务任务 |
| Studio 侧栏名称 | T4.3 | "用药提醒" | 需 UX 评审确认 |

### 11.6 并行度与关键路径

- 可并行：T1.1 之后，T1.4（宿主模型）与 T1.5／T1.6（Swift／Sim）同时推进；T1.7 实机容量门禁与
  T1.3–T1.6 并行。
- 串行关键路径：T1.1 → T1.2 → T1.3 → T2.2 → T2.5 → T3.1 → T3.3 → T4.2 → T4.3 → T5.2。
- 每阶段结束回写本文档状态；未完成项保持"待办"，不得提前写成已支持。

## 12. T1.7 NVS 容量门禁实测记录（2026-12-16）

> 本节是 §11.3 T1.7 的实测结论，在 2.16 实机（固件 0.4.1 / build 611 / `ota_0` / ESP-IDF v5.5.6）完成，
> 所有写入均已还原并校验。**结论：最坏场景不通过；回退方向确认为把 `sync_marks` 上限下调到 96。**

### 12.1 方法与可逆性

- **只读基线**：`esptool read_flash 0x9000 0x6000` 导出 NVS 分区（24 KB = 6 页 × 4096 B，entry 32 B），
  用 IDF `nvs_partition_tool` 统计；页 5 为空页（GC 保留），可用于 live 数据的上限约 **630 slots（20,160 B）**。
- **最坏镜像**：用 `nvs_partition_gen` 生成完整分区镜像，含 `bee_sync:marks`（256 条 × 33 B + 2 B = 8,450 B）、
  `bee_med`（plan 1,900 B + meta 32 B + rem 256 B + 3 个 1,728 B 日分片）与 `bee_cfg:timectx`；
  写入后启动，再用 BLE 下载一条录音触发 `sync_marks` 整表重写（`DL_END` → `sync_marks_add`）。
- **可逆性**：测试前已备份原始 NVS（SHA-256 `fe24a522…2fd6e`，另存 `~/beecord-artifacts/`），
  结束后写回并回读校验**字节级一致**；设备启动正常（`sync marks loaded: 0/256`）。
- **未覆盖**：长期反复重写的磨损与碎片、2.06 板（本节只测 2.16）。

### 12.2 实测数据

| 场景 | 启动后 live | BLE 启动后 | 下载触发 marks 整表重写 |
|---|---|---|---|
| 原始基线 | 14 条目 / 77 slots（含 `phy:cal_data` 1,904 B） | — | — |
| 最坏（marks 256 + med 3 历史日） | 521 slots | **588 slots（余量 42）** | 失败：`W buzz_dl: sync mark add failed (-2)`；旧 blob 完好、无 Invalid |
| marks 96 + med 3 历史日 | 354 slots | 416 slots | 成功：`I buzz_dl: sync marked … (new)`；重写后 live 423 slots、**余量 207 slots**；旧分片 `Erased=2`、无 Invalid |

离线扫描（同一生成器 + `nvs_tool`，含 phy 62 slots 与 med 3 历史日；"峰值"= live + 新 marks blob 并存）：

| `SYNC_MARKS_MAX` | blob | live+phy | 重写峰值 | 峰值余量 |
|---|---|---|---|---|
| 64 | 2,114 B | 383 | 452 | +178 |
| **96** | 3,170 B | 416 | 518 | **+112** |
| 128 | 4,226 B | 450 | 586 | +44 |
| 160 | 5,282 B | 483 | 652 | −22 |
| 176 | 5,810 B | 499 | 684 | −54 |
| 192 | 6,338 B | 516 | 718 | −88 |
| 224 | 7,394 B | 549 | 784 | −154 |
| 256 | 8,450 B | 583 | 852 | −222 |

### 12.3 结论与影响

1. **门禁结论**：最坏场景（marks 满 256 + med 3 个历史日 + phy）**不通过**；瓶颈是 `sync_marks` 的整表重写峰值
   （新旧 blob 并存），不是 med 的历史日分片——med 保留 3 日本身余量充足。
2. **回退（2026-12-16 确认）**：`SYNC_MARKS_MAX` 由 256 **下调到 96**（实测重写成功，峰值余量 112 slots ≈ 3.6 KB）；
   128 为可行上限但余量仅 44 slots（≈1.4 KB），≥160 不可行。med 保留 3 个历史日分片不变。
3. **预算修正**：BLE／RF 启动会把 **phy 校准（约 62 slots）写入 `nvs`**，必须计入容量预算；
   med 固定部分（plan + meta + rem + 命名空间 + timectx）实测约 252 slots，每个历史日分片约 56–57 slots。
4. **失败行为可接受**：写入失败不损坏既有数据（无 Invalid、旧 blob 完好），下载不受影响；
   设备侧运行态保留、持久态为上次成功版本（与 `sync_marks` 既有语义一致）。
5. **语义影响（已复核）**：`SYNC_MARKS_MAX` 是两板共享常量（`main/sys/sync_marks.h`），下调后超过 96 条按 LRU 淘汰。
   影响仅限**设备端**"待同步"计数与列表徽标：`LIST_RESP`／`FILE_INFO_RESP` 不暴露 `synced`，Studio 不消费设备标记
   （按本机录音库判断是否已下载），**不会触发 Studio 重新下载**。旧固件 >96 项的持久 blob 在装载时迁移为最新
   96 项并回写（不整份丢弃），结构非法仍视为空；2.06 行为与 `test_host/test_sync_marks` 期望同步更新。
6. **设备残留**：SD 卡上留有一条测试录音 `REC_20261216_164954_FBE3.OGG`（25,037 B），用户已确认自行删除；
   NVS 已字节级还原。

### 12.4 由此产生的任务

- **T1.8（新增，P1，已完成 2026-12-16）**：把 `SYNC_MARKS_MAX` 下调到 96，并补装载迁移（>96 项旧 blob 保留最新
  96 项并回写），复核两端语义与测试（`test_host/test_sync_marks` 期望、2.06 回归、Studio 不消费设备标记）；
  同步更新 `FIRMWARE.md` 与同步标记相关说明。宿主全量与两板目标构建已通过；**实机复测已完成（§12.5）**：
  新固件 `0/96`、旧 256 项 blob 迁移为 `96/96`、满容量整表重写成功且 Invalid=0。
- **T2.1 预算更新**：按 §12.3 第 3 条的实测槽位重算 `bee_med` 预算（plan + meta + rem + 命名空间 ≈ 79 slots，
  每个历史日分片 ≈ 57 slots，3 日 ≈ 171 slots；合计约 250 slots ≈ 8 KB），保留"今日分片永不淘汰"与
  `dropped` 可见告警。

### 12.5 T1.8 实机复测（2026-12-16）

复测在 2.16 实机完成：刷入本次构建的**非 OTA 镜像**（bootloader + 分区表 + app@factory，
`build/t18-2.16`），设备原有的签名 A/B OTA 链因此被替换（用户确认不还原）；NVS 分区偏移不变。

| 检查项 | 结果 |
|---|---|
| 新固件启动 | `sync marks loaded: 0/96`（容量已是 96）；内部 RAM 空闲 49,148 → **54,768 B**（+5.6 KB，与 `s_names` 缩容一致）；任务栈水位正常（`buzz_cmds` 5,356 B / 8,192 B） |
| 旧 256 项 blob 装载迁移 | 写入旧固件风格 8,450 B blob 后启动 → `sync marks loaded: 96/96`；回读 NVS：新 blob 收敛为 96 项（102 slots），旧 3 个分片与 index 全部 erase，**Invalid=0** |
| 满容量整表重写 | BLE 下载触发 `sync marked … (new)`（96 项满容 → LRU 淘汰 + 整表重写）；回读 Invalid=0，live 175 slots（含 phy 校准 62），余量 455 slots |

测试后 NVS 已还原为测试前备份（SHA-256 `fe24a522…2fd6e`，回读字节级一致），设备启动正常；
SD 卡仍留有一条测试录音 `REC_20261216_164954_FBE3.OGG`（用户已确认自行删除）。

### 12.6 P3 设备 UI 实机验收与资源审计（2026-12-16）

在 2.16 实机刷入 P3 镜像（`build/p2-2.16`，IDF 5.5.6）完成页面、提醒与录音协同验收，并据审计结果做了两处调整：
`sync_marks` 的非实时 `s_names`＋`s_blob_buf`（11,618 B）移入 PSRAM（两板共享，宿主测试通过）；`med` 任务栈
由 4 KB 调至 6 KB（见下），`heap` 命令增加最大连续块输出。2.06 以 IDF 5.4.4 构建与 `test_host` 回归验证。

| 检查项 | 结果 |
|---|---|
| 构建与静态占用 | 2.16 DIRAM 174,963 B（51.19%），`.bss` 52,752 B；med 服务/存储/快照均在 `.ext_ram.bss`，med 入向重组器 +4,403 B（`buzz_server` 合计 9,920 B，仍满足 ≤6 KB 静态预算）；2.06 DIRAM 146,727 B（42.93%），ELF 中 med 符号 0 个 |
| 宿主/Sim 回归 | `make -C firmware/test_host test` 全通过（含 `test_med_service` 280 checks）；`make -C firmware/sim BOARD=desk` 与 `make flows` 通过；62 场景（27 个 med）+ 9 条 med 操作流 |
| 2.16 页面与图标 | `ui page home／widgets／med` 连续切换无崩溃、无泄漏；`ui snapusb` 抓取 480×480 BMP 并读图：5 个 dock 图标为统一 24×24／2 px 线框（桌面／录音／小组件／同步／设置），小组件页与吃药打卡页显示正常；多轮切页内部 RAM 稳定 |
| BLE 与下载 | `ble on` 无 `Malloc failed`，独立 CLI `info`／`med state`／`med plan-get`／`med plan-set`（v2、v3）／`list`／`download` 均通过；25,037 B 样本三方 CRC=32186、68.0 KB/s |
| 提醒与录音协同 | plan-set 后 `rem[0] promptCount=1`、两声提示音；录音中 `med taken` → `buffered=5 today=5 unsaved=1 maxSeq=7`；`rec stop` 后 `unsaved=0`，依次出现一次 `已保存` 与 `已保存录音 · 有待处理的用药提醒`；补 `med taken` 后提示结束（`buffered=6 maxSeq=8`） |
| 内部 RAM（`heap`／`tasks`） | 启动后 49,856 B／最大连续 31,744 B；BLE 广播中（4 KB 栈版本）10,028 B／8,192 B（`tasks` 17,456 B、min 15,760 B）；BLE＋双时段提醒浮层最差（6 KB 栈版本）4,356 B／6,656 B（`tasks` 11,684 B、min 5,252 B）；BLE 关闭后回升，无泄漏趋势 |
| 任务栈（余量） | `med` 4 KB 栈时峰值余 500 B（低于 ≥1 KB 门禁）→ 调至 6 KB 后余 **2,548 B**；`lvgl` 9,160 B、`buzz_cmds` 4,784 B、`buzz_rec` 4,408 B；`nimble_host` 余 524 B 属既有 NimBLE 任务，本轮未改动 |

**测试残留（开发板，用户可自行清理）**：SD 卡新增本轮测试录音 `REC_20261216_233402_8C1E.OGG`（25,037 B）、
`REC_20261216_233424_4EE5.OGG`（19,569 B）、`REC_20261216_233844_9759.OGG`（29,432 B）、
`REC_20261216_234553_6CBF.OGG`（21,079 B）；设备用药数据为 planVersion 3（2 个时段 6 项）、6 条本地事件
（maxSeq 8、ackedSeq 3），未清理。

### 12.7 P4 Studio 验收与控件高度一致性复核（2026-12-17）

- **包测试/构建**：`swift test`（BuzzLink）393 项、8 skip、0 fail；`xcodebuild build -scheme BeecordStudio` 与 `-scheme BuzzLinkSim`（macOS，`CODE_SIGNING_ALLOWED=NO`）均成功。
- **本地 UI 测试**：本机菜单/键盘注入与无障碍审计类用例受本机 macOS 环境限制（微信输入法触发的 testmanagerd 授权弹窗遮挡、本机 XCTest 键注入失效、`accessibilityAudit` 超时），改由 **mac-test CI** 复核：run **49873542267**（提交 `fa73d9c`）61 项 UI 测试全部通过；同时修复了 `SyncEngine.connectForFirmware()` 在 `.ready` 但 client 未收敛时无休眠空转的竞态（`fa73d9c`）。
- **控件高度一致性复核（用户反馈）**：按 `DESIGN_SYSTEM` §2.3/§2.7「同一行按钮、复选、滑块、输入框同高；工具行 24／常规 28／表单 32」逐页核对并修正：
  - 原生 macOS 控件实测：工具行 `Picker.segmented .small` 仅 20px、`.regular` 24px，原生 `DatePicker.field` 仅 24px，`TextField.roundedBorder .small` 21–22px；不能靠外层 `frame` 拉伸；
  - 新增共享组件：`DSSegmentedControl`（工具行分段 h24，选项 h20 + 2px 内边距）、`DSToolTextField`（工具行输入 h24）、`DSDateField`（`NSDatePicker` 无边框 + 自绘 h32 外框）、`DSIconButton.Size.small`（h24）；
  - 用药历史工具栏改用 `DSTabs`（h32／选项 h28）+ `DSDateField`（h32）+ `tall` 按钮（h32）；用药编辑页时间字段用 `DSDateField`、条目删除钮与输入同为 h32、复选行高 24；控制台方向过滤/文本过滤/自定义 hex 改用 `DSSegmentedControl`／`DSToolTextField`（h24），“显示用药帧原文”复选行高 24；设备页刷新图标钮改 `DSIconButton(size: .small)` 匹配 h24 工具行；录音时间编辑行日期/时间字段改 `DSDateField` 与 form 按钮同为 h32；
  - Web 原型 `prototype/medication.html` 同步 `.item-edit-row .btn` 为 32px；应用浅色／深色截图读图确认用药页、编辑页、控制台行内控件高度已对齐。

### 12.8 P5 端到端验收与文档（2026-12-17）

> 环境：2.16 实机（`esp32_s3_touch_amoled_2_16`，`factory-v1`，NVS 24 KB @0x9000）。
> 开发固件由 `firmware/build/p2-2.16`（IDF 5.5.6）构建并刷写（含 RTC 快照缓存修复；BIN 0x205850 字节）；
> 该镜像为 factory 单槽（`ota.supported=false`），OTA busy 4009 由宿主/Sim 覆盖。
> 测试前 2.16 NVS 备份到 `~/beecord-artifacts/nvs-2.16-pre-p5-20261217.bin`
> （SHA-256 `295a9e94c3d7b38f36f810293eae5a67a5bf07fc354be0128be954400bad7d3b`）；
> 2.06 刷机前备份到 `~/beecord-artifacts/nvs-2.06-pre-p5-20261217.bin`
> （SHA-256 `1baaededdef5de697566250633bc987c6c352acfd21970124c370e3c73565d29`）。

#### 12.8.1 T5.1 Sim 故障矩阵

- 新增/补齐同步层用例：`MedicationSyncTests.testBusyAndStorageErrorsKeepDirtyStateForRetry`（4009／4500 保留本机计划与事件待同步，故障清除后重试成功）、`testTimeUntrustedSkipsPutAndKeepsPending`（时间无效/可疑期间拉取与计划对账继续、仅跳过 PUT，恢复后自动重发）、`testPutAfterPendingDeviceEventsPullsAndAcksWithoutLoss`（断连期间设备打卡 + 本机回改合并为唯一胜者）、`testAckLossRecoveryAcksPersistedCursorWithoutNewEvents`（ACK 响应丢失后，下一轮无新事件也补确认已持久化游标）；`SimMedicationTests` 新增 `testReadCommandsStayAvailableWhileBusyOrStorageError` 并显式断言 PUT/拉取不隐式推进 `ackedSeq`；`SimFaults` 新增 `medicationDropAckOnce`。
- 完整 `swift test`：**401 项、12 项按环境跳过、0 失败**；故障矩阵逐行映射见 `TESTING.md` §5。

#### 12.8.2 T5.2 实机全链路（2.16 + Studio）

- 新增长默认跳过活体测试 `MedicationLiveTests`（默认全部 skip；命令与环境变量见 TESTING §7），四阶段共用同一 store 文件，阶段之间用 CLI/REPL 或 NVS 注入改变设备状态。实机执行结果：

| 阶段 | 设备前置 | 结果 |
|---|---|---|
| `primary` | 设备为原 plan v3（2 时段 6 项）、6 条历史事件（maxSeq 8、ackedSeq 3、oldestSeq 3） | 新建 store 拉取 6 条事件并显式 ACK 到 8、采用设备 plan v3（本机无计划）；保存新计划 v4 并经 `MED_STATE`／`MED_PLAN_GET` 校验一致；今日补登 + 回改产出唯一胜者（seq 9→10、ackedSeq=10）；断连重连再次对账幂等（0 push、事件数不变）。5.23 s PASS |
| `conflict-adopt` | CLI 先将设备计划设为 v5（本机 v4） | 检测 `device_newer` 冲突，不自动覆盖本机 v4；`adoptDevicePlan` 后本机与设备 v5 一致，再次对账 synced。8.30 s PASS |
| `conflict-overwrite` | CLI 将设备计划设为 v6（本机 v5） | 冲突不自动覆盖；`overwriteDevicePlan` 提升为 v7（保留本机内容，digest `db2fe81e`）并下发；再次对账 synced。1.72 s PASS |
| `epoch-reset` | 备份后破坏 NVS `bee_med:meta` blob 并写回重启：storeEpoch 1→2、计划 v7 保留、事件清空；09:20 重启时 08:00 时段已过宽限，自动补写 1 条 `missed`（边界时间、auto=true），maxSeq=1 | 对账 `storeEpochChanged`、游标归零全量拉取并 ACK 到 1；本机 7 条历史全部保留（含较新的本机回改，未被 auto missed 覆盖）；重置后本机新补登 PUT 得 seq 2、ackedSeq=2。1.21 s PASS |

- **提醒／稍后／打卡／回改／ACK 纪律**（CLI + REPL 同一串口会话）：
  - plan v8 新增“验收时段”设于下一分钟到点：空闲到点 `promptCount=1`；`med snooze 0` 后 `snoozed=1` 且 `promptCount` 仍为 1；`med taken 0` 后 `buffered/today=2`、`maxSeq=3`、`ackedSeq` 仍为 2，显式 `med ack 3` 后 `ackedSeq=3`。
  - 回改 `med skipped 0 0` → 同键 revision 2、seq=4、`origin=device`、`auto=false`；`ackedSeq` 仍停 3，显式 `med ack 4` 后才到 4。整时段 `med skipped 0` 对已全部终态的时段为 no-op，回改须带 item 下标。
  - 同版本幂等与旧版本拒绝：设备 v10 上重发同版本/同摘要返回 ok；重发 v9 返回 in-payload 4601。
- **时间护栏**：
  - 运行中 `rtc set` +1 小时：tick 置 `timeValid=1 timeSuspect=1`（`MED_STATE` 的 `localDate/localTime` 置空）；`med put` 返回 4603 `time_untrusted`；`time`（TIME_SET）后 `timeSuspect=0`，随后 PUT 成功（seq 5）并 ACK 5。
  - 启动回退：`rtc set` −1 天 + 硬复位 → 启动首拍 `timeSuspect=1`；TIME_SET 恢复。**验收中复现并修复一个竞态**：`TIME_SET` 后 1 s 左右若 1 Hz RTC 快照缓存尚未刷新，时间护栏可能再次读到旧日期并误判为时间跳变（曾观察到 TIME_SET 1.5 s 后仍为可疑）。修复 `rtc_pcf_write` 成功后同步提交快照缓存（临界区 + 写入代号丢弃在途旧读回）并重刷 2.16 后：连续 3 轮“启动回退→可疑→TIME_SET”压测均在恢复后 3 s 内保持 `timeSuspect=0`（无回弹），运行中 +1 小时跳变仍能触发可疑。
  - 实机共享 I²C 偶发：压测期间观察到 1 次 `rtc write failed (ESP_ERR_INVALID_STATE)`（重试成功）与 1 次 `power: sample_once ... read STATUS2` 错误；长期风险保留。
  - 时间无效（RTC 无效/未对时）未做实机注入，依据宿主 `test_time_guard_and_time_set` 与仿真 `med-unset`／`med-time-suspect` 场景。
- **长录打卡（30 分钟）**：plan v9 在“长录测试”时段（测试前设置、到点在录音中）下 `rec start` 后到点：`promptCount=1`，整段日志无 `beep done`（录音静音）；`med taken 0` 后 `buffered=6/today=6 unsaved=1 maxSeq=9`（停录前保持）。约 30 分钟后 `rec stop`：`unsaved=0`，文件 `REC_20261217_093601_E787.OGG` 大小 **9,951,697 B**、88,227 帧、设备计时 **1,764,540 ms**（29 分 24 秒）、`read_errs=0 encode_errs=0`、`crc16=17129`；BLE 下载 9,951,697 字节、214.01 s（45.4 KB/s）、三方 CRC=17129，`tools/ogg_check.py` **2,597 页全部校验通过**。资源：t+604 s `internal free=41,484 B / min=4,972 B`，`med` 栈余量 2,660 B、`buzz_rec` 4,264 B；停录后 `internal free=45,164 B / min=4,972 B`、`psram free=8,074,092 B`。
- **掉电未落盘**：plan v11 新时段 `bbbb…`（due=当前分钟）；`rec start` 后 `med taken 0`：`buffered=6/today=6 unsaved=1 maxSeq=9`（仅内存，日志有 `beep done (tones=2)` 是开录前提示音，见下）。不回停录直接 esptool 硬复位（模拟掉电）重启：`unsaved=0`、`buffered=5/today=5 maxSeq=8 ackedSeq=5`，`MED_STATE`/`MED_EVENTS` 中无 `bbbb…` 事件（`planVersion=11`、`rem promptCount=1` 保留）——未落盘记录如实丢失、不谎报；中断录音经 journal 恢复为 `REC_20261217_100755_85C3.OGG`（53,786 B）。同次重启另有共享 I²C 偶发：`rtc: read time failed` 与 `power: sample_once read PERCENT` 各 1 次，随后恢复。
- **停录一次性提示（双项短录）**：plan v10 时段 `cccc…`（2 项，due=当前分钟前 1 分钟）到点 `promptCount=1`；录音中 `med taken 0 0` → `unsaved=1 / maxSeq=7`；`rec stop` 后 `unsaved=0`，日志依次各出现一次 `ui_toast: show: '已保存'` 与 `ui_toast: show: '已保存录音 · 有待处理的用药提醒'`（计数 1），补 `med taken 0` 处理剩余项后 `maxSeq=8 / buffered=today=5`；录得 `REC_20261217_100704_A912.OGG`（28,648 B／5,040 ms）。
- **隐私验收**：
  - 静态检查：引用用药模型的 Swift 模块限于 BuzzLinkCore/BuzzLink/SimCore/Sync、Studio 用药页与控制台脱敏；`Medication*.swift` 与用药页面无 `URLSession`、云转写或第三方 API 引用。
  - 控制台/导出：`FrameLogBufferTests.testMedicationRedactionFilterAndExportExclusion`、`MedicationUITests.testConsoleRedactionAndExportExcludeMedicationFrames` 覆盖 MED 帧默认脱敏、文本过滤不扫 payload、导出默认排除与仅内存显示原文；P4 CI run 49873542267 的 61 项 UI 测试全绿。
  - 医疗声明：设备 `desk_med.c` 页面页脚与提醒层、Studio `MedicationView.swift:284` 页脚；UI 测试断言空态页脚文案。
  - 本机 UI 定向复跑：本次 SwiftPM 同步改动后，本机以 ABC 输入源跑 `BeecordStudioUITests/MedicationUITests`，5/9 通过、4 项在 app 侧找不到侧栏入口（与 P4 记录的本机运行器环境限制一致；改动未触及 Sidebar/UI 代码）；完整 UI/AX 套件待推送后由 mac-test CI 复核，不记为本机全绿。
- **§7.2 逐项证据索引**（L1＝宿主/SwiftPM，L2＝Sim，L3＝UI 测试，L4＝2.16 实机）：

| §7.2 验收项 | 证据 |
|---|---|
| 重复下发同版本幂等、旧版本 4601、中断重发、写失败保留旧计划、无计划/损坏时 `MED_PLAN_GET` 空计划 | L1 `test_med_proto`／`test_med_store`；L2 `SimMedicationTests.testPlanSetRulesAndGet`；L4 同版本 ok／v9→4601；L2 `testBusyAndStorageErrorsKeepDirtyStateForRetry`（保留重试） |
| 重复拉取/PUT、同键冲突、ACK 丢失、分页中新增、断连重连、PUT 后未拉空即 ACK 不丢、`oldestSeq`/`dropped`、`storeEpoch` 重拉 | L1 合并向量与 `MedicationSyncTests`（`testPullPagingAndAckDiscipline`、`testPutAfterPendingDeviceEventsPullsAndAcksWithoutLoss`、`testAckLossRecoveryAcksPersistedCursorWithoutNewEvents`、`testStoreEpochResetAndDroppedGapWarning`）；L2 `testEventPutMergeAndAckDiscipline`、`testRetentionEvictionPrefersAckedAndProtectsToday`、`testStoreResetBumpsEpochAndClearsEventsKeepsPlan`；L4 `MedicationLiveTests` 四阶段 |
| 断连期间设备打卡与 Studio 回改收敛唯一胜者；设备丢失后 auto missed 不覆盖更早真实打卡 | L1 合并向量、`testPutAfterPendingDeviceEventsPullsAndAcksWithoutLoss`；L4 epoch-reset（auto missed 被本机较新记录覆盖） |
| 历史三层／范围切换／空日遍历／旧版本还原／未记录≠错过／过去补登仅本机／未来日期禁用 | L3 `MedicationUITests`（CI run 49873542267 全绿）；L1 `MedicationStoreTests` |
| 时间无效→对时恢复；可疑→暂停→重新对时；跨窗口；DST 前后；跨时区；跨午夜宽限 | L1 `test_med_model`／`test_med_service`/`MedicationSyncTests.testTimeUntrustedSkipsPutAndKeepsPending`；L2 med 场景与 `testEventPutValidationErrors`（4603）；L4 运行中 +1h 与启动回退恢复 |
| 录音中/暂停中静音、未落盘、停录补写一次提示；系统/OTA/低电/格式化浮层优先 | L1 `test_med_service`；L2 med 场景与 9 条操作流（`reminder-recording`/`paused`/`blocked`/`blocked-power`）；L4 30 分钟长录与掉电测试 |
| 隐私（无外传、云转写/AI 纪要无药物数据、控制台/导出脱敏、医疗声明） | 静态审计；L1 `FrameLogBufferTests`；L3 控制台用例与空态文案；设备/Studio 固定文案 |

- **已知边界（记录，不改写为通过项）**：本轮一次在设备刚启动后下发“已过点”计划并约 0.5 s 内立即 `rec start`，日志显示 `beep done` 晚于 `recording started` 约 6.7 s（`I2S_IF: Pending out channel for in channel running`）；开录前触发但播放延迟的提示音与开录重叠的原因未继续定位，列为后续评估项（可在开录路径等待/取消用药提示音）。正常到点发生在录音中的长录场景整段无 `beep done`。

#### 12.8.3 T5.3 双板回归

- 2.06（IDF 5.4.4，`firmware/build/p2-2.06`）构建成功：`beecord-amoled-2.06.bin` **1,741,232 B**（0x1a91b0），DIRAM **146,743 B（42.94%）**、`.bss` 31,520 B；相对 §12.6 基线 DIRAM +16 B，来自共享 `rtc_pcf.c` 快照缓存同步（`s_clock_mux`+`s_clock_write_gen`）；`nm` 无 `med_service/med_store/med_model/med_proto/desk_med` 业务符号，`strings` 无 `MED_STATE`/`bee_med`/`用药`；共享 `beep.c` 的 `BEEP_EVT_MEDICATION` 枚举与音序表条目随 beep 模块编入（2.06 无调用入口，行为不变）。宿主 32 个程序 clang 与 gcc-16 均 0 失败。
- 2.16（IDF 5.5.6，`firmware/build/p2-2.16`）：`beecord-amoled-2.16.bin` **2,119,760 B**（0x205850），DIRAM **174,963 B（51.19%）**、`.bss` 52,752 B；Sim 62 场景/9 条 med 操作流 PASS；实机见 §12.8.2。
- **2.06 实机冒烟（2026-12-17 补做，通过）**：2.06 板原为 `0.4.1/611`、`ab-v1` 分区；USB 刷入本轮 2.06 factory 构建（bootloader + partition table + app，factory-v1；原 `ab-v1` OTA 链按开发板惯例替换，NVS 未擦除并已备份）。启动后 `heap` internal free 108,428 B／largest 47,104 B、`settings` 与 2 条既有录音（含 23,591,336 B 旧文件）保留、`rtc` 正常；`rec start/stop` 新录 `REC_20261217_102229_02CA.OGG` 23,245 B／4,080 ms／crc16 46809／`read_errs=0 encode_errs=0`；`ble on` 后 CLI `info` 确认 `boardId=esp32_s3_touch_amoled_2_06`、`partitionSchema=factory-v1`、**无 `med` 字段**，`list` 2 条（含新录音 recordingID），下载 23,245 B／104 chunks／CRC 46809 三方一致／0.40 s（56.9 KB/s），`ogg_check.py` 9 页全部通过；开启后空闲 62.5 s 查询 `ble` 为 `state: off / running: no / window: 0s`（按需自动关闭）。`med status` 在 2.06 为 `Unrecognized command`。NVS 已写回备份；启动首次 `rtc` 读取出现一次 `ESP_ERR_INVALID_STATE`，随后连续读取正常（既有共享 I²C 偶发记录）。

#### 12.8.4 T5.4 文档与发布说明

- 已更新：`FIRMWARE.md`（新增“用药提醒（W1）”与 RTC 快照缓存修复/限制）、`ux-design.md`（§2 侧栏 4(+1) 与 §3.7 用药章节）、`ux-desktop-2.16.md`（五导航、W1 已实现、W2/W3 仍隐藏）、`TESTING.md`（§2 规模 401、§5 故障矩阵映射、§7 活体测试与串口纪律）、`CHANGELOG.md` 新增 `[Unreleased]`（Added/Changed/Fixed/Limitations）。
- 发布说明与限制已写入 `CHANGELOG [0.5.0]` 与 §12.8.4：仅 2.16；2.16 共享 I²C／PMIC／RTC 间歇异常与长期可靠性风险保留；用药数据仅本机与设备本地，不进入云转写／AI 纪要（AI 纪要仍未实现）；提示音听辨待确认；长期 NVS 磨损未测。

#### 12.8.5 记录与还原

- NVS 已写回测试前备份（写入后 `read_flash` 复核写入数据 hash 成功）；启动后 `med status`/`rem` 与备份前一致（`storeEpoch=1 planVersion=3 buffered=6 maxSeq=8 ackedSeq=3 oldestSeq=3 dropped=0`、`rem` 归零）；`last_trusted` 因启动自动更新到当前时间（预期写入，回读 NVS 哈希 `d3c15347…` 与静态备份不同）。2.16 开发固件镜像保留（含 RTC 快照缓存修复）。
- 本机临时产物：`/tmp/beecord-med-live/`、`/tmp/t52-*.log` 等仅作现场记录，不入库。
- 2.06 NVS 已写回测试前备份（SHA-256 `1baaeded…`），启动后 `heap`／`settings`／`rtc` 正常；2.06 开发固件镜像保留（factory-v1，原 `ab-v1` OTA 链已替换）。
- SD 卡新增测试录音：2.16 `REC_20261217_093601_E787.OGG`（9,951,697 B）、`REC_20261217_100704_A912.OGG`（28,648 B）、`REC_20261217_100755_85C3.OGG`（53,786 B）及其 `.json` 伴随文件；2.06 新增 `REC_20261217_102229_02CA.OGG`（23,245 B）及 `.json`（测试残留，用户可自行删除；2.06 既有 2 条录音未改动）。

### 12.9 用药页视觉一致性统一（2026-12-17）

> 触发：用户反馈用药提醒页「标题文字大小」「文字与分割线间距」与设备页不一致，并要求审计同类问题。
> 范围（用户拍板）：全量令牌化 + 尽量全部换成 DS 组件（缺失能力先给 DS 扩参数）；改完重拍发布素材并重渲染。

- **根因**：窗口壳在顶部 52pt 画 0.5pt 贯通横线（`App/MainWindow.swift`），标准页头（设备／控制台／录音库）把 `detailTitle` 17/600 放在 h52 行内、副标题块在横线下方、页头固定在滚动区之外；用药页整页在 `ScrollView` 内，标题 22/700、副标题 13、`VStack(spacing: 4)`，未预留 52pt 标题栏，横线切在标题与副标题之间。审计另发现用药页 5 个文件约 150 处硬编码样式（仅 1 处 `FontToken`、0 处 `Space`），自定义按钮／徽标／输入框／遮罩／空态与 DS 组件度量不一致。
- **规范与原型先行**：`DESIGN_SYSTEM.md` 升 v1.37（§1.2/§2.1 页头统一为 h52 标题栏 + `detailTitle` 17/600、副标题在横线下方、页头固定在滚动区外；`pageTitle` 22/700 标注 Mac 页头不再使用；§6 新增规则 15 禁止自绘页头、规则 16 优先复用 DS 组件）；`ux-design.md` §3.7 补页头规范；本文件 Studio 基线改为新标准；`prototype/medication.html` 页头改 52pt 标题栏 + 17/600 + 横线下方副标题 + 标题栏右侧连接点。
- **DS 组件扩展（只增参数，不改既有默认）**：`DSButton` 新增 `amber`／`dangerFill`／`dangerSecondary` 样式、`help`、`showsFocusRing`（默认关闭）；新增 `DSFormTextField`（h32、错误态红框、焦点环）；`DSMenuButton` switch 补全新 case。`.help` 仅在传入 `help` 时挂载，避免给设备／录音库／控制台既有按钮加空提示；既有分支的字号、内边距、高度、圆角、按下态均未改动。
- **用药页改造**：`MedicationView` 页头移出 `ScrollView`（标题 `detailTitle` + h52、连接状态点 `Metrics.statusDotSize` + `caption` 在标题栏右侧、副标题 `control` + 垂直 `s3`），内容内边距改 `s5`/`s4`；`MedicationComponents` 删除自定义按钮／徽标／文本框，横幅、区块标签、弹窗遮罩（`ColorToken.scrim` + `DSPanel`）保留并令牌化；`MedicationEditorView`／`MedicationHistoryView`／`MedicationDialogs` 约 150 处字号／间距／圆角／透明度归一令牌，`.cardStyle()` 改 `DSPanel`，按钮／徽标／输入框改 DS 组件，10pt 说明文字提到 11pt `caption`。AX 标识 `medication.*` 全部不变。
- **历史空态保留自定义块**（`emptyStateTitle` + `body`）：`MedicationUITests` 以 `waitForElementTextEqual("medication.history.emptyTitle", …)` 断言 id 挂在标题 Text 上，改 `EmptyStateView` 会破坏断言。
- **验证**：`swift test`（BuzzLink）401 项、12 项按环境跳过、0 失败；`xcodebuild build -scheme BeecordStudio` 成功（含 `.help` 按需挂载微调后的复编）；本机 `BeecordStudioUITests/MedicationUITests` 9 项全部通过（在微调前执行；微调只影响未传 `help` 的按钮在悬停时的空提示，静态判断无视觉差异）；浅色／深色截图逐张读图核对（标题 17/600 位于 52pt 标题栏、副标题在横线下方、贯通横线唯一、卡片 r12、按钮 28/24 高与 12pt、徽标 10pt、弹窗遮罩与圆角）。设备／录音库／控制台页默认外观以 DS diff 静态复核为准，其截图回归与完整 UI/AX 套件待推送后由 mac-test CI 复核，不记为本机全绿。
- **素材重拍**：11 张 `docs/images/studio-medication-*.png` 改用 UI 测试模拟设备（BCD-DEMO、示例药品名）窗口截图重拍（2280×1360，无需脱敏）；`docs/images/med-gallery.png` 与 `docs/images/desktop-2.16-gallery.png` 重渲染，与 `docs/beecord/waveshare-upload-05/gallery-06-medication.png`、`gallery-05-desktop-ui.png` 逐字节一致。

### 12.10 2.16 提醒浮层熄屏无响应修复（2026-12-18）

> 触发：用户反馈 2.16 用药提醒已显示，但点击按钮多次无响应，稍后点击才恢复。

- **根因**：2.16 `screen_pwr_init(lv_layer_top(), …)` 在系统/提醒/OTA 等 `layer_top` 浮层创建前就创建了全屏黑层；30 秒自动熄屏时 `screen_pwr_set_on(false)` 只隐藏显示黑层并禁用触摸 indev，黑层仍在浮层下方。提醒浮层晚于黑层创建、最终 z 序在上，结果屏幕仍显示提醒浮层，但触摸已被禁用。原 `desk_med_overlay_render()` 只在隐藏→显示跳变时点亮屏幕，重提/稍后到点不会穿透点亮。另修复 `find_prompt_locked()` 未跳过稍后中记录导致 `prompt_active` 与仿真不一致。
- **修复**：`screen_pwr_set_on(false)` 显示黑层时调用 `lv_obj_move_foreground(s_black)` 将黑层提到 `layer_top` 最前，确保熄屏时所有浮层被覆盖且触摸禁用；`desk_med_overlay_render()` 跟踪提醒槽位/`prompt_count`/`prompt_extra_count` 变化，提醒事件到达时即使已可见也调用 `screen_pwr_set_on(true)` 点亮并恢复 indev；`find_prompt_locked()` 对 `snooze_until_ms > 0` 的提醒与 carry 跳过提示。
- **验证**：`make -C firmware/test_host test` 全通过（`test_med_service` 283 checks）；`make -C firmware/sim BOARD=desk flows` 与 `BOARD=watch flows` 通过；2.16 以 OTA 生产签名密钥构建并写入 `ota_1`（生产 `ota_0` / NVS 备份到 `~/beecord-artifacts/partition-table-2.16-20261218-pre-medfix.bin`、`nvs-2.16-20261218-pre-medfix.bin`、`otadata-2.16-20261218-pre-medfix.bin`）。实机 23:22:23 手动 `screen off`，BLE 下发 plan v18 两个连续分钟时段后：23:23:01 自动 `screen on`、23:23:32 自动 `screen off`、23:24:01 再次 `screen on`、23:24:32 自动 `screen off`；测试后 NVS 已写回备份，plan v17 与事件保留。修复已随 0.5.2 / build 614 发布；2.16 与 2.06 均完成 0.5.1 → 0.5.2 真实 BLE OTA（2.16 为 `ota_0 / 614 / idle`，plan v17 与事件保留），按钮点击的日常复核仍待用户在下一次提醒时确认。

### 12.11 用药事件序号回退游标修复（2026-12-19）

- **现象**：2.16 与 Studio 已通过蓝牙连接，但设备上 2 条 12-18 23:04“睡前”已服用记录一直不同步到 Studio。
- **根因**：设备事件存储回到旧快照（`storeEpoch=1` 未变，`maxSeq=2, oldestSeq=1, ackedSeq=0`），而 Studio 本机该设备 `sinceSeq=17, lastAckedSeq=17`。`MedicationSync` 原实现只处理 `storeEpoch` 变化，未按协议 §3.3 检测 `maxSeq < sinceSeq`，从 17 之后拉取始终为空。
- **修复**：`MedicationSync` 检测 `maxSeq < sinceSeq` 时归零本机游标并从 `oldestSeq - 1` 重拉（保留本机历史，复用“设备上的用药记录被重置过”提示）；`oldestSeq > sinceSeq + 1` 时同样从 `oldestSeq - 1` 重拉并告警；新增 `testCursorRewindWhenDeviceSequenceRollsBackWithoutEpochChange`。
- **验证**：`swift test` 407 项通过（12 项跳过），`xcodebuild build -scheme BeecordStudio` 成功；修复前已备份 Studio 状态并临时重置本机游标，应用重连后拉回 2 条记录（本机事件 13→15，`sinceSeq=2, lastAckedSeq=2`）。修复已随 Studio 0.5.3 / build 16 发布并完成 Sparkle 生产升级验收。
