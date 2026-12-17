#!/usr/bin/env python3
"""校验 Beecord 双板正式固件清单、三地址顺序和本地资产摘要。"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re

BOARDS = {
    "esp32_s3_touch_amoled_2_06": "2.06",
    "esp32_s3_touch_amoled_2_16": "2.16",
}


class FirmwareManifestValidationError(ValueError):
    pass


def _require(condition: bool, message: str) -> None:
    if not condition:
        raise FirmwareManifestValidationError(message)


def expected_urls(version: str, filename: str) -> list[str]:
    return [
        f"https://beecord.beeuc.com/dl/s/studio/ms/v{version}/{filename}",
        f"https://www.modelscope.cn/models/zhongmou/beecord-releases/resolve/master/v{version}/{filename}",
        f"https://github.com/scottli139/beecord/releases/download/v{version}/{filename}",
    ]


def validate_firmware_manifest(
    manifest_path: Path,
    version: str,
    build: int,
    assets_dir: Path | None = None,
) -> None:
    _require(re.fullmatch(r"\d+\.\d+\.\d+", version) is not None, "固件版本必须为三段数字")
    _require(isinstance(build, int) and not isinstance(build, bool) and build > 0, "固件 build 必须为正整数")
    try:
        manifest = json.loads(manifest_path.read_text())
    except (OSError, json.JSONDecodeError) as error:
        raise FirmwareManifestValidationError(f"无法读取固件清单：{error}") from error
    _require(isinstance(manifest, dict), "固件清单必须为 JSON 对象")
    _require(manifest.get("schema") == "beecord-firmware/1", "固件清单 schema 无效")
    _require(manifest.get("channel") == "stable", "正式固件清单 channel 必须为 stable")
    signature = manifest_path.with_name(manifest_path.name + ".sig")
    _require(signature.is_file() and signature.stat().st_size == 64, "清单签名必须为 64 字节")

    images = manifest.get("images")
    _require(isinstance(images, list) and len(images) == len(BOARDS), "正式清单必须且只能包含双板镜像")
    _require(all(isinstance(image, dict) for image in images), "镜像条目必须为 JSON 对象")
    by_board = {image.get("boardId"): image for image in images}
    _require(set(by_board) == set(BOARDS), "正式清单 boardId 必须准确覆盖 2.06 与 2.16")

    for board_id, board_suffix in BOARDS.items():
        image = by_board[board_id]
        filename = f"beecord-{version}-esp32-s3-touch-amoled-{board_suffix}.bin"
        _require(image.get("version") == version, f"{board_id} 版本与发布版本不一致")
        image_build = image.get("build")
        _require(
            isinstance(image_build, int) and not isinstance(image_build, bool) and image_build == build,
            f"{board_id} build 与发布 build 不一致",
        )
        _require(image.get("partitionSchema") == "ab-v1", f"{board_id} 必须使用 ab-v1 分区")
        minimum_app_build = image.get("minimumAppBuild")
        _require(
            isinstance(minimum_app_build, int)
            and not isinstance(minimum_app_build, bool)
            and minimum_app_build >= 0,
            f"{board_id} minimumAppBuild 无效",
        )
        size = image.get("size")
        _require(
            isinstance(size, int) and not isinstance(size, bool) and 0 < size <= 4 * 1024 * 1024,
            f"{board_id} 镜像大小无效",
        )
        digest = image.get("sha256")
        _require(isinstance(digest, str) and re.fullmatch(r"[0-9a-f]{64}", digest) is not None,
                 f"{board_id} SHA-256 无效")
        _require(image.get("urls") == expected_urls(version, filename),
                 f"{board_id} urls 必须依次为自有入口、ModelScope、GitHub 的固定版本应用 BIN")

        if assets_dir is not None:
            asset = assets_dir / filename
            _require(asset.is_file(), f"缺少资产：{filename}")
            data = asset.read_bytes()
            _require(len(data) == size, f"{filename} 字节数与清单不一致")
            _require(hashlib.sha256(data).hexdigest() == digest, f"{filename} SHA-256 与清单不一致")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("--version", required=True)
    parser.add_argument("--build", required=True, type=int)
    parser.add_argument("--assets-dir", type=Path)
    arguments = parser.parse_args()
    try:
        validate_firmware_manifest(arguments.manifest, arguments.version, arguments.build, arguments.assets_dir)
    except (FirmwareManifestValidationError, OSError) as error:
        parser.exit(1, f"校验失败：{error}\n")
    print("固件清单结构、双板三地址与资产校验通过")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
