#!/usr/bin/env python3
"""生成 W5 节拍器演示 GIF（来源：2.16 固件真实 LVGL 仿真器逐帧渲染，非手绘示意、非实机拍摄）。

原理：
- 固件 sim 使用虚拟时钟，场景与点击时间固定时，--frames-ms T 的输出帧只取决于 T（字节级确定）。
- 120 BPM 下拍间隔 500ms，摆角 θ=22°·cos(π·φ) 周期 1.0s，四拍圆点组周期 2.0s；
  取 φ∈[0,4) 共 40 帧（每帧步进 50ms / 0.1 拍），GIF 循环回到第 1 帧时摆角与拍点完全无缝。
- 全局共享调色板（首帧 MEDIANCUT 256 色）逐帧量化，避免帧间调色板抖动闪色。

用法：
  python3 tools/gen_metronome_gif.py [--sim build/sim-2.16/ui_sim] [--out docs/images/metronome-demo-sim.gif]
"""
import argparse
import filecmp
from pathlib import Path
import subprocess
import tempfile

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
FRAMES = 40
STEP_MS = 50
# metro 场景 crown tap@50 在虚拟 t=150ms 松开并触发 CLICKED，假流锚点 t_postlead0 = 150ms。
BASE_MS = 150


def render_frame(sim, t_ms, bmp_path):
    subprocess.run(
        [str(sim), "--scene", "metro", "--theme", "porcelain",
         "--ptr", "tap@50:m-crown", "--frames-ms", str(t_ms), "--shot", str(bmp_path)],
        check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60,
    )


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sim", default=str(ROOT / "build" / "sim-2.16" / "ui_sim"))
    ap.add_argument("--out", default=str(ROOT / "docs" / "images" / "metronome-demo-sim.gif"))
    ap.add_argument("--preview", default="", help="可选：8 帧缩略总览 PNG 输出路径（默认不生成）")
    args = ap.parse_args()

    sim = Path(args.sim).resolve()
    out = Path(args.out).resolve()
    if not sim.is_file():
        raise SystemExit(f"仿真二进制不存在，请先 make -C firmware/sim：{sim}")
    out.parent.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="metro_gif_") as td:
        td = Path(td)
        frames = []
        for k in range(FRAMES):
            bmp = td / f"f_{k:02d}.bmp"
            render_frame(sim, BASE_MS + k * STEP_MS, bmp)
            with Image.open(bmp) as im:
                frames.append(im.convert("RGB").copy())

        # 确定性自检：同时间点重渲染必须逐字节一致
        again_bmp = td / "repeat_first.bmp"
        render_frame(sim, BASE_MS, again_bmp)
        if not filecmp.cmp(str(td / "f_00.bmp"), str(again_bmp), shallow=False):
            raise SystemExit("帧确定性自检失败：同一虚拟时刻两次渲染字节不一致")

        pal_img = frames[0].quantize(colors=256, method=Image.Quantize.MEDIANCUT)
        qframes = [im.quantize(palette=pal_img, dither=Image.Dither.NONE) for im in frames]
        qframes[0].save(
            out, format="GIF", save_all=True, append_images=qframes[1:],
            duration=STEP_MS, loop=0, disposal=1, optimize=False,
        )

        # 校验 GIF 帧数；按需导出 8 帧缩略总览供读图检查
        check = Image.open(out)
        n_gif = getattr(check, "n_frames", 1)
        preview_msg = ""
        if args.preview:
            preview = Path(args.preview).resolve()
            preview.parent.mkdir(parents=True, exist_ok=True)
            thumbs = []
            for idx in range(0, FRAMES, 5):
                im = Image.open(out)
                im.seek(idx)
                thumbs.append(im.convert("RGB").resize((240, 240), Image.LANCZOS))
            sheet = Image.new("RGB", (240 * 4, 240 * 2), (255, 255, 255))
            for i, th in enumerate(thumbs):
                sheet.paste(th, ((i % 4) * 240, (i // 4) * 240))
            sheet.save(preview)
            preview_msg = f", preview={preview}"
        print(f"GIF written: {out} ({n_gif} frames, size={out.stat().st_size} B){preview_msg}")


if __name__ == "__main__":
    main()
