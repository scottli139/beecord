import copy
from pathlib import Path
import subprocess
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))

from check_product_copy import (
    DEFAULT_POSTERS,
    ROOT,
    check_markdown_links,
    check_poster_copy_strings,
    check_readme_text,
    extract_copy_json,
)


class ProductCopyGateTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.readme_path = ROOT / "README.md"
        cls.readme_text = cls.readme_path.read_text(encoding="utf-8")
        cls.poster_dir = ROOT / "docs/images/src"

    def test_real_readme_and_links_pass(self):
        self.assertEqual(check_readme_text(self.readme_text), [])
        errors, checked = check_markdown_links(self.readme_text, self.readme_path)
        self.assertEqual(errors, [])
        self.assertGreater(checked, 30)

    def test_real_posters_pass(self):
        for name in DEFAULT_POSTERS:
            copy_obj = extract_copy_json((self.poster_dir / name).read_text(encoding="utf-8"))
            self.assertEqual(check_poster_copy_strings(copy_obj, name), [], name)

    def test_readme_internal_codes_caught(self):
        for bad in ["首页 H1", "代号 L3", "组件 W2", "W1 卡", "five-slot card view", "零死区", "9×9 dead zone"]:
            mutant = self.readme_text.replace("## Quick start", f"- {bad}\n\n## Quick start", 1)
            self.assertTrue(check_readme_text(mutant), f"should catch: {bad}")

    def test_readme_urls_with_lowercase_h1_not_flagged(self):
        mutant = self.readme_text + "\n![alt](docs/images/h1-home-porcelain.png)\n"
        self.assertEqual(check_readme_text(mutant), [])

    def test_release_history_in_product_sections_caught(self):
        sec = "## What works today\n\n| A | B |\n|---|---|\n| x | released in 0.5.11 |\n"
        self.assertTrue(check_readme_text("## Other\n\nok\n\n" + sec))

    def test_version_number_in_product_section_caught(self):
        sec = "## What works today\n\n- 新增 0.5.12 特性\n"
        errs = check_readme_text(sec)
        self.assertTrue(any("版本号" in e for e in errs))

    def test_version_in_quick_start_allowed(self):
        sec = "## Why Beecord\n\nok\n\n## What works today\n\nClean product text.\n\n### 2.16 desktop experience\n\nok\n\n## Quick start\n\nDownload 0.5.10 DMG.\n"
        self.assertEqual(check_readme_text(sec), [])

    def test_shipped_history_in_roadmap_caught(self):
        mutant = self.readme_text.replace(
            "- Explore additional desktop widget ideas",
            "- Medication shipped in 0.5.0 for 2.16.\n- Explore additional desktop widget ideas",
            1,
        )
        self.assertTrue(any("Roadmap" in e for e in check_readme_text(mutant)))

    def test_broken_links_and_anchors_caught(self):
        errs, _ = check_markdown_links("[a](docs/no-such-file-12345.md)\n[b](#no-such-anchor-12345)", self.readme_path)
        self.assertEqual(len(errs), 2)
        # Code-span example must not be treated as a link
        errs2, _ = check_markdown_links("`[example](not-a-real-file.xyz)`", self.readme_path)
        self.assertEqual(errs2, [])

    def test_poster_copy_negative_mutations(self):
        base = extract_copy_json((self.poster_dir / "render-h1-home-gallery.html").read_text(encoding="utf-8"))
        mutations = [
            "主按钮圆角内 9×9 网格零死区",
            "Home H1 电平",
            "1.2s L3 celebration FX",
            "通用五槽卡组件",
            "当前生产上屏两张卡",
            "点按热区统一",
        ]
        for m in mutations:
            c = copy.deepcopy(base)
            c["zh"]["steps"][0][1] = m
            self.assertTrue(check_poster_copy_strings(c, "mutant"), f"poster mutation not caught: {m}")

    def test_extract_copy_invalid_raises(self):
        with self.assertRaises(ValueError):
            extract_copy_json("<html>no copy symbol</html>")

    def test_cli_exit_code_on_repo(self):
        script = ROOT / "tools" / "check_product_copy.py"
        proc = subprocess.run([sys.executable, str(script)], capture_output=True, text=True)
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)


if __name__ == "__main__":
    unittest.main()
