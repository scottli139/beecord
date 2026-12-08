# Beecord 编码标准（Coding Standards）

> 状态：**v1.0 定稿**（2026-10-14）。适用于本仓库全部代码与文档：**所有贡献者（人类与 AI）同等遵守**。
> 测试相关要求另见 [`TESTING.md`](TESTING.md)；视觉与 AX 规则见 [`DESIGN_SYSTEM.md`](DESIGN_SYSTEM.md)。

## 1. 通用原则

1. **正确性 > 简洁 > 技巧**。不为了少几行引入理解成本；与所在文件的既有风格保持一致。
2. **标识符英文，注释与文档中文**。公共 API 的文档注释写"契约"（参数/返回/错误/线程模型），
   不写复述代码的注释；历史、原因、出处交给 git 提交信息。
3. **无魔法数**：协议常量集中 `BuzzLinkConstants`（Swift）/ `buzz_proto.h`（C）；
   设计常量集中 `DesignTokens`（Swift，值取自 DESIGN_SYSTEM §1）。
4. **依赖先评审**：新增或升级三方依赖（含 SwiftPM 包、IDF 组件、原生运行时）先开 issue 讨论。
   已落地例外包括 ESP-IDF 官方组件仓库的锁定组件，以及本地转写使用的 sherpa-onnx 2.0.3
   与其 ONNX Runtime（见 `tools/asr-bridge/` 和 `THIRD_PARTY_NOTICES.md`）。whisper.cpp 尚未接入，
   不得把规划中的候选写成现有依赖。
5. **合规红线**：本仓库是独立开源项目——不得提交任何第三方商业产品的商标、
   专有协议常量、二进制产物或逆向工程产物；不得提交密钥、证书、个人数据、录音样本
   （合成测试样本除外）。
6. **构建产物与本地文件不入库**：`build/`、`DerivedData/`、`.DS_Store`、模型文件、
   大于 5MB 的二进制（确有必要先讨论）。

## 2. Swift（apps/mac，Swift 6，macOS 15+）

- **并发**：开启严格并发检查；UI 状态用 `@Observable`（不混用 `ObservableObject`）；
  异步一律 `async/await` + 结构化并发，BLE/IO 回调统一桥接为 `AsyncStream`，禁止散养 `Task`。
- **类型**：`struct` 优先；`class` 仅用于引用语义或框架要求。访问级别最小化——
  仅 SDK 公开 API 标 `public`，其余默认 `internal`。
- **命名**：类型 `UpperCamelCase`，成员 `lowerCamelCase`，布尔 `is/has/should` 前缀；
  协议名按能力命名（`FrameParsing`），不用 `I` 前缀。
- **错误处理**：可失败路径用 `throws` + 具名 `Error` 枚举（带 `LocalizedError` 描述）；
  **禁止** `try!`、`!` 强解包、数组越界硬编码（测试代码与 XCTest 断言除外）。
- **日志**：`os.Logger` 分级（`.debug/.info/.error`），禁止向仓库提交 `print`。
- **SwiftUI 视图**：单一职责，单文件超 150 行考虑拆分；样式只取 `DesignTokens`，
  不内联颜色/字号/间距字面量。
- **SwiftUI 布局**：复用组件内部禁 `.frame(maxWidth/maxHeight: .infinity)` 贪婪扩张
  （扩张归调用点）；页面骨架与对齐规则见 DESIGN_SYSTEM §2.1；
  布局/样式改动必做 TESTING §4.5 截图自检。
- **Result-builder 陷阱**（2026-10-18 实录，CI run 39052743715）：`App.body`/`SceneBuilder`
  等多语句 builder 体内加 `let` 语句后**不得顺手写显式 `return`**——return 之后的场景
  表达式成为不可达代码（编译仅 warning 不拦构建），`Settings` 等场景会静默不注册。
  写法：注入用 `let _ = ...`，场景全部保持平列表达式、无 return。review 检查点。
- **AX 强制**：所有可交互控件必须 `.accessibilityIdentifier`，命名遵守
  DESIGN_SYSTEM §4 R1-R8；**没有 AX id 的交互控件视为未完成**。
- **格式**：4 空格缩进（Xcode 默认）；文件头不写作者/日期注释块；`// MARK: -` 分区适度。

## 3. C（firmware，C11，ESP-IDF v5.4）

- **组件结构**：遵循 IDF 组件布局（`CMakeLists.txt` + `include/` + 源文件）；公开头文件
  用 `buzz_` 前缀 + include guard + `extern "C"` 包裹。
- **命名**：函数/变量 `snake_case`，宏与枚举值 `UPPER_SNAKE_CASE`，类型 `_t` 结尾。
- **协议层硬件无关**：`main/proto/` 下代码**禁止 include 任何 `esp_*` 头文件**，
  不调用 IDF API——必须能在 macOS 宿主用 gcc/clang 编译跑单测（见 TESTING.md L1）。
- **内存**：音频采集、BLE 回调与 UI 渲染路径零 `malloc`；仅非实时 buzz 服务任务的
  `file_index` 重建可经注入分配器扩容（目标侧 PSRAM），失败必须显式报错。其余运行路径启动期
  完成分配；禁递归（栈深受限）；缓冲区长度显式传递。
- **错误码**：组件内统一返回 `esp_err_t` 风格（`BUZZ_OK = 0`，负值为错）。
- **警告**：`-Wall -Wextra` 零警告；格式化以仓库根 `.clang-format` 为准（提交前执行）。

## 4. Python（tools/，3.11+）

PEP 8；公共函数带 type hints；stdlib 优先，三方依赖写入 `requirements.txt` 并说明用途。

## 5. 文档与插图

- 设计文档中文；Markdown 表格优先于长段落（协议字段、命令集等）。
- **禁止 ASCII 示意图**：需要架构/时序/流程图时，写图源（Graphviz `.dot` / HTML），
  渲染 PNG 后用 ReadMediaFile 读回检查（无乱码/截断/重叠）才定稿；图源与 PNG 同目录保存，
  文档用相对路径引用。

## 6. Git 提交

- 提交信息**英文**、祈使句（`Add frame reassembly`）；一个提交只做一件事；
  正文（可选）说明 *why*，不复述 *what*。
- 提交前自检：按 TESTING.md §2 的变更范围完成检查；代码编译零警告、相关测试通过，
  改动涉及的设计文档已同步。纯文档/图片不跑产品自动化测试，但必须完成链接/素材渲染与读图、
  文件引用和 `git diff --check`。

## 7. 完成定义（Definition of Done）

一项改动算"完成"当且仅当：

1. 涉及代码时构建通过、零警告（Swift 严格并发检查无新告警）；纯文档/图片无额外构建要求；
2. 按 TESTING.md §2 完成对应验证；新增/变更逻辑有对应测试且全部通过，纯文档/图片以链接、
   素材渲染读图和文件引用检查作为验收；
3. 涉及 UI 的改动：AX id 齐全、DESIGN_SYSTEM 无冲突；
4. 涉及协议/设计的改动：对应规范文档已同步更新；
5. 不违反 §1.5/§1.6 红线。
