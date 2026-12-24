#!/usr/bin/env python3
"""产品向文案门禁（纯标准库、离线秒级执行）。

检查对象：
1. README.md 中的内部方案代号、构件／测试术语与产品章节的发版流水账；
2. docs/images/src/render-*-gallery.html 内 `const COPY = {...}` 的画面文案字符串
   （这些字符串会被渲染进 PNG，普通 Markdown 链接检查看不到）；
3. README.md 相对链接文件存在性与页内／跨 Markdown 标题锚点。

不检查 `docs/` 内部设计与测试规范文档——那些文档允许使用 H1 等设计规范编号。
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_POSTERS = [
    "render-h1-home-gallery.html",
    "render-widgets-sticker-gallery.html",
    "render-hanoi-gallery.html",
]

# 高置信内部代号（区分大小写、词边界，避免误伤 URL 里小写 h1 文件名或普通英文单词）。
CODE_PATTERNS = [
    re.compile(r"\bH1\b"),
    re.compile(r"\bL3\b"),
    re.compile(r"\bW[123]\b"),
]
# 产品文案全局禁用的高置信内部构件／测试指标短语。
PHRASE_PATTERNS = [
    re.compile(r"five-slot", re.I),
    re.compile(r"五槽"),
    re.compile(r"贴纸小组件"),
    re.compile(r"零死区"),
    re.compile(r"dead\s*zone", re.I),
    re.compile(r"desktop-recorder\s+candidate", re.I),
]

# 面向用户的产品功能小节：禁版本号与发版说明动词。
PRODUCT_SECTION_PREFIXES = [
    "## What works today",
    "## Why Beecord",
    "### 2.16 desktop experience",
]
RELEASE_WORD_PATTERNS = [
    re.compile(r"\breleased\s+in\s+\d+\.\d", re.I),
    re.compile(r"\bships?\s+in\s+\d+\.\d", re.I),
    re.compile(r"\bshipped\s+in\s+\d+\.\d", re.I),
    re.compile(r"新增"),
    re.compile(r"本次更新"),
]
VERSION_RE = re.compile(r"\d+\.\d+\.\d+")


def _strip_code_spans(text):
    text = re.sub(r"```.*?```", "", text, flags=re.S)
    return re.sub(r"`[^`\n]*`", "", text)


def github_slug(heading):
    h = re.sub(r"<[^>]+>", "", heading).strip().lower()
    h = re.sub(r"\s+#*$", "", h)
    out = []
    for ch in h:
        if ch.isalnum() or ch in ("-", "_", " "):
            out.append(ch)
    return "".join(out).replace(" ", "-")


def heading_slugs(markdown_text):
    slugs = set()
    for line in markdown_text.splitlines():
        m = re.match(r"^(#{1,6})\s+(.*)$", line)
        if m:
            slugs.add(github_slug(m.group(2)))
    return slugs


def check_markdown_links(text, file_path):
    errors = []
    path = Path(file_path)
    clean = _strip_code_spans(text)
    slugs = heading_slugs(text)
    checked = 0
    for m in re.finditer(r"\]\(([^)\n]+)\)", clean):
        url = m.group(1).strip()
        if url.startswith(("http://", "https://", "mailto:")):
            continue
        if url.startswith("#"):
            checked += 1
            if url[1:] not in slugs:
                errors.append(f"页内锚点不存在: #{url[1:]}")
            continue
        parts = url.split("#", 1)
        target = (path.parent / parts[0]).resolve()
        checked += 1
        if not target.exists():
            errors.append(f"相对链接目标不存在: {url}")
        elif len(parts) == 2 and parts[1] and target.suffix.lower() == ".md":
            target_slugs = heading_slugs(target.read_text(encoding="utf-8"))
            if parts[1] not in target_slugs:
                errors.append(f"跨文件锚点不存在: {url}")
    return errors, checked


def extract_markdown_section(markdown_text, heading_prefix):
    """取某个 # 或 ## 标题起始到下一个同级或更高级标题前的文本。"""
    lines = markdown_text.splitlines()
    level = len(heading_prefix) - len(heading_prefix.lstrip("#"))
    out = []
    active = False
    for line in lines:
        m = re.match(r"^(#{1,6})\s+", line)
        if line.startswith(heading_prefix) and (len(line) == len(heading_prefix) or line[len(heading_prefix)] in (" ", "\t")):
            active = True
            out.append(line)
            continue
        if active and m and len(m.group(1)) <= level:
            break
        if active:
            out.append(line)
    return "\n".join(out)


