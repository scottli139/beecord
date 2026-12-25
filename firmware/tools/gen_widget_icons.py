#!/usr/bin/env python3
"""开发者手动运行：把 docs/prototype/icons/ 贴纸 SVG 渲染并生成 RGB565A8 静态 lv_image_dsc_t 数组（入仓）。

生成物入仓后，固件构建与 CI 不运行本脚本（只运行零依赖校验脚本 check_widget_icons.py）。
数据布局按 LVGL 9 源码核实为平面分离：前 w*h*2 字节小端 RGB565 色图（stride=w*2），后 w*h 字节 A8 掩码。
"""
import base64
import hashlib
import html
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
ICON_DIR = ROOT / "docs" / "prototype" / "icons"
HTML_PROTO = ROOT / "docs" / "prototype" / "desktop-2.16.html"
OUT_DIR = ROOT / "firmware" / "main" / "ui" / "desktop"

ASSETS = [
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


def find_chrome():
    env = os.environ.get("CHROME_BIN")
    if env and Path(env).exists():
        return env
    candidates = [
        "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
        shutil.which("google-chrome") or "",
        shutil.which("chromium") or "",
        shutil.which("chromium-browser") or "",
    ]
    for c in candidates:
        if c and Path(c).exists():
            return c
    raise SystemExit("找不到 Chrome／Chromium（可用环境变量 CHROME_BIN 指定）")


def check_symbol_sources():
    html_text = HTML_PROTO.read_text(encoding="utf-8")
    for _name, svg_file, _w, _h in ASSETS:
        stem = svg_file[:-4]
        svg_text = (ICON_DIR / svg_file).read_text(encoding="utf-8").strip()
        m_svg = re.match(r"^<svg[^>]*>(.*)</svg>$", svg_text, re.S)
        m_sym = re.search(r'<symbol id="' + re.escape(stem) + r'" viewBox="[^"]+">(.*?)</symbol>', html_text, re.S)
        if not m_svg or not m_sym or m_svg.group(1) != m_sym.group(1):
            raise SystemExit(f"SVG 源与 HTML <symbol> 不一致: {svg_file}，请先同步再生成")


def render_rgba():
    check_symbol_sources()
    jobs = []
    for name, svg_file, w, h in ASSETS:
        svg_bytes = (ICON_DIR / svg_file).read_bytes()
        jobs.append({"name": name, "w": w, "h": h, "b64": base64.b64encode(svg_bytes).decode("ascii")})

    page = """<!doctype html><html><body><pre id="out">PENDING</pre><script>
const JOBS = %s;
function toB64(u8){let s="";for(let i=0;i<u8.length;i+=32768){s+=String.fromCharCode.apply(null,u8.subarray(i,i+32768))}return btoa(s)}
(async()=>{
  const out=[];
  for(const j of JOBS){
    const img=new Image();
    await new Promise((res,rej)=>{img.onload=res;img.onerror=()=>rej(new Error("img load fail "+j.name));img.src="data:image/svg+xml;base64,"+j.b64});
    const hi=document.createElement("canvas");hi.width=j.w*4;hi.height=j.h*4;
    const hx=hi.getContext("2d");hx.clearRect(0,0,hi.width,hi.height);hx.drawImage(img,0,0,hi.width,hi.height);
    const lo=document.createElement("canvas");lo.width=j.w;lo.height=j.h;
    const lx=lo.getContext("2d");lx.imageSmoothingEnabled=true;lx.imageSmoothingQuality="high";
    lx.clearRect(0,0,j.w,j.h);lx.drawImage(hi,0,0,j.w,j.h);
    const data=lx.getImageData(0,0,j.w,j.h).data;
    out.push({name:j.name,w:j.w,h:j.h,rgba:toB64(new Uint8Array(data.buffer))});
  }
  document.getElementById("out").textContent=JSON.stringify(out);
  document.title="DONE";
})().catch(e=>{document.getElementById("out").textContent=JSON.stringify({error:String(e)})});
</script></body></html>
""" % json.dumps(jobs)

    with tempfile.TemporaryDirectory(prefix="wicon_gen_") as td:
        hp = Path(td) / "render.html"
        hp.write_text(page, encoding="utf-8")
        cmd = [find_chrome(), "--headless=new", "--no-sandbox", "--disable-gpu", "--no-proxy-server",
               "--allow-file-access-from-files", "--virtual-time-budget=8000", "--dump-dom", hp.as_uri()]
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
        m = re.search(r'<pre id="out">(.*?)</pre>', proc.stdout, re.S)
        if not m:
            raise SystemExit("Chrome 未输出渲染结果:\n" + proc.stderr[-1000:])
        data = json.loads(html.unescape(m.group(1)))
        if type(data) is dict and "error" in data:
            raise SystemExit("渲染失败: " + data["error"])
        return data


def rgba_to_rgb565a8(rgba, w, h):
    if len(rgba) != w * h * 4:
        raise SystemExit(f"RGBA 长度错误: {len(rgba)} != {w*h*4}")
    color = bytearray(w * h * 2)
    alpha = bytearray(w * h)
    for i in range(w * h):
        r, g, b, a = rgba[4 * i:4 * i + 4]
        v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
        color[2 * i] = v & 0xFF
        color[2 * i + 1] = (v >> 8) & 0xFF
        alpha[i] = a
    return bytes(color + alpha)


def main():
    rendered = {r["name"]: r for r in render_rgba()}
    lines_c = [
        "/* 由 firmware/tools/gen_widget_icons.py 生成（贴纸 SVG → RGB565A8 静态数组）。请勿手改像素。 */",
        "#include <stddef.h>",
        "#include \"widget_icons.h\"",
        "",
    ]
    total_bytes = 0
    for name, svg_file, w, h in ASSETS:
        r = rendered.get(name)
        if not r or r["w"] != w or r["h"] != h:
            raise SystemExit("缺少或尺寸不符的渲染输出: " + name)
        rgba = base64.b64decode(r["rgba"])
        data = rgba_to_rgb565a8(rgba, w, h)
        total_bytes += len(data)
        sha = hashlib.sha256((ICON_DIR / svg_file).read_bytes()).hexdigest()
        lines_c.append(f"/* SRC name={name} file={svg_file} size={w}x{h} sha256={sha} bytes={len(data)} */")
        lines_c.append(f"static const uint8_t s_map_{name}[] = {{")
        for off in range(0, len(data), 16):
            chunk = data[off:off + 16]
            lines_c.append("    " + ", ".join(f"0x{b:02x}" for b in chunk) + ",")
        lines_c.append("};")
        stride = w * 2
        lines_c.append(f"const lv_image_dsc_t wicon_{name} = {{")
        lines_c.append(f"    .header = {{ .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565A8, .flags = 0, .w = {w}, .h = {h}, .stride = {stride}, .reserved_2 = 0 }},")
        lines_c.append(f"    .data_size = {len(data)},")
        lines_c.append(f"    .data = s_map_{name},")
        lines_c.append("    .reserved = NULL,")
        lines_c.append("    .reserved_2 = NULL,")
        lines_c.append("};")
        lines_c.append("")

    lines_h = [
        "/* 由 firmware/tools/gen_widget_icons.py 生成的静态贴纸图像描述符（仅 2.16 与桌面 sim 编译）。 */",
        "#pragma once",
        "",
        "#ifdef LV_LVGL_H_INCLUDE_SIMPLE",
        '#include "lvgl.h"',
        "#else",
        '#include "lvgl/lvgl.h"',
        "#endif",
        "",
        "#ifdef __cplusplus",
        'extern "C" {',
        "#endif",
        "",
    ]
    for name, _svg_file, _w, _h in ASSETS:
        lines_h.append(f"extern const lv_image_dsc_t wicon_{name};")
    lines_h += ["", "#ifdef __cplusplus", "}", "#endif", ""]

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    (OUT_DIR / "widget_icons.c").write_text("\n".join(lines_c) + "\n", encoding="utf-8")
    (OUT_DIR / "widget_icons.h").write_text("\n".join(lines_h), encoding="utf-8")
    print(f"已生成 widget_icons.c/.h：{len(ASSETS)} 个资产，RGB565A8 合计 {total_bytes} 字节（{total_bytes/1024:.2f} KiB Flash）")


if __name__ == "__main__":
    main()
