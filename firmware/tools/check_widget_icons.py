#!/usr/bin/env python3
"""零第三方依赖校验贴纸 RGB565A8 生成物：尺寸/字节数/stride、源 SVG SHA-256 与 HTML <symbol> 一致性。

挂入 firmware/test_host/Makefile，在 CI 与 make test 中自动拦截源改动后忘重新生成的问题。
"""
from pathlib import Path
import hashlib
import re
import sys

ROOT = Path(__file__).resolve().parents[2]
ICON_DIR = ROOT / "docs" / "prototype" / "icons"
HTML_PROTO = ROOT / "docs" / "prototype" / "desktop-2.16.html"
C_PATH = ROOT / "firmware" / "main" / "ui" / "desktop" / "widget_icons.c"
H_PATH = ROOT / "firmware" / "main" / "ui" / "desktop" / "widget_icons.h"

EXPECTED = [
    ("st_med_40", "st-med.svg", 40, 40),
    ("st_med_done_40", "st-med-done.svg", 40, 40),
    ("st_hanoi_40", "st-hanoi.svg", 40, 40),
    ("st_hanoi_won_40", "st-hanoi-won.svg", 40, 40),
    ("st_crown_40", "st-crown.svg", 40, 40),
    ("st_crown_28", "st-crown.svg", 28, 28),
    ("st_crown_18", "st-crown.svg", 18, 18),
    ("st_crown_perfect_40", "st-crown-perfect.svg", 40, 40),
    ("st_crown_perfect_28", "st-crown-perfect.svg", 28, 28),
    ("st_crown_perfect_18", "st-crown-perfect.svg", 18, 18),
    ("st_metro_40", "st-metro.svg", 40, 40),
    ("st_power_40", "st-power.svg", 40, 40),
]


def main():
    if not C_PATH.exists() or not H_PATH.exists():
        print("widget_icons.c/.h 不存在，请先运行 firmware/tools/gen_widget_icons.py", file=sys.stderr)
        return 1
    c = C_PATH.read_text(encoding="utf-8")
    h = H_PATH.read_text(encoding="utf-8")
    html_text = HTML_PROTO.read_text(encoding="utf-8")
    errors = []

    src_map = {}
    for m in re.finditer(r"/\* SRC name=(\S+) file=(\S+) size=(\d+)x(\d+) sha256=([0-9a-f]{64}) bytes=(\d+) \*/", c):
        name = m.group(1)
        if name in src_map:
            errors.append(f"重复 SRC 记录: {name}")
        src_map[name] = (m.group(2), int(m.group(3)), int(m.group(4)), m.group(5), int(m.group(6)))

    total_bytes = 0
    for name, svg_file, w, hgt in EXPECTED:
        want_bytes = w * hgt * 3
        total_bytes += want_bytes
        rec = src_map.get(name)
        if rec is None:
            errors.append(f"缺少 SRC 记录: {name}")
            continue
        r_file, rw, rh, sha, nbytes = rec
        svg_path = ICON_DIR / svg_file
        if not svg_path.exists():
            errors.append(f"源 SVG 不存在: {svg_file}")
            continue
        actual_sha = hashlib.sha256(svg_path.read_bytes()).hexdigest()
        if (r_file, rw, rh, nbytes) != (svg_file, w, hgt, want_bytes):
            errors.append(f"{name} SRC 元数据不符: {rec}")
        if sha != actual_sha:
            errors.append(f"{name} 源 SVG 已修改但像素未重新生成（sha256 不符）")
        if want_bytes != w * hgt * 3:
            errors.append(f"{name} 预期字节数公式错误")

        arr_m = re.search(r"static const uint8_t s_map_" + re.escape(name) + r"\[\] = \{(.*?)\};", c, re.S)
        if not arr_m:
            errors.append(f"缺少像素数组: {name}")
        else:
            body = arr_m.group(1)
            hexes = re.findall(r"0x[0-9a-fA-F]{2}", body)
            stripped = re.sub(r"0x[0-9a-fA-F]{2}|[\s,]", "", body)
            if stripped:
                errors.append(f"{name} 数组含非十六进制字面量内容")
            if len(hexes) != want_bytes:
                errors.append(f"{name} 数组元素数 {len(hexes)} != {want_bytes}")

        dsc_m = re.search(r"const lv_image_dsc_t wicon_" + re.escape(name) + r" = \{(.*?)\n\};", c, re.S)
        if not dsc_m:
            errors.append(f"缺少 lv_image_dsc_t 描述符: {name}")
        else:
            d = dsc_m.group(1)
            def field_i(key):
                fm = re.search(r"\." + key + r"\s*=\s*(\d+)", d)
                return int(fm.group(1)) if fm else None
            if "LV_COLOR_FORMAT_RGB565A8" not in d or "LV_IMAGE_HEADER_MAGIC" not in d:
                errors.append(f"{name} header.cf/magic 不正确")
            if (field_i("w"), field_i("h"), field_i("stride"), field_i("data_size")) != (w, hgt, w * 2, want_bytes):
                errors.append(f"{name} 描述符字段尺寸不符")
            if f".data = s_map_{name}" not in d:
                errors.append(f"{name} 描述符 .data 指针不匹配")
        if f"extern const lv_image_dsc_t wicon_{name};" not in h:
            errors.append(f"{name} 头文件 extern 声明缺失")

        stem = svg_file[:-4]
        svg_text = svg_path.read_text(encoding="utf-8").strip()
        sm = re.match(r"^<svg[^>]*>(.*)</svg>$", svg_text, re.S)
        sym_m = re.search(r'<symbol id="' + re.escape(stem) + r'" viewBox="[^"]+">(.*?)</symbol>', html_text, re.S)
        if not sm or not sym_m or sm.group(1) != sym_m.group(1):
            errors.append(f"{svg_file} 与 desktop-2.16.html 中 <symbol> 内容不一致")

    extra_src = set(src_map) - {x[0] for x in EXPECTED}
    if extra_src:
        errors.append("存在未声明的额外 SRC 资产: " + ",".join(sorted(extra_src)))

    if errors:
        for e in errors:
            print("widget icon check FAIL:", e, file=sys.stderr)
        return 1
    print(f"贴纸资产检查通过（{len(EXPECTED)} 项 RGB565A8 图像、合计 {total_bytes} B，尺寸/字节数/SHA-256/SVG 同源一致）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
