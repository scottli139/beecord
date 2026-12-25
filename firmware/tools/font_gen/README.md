# font_gen —— 手表 UI 字体子集生成（词表法）

LVGL 字体生成流水线。手表 Flash 资源紧张，中文按 **UI 文案词表 + ASCII 可打印区**
子集化（DESIGN_SYSTEM §1.2；M5_PLAN D7 决策，"常用 GB2312 字"收敛为逐子步收集的词表），
生成物为 `lv_font_conv` 输出的 LVGL v9 字体 C 表，**入仓到 `main/ui/fonts/`，
固件构建不依赖 node/网络**。

## 产物

| 文件 | 源字体 | 字号/字重 | 用途（theme.h 宏） |
|---|---|---|---|
| `ui_font_cjk10.c` | 思源黑体 CN Regular | 10/400 | `FONT_TINY`——状态小件标签、弱装饰文本 |
| `ui_font_cjk11.c` | 思源黑体 CN Regular | 11/400 | `FONT_CAPTION`——列表副标题、页面弱提示 |
| `ui_font_cjk12.c` | 思源黑体 CN Regular | 12/400 | `FONT_CALLOUT`——状态栏、横幅、键值行、设置值、Toast |
| `ui_font_cjk13.c` | 思源黑体 CN Regular | 13/400 | `FONT_BODY`——列表、正文 |
| `ui_font_cjk13b.c` | 思源黑体 CN Bold | 13/700 | `FONT_BODY_STRONG`——卡片标题、告警标题（代设计 13/600） |
| `ui_font_cjk14.c` | 思源黑体 CN Regular | 14/400 | `FONT_SUBTITLE`——表盘日期、次按钮文字 |
| `ui_font_cjk15b.c` | 思源黑体 CN Bold | 15/700 | `FONT_TITLE`——页面标题、状态小件值（代设计 16/600，无对应字重） |
| `ui_font_num56.c` | Montserrat Light | 56/300 | `FONT_TIMER`——录音计时（数字+冒号+连字符） |
| `ui_font_num64.c` | Montserrat Light | 64/300 | `FONT_DISPLAY`——表盘时间（数字+冒号+连字符） |
| `ui_font_num36.c` | Montserrat Light | 36/300 | W2 电源主页电量与体检倒计时/斜率大字（仅 2.16 引用；字符集 `0-9:%.-mV/in` 与空格，比例字形不做等宽居中） |

参数：bpp=4（抗锯齿灰度，`med13` 为 2bpp）；`num56/64` 含 `0-9:-`（连字符用于未对时占位），`num36` 含 `0123456789 :%.-mV/in`；中文共享 `cjk*` 共用 `charset.txt` 词表。`gen.sh` 的 `conv` 在 `firmware/` 目录用 `tools/font_gen/vendor/...` 与 `main/ui/fonts/...` 相对路径调用 `lv_font_conv`，生成物 `Opts` 注释不含本机绝对路径；重跑全量后 `med13` 若仅末尾空行差异可还原基线。

## 用法

```bash
bash beecord/firmware/tools/font_gen/gen.sh
```

依赖：node ≥18（`npx` 自动取 `lv_font_conv`）。字体源自动下载并缓存到 `vendor/`
（不入库）。新增 UI 文案时：把新汉字补进 `charset.txt` → 重跑 `gen.sh`。
体积超标（目标 <200KB 二进制）时裁剪词表到必要字符。

## 字体来源与许可

- **思源黑体 CN（Source Han Sans）**：Adobe/Google 联合开发，本工具经 npm 包
  `@fontpkg/source-han-sans@2.5.2` 取得静态 OTF（canonical 源：
  <https://github.com/adobe-fonts/source-han-sans> releases）。
  许可：**SIL Open Font License 1.1**——可自由使用/嵌入/再分发（含二进制），
  保留版权与许可声明即可。
- **Montserrat**：Julieta Ulanovsky 等，本工具经 npm 包
  `@expo-google-fonts/montserrat@0.4.2` 取得静态 TTF（canonical 源：
  <https://github.com/google/fonts> `ofl/montserrat`，当前为可变字体，
  上游历史提交保留静态字重）。
  许可：**SIL Open Font License 1.1**。

两款字体均为 OFL，固件二进制嵌入与开源仓再分发无合规障碍。

## 缺字防护（M5.3 起）

`make -C test_host fontcheck`（已挂进 `make test`）扫描 `main/ui/*.c`、
`main/ui/desktop/*.c` 以及 W2 上屏模型/桥文件 `sys/pwrw_{model,review,test,bridge_esp}.c`
字符串字面量中的非 ASCII 字符，对 `charset.txt` 词表做比对；同时直接检查
`num56/num64` 生成物包含 `0-9:-`，防止未对时占位符缺字。缺字即报错。
新增 UI 文案忘补字符集会在构建期被拦下（DESIGN_SYSTEM 防跑偏规则 14）。
