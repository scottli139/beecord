#!/usr/bin/env bash
# Beecord 手表 UI 字体子集生成脚本（M5.1，词表法）。
#
# 产物（入仓，构建不依赖 node/网络）：
#   main/ui/fonts/ui_font_cjk10.c    思源黑体 CN Regular 10px（tiny：状态小件标签/弱装饰文本）
#   main/ui/fonts/ui_font_cjk11.c    思源黑体 CN Regular 11px（caption：列表副标题/页面弱提示）
#   main/ui/fonts/ui_font_cjk12.c    思源黑体 CN Regular 12px（callout：状态栏/键值行/Toast）
#   main/ui/fonts/ui_font_cjk13.c    思源黑体 CN Regular 13px（body：列表/正文）
#   main/ui/fonts/ui_font_cjk13b.c   思源黑体 CN Bold    13px（bodyStrong：卡片/告警标题，代 600）
#   main/ui/fonts/ui_font_cjk14.c    思源黑体 CN Regular 14px（subtitle：表盘日期/次按钮）
#   main/ui/fonts/ui_font_cjk15b.c   思源黑体 CN Bold    15px（title：页面标题/小件值，代 600）
#   main/ui/fonts/ui_font_cjk16.c    思源黑体 CN Regular 16px（2.16 桌面正文，§3B）
#   main/ui/fonts/ui_font_cjk16b.c   思源黑体 CN Bold    16px（2.16 桌面强调，§3B）
#   main/ui/fonts/ui_font_med16.c    思源黑体 CN Regular 16px（2.16 放大动态用药文案，§3B）
#   main/ui/fonts/ui_font_cjk18b.c   思源黑体 CN Bold    18px（2.16 桌面页面/浮层标题，§3A）
#   main/ui/fonts/ui_font_brand25.c  思源黑体 CN Bold    25px（关于页品牌字，"Becord" 子集）
#   main/ui/fonts/ui_font_num56.c    Montserrat Light  56px（timer：录音计时，数字+冒号+连字符）
#   main/ui/fonts/ui_font_num64.c    Montserrat Light  64px（display：表盘时间，数字+冒号+连字符）
#
# 用法：bash gen.sh   （依赖 node>=18 与离线缓存 lv_font_conv@1.5.3；首次自动下载字体源到 vendor/）
set -euo pipefail

GEN_DIR="$(cd "$(dirname "$0")" && pwd)"
VENDOR="$GEN_DIR/vendor"
OUT_DIR="$GEN_DIR/../../main/ui/fonts"
CHARSET_FILE="$GEN_DIR/charset.txt"

# npm 字体包（上游均为 OFL 许可；本机 GitHub raw 直连不可用，npm registry 稳定可达。
# 上游 canonical 源见 README.md 的 license 注记）
NPM_SHANS_PKG="@fontpkg/source-han-sans@2.5.2"   # Source Han Sans（= 思源黑体，Adobe/Google 同源）
NPM_MONTS_PKG="@expo-google-fonts/montserrat@0.4.2" # Montserrat（Google Fonts 同款静态实例）
SHANS_REG="SourceHanSans-Regular.otf"
SHANS_BOLD="SourceHanSans-Bold.otf"
MONTS_LIGHT="Montserrat_300Light.ttf"

mkdir -p "$VENDOR" "$OUT_DIR"

# ---------- 1. 下载字体源（幂等，已存在则跳过） ----------
fetch_pkg() { # $1=npm 包标识  $2=要提取的文件（相对包内路径，可多个）
    local pkg="$1"; shift
    if [ -f "$VENDOR/$1" ]; then return 0; fi
    echo ">> 下载 $pkg"
    local tmp; tmp="$(mktemp -d)"
    (cd "$tmp" && npm pack "$pkg" --silent >/dev/null)
    local tgz; tgz="$(ls "$tmp"/*.tgz | head -1)"
    for f in "$@"; do
        tar xzf "$tgz" -C "$tmp" "package/$f"
        cp "$tmp/package/$f" "$VENDOR/$(basename "$f")"
    done
    rm -rf "$tmp"
}

[ -f "$VENDOR/$SHANS_REG" ] && [ -f "$VENDOR/$SHANS_BOLD" ] || \
    fetch_pkg "$NPM_SHANS_PKG" "$SHANS_REG" "$SHANS_BOLD"
[ -f "$VENDOR/$MONTS_LIGHT" ] || \
    fetch_pkg "$NPM_MONTS_PKG" "300Light/$MONTS_LIGHT"

# ---------- 2. 词表 = charset.txt 去重 + ASCII 可打印区 ----------
# 去掉注释与空白行，逐字去重（python3 保证 Unicode 按码点处理）
CHARS="$(python3 - "$CHARSET_FILE" <<'PY'
import sys
text = open(sys.argv[1], encoding="utf-8").read()
chars = set()
for line in text.splitlines():
    line = line.split("#", 1)[0]
    chars.update(line.strip())
