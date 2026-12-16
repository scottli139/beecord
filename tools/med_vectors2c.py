#!/usr/bin/env python3
"""用药提醒共享模型向量（med-vectors/1）转 C 表（W1 T1.1/T1.4，TESTING.md §3）。

向量 JSON 位于 BuzzLinkCoreTests/Fixtures/med-model-vectors.json，Swift 侧直读，
固件宿主单测（test_med_model）消费本脚本生成的 C 表——同一份计划/事件向量锁定
两端 planDigest 与合并全序逐字节一致。

用法：
    python3 med_vectors2c.py <med-model-vectors.json> <out_dir>
输出：
    med_model_vectors.h / med_model_vectors.c
"""

from __future__ import annotations

import json
import re
import sys
from pathlib import Path

SCHEMA = "med-vectors/1"
WINNER_MAP = {"a": 0, "b": 1, "equal": 2}


class VectorError(Exception):
    pass


def _c_string(text: str) -> str:
    out = (
        text.replace("\\", "\\\\")
        .replace('"', '\\"')
        .replace("\n", "\\n")
        .replace("\r", "\\r")
        .replace("\t", "\\t")
    )
    return f'"{out}"'


def _emit_bytes(symbol: str, data: bytes) -> list[str]:
    lines = [f"static const uint8_t {symbol}[{max(len(data), 1)}] = {{"]
    if not data:
        lines.append("    0x00,")
    else:
        for offset in range(0, len(data), 12):
            chunk = ", ".join(f"0x{b:02X}" for b in data[offset : offset + 12])
            lines.append(f"    {chunk},")
    lines.append("};")
    return lines


def _parse_event(raw: object, where: str) -> dict[str, object]:
    if not isinstance(raw, dict):
        raise VectorError(f"{where}: 期望事件对象")
    required = (
        "eventId",
        "slotId",
        "itemId",
        "localDate",
        "status",
        "auto",
        "revision",
        "updatedAtEpochMs",
        "updatedUtcOffsetMin",
        "origin",
    )
    for key in required:
        if key not in raw:
            raise VectorError(f"{where}.{key}: 缺少字段")
    hex32 = re.compile(r"[0-9a-f]{32}")
    for key in ("eventId", "slotId", "itemId"):
        if not isinstance(raw[key], str) or not hex32.fullmatch(raw[key]):
            raise VectorError(f"{where}.{key}: 需 32 位小写 hex")
    if not isinstance(raw["localDate"], str) or not re.fullmatch(r"\d{4}-\d{2}-\d{2}", raw["localDate"]):
        raise VectorError(f"{where}.localDate: 非法日期")
    if raw["status"] not in ("taken", "skipped", "missed"):
        raise VectorError(f"{where}.status: 非法状态")
    if raw["origin"] not in ("device", "studio"):
        raise VectorError(f"{where}.origin: 非法来源")
    if not isinstance(raw["auto"], bool):
        raise VectorError(f"{where}.auto: 需布尔")
    if not isinstance(raw["revision"], int) or raw["revision"] < 1:
        raise VectorError(f"{where}.revision: 需正整数")
    if not isinstance(raw["updatedAtEpochMs"], int):
        raise VectorError(f"{where}.updatedAtEpochMs: 需整数")
    if not isinstance(raw["updatedUtcOffsetMin"], int):
        raise VectorError(f"{where}.updatedUtcOffsetMin: 需整数")
    return raw


def load_vectors(path: Path) -> tuple[list[dict[str, object]], list[dict[str, object]]]:
    try:
        doc = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise VectorError(f"无法解析 {path}: {exc}") from exc
    if not isinstance(doc, dict) or doc.get("schema") != SCHEMA:
        raise VectorError(f"不支持的向量 schema：{doc.get('schema') if isinstance(doc, dict) else None!r}")
    digests = doc.get("digest")
    merges = doc.get("merge")
    if not isinstance(digests, list) or not isinstance(merges, list):
        raise VectorError("缺少 digest/merge 数组")
    for i, item in enumerate(digests):
        if not isinstance(item, dict) or not isinstance(item.get("plan"), dict):
            raise VectorError(f"digest[{i}]: 缺 plan")
        if not isinstance(item.get("canonicalHex"), str) or not isinstance(item.get("planDigest"), str):
            raise VectorError(f"digest[{i}]: 缺 canonicalHex/planDigest")
        if not re.fullmatch(r"[0-9a-f]{8}", item["planDigest"]):
            raise VectorError(f"digest[{i}].planDigest: 需 8 位小写 hex")
    for i, item in enumerate(merges):
        if not isinstance(item, dict):
            raise VectorError(f"merge[{i}]: 期望对象")
        _parse_event(item.get("a"), f"merge[{i}].a")
        _parse_event(item.get("b"), f"merge[{i}].b")
        if item.get("winner") not in WINNER_MAP:
            raise VectorError(f"merge[{i}].winner: 期望 a/b/equal")
    return digests, merges


