#!/usr/bin/env python3
"""ESP32-S3-Touch-AMOLED-2.16 到货自检日志采集。

在 IDF 5.5.6 环境中从仓库根目录运行：

    python3 firmware/tools/bringup_2_16.py flash-id --port /dev/cu.usbmodemXXXX
    python3 firmware/tools/bringup_2_16.py console --port /dev/cu.usbmodemXXXX

flash-id 在下载模式采集；console 在 Beecord REPL 可用后采集。console 只运行
只读命令，不录音、不改设置或 RTC、不启停 BLE、不格式化。退出码 0 仅表示
日志采集命令成功，不代表任何外设或整板验收通过。
"""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import re
import shlex
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[2]
SCHEMA = "beecord-2.16-bringup/1"
CONSOLE_COMMANDS = (
    "heap",
    "model",
    "i2cscan",
    "keylvl",
    "pwr",
    "rtc",
    "rtc config",
    "settings",
    "ls",
    "ble",
)


def utc_now() -> str:
    return datetime.now(timezone.utc).isoformat(timespec="seconds")


def text(value: str | bytes | None) -> str:
    if value is None:
        return ""
    if isinstance(value, bytes):
        return value.decode("utf-8", "replace")
    return value


def source_state() -> dict[str, object]:
    result: dict[str, object] = {}
    try:
        head = subprocess.run(
            ["git", "rev-parse", "HEAD"], cwd=ROOT, check=True,
            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, timeout=5,
        )
        dirty = subprocess.run(
            ["git", "status", "--porcelain"], cwd=ROOT, check=True,
            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, timeout=5,
        )
        result["commit"] = head.stdout.strip()
        result["dirty"] = bool(dirty.stdout.strip())
    except (OSError, subprocess.SubprocessError):
        result["commit"] = None
        result["dirty"] = None
    return result


def output_directory(raw: str | None, mode: str) -> Path:
    if raw:
        path = Path(raw).expanduser().resolve()
    else:
        stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
        path = ROOT / "build" / "bringup-2.16" / f"{stamp}-{mode}"
    path.mkdir(parents=True, exist_ok=False)
    return path


def command_for(args: argparse.Namespace) -> tuple[list[str], str]:
    if args.mode == "flash-id":
        return [args.esptool, "--port", args.port, "flash_id"], "flash-id.log"
    return [
        sys.executable, str(args.repl),
        "--timeout", str(args.timeout),
        "--boot-timeout", str(args.boot_timeout),
        args.port, *CONSOLE_COMMANDS,
    ], "console.log"


def capture(args: argparse.Namespace) -> int:
    try:
        out = output_directory(args.out, args.mode)
    except OSError as exc:
        print(f"无法创建日志目录：{exc}", file=sys.stderr)
        return 2

    command, log_name = command_for(args)
    started = time.monotonic()
    returncode = 0
    try:
        completed = subprocess.run(
            command, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            text=True, encoding="utf-8", errors="replace", check=False,
            timeout=args.overall_timeout,
        )
        output = completed.stdout
        returncode = completed.returncode
    except subprocess.TimeoutExpired as exc:
        output = text(exc.stdout) + "\n[采集超过 overall-timeout，已终止]\n"
        returncode = 124
    except FileNotFoundError as exc:
        output = f"命令不存在：{exc}\n"
        returncode = 127
    except OSError as exc:
        output = f"无法执行命令：{exc}\n"
        returncode = 126
    except KeyboardInterrupt:
        output = "[用户中断采集]\n"
        returncode = 130

    log_text = f"$ {shlex.join(command)}\n\n{output}"
    (out / log_name).write_text(log_text, encoding="utf-8")
    manifest: dict[str, object] = {
        "schema": SCHEMA,
        "board": "esp32_s3_touch_amoled_2_16",
        "mode": args.mode,
        "captured_at": utc_now(),
        "duration_s": round(time.monotonic() - started, 3),
        "port": args.port,
        "command": command,
        "log": log_name,
        "returncode": returncode,
        "scope": "log_collection_only_not_hardware_acceptance",
        "source": source_state(),
    }
    if args.mode == "console":
        manifest["console_commands"] = list(CONSOLE_COMMANDS)
    else:
        detected = re.search(r"Detected flash size:\s*(\d+)\s*MB", output, re.IGNORECASE)
        size_mb = int(detected.group(1)) if detected else None
        manifest["configured_flash_mb"] = 16
        manifest["detected_flash_mb"] = size_mb
        manifest["flash_size_matches_candidate"] = (
            size_mb == 16 if size_mb is not None else None
        )

    (out / "manifest.json").write_text(
        json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    print(output, end="" if output.endswith("\n") else "\n")
    print(f"\n日志目录：{out}")
    if returncode != 0:
        print(f"采集失败（returncode={returncode}），原始输出与 manifest 已保留。")
    elif args.mode == "flash-id":
        match = manifest["flash_size_matches_candidate"]
        if match is False:
            print("警告：实测 Flash 与 16MB 候选配置不一致，暂停烧录并复核分区配置。")
        elif match is None:
            print("未能解析 Flash 容量，请在记录模板中人工核对原始日志。")
    else:
        print("采集完成；请逐项人工核对，成功退出不代表硬件验收通过。")
    return 0 if returncode == 0 else 1


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    sub = parser.add_subparsers(dest="mode", required=True)

    flash = sub.add_parser("flash-id", help="用 esptool flash_id 采集 Flash 信息")
    flash.add_argument("--port", required=True, help="下载模式串口，例如 /dev/cu.usbmodemXXXX")
    flash.add_argument("--esptool", default="esptool.py", help="esptool 可执行命令")
    flash.add_argument("--overall-timeout", type=float, default=120.0, help="整体采集秒数")
    flash.add_argument("--out", help="新日志目录；默认在 build/bringup-2.16/ 下创建")

    console = sub.add_parser("console", help="通过现有 repl.py 采集只读 REPL 命令输出")
    console.add_argument("--port", required=True, help="Beecord USB Serial/JTAG 控制台端口")
    console.add_argument("--repl", type=Path, default=Path(__file__).with_name("repl.py"))
    console.add_argument("--timeout", type=float, default=45.0, help="单条 REPL 命令秒数")
    console.add_argument("--boot-timeout", type=float, default=30.0, help="等待 REPL 提示符秒数")
    console.add_argument("--overall-timeout", type=float, default=540.0, help="整体采集秒数")
    console.add_argument("--out", help="新日志目录；默认在 build/bringup-2.16/ 下创建")
    return parser


def main() -> int:
    args = build_parser().parse_args()
    if args.overall_timeout <= 0:
        print("overall-timeout 必须大于 0", file=sys.stderr)
        return 2
    if args.mode == "console" and (args.timeout <= 0 or args.boot_timeout <= 0):
        print("timeout 与 boot-timeout 必须大于 0", file=sys.stderr)
        return 2
    if args.mode == "console":
        args.repl = args.repl.expanduser().resolve()
    return capture(args)


if __name__ == "__main__":
    sys.exit(main())