def check_readme_text(text):
    errors = []
    clean = _strip_code_spans(text)
    # 去掉图片 URL 与链接目标，仅检查可见文本（alt 与正文）
    visible_only_lines = []
    for line in clean.splitlines():
        line = re.sub(r"!\[[^\]]*\]\([^)]+\)", lambda m: m.group(0).split("](")[0] + "]", line)
        line = re.sub(r"\[([^\]]*)\]\([^)]+\)", r"\1", line)
        visible_only_lines.append(line)
    visible = "\n".join(visible_only_lines)

    for pat in CODE_PATTERNS:
        for m in pat.finditer(visible):
            errors.append(f"README 可见文案含内部代号 {m.group(0)!r}")
    for pat in PHRASE_PATTERNS:
        if pat.search(visible):
            errors.append(f"README 可见文案含构件／测试短语 {pat.pattern!r}")

    for prefix in PRODUCT_SECTION_PREFIXES:
        sec = extract_markdown_section(text, prefix)
        if not sec:
            errors.append(f"README 缺少预期产品小节 {prefix!r}（结构变更时请同步门禁白名单）")
            continue
        sec_clean = _strip_code_spans(sec)
        for pat in RELEASE_WORD_PATTERNS:
            if pat.search(sec_clean):
                errors.append(f"产品小节 {prefix!r} 含发版说明措辞: {pat.pattern}")
        mv = VERSION_RE.search(sec_clean)
        if mv:
            errors.append(f"产品小节 {prefix!r} 出现具体版本号 {mv.group(0)}（版本信息统一放版本说明／Releases）")

    roadmap = extract_markdown_section(text, "## Roadmap")
    if roadmap and re.search(r"\b(shipped|released)\s+in\s+\d+\.\d", roadmap, re.I):
        errors.append("Roadmap 含已完成发版记录（应移至 CHANGELOG／Releases，Roadmap 只写未来计划）")
    return errors


def extract_copy_json(html_text):
    m = re.search(r"const COPY = (\{.*?\});\n", html_text, flags=re.S)
    if not m:
        raise ValueError("未找到 const COPY = {...}; 定义")
    return json.loads(m.group(1))


def iter_strings(obj, path="COPY"):
    if type(obj) is str:
        yield path, obj
    elif type(obj) is dict:
        for k, v in obj.items():
            for item in iter_strings(v, f"{path}.{k}"):
                yield item
    elif type(obj) in (list, tuple):
        for i, v in enumerate(obj):
            for item in iter_strings(v, f"{path}[{i}]"):
                yield item


COPY_FORBIDDEN = [
    re.compile(r"\bH1\b"),
    re.compile(r"\bL3\b"),
    re.compile(r"\bW[123]\b"),
    re.compile(r"five-slot", re.I),
    re.compile(r"五槽"),
    re.compile(r"零死区"),
    re.compile(r"dead\s*zone", re.I),
    re.compile(r"网格"),
    re.compile(r"热区"),
    re.compile(r"生产上屏"),
    re.compile(r"当前生产"),
    re.compile(r"\d+(?:\.\d+)?\s*(?:毫秒|ms)\b", re.I),
    re.compile(r"1\.2\s*(?:秒|s)\b", re.I),
]


def check_poster_copy_strings(copy_obj, source_name="poster"):
    errors = []
    for loc, s in iter_strings(copy_obj):
        for pat in COPY_FORBIDDEN:
            if pat.search(s):
                errors.append(f"{source_name} {loc} 含内部代号／测试指标／发版词 ({s!r} 命中 {pat.pattern!r})")
    for lang in ("zh", "en"):
        if lang not in copy_obj or "steps" not in copy_obj[lang]:
            errors.append(f"{source_name} COPY 缺少 {lang}.steps")
    return errors


def main(argv=None):
    import argparse
    parser = argparse.ArgumentParser(description="检查 README 与海报 COPY 的产品向文案及 README 链接锚点")
    parser.add_argument("--readme", default=str(ROOT / "README.md"))
    parser.add_argument("--poster-src-dir", default=str(ROOT / "docs/images/src"))
    parser.add_argument("--poster", action="append", default=None, help="海报源 HTML 文件名（默认检查三张专题海报）")
    args = parser.parse_args(argv)

    readme_path = Path(args.readme)
    poster_dir = Path(args.poster_src_dir)
    errors = []

    text = readme_path.read_text(encoding="utf-8")
    errors.extend(f"README: {e}" for e in check_readme_text(text))
    link_errors, checked_links = check_markdown_links(text, readme_path)
    errors.extend(f"README: {e}" for e in link_errors)

    posters = args.poster if args.poster else DEFAULT_POSTERS
    for name in posters:
        html_path = poster_dir / name
        try:
            copy_obj = extract_copy_json(html_path.read_text(encoding="utf-8"))
        except Exception as exc:
            errors.append(f"{name}: 解析 COPY JSON 失败: {exc}")
            continue
        errors.extend(check_poster_copy_strings(copy_obj, name))

    if errors:
        print(f"产品文案门禁未通过（{len(errors)} 项错误）：", file=sys.stderr)
        for e in errors:
            print(f"  - {e}", file=sys.stderr)
        return 1
    print(f"产品文案门禁通过：README 无内部代号／发版流水账、{checked_links} 个链接与锚点有效、{len(posters)} 份海报 COPY 文案干净")
    return 0


if __name__ == "__main__":
    sys.exit(main())