def render(digests: list[dict[str, object]], merges: list[dict[str, object]]) -> tuple[str, str]:
    header = """// 由 tools/med_vectors2c.py 生成（源：med-model-vectors.json）；请勿手改，改 JSON 后重新生成。
#ifndef MED_MODEL_VECTORS_H
#define MED_MODEL_VECTORS_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *comment;
    const uint8_t *plan_json;
    uint32_t plan_json_len;
    const uint8_t *canonical;
    uint32_t canonical_len;
    uint32_t digest; // FNV-1a 32
} med_digest_vector_t;

typedef struct {
    const char *event_id;
    const char *slot_id;
    const char *item_id;
    const char *local_date;
    const char *status;
    uint8_t auto_flag;
    uint32_t revision;
    int64_t updated_at_ms;
    int16_t offset_min;
    const char *origin;
} med_merge_event_vector_t;

typedef struct {
    const char *comment;
    med_merge_event_vector_t a;
    med_merge_event_vector_t b;
    uint8_t expected; // 0 = A 胜; 1 = B 胜; 2 = 相等
} med_merge_vector_t;

extern const med_digest_vector_t kMedDigestVectors[];
extern const size_t kMedDigestVectorCount;
extern const med_merge_vector_t kMedMergeVectors[];
extern const size_t kMedMergeVectorCount;

#endif // MED_MODEL_VECTORS_H
"""
    body: list[str] = [
        "// 由 tools/med_vectors2c.py 生成（源：med-model-vectors.json）；请勿手改。",
        '#include "med_model_vectors.h"',
        "",
    ]
    rows = []
    for i, item in enumerate(digests):
        plan_json = json.dumps(item["plan"], ensure_ascii=False, separators=(",", ":")).encode("utf-8")
        canonical = bytes.fromhex(item["canonicalHex"])
        body.extend(_emit_bytes(f"kMedDigest{i}Json", plan_json))
        body.extend(_emit_bytes(f"kMedDigest{i}Canonical", canonical))
        body.append("")
        rows.append(
            "    { "
            + f"{_c_string(str(item.get('comment', '')))}, kMedDigest{i}Json, {len(plan_json)}u, "
            + f"kMedDigest{i}Canonical, {len(canonical)}u, 0x{item['planDigest']}u }},"
        )
    body.append("const med_digest_vector_t kMedDigestVectors[] = {")
    body.extend(rows)
    body.append("};")
    body.append(f"const size_t kMedDigestVectorCount = {len(digests)}u;")
    body.append("")

    merge_rows = []
    for i, item in enumerate(merges):
        a = item["a"]
        b = item["b"]

        def ev_row(ev: dict[str, object]) -> str:
            return (
                "{ "
                + f"{_c_string(ev['eventId'])}, {_c_string(ev['slotId'])}, {_c_string(ev['itemId'])}, "
                + f"{_c_string(ev['localDate'])}, {_c_string(ev['status'])}, {1 if ev['auto'] else 0}u, "
                + f"{ev['revision']}u, {ev['updatedAtEpochMs']}LL, {ev['updatedUtcOffsetMin']}, "
                + f"{_c_string(ev['origin'])} }}"
            )

        merge_rows.append(
            f"    {{ {_c_string(str(item.get('comment', '')))}, {ev_row(a)}, {ev_row(b)}, "
            f"{WINNER_MAP[str(item['winner'])]}u }},"
        )
    body.append("const med_merge_vector_t kMedMergeVectors[] = {")
    body.extend(merge_rows)
    body.append("};")
    body.append(f"const size_t kMedMergeVectorCount = {len(merges)}u;")
    body.append("")
    return header, "\n".join(body)


def main(argv: list[str]) -> int:
    if len(argv) != 3:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    try:
        digests, merges = load_vectors(Path(argv[1]))
        header, source = render(digests, merges)
        out_dir = Path(argv[2])
        out_dir.mkdir(parents=True, exist_ok=True)
        (out_dir / "med_model_vectors.h").write_text(header, encoding="utf-8")
        (out_dir / "med_model_vectors.c").write_text(source, encoding="utf-8")
    except VectorError as exc:
        print(f"med_vectors2c: 错误: {exc}", file=sys.stderr)
        return 1
    print(f"med_vectors2c: {len(digests)} 条摘要向量 + {len(merges)} 条合并向量 → {argv[2]}/med_model_vectors.c/.h")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
