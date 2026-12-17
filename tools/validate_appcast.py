#!/usr/bin/env python3
"""校验 Beecord Studio 的单版本 stable appcast 及最终 DMG。"""

from __future__ import annotations

import argparse
import base64
import os
import plistlib
import re
import subprocess
from pathlib import Path
import xml.etree.ElementTree as ET

SPARKLE = "http://www.andymatuschak.org/xml-namespaces/sparkle"
NS = {"sparkle": SPARKLE}
PUBLIC_KEY_TOOL = Path(__file__).with_name("sparkle_public_key.swift")
FEED_SIGNATURE = re.compile(
    rb"<!--\s*sparkle-signatures:\s*edSignature:\s*(\S+)\s*"
    rb"length:\s*(\d+)\s*-->\s*$"
)


class AppcastValidationError(ValueError):
    pass


def _require(condition: bool, message: str) -> None:
    if not condition:
        raise AppcastValidationError(message)


def _decode_signature(value: str, label: str, length: int) -> None:
    try:
        decoded = base64.b64decode(value, validate=True)
    except ValueError as error:
        raise AppcastValidationError(f"{label}不是有效的 Base64") from error
    _require(len(decoded) == length, f"{label}解码后必须为 {length} 字节")


def _single(parent: ET.Element | None, path: str, label: str) -> ET.Element:
    elements = [] if parent is None else parent.findall(path, NS)
    _require(len(elements) == 1, f"{label}必须且只能出现一次")
    return elements[0]


def derive_public_key(private_key: str, swift: str = "swift") -> str:
    result = subprocess.run(
        [swift, str(PUBLIC_KEY_TOOL)],
        input=private_key,
        text=True,
        capture_output=True,
        check=False,
    )
    _require(result.returncode == 0, "Sparkle 私钥格式无效")
    public_key = result.stdout.strip()
    _decode_signature(public_key, "Sparkle 公钥", 32)
    return public_key


def _verify_signature(
    sign_update: str,
    private_key: str,
    path: Path,
    signature: str | None,
) -> None:
    command = [sign_update, "--verify", "--ed-key-file", "-", str(path)]
    if signature is not None:
        command.append(signature)
    result = subprocess.run(
        command,
        input=private_key,
        text=True,
        capture_output=True,
        check=False,
    )
    if result.returncode != 0:
        detail = result.stderr.strip() or result.stdout.strip()
        raise AppcastValidationError(f"Sparkle 验签失败：{path.name}：{detail}")


def _verify_apple_signature(codesign: str, path: Path, identity: str) -> None:
    verified = subprocess.run(
        [codesign, "--verify", "--verbose=2", str(path)],
        text=True,
        capture_output=True,
        check=False,
    )
    if verified.returncode != 0:
        detail = verified.stderr.strip() or verified.stdout.strip()
        raise AppcastValidationError(f"DMG 未通过 Apple Developer ID 验签：{detail}")
    displayed = subprocess.run(
        [codesign, "--display", "--verbose=4", str(path)],
        text=True,
        capture_output=True,
        check=False,
    )
    if displayed.returncode != 0 or f"Authority={identity}" not in displayed.stdout + displayed.stderr:
        raise AppcastValidationError("DMG 的 Apple Developer ID 签名身份不符合预期")


