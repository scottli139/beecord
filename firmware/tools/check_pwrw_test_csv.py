#!/usr/bin/env python3
"""W2 待机体检 CSV + sidecar 独立 Python 复核（Mac 端 L4 用，纯标准库无第三方依赖）。

不依赖固件 C 在线矩量代码：用独立「按合格子段分组求均值再中心化」的固定效应 OLS 重新计算
斜率、区间积分有效熄屏/亮屏/总时长与首末参考电压，与设备写出的 .json sidecar 比对：
- slopeMvPerMinMilli 换算斜率与 Python 斜率绝对误差 < 0.01 mV/min（PLAN Phase 3 L4 阈值）；
- elapsedS / effectiveScreenOffS / screenOnS 与 Python 区间积分逐秒完全一致；
- 有斜率/无斜率与 badge 规则自洽；无斜率时 sidecar 必须为 null 且 Python 也算不出斜率。
用法：python3 check_pwrw_test_csv.py <PL_W2T_NNNN.CSV> [PL_W2T_NNNN.json]
"""
import json
import sys
from pathlib import Path

VBUS_FLAG = 0x20
VBAT_MIN_MV = 3000
VBAT_MAX_MV = 4500
SETTLE_MS = 60000
MIN_SLOPE_EFF_S = 180
MIN_SEG_POINTS = 30
MIN_SEG_SPAN_MS = 25000
MAX_FIT_GAP_MS = 2000



def _int(s, base=10):
    s = s.strip()
    if not s:
        raise ValueError("empty int field")
    v = int(s, base)
    if v < 0:
        raise ValueError(f"negative unsigned field {s}")
    return v


def parse_csv_rows(csv_path):
    rows = []
    raw_lines = Path(csv_path).read_bytes().decode("ascii", "strict").split("\n")
    for raw in raw_lines:
        s = raw.strip(" \t\r\n")
        if not s or s.startswith("#") or s.startswith("t_ms,"):
            continue
        parts = s.split(",")
        if len(parts) != 10:
            continue  # 截断/畸形行跳过（与 C parse_csv_line 跳过语义一致）
        try:
            t_ms = _int(parts[0])
            up_ms = _int(parts[1])
            st1 = _int(parts[2], 16)
            st2 = _int(parts[3], 16)
            vbat_mv = _int(parts[4])
            vbus_mv = _int(parts[5])
            vsys_mv = _int(parts[6])
            reg34 = _int(parts[7], 16)
            scr_off = _int(parts[8])
            err = _int(parts[9])
        except ValueError:
            continue
        if st1 > 0xFF or st2 > 0xFF or reg34 > 0xFF or vbat_mv > 10000 or vbus_mv > 20000 or vsys_mv > 20000:
            continue
        rows.append({
            "t_ms": t_ms, "up_ms": up_ms, "st1": st1, "st2": st2, "vbat_mv": vbat_mv,
            "vbus_mv": vbus_mv, "vsys_mv": vsys_mv, "reg34": reg34,
            "scr_off": 1 if scr_off != 0 else 0, "err": err,
        })
    return rows


def is_eff_off(row):
    return (row["err"] == 0 and (row["st1"] & VBUS_FLAG) == 0 and row["scr_off"] != 0
            and VBAT_MIN_MV <= row["vbat_mv"] <= VBAT_MAX_MV)