chars.update(chr(c) for c in range(0x20, 0x7F))  # ASCII printable
print("".join(sorted(chars)))
PY
)"
echo ">> 词表字符数: ${#CHARS}"

# ---------- 3. 子集化生成 ----------
conv() { # $1=源字体 $2=字号 $3=产物名 $4=词表 $5=bpp（默认4；med13 与仓内基线一致用2）
    local bpp="${5:-4}"
    echo ">> $3 (bpp=$bpp)"
    local rel_font rel_out
    rel_font="tools/font_gen/vendor/$(basename "$1")"
    rel_out="main/ui/fonts/$3.c"
    (cd "$GEN_DIR/../.." && npx --offline --yes lv_font_conv@1.5.3 \
        --font "$rel_font" --size "$2" --bpp "$bpp" --format lvgl --no-compress \
        --symbols "$4" \
        --output "$rel_out")
}

conv "$VENDOR/$SHANS_REG"   10 ui_font_cjk10  "$CHARS"
conv "$VENDOR/$SHANS_REG"   11 ui_font_cjk11  "$CHARS"
conv "$VENDOR/$SHANS_REG"   12 ui_font_cjk12  "$CHARS"
conv "$VENDOR/$SHANS_REG"   13 ui_font_cjk13  "$CHARS"
conv "$VENDOR/$SHANS_BOLD"  13 ui_font_cjk13b "$CHARS"
conv "$VENDOR/$SHANS_REG"   14 ui_font_cjk14  "$CHARS"
conv "$VENDOR/$SHANS_BOLD"  15 ui_font_cjk15b "$CHARS"
# 2.16 桌面：正文 16/400（§3B）、页面/浮层标题 18/600（§3A）
conv "$VENDOR/$SHANS_REG"   16 ui_font_cjk16  "$CHARS"
conv "$VENDOR/$SHANS_BOLD"  16 ui_font_cjk16b "$CHARS"
conv "$VENDOR/$SHANS_BOLD"  18 ui_font_cjk18b "$CHARS"
# 关于页品牌字 "Beecord"：仅所需字母子集，体积可忽略
conv "$VENDOR/$SHANS_BOLD"  25 ui_font_brand25 "Becord"

# 2.16 用药提醒动态文案（时段名/药品名/剂量为用户输入）：GB2312 一级字 + UI 词表
MED_CHARS="$(python3 -c "import sys; t=open(sys.argv[1],encoding='utf-8').read(); c=set(); [c.update(l.split('#',1)[0].strip()) for l in t.splitlines()]; c.update(chr(x) for x in range(0x20,0x7F)); print(''.join(sorted(c)))" "$GEN_DIR/charset_med.txt")"
conv "$VENDOR/$SHANS_REG"   13 ui_font_med13  "$MED_CHARS" 2 # 与已入库基线一致保持 2bpp，避免体积翻倍
conv "$VENDOR/$SHANS_REG"   16 ui_font_med16  "$MED_CHARS"

# 大数字覆盖计时数字、冒号与未对时占位符连字符
NUM_CHARS="0123456789:-"
conv "$VENDOR/$MONTS_LIGHT" 56 ui_font_num56 "$NUM_CHARS"
conv "$VENDOR/$MONTS_LIGHT" 64 ui_font_num64 "$NUM_CHARS"
# W2 电源/体检大数字与斜率（仅 2.16 desk_pwr 引用）：数字、:/%/./- 与 mV/min 单位字母；比例字形保留不跑 tabularize
NUM_PWR_CHARS="0123456789 :%.-mV/in"
conv "$VENDOR/$MONTS_LIGHT" 36 ui_font_num36 "$NUM_PWR_CHARS"

# Montserrat 源字体是比例数字：统一 0–9 advance 并将原始字形居中，避免时间/计时跳动。
python3 "$GEN_DIR/tabularize.py" "$OUT_DIR/ui_font_num56.c" "$OUT_DIR/ui_font_num64.c"

# lv_font_conv 会在末尾保留额外空行，统一为单个换行以通过新增文件的 diff 检查。
python3 - "$OUT_DIR"/ui_font_*.c <<'PY'
from pathlib import Path
import sys

for name in sys.argv[1:]:
    path = Path(name)
    path.write_text(path.read_text(encoding="utf-8").rstrip("\n") + "\n", encoding="utf-8")
PY

echo ">> 完成，产物："
ls -l "$OUT_DIR"/ui_font_*.c
echo ">> C 源文本总体积: $(du -ck "$OUT_DIR"/ui_font_*.c | tail -1 | cut -f1) KB（仅清单参考；发布预算以目标 bin 与分区槽余量为准）"
