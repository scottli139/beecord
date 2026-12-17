#!/usr/bin/env python3
"""用 Sparkle 官方工具生成 stable appcast，并验证最终 DMG、发布说明和签名。"""

from __future__ import annotations

import argparse
import hashlib
import os
from pathlib import Path
import plistlib
import subprocess

from validate_appcast import AppcastValidationError, validate_appcast

PRODUCTION_PREFIX = "https://beecord.beeuc.com/dl/s/sparkle/ms/"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archives-dir", type=Path, required=True)
    parser.add_argument("--app", type=Path, required=True)
    parser.add_argument("--previous-build", type=int, required=True)
    parser.add_argument("--download-url-prefix", required=True)
    parser.add_argument("--staging", action="store_true")
    parser.add_argument("--ed-key-file", type=Path, help="仅本地 staging 可读取密钥文件；正式 CI 从标准输入传递")
    parser.add_argument(
        "--generate-appcast",
        default=os.environ.get("SPARKLE_GENERATE_APPCAST", "generate_appcast"),
    )
    parser.add_argument("--sign-update", default=os.environ.get("SPARKLE_SIGN_UPDATE", "sign_update"))
    parser.add_argument(
        "--apple-signing-identity",
        default=os.environ.get("EXPECTED_SIGNING_IDENTITY"),
        help="要求 DMG 由指定 Developer ID Application 身份签名",
    )
    arguments = parser.parse_args()
    if arguments.ed_key_file and not arguments.staging:
        parser.error("正式发布只接受 SPARKLE_ED25519_PRIVATE_KEY 环境变量，经标准输入传给 Sparkle")

    try:
        private_key = (
            arguments.ed_key_file.read_text().strip()
            if arguments.ed_key_file
            else os.environ.get("SPARKLE_ED25519_PRIVATE_KEY")
        )
        if not private_key:
            raise AppcastValidationError("需要 Sparkle 私钥")
        with (arguments.app / "Contents" / "Info.plist").open("rb") as info_file:
            info = plistlib.load(info_file)
        version = str(info["CFBundleShortVersionString"])
        basename = f"Beecord-Studio-{version}-macos-arm64"
        archive = arguments.archives_dir / f"{basename}.dmg"
        notes = arguments.archives_dir / f"{basename}.md"
        if not archive.is_file() or not notes.is_file():
            raise AppcastValidationError("发布目录必须包含最终 DMG 与同 basename 的 Markdown 发布说明")
        prefix = arguments.download_url_prefix.rstrip("/") + "/"
        if not arguments.staging and prefix != f"{PRODUCTION_PREFIX}v{version}/":
            raise AppcastValidationError(f"正式下载前缀必须为 {PRODUCTION_PREFIX}v{version}/")

        result = subprocess.run(
            [
                arguments.generate_appcast,
                "--ed-key-file", "-",
                "--download-url-prefix", prefix,
                "--maximum-deltas", "0",
                "--maximum-versions", "1",
                "--embed-release-notes",
                str(arguments.archives_dir),
            ],
            input=private_key,
            text=True,
            capture_output=True,
            check=False,
        )
        if result.returncode != 0:
            raise AppcastValidationError(result.stderr.strip() or "generate_appcast 执行失败")
        if result.stdout.strip():
            print(result.stdout.strip())

        appcast = arguments.archives_dir / "appcast.xml"
        validate_appcast(
            appcast_path=appcast,
            archive_path=archive,
            app_bundle=arguments.app,
            previous_build=arguments.previous_build,
            download_url_prefix=prefix,
            staging=arguments.staging,
            private_key=private_key,
            sign_update=arguments.sign_update,
            apple_signing_identity=arguments.apple_signing_identity,
        )
        assets = sorted([archive, notes, appcast], key=lambda path: path.name)
        checksum_lines = []
        for asset in assets:
            digest = hashlib.sha256(asset.read_bytes()).hexdigest()
            checksum_lines.append(f"{digest}  {asset.name}\n")
        (arguments.archives_dir / "SHA256SUMS.txt").write_text("".join(checksum_lines))
    except (AppcastValidationError, OSError, KeyError, plistlib.InvalidFileException) as error:
        parser.exit(1, f"appcast 发布准备失败：{error}\n")

    print("appcast 生成、签名、字段校验和 SHA-256 汇总完成")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
