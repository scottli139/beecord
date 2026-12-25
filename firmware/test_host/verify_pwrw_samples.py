#!/usr/bin/env python3
"""Cross-check W2 Phase 0 host outputs (JSON, CRC32, fixed-effect OLS) independently.

Invoked by test_host/Makefile `test` after test binaries run. Uses stdlib only.
"""

import json
import math
import pathlib
import sys
import zlib


def parse_csv_rows(text):
    rows = []
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith("#") or line.startswith("t_ms,"):
            continue
        parts = line.split(",")
        if len(parts) != 10:
            continue
        try:
            rows.append({
                "t_ms": int(parts[0], 10),
                "st1": int(parts[2], 16),
                "vbat_mv": int(parts[4], 10),
                "scr_off": 1 if int(parts[8], 10) != 0 else 0,
                "err": int(parts[9], 10),
            })
        except ValueError:
            continue
    return rows


def is_eff_off(r):
    return (r["err"] == 0 and (r["st1"] & 0x20) == 0 and r["scr_off"] == 1
            and 3000 <= r["vbat_mv"] <= 4500)


def python_fe_analysis(csv_text):
    """Reference implementation using explicit per-segment means (independent path from C moments)."""
    rows = parse_csv_rows(csv_text)
    if not rows:
        return 0, 0, 0, False, 0.0

    first_t = min(r["t_ms"] for r in rows)
    last_t = max(r["t_ms"] for r in rows)
    total_s = (last_t - first_t) // 1000 + 1

    # Interval ownership integration: each row owns [t_k, t_{k+1}) if gap <= 2000 ms.
    eff_ms = 0
    on_ms = 0
    other_ms = 0
    last_gap = 1000
    for idx, r in enumerate(rows):
        if idx + 1 < len(rows):
            dt = max(0, rows[idx + 1]["t_ms"] - r["t_ms"])
            if 0 < dt <= 2000:
                last_gap = dt
        else:
            dt = last_gap
        if dt > 2000:
            other_ms += dt
            continue
        if is_eff_off(r):
            eff_ms += dt
        elif r["scr_off"] == 0:
            on_ms += dt
        else:
            other_ms += dt

    total_ms = eff_ms + on_ms + other_ms
    eff_s = (eff_ms + 500) // 1000
    lit_s = (on_ms + 500) // 1000
    ratio = int((eff_ms * 100 + total_ms // 2) // total_ms) if total_ms > 0 else 0

    # Build fit segments (only eff_off points with t - first_t >= 60000 ms, gap 1..2000 ms).
    segs = []
    cur = []
    for r in rows:
        if not is_eff_off(r) or (r["t_ms"] - first_t) < 60000:
            if cur:
                segs.append(cur)
                cur = []
            continue
        if cur:
            gap = r["t_ms"] - cur[-1]["t_ms"]
            if gap < 1 or gap > 2000:
                segs.append(cur)
                cur = []
        cur.append(r)
    if cur:
        segs.append(cur)

    s_tt = 0.0
    s_tv = 0.0
    for seg in segs:
        if len(seg) < 30:
            continue
        span_ms = seg[-1]["t_ms"] - seg[0]["t_ms"]
        if span_ms < 25000:
            continue
        xs = [(p["t_ms"] - seg[0]["t_ms"]) / 1000.0 for p in seg]
        vs = [float(p["vbat_mv"]) for p in seg]
        mx = sum(xs) / len(xs)
        mv = sum(vs) / len(vs)
        s_tt += sum((x - mx) ** 2 for x in xs)
        s_tv += sum((x - mx) * (y - mv) for x, y in zip(xs, vs))

    has_slope = eff_s >= 180 and s_tt > 0.0
    slope = 60.0 * s_tv / s_tt if has_slope else 0.0
    return eff_s, lit_s, ratio, has_slope, slope


def main():
    build = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path("build")

    # 1. JSON syntax and schema checks via Python json parser.
    sidecar = json.loads((build / "pwrw_test_sample_sidecar.json").read_text(encoding="utf-8"))
    assert sidecar["schemaVersion"] == 1
    assert sidecar["slopeMvPerMinMilli"] == -1250
    assert type(sidecar["startRtcValid"]) is bool

    manifest = json.loads((build / "pwrw_export_sample_manifest.json").read_text(encoding="utf-8"))
    assert manifest["schemaVersion"] == 1
    assert manifest["status"] == "ok"
    assert manifest["countScope"] == "data_files_excluding_manifest"
    assert manifest["filesExpected"] == 7 and manifest["filesSucceeded"] == 7
    assert len(manifest["files"]) == 7
    assert manifest["optionalFiles"] == ["core_dump.elf", "medical_events.json"]

    # 2. Independent CRC32 cross-check with zlib.crc32.
    crc_lines = (build / "pwrw_crc_vectors.txt").read_text(encoding="utf-8").strip().splitlines()
    assert len(crc_lines) >= 4
    for line in crc_lines:
        hexs, dec = line.split(",")
        assert zlib.crc32(bytes.fromhex(hexs)) == int(dec, 10), line

    # 3. Independent fixed-effect OLS cross-check on identical integer CSV inputs.
    expected = {}
    for line in (build / "pwrw_ols_c_results.txt").read_text(encoding="utf-8").strip().splitlines():
        cid, slope, eff_s, ratio = line.split(",")
        expected[int(cid)] = (float(slope), int(eff_s), int(ratio))

    for cid in (1, 2):
        py_eff, _py_lit, py_ratio, py_has, py_slope = python_fe_analysis(
            (build / ("pwrw_ols_case_%d.csv" % cid)).read_text(encoding="utf-8"))
        c_slope, c_eff, c_ratio = expected[cid]
        assert py_eff == c_eff, (cid, py_eff, c_eff)
        assert py_ratio == c_ratio, (cid, py_ratio, c_ratio)
        assert py_has, (cid, "python expected slope")
        assert math.isfinite(c_slope) and abs(c_slope - py_slope) < 1e-9, (cid, c_slope, py_slope)

    print("pwrw sample cross-check: JSON, CRC32 (zlib), fixed-effect OLS all PASS")


if __name__ == "__main__":
    main()
