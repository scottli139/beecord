#!/usr/bin/env python3
"""导出 Beecord 启动历史与 Flash core dump（USB Serial/JTAG）。"""

import argparse
import base64
import json
import pathlib
import re
import sys
import time

import serial

from repl import run_cmd, wait_prompt


def json_lines(text):
    records = []
    for line in text.splitlines():
        line = line.strip()
        if line.startswith("{") and line.endswith("}"):
            records.append(json.dumps(json.loads(line), ensure_ascii=False, separators=(",", ":")))
    return records


def _fmt_sample(s):
    return (f"rtc={s.get('rtcLocal')} up={s.get('uptimeS')}s "
            f"vbat={s.get('vbatMv')}mV(valid={int(bool(s.get('vbatValid')))}) "
            f"pct={s.get('batteryPct')} chg={int(bool(s.get('charging')))} "
            f"dbg={s.get('adcDebug')} reason={s.get('saveReason')} flags=0x{s.get('flags', 0):X}")


def print_summary(records):
    parsed = [json.loads(r) for r in records]
    boots = [d for d in parsed if d.get("type") == "boot"]
    windows = {}
    order = []
    samples_by_slot = {}
    cur_slot = None
    for d in parsed:
        t = d.get("type")
        if t == "powerWindow":
            cur_slot = d.get("slot")
            windows[cur_slot] = d
            order.append(cur_slot)
            samples_by_slot.setdefault(cur_slot, [])
        elif t == "powerSample":
            slot = d.get("slot", cur_slot)
            samples_by_slot.setdefault(slot, []).append(d)

    powerons = [b for b in boots if b.get("resetName") == "POWERON"]
    if powerons:
        b = powerons[-1]
        print(f"最近 POWERON 启动：seq={b.get('seq')} rtc={b.get('rtcLocal')} "
              f"pmicOn=0x{b.get('pmicOn', 0):02X} pmicOff=0x{b.get('pmicOff', 0):02X} "
              f"vbat={b.get('vbatMv')}mV(valid={int(bool(b.get('batteryValid')))}) pct={b.get('batteryPct')}")

    for slot in order:
        w = windows[slot]
        if not w.get("incident"):
            continue
        rows = samples_by_slot.get(slot, [])
        valid_vbat = [r["vbatMv"] for r in rows if r.get("vbatValid")]
        repaired = sum(1 for r in rows if r.get("flags", 0) & (1 << 13))
        print(f"事故快照 slot={slot} bootSeq={w.get('bootSeq')} 样本={w.get('count')} "
              f"lastSave={w.get('lastSaveReason')}@{w.get('lastSavedUptimeS')}s "
              f"有效VBAT范围={(min(valid_vbat), max(valid_vbat)) if valid_vbat else '无'} 修复样本={repaired}")
        for r in rows[-4:]:
            print("  " + _fmt_sample(r))

    cur_slot = next((slot for slot, w in windows.items() if w.get("current")), None)
    if cur_slot is not None and samples_by_slot.get(cur_slot):
        print("当前窗口最新样本：")
        print("  " + _fmt_sample(samples_by_slot[cur_slot][-1]))


def coredump_bytes(text):
    lines = text.replace("\r", "").split("\n")
    begin = next((line for line in lines if line.startswith("-----BEGIN COREDUMP.ELF size=")), None)
    if begin is None:
        raise ValueError("导出结果缺少 COREDUMP.ELF 起点")
    expected_size = int(begin.split("size=", 1)[1].split("-", 1)[0])
    start = lines.index(begin) + 1
    end = next((i for i in range(start, len(lines)) if lines[i].startswith("-----END COREDUMP.ELF")), None)
    if end is None:
        raise ValueError("导出结果缺少 COREDUMP.ELF 终点")
    encoded = "".join(line.strip() for line in lines[start:end]
                      if re.fullmatch(r"[A-Za-z0-9+/=]+", line.strip()))
    data = base64.b64decode(encoded, validate=True)
    if len(data) != expected_size:
        raise ValueError(f"core dump 长度不符：{len(data)} != {expected_size}")
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port")
    parser.add_argument("output_dir", type=pathlib.Path)
    parser.add_argument("--timeout", type=float, default=90.0)
    parser.add_argument("--boot-timeout", type=float, default=30.0)
    args = parser.parse_args()
    args.output_dir.mkdir(parents=True, exist_ok=True)

    last_error = None
    for _ in range(5):
        try:
            ser = serial.Serial(args.port, 115200, dsrdtr=False, timeout=0.1, write_timeout=2)
            break
        except OSError as exc:
            last_error = exc
            time.sleep(2)
    else:
        raise last_error

    try:
        ser.setDTR(False)
        ser.setRTS(False)
        ser.write(b"\r\n")
        ser.flush()
        wait_prompt(ser, args.boot_timeout)

        history = run_cmd(ser, "diag export", args.timeout)
        records = json_lines(history)
        if not records or not any(json.loads(line).get("type") == "boot" for line in records):
            raise ValueError("未读到启动历史")
        history_path = args.output_dir / "boot-history.jsonl"
        history_path.write_text("\n".join(records) + "\n", encoding="utf-8")

        detail = run_cmd(ser, "pwr detail", args.timeout)
        (args.output_dir / "power-detail.txt").write_text(detail + "\n", encoding="utf-8")

        summary = run_cmd(ser, "diag coredump", args.timeout)
        (args.output_dir / "coredump-summary.txt").write_text(summary + "\n", encoding="utf-8")

        core_path = None
        if "check=ESP_OK " in summary:
            exported = run_cmd(ser, "diag coredump base64", args.timeout)
            data = coredump_bytes(exported)
            core_path = args.output_dir / "coredump.elf"
            core_path.write_bytes(data)

        boot_count = sum(json.loads(line).get("type") == "boot" for line in records)
        windows = [json.loads(line) for line in records if json.loads(line).get("type") == "powerWindow"]
        incident_count = sum(bool(window.get("incident")) for window in windows)
        power_count = sum(json.loads(line).get("type") == "powerSample" for line in records)
        print(f"诊断历史：{history_path}（{boot_count} 次启动，{len(windows)} 个电源窗口，"
              f"{incident_count} 个事故快照，{power_count} 条电源样本）")
        print_summary(records)
        if core_path is not None:
            print(f"崩溃转储：{core_path}（{core_path.stat().st_size} 字节）")
        else:
            print("崩溃转储：无有效记录")
    finally:
        ser.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