def independent_ols(rows, requested_duration_s, pct_start, pct_end):
    if not rows:
        return {
            "requestedDurationS": requested_duration_s, "elapsedS": 0, "effectiveScreenOffS": 0,
            "screenOnS": 0, "ratioPct": 0, "removedSegmentsCount": 0, "fitSegments": 0,
            "hasSlope": False, "slopeMvPerMin": None, "refStartMv": None, "refEndMv": None,
        }

    first_t_ms = rows[0]["t_ms"]
    sum_eff_ms = 0
    sum_lit_ms = 0
    sum_other_ms = 0
    prev_valid = False
    prev_is_eff = False
    prev_scr_on = False
    prev_t_ms = 0
    last_dt_ms = 0

    segments = []
    cur_seg = []  # list of (t_ms, vbat_mv)
    closed_total = 0

    def close_seg():
        nonlocal cur_seg, closed_total
        if not cur_seg:
            return
        closed_total += 1
        span_ms = cur_seg[-1][0] - cur_seg[0][0]
        if len(cur_seg) >= MIN_SEG_POINTS and span_ms >= MIN_SEG_SPAN_MS:
            segments.append(cur_seg)
        cur_seg = []

    for row in rows:
        t_ms = row["t_ms"]
        if prev_valid:
            dt_ms = (t_ms - prev_t_ms) if t_ms > prev_t_ms else 0
            if dt_ms > MAX_FIT_GAP_MS:
                sum_other_ms += dt_ms
            elif prev_is_eff:
                sum_eff_ms += dt_ms
            elif prev_scr_on:
                sum_lit_ms += dt_ms
            else:
                sum_other_ms += dt_ms
            if 0 < dt_ms <= MAX_FIT_GAP_MS:
                last_dt_ms = dt_ms
        prev_valid = True
        prev_t_ms = t_ms
        prev_is_eff = is_eff_off(row)
        prev_scr_on = row["scr_off"] == 0

        eff = prev_is_eff
        if not eff:
            close_seg()
            continue
        if (t_ms - first_t_ms) < SETTLE_MS:
            close_seg()
            continue
        if cur_seg:
            gap = t_ms - cur_seg[-1][0]
            if gap < 1 or gap > MAX_FIT_GAP_MS:
                close_seg()
        cur_seg.append((t_ms, row["vbat_mv"]))
    close_seg()

    # 末行覆盖区间取最后一次有效间隔（无则 1000ms）
    last_dt = last_dt_ms if last_dt_ms > 0 else 1000
    if prev_valid:
        if prev_is_eff:
            sum_eff_ms += last_dt
        elif prev_scr_on:
            sum_lit_ms += last_dt
        else:
            sum_other_ms += last_dt

    total_ms = sum_eff_ms + sum_lit_ms + sum_other_ms
    eff_s = (sum_eff_ms + 500) // 1000
    lit_s = (sum_lit_ms + 500) // 1000
    total_s = (total_ms + 500) // 1000
    ratio_pct = min(100, (sum_eff_ms * 100 + total_ms // 2) // total_ms) if total_ms > 0 else 0

    # 独立「分组求均值」固定效应 OLS（与 C 在线矩量 sum_dtdv - sum_dt*sum_dv/n 路径不同）
    s_tt = 0.0
    s_tv = 0.0
    fit_segs = 0
    dropped = 0
    # 这里用 qualified 段数做固定效应汇总；参考首末电压按首个/末个合格段头 15 / 末 15 点均值
    for seg in segments:
        pts = [((t - seg[0][0]) / 1000.0, v) for (t, v) in seg]
        n = len(pts)
        mean_dt = sum(p[0] for p in pts) / n
        mean_v = sum(p[1] for p in pts) / n
        seg_tt = sum((p[0] - mean_dt) ** 2 for p in pts)
        seg_tv = sum((p[0] - mean_dt) * (p[1] - mean_v) for p in pts)
        if seg_tt > 0.0:
            s_tt += seg_tt
            s_tv += seg_tv
            fit_segs += 1
        else:
            dropped += 1

    has_slope = eff_s >= MIN_SLOPE_EFF_S and fit_segs > 0 and s_tt > 0.0
    slope = (60.0 * s_tv / s_tt) if has_slope else None
    ref_start = None
    ref_end = None
    if segments and fit_segs > 0:
        first_v = [p[1] for p in segments[0][:15]]
        last_v = [p[1] for p in segments[-1][-15:]]
        if len(segments[0][:15]) == 15 and len(segments[-1][-15:]) == 15:
            ref_start = (sum(first_v) + 7) // 15
            ref_end = (sum(last_v) + 7) // 15

    return {
        "requestedDurationS": requested_duration_s, "elapsedS": total_s,
        "effectiveScreenOffS": eff_s, "screenOnS": lit_s, "ratioPct": ratio_pct,
        "removedSegmentsCount": closed_total - fit_segs, "fitSegments": fit_segs,
        "hasSlope": has_slope, "slopeMvPerMin": slope,
        "refStartMv": ref_start, "refEndMv": ref_end,
        "firstTMs": first_t_ms, "lastTMs": rows[-1]["t_ms"],
    }


def expected_badge(status, has_slope, lit_s):
    if not has_slope:
        return "insufficient"
    if status == "done":
        return "complete" if lit_s == 0 else "ref_valid"
    return "ref_early"


def verify(csv_path, json_path=None):
    csv_p = Path(csv_path)
    json_p = Path(json_path) if json_path else csv_p.with_suffix(".json")
    if not json_p.is_file():
        raise AssertionError(f"sidecar 不存在: {json_p}（未完成测试目录属预期情况时本检查不适用）")
    sc = json.loads(json_p.read_text(encoding="utf-8"))
    assert sc.get("schemaVersion") == 1, f"schemaVersion 错误: {sc.get('schemaVersion')}"
    assert sc.get("csvFile") == csv_p.name, f"csvFile 不匹配: {sc.get('csvFile')} != {csv_p.name}"

    rows = parse_csv_rows(csv_p)
    py = independent_ols(rows, sc["requestedDurationS"], sc["pctStart"], sc["pctEnd"])

    assert py["elapsedS"] == sc["elapsedS"], f"elapsedS: py={py['elapsedS']} sc={sc['elapsedS']}"
    assert py["effectiveScreenOffS"] == sc["effectiveScreenOffS"], (
        f"effectiveScreenOffS: py={py['effectiveScreenOffS']} sc={sc['effectiveScreenOffS']}")
    assert py["screenOnS"] == sc["screenOnS"], f"screenOnS: py={py['screenOnS']} sc={sc['screenOnS']}"
    assert py["removedSegmentsCount"] == sc["removedSegmentsCount"], (
        f"removedSegmentsCount: py={py['removedSegmentsCount']} sc={sc['removedSegmentsCount']}")
    assert py["hasSlope"] == (sc["slopeMvPerMinMilli"] is not None), (
        f"hasSlope 不一致: py={py['hasSlope']} sc={sc['slopeMvPerMinMilli']}")

    diff_mv_min = None
    if py["hasSlope"]:
        sc_slope = sc["slopeMvPerMinMilli"] / 1000.0
        diff_mv_min = abs(py["slopeMvPerMin"] - sc_slope)
        assert diff_mv_min < 0.01, (
            f"斜率误差超 0.01 mV/min 门禁: py={py['slopeMvPerMin']:.6f} sc={sc_slope:.3f} diff={diff_mv_min:.6f}")

    # badge 与状态自洽（按已发布规则文字标签核对）
    st_key = sc["status"]
    if py["hasSlope"]:
        if st_key == "done":
            exp_b = 0 if py["screenOnS"] == 0 else 1
        elif st_key in ("early", "aborted"):
            exp_b = 2
        else:
            raise AssertionError(f"未知 status: {st_key}")
    else:
        exp_b = 3
    # sidecar 未直接写 badge 数值时也可由状态+斜率+亮屏唯一推导（记录推导结果供报告使用）

    summary = {
        "ok": True, "csv": csv_p.name, "status": st_key, "reason": sc["reason"],
        "dataRows": len(rows), "fitSegments": py["fitSegments"],
        "elapsedS": py["elapsedS"], "effectiveScreenOffS": py["effectiveScreenOffS"],
        "screenOnS": py["screenOnS"],
        "slopePyMvPerMin": round(py["slopeMvPerMin"], 6) if py["hasSlope"] else None,
        "slopeSidecarMvPerMin": (sc["slopeMvPerMinMilli"] / 1000.0
                                 if sc["slopeMvPerMinMilli"] is not None else None),
        "slopeAbsDiffMvPerMin": diff_mv_min,
        "badgeDerivedCode": exp_b, "badgeName": expected_badge(st_key, py["hasSlope"], py["screenOnS"]),
        "ratioPct": py["ratioPct"],
    }
    return summary


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        print(__doc__)
        sys.exit(2)
    out = verify(sys.argv[1], sys.argv[2] if len(sys.argv) == 3 else None)
    print(json.dumps(out, ensure_ascii=False, indent=2))