def validate_appcast(
    appcast_path: Path,
    archive_path: Path,
    app_bundle: Path,
    previous_build: int,
    download_url_prefix: str,
    staging: bool = False,
    private_key: str | None = None,
    sign_update: str = "sign_update",
    swift: str = "swift",
    apple_signing_identity: str | None = None,
    codesign: str = "codesign",
) -> None:
    raw = appcast_path.read_bytes()
    _require(b"<!DOCTYPE" not in raw and b"<!ENTITY" not in raw, "appcast 不允许 DTD 或实体声明")
    try:
        root = ET.fromstring(raw)
    except ET.ParseError as error:
        raise AppcastValidationError(f"appcast XML 无效：{error}") from error

    plist_path = app_bundle / "Contents" / "Info.plist"
    with plist_path.open("rb") as plist_file:
        info = plistlib.load(plist_file)
    version = str(info.get("CFBundleShortVersionString", ""))
    build_text = str(info.get("CFBundleVersion", ""))
    bundle_id = str(info.get("CFBundleIdentifier", ""))
    minimum_system = str(info.get("LSMinimumSystemVersion", ""))
    public_key = str(info.get("SUPublicEDKey", ""))
    _require(bool(version and build_text.isdigit() and bundle_id), "App 的版本、build 或 bundle id 无效")
    build = int(build_text)
    _require(build > previous_build >= 0, f"App build {build} 必须大于上一正式 build {previous_build}")
    _require(minimum_system == "15.0", "App 最低系统版本必须为 15.0")
    _require(info.get("SURequireSignedFeed") is True, "App 必须启用 SURequireSignedFeed")
    _require(info.get("SUAllowsAutomaticUpdates") is False, "App 必须禁用自动下载")
    _require(info.get("SUAutomaticallyUpdate") is False, "App 必须禁用静默安装")
    _decode_signature(public_key, "SUPublicEDKey", 32)

    _require(root.tag == "rss" and root.get("version") == "2.0", "appcast 必须是 RSS 2.0")
    channel = _single(root, "channel", "RSS channel")
    _require(len(channel.findall("item")) == 1, "stable appcast 只能包含当前一个 item")
    item = channel.find("item")
    _require(item is not None, "appcast 缺少 item")
    _single(channel, "sparkle:bundleIdentifier", "sparkle:bundleIdentifier")
    _require(
        channel.findtext("sparkle:bundleIdentifier", namespaces=NS) == bundle_id,
        "appcast bundle id 与 App 不一致",
    )
    _require(channel.findtext("title") not in (None, ""), "appcast 缺少产品标题")
    _require(item.findtext("title") == version, "item 标题必须为 App 市场版本")
    _require(item.findtext("sparkle:version", namespaces=NS) == str(build), "item build 与 App 不一致")
    _require(
        item.findtext("sparkle:shortVersionString", namespaces=NS) == version,
        "item 市场版本与 App 不一致",
    )
    _require(
        item.findtext("sparkle:minimumSystemVersion", namespaces=NS) == "15.0",
        "item 最低系统版本必须为 15.0",
    )
    _require(
        item.findtext("sparkle:hardwareRequirements", namespaces=NS) == "arm64",
        "item 必须限定 arm64",
    )
    _require(item.find("sparkle:channel", NS) is None, "stable item 不得声明 sparkle:channel")
    _require(not item.findall("sparkle:delta", NS), "首版不得包含 delta 更新")
    description = _single(item, "description", "内嵌发布说明")
    _require(description.get(f"{{{SPARKLE}}}format") == "markdown", "发布说明必须为内嵌 Markdown")
    _require(bool(description.text and description.text.strip()), "发布说明不能为空")

    _require(archive_path.is_file() and archive_path.suffix == ".dmg", "更新包必须是存在的 DMG")
    if apple_signing_identity is not None:
        _verify_apple_signature(codesign, archive_path, apple_signing_identity)
    _require(
        archive_path.name == f"Beecord-Studio-{version}-macos-arm64.dmg",
        "DMG 文件名必须符合 Beecord-Studio-版本-macos-arm64.dmg",
    )
    download_url_prefix = download_url_prefix.rstrip("/") + "/"
    expected_prefix = (
        f"https://www.modelscope.cn/models/zhongmou/beecord-releases/resolve/master/staging/pr4/{version}/"
        if staging
        else f"https://beecord.beeuc.com/dl/s/sparkle/ms/v{version}/"
    )
    _require(download_url_prefix == expected_prefix, f"下载前缀必须为 {expected_prefix}")
    enclosure = _single(item, "enclosure", "enclosure")
    _require(
        enclosure.get("url") == download_url_prefix + archive_path.name,
        "DMG 下载地址不是固定版本目录中的最终文件",
    )
    _require(enclosure.get("length") == str(archive_path.stat().st_size), "DMG length 与实际字节数不一致")
    _require(enclosure.get("type") == "application/octet-stream", "enclosure 类型无效")
    archive_signature = enclosure.get(f"{{{SPARKLE}}}edSignature", "")
    _decode_signature(archive_signature, "DMG EdDSA 签名", 64)

    signature_match = FEED_SIGNATURE.search(raw)
    _require(signature_match is not None, "appcast 末尾缺少整份 feed 签名")
    assert signature_match is not None
    _require(
        int(signature_match.group(2)) == signature_match.start(),
        "appcast feed 签名长度与 XML 正文不一致",
    )
    feed_signature = signature_match.group(1).decode("ascii")
    _decode_signature(feed_signature, "feed EdDSA 签名", 64)

    if private_key is not None:
        _require(derive_public_key(private_key, swift=swift) == public_key, "Sparkle 私钥与 App 公钥不匹配")
        _verify_signature(sign_update, private_key, appcast_path, None)
        _verify_signature(sign_update, private_key, archive_path, archive_signature)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("appcast", type=Path)
    parser.add_argument("--archive", type=Path, required=True)
    parser.add_argument("--app", type=Path, required=True, dest="app_bundle")
    parser.add_argument("--previous-build", type=int, required=True)
    parser.add_argument("--download-url-prefix", required=True)
    parser.add_argument("--staging", action="store_true")
    parser.add_argument("--verify-signatures", action="store_true")
    parser.add_argument(
        "--sign-update",
        default=os.environ.get("SPARKLE_SIGN_UPDATE", "sign_update"),
        help="Sparkle sign_update 路径；也可通过 SPARKLE_SIGN_UPDATE 设置",
    )
    parser.add_argument("--swift", default="swift")
    parser.add_argument(
        "--apple-signing-identity",
        default=os.environ.get("EXPECTED_SIGNING_IDENTITY"),
        help="要求 DMG 由指定 Developer ID Application 身份签名",
    )
    parser.add_argument("--codesign", default=os.environ.get("CODESIGN", "codesign"))
    arguments = parser.parse_args()
    private_key = None
    if arguments.verify_signatures:
        private_key = os.environ.get("SPARKLE_ED25519_PRIVATE_KEY")
        if not private_key:
            parser.error("验签需要环境变量 SPARKLE_ED25519_PRIVATE_KEY")
    try:
        validate_appcast(
            appcast_path=arguments.appcast,
            archive_path=arguments.archive,
            app_bundle=arguments.app_bundle,
            previous_build=arguments.previous_build,
            download_url_prefix=arguments.download_url_prefix,
            staging=arguments.staging,
            private_key=private_key,
            sign_update=arguments.sign_update,
            swift=arguments.swift,
            apple_signing_identity=arguments.apple_signing_identity,
            codesign=arguments.codesign,
        )
    except (AppcastValidationError, OSError, plistlib.InvalidFileException) as error:
        parser.exit(1, f"校验失败：{error}\n")
    print("appcast 结构、版本、下载地址和文件长度校验通过")
    if private_key is not None:
        print("Sparkle 私钥与 App 公钥匹配，feed 与 DMG 验签通过")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
