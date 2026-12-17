import base64
import os
from pathlib import Path
import plistlib
import subprocess
import tempfile
import unittest

from validate_appcast import AppcastValidationError, derive_public_key, validate_appcast

PREFIX = "https://beecord.beeuc.com/dl/s/sparkle/ms/v0.4.5/"
STAGING_PREFIX = "https://www.modelscope.cn/models/zhongmou/beecord-releases/resolve/master/staging/pr4/0.4.5/"
BUNDLE_ID = "com.beeuc.beecord.studio"
SIGN_UPDATE = os.environ.get("SPARKLE_SIGN_UPDATE")
PUBLIC_KEY = base64.b64encode(bytes([7] * 32)).decode()
ARCHIVE_SIGNATURE = base64.b64encode(bytes([3] * 64)).decode()
FEED_SIGNATURE = base64.b64encode(bytes([4] * 64)).decode()


class AppcastFixture:
    def __init__(self, root: Path, public_key: str = PUBLIC_KEY):
        self.root = root
        self.archive = root / "Beecord-Studio-0.4.5-macos-arm64.dmg"
        self.archive.write_bytes(b"Beecord appcast test archive")
        self.appcast = root / "appcast.xml"
        self.app = root / "Beecord Studio.app"
        contents = self.app / "Contents"
        contents.mkdir(parents=True)
        with (contents / "Info.plist").open("wb") as info_file:
            plistlib.dump(
                {
                    "CFBundleShortVersionString": "0.4.5",
                    "CFBundleVersion": "10",
                    "CFBundleIdentifier": BUNDLE_ID,
                    "LSMinimumSystemVersion": "15.0",
                    "SUPublicEDKey": public_key,
                    "SURequireSignedFeed": True,
                    "SUAllowsAutomaticUpdates": False,
                    "SUAutomaticallyUpdate": False,
                },
                info_file,
            )

    def write(self, signature: str = ARCHIVE_SIGNATURE, signed_feed: bool = True, prefix: str = PREFIX) -> None:
        prefix = f'''<?xml version="1.0" encoding="utf-8"?>
<rss xmlns:sparkle="http://www.andymatuschak.org/xml-namespaces/sparkle" version="2.0">
  <channel>
    <title>BeecordStudio</title>
    <sparkle:bundleIdentifier>{BUNDLE_ID}</sparkle:bundleIdentifier>
    <item>
      <title>0.4.5</title>
      <pubDate>Tue, 15 Dec 2026 00:00:00 +0800</pubDate>
      <sparkle:version>10</sparkle:version>
      <sparkle:shortVersionString>0.4.5</sparkle:shortVersionString>
      <sparkle:minimumSystemVersion>15.0</sparkle:minimumSystemVersion>
      <sparkle:hardwareRequirements>arm64</sparkle:hardwareRequirements>
      <description sparkle:format="markdown"><![CDATA[# Staging\n\n测试发布说明。]]></description>
      <enclosure url="{prefix}{self.archive.name}" length="{self.archive.stat().st_size}" type="application/octet-stream" sparkle:edSignature="{signature}" />
    </item>
  </channel>
</rss>'''
        if signed_feed:
            prefix += f"<!-- sparkle-signatures:\nedSignature: {FEED_SIGNATURE}\nlength: {len(prefix.encode())}\n-->"
        self.appcast.write_text(prefix)

    def rewrite(self, old: str, new: str) -> None:
        original = self.appcast.read_text()
        self.assert_replaced(old in original)
        prefix, marker, signature = original.partition("<!-- sparkle-signatures:")
        prefix = prefix.replace(old, new)
        signature = signature.replace(old, new)
        if marker:
            fields = signature.split("length:", 1)
            prefix += f"{marker}{fields[0]}length: {len(prefix.encode())}\n-->"
        self.appcast.write_text(prefix)

    @staticmethod
    def assert_replaced(condition: bool) -> None:
        if not condition:
            raise AssertionError("fixture 替换目标不存在")

    def validate(
        self,
        previous_build: int = 9,
        private_key: str | None = None,
        apple_signing_identity: str | None = None,
        codesign: str = "codesign",
        prefix: str = PREFIX,
        staging: bool = False,
    ) -> None:
        validate_appcast(
            appcast_path=self.appcast,
            archive_path=self.archive,
            app_bundle=self.app,
            previous_build=previous_build,
            download_url_prefix=prefix,
            staging=staging,
            private_key=private_key,
            sign_update=SIGN_UPDATE or "sign_update",
            apple_signing_identity=apple_signing_identity,
            codesign=codesign,
        )

    def fake_codesign(self, identity: str | None, valid: bool = True) -> str:
        executable = self.root / "codesign"
        if not valid:
            executable.write_text("#!/bin/sh\nexit 1\n")
        else:
            executable.write_text(
                "#!/bin/sh\n"
                "if [ \"$1\" = \"--display\" ]; then\n"
                f"  printf 'Authority={identity}\\n' >&2\n"
                "fi\n"
                "exit 0\n"
            )
        executable.chmod(0o755)
        return str(executable)


class ValidateAppcastTests(unittest.TestCase):
    def setUp(self):
        self.temporary_directory = tempfile.TemporaryDirectory()
        self.fixture = AppcastFixture(Path(self.temporary_directory.name))
        self.fixture.write()

    def tearDown(self):
        self.temporary_directory.cleanup()

    def assert_invalid(self, message: str, previous_build: int = 9):
        with self.assertRaisesRegex(AppcastValidationError, message):
            self.fixture.validate(previous_build=previous_build)

    def test_valid_fixture(self):
        self.fixture.validate()

    def test_valid_staging_prefix(self):
        self.fixture.write(prefix=STAGING_PREFIX)
        self.fixture.validate(prefix=STAGING_PREFIX, staging=True)

    def test_rejects_invalid_download_prefixes(self):
        prefixes = [
            "http://beecord.beeuc.com/dl/s/sparkle/ms/v0.4.5/",
            "https://example.com/dl/s/sparkle/ms/v0.4.5/",
            "https://beecord.beeuc.com/dl/ms/v0.4.5/",
            "https://beecord.beeuc.com/dl/s/docs/ms/v0.4.5/",
            "https://beecord.beeuc.com/dl/s/sparkle/ms/v0.4.6/",
            "https://beecord.beeuc.com/dl/s/sparkle/ms/v0.4.5/?x=1",
            "https://beecord.beeuc.com/dl/s/sparkle/ms/v0.4.5/#fragment",
        ]
        for prefix in prefixes:
            with self.subTest(prefix=prefix):
                self.fixture.write(prefix=prefix)
                with self.assertRaisesRegex(AppcastValidationError, "下载前缀必须为"):
                    self.fixture.validate(prefix=prefix)

    def test_staging_rejects_production_prefix(self):
        with self.assertRaisesRegex(AppcastValidationError, "下载前缀必须为"):
            self.fixture.validate(staging=True)

    def test_valid_apple_signing_identity(self):
        identity = "Developer ID Application: Test (TEAM)"
        codesign = self.fixture.fake_codesign(identity)
        self.fixture.validate(apple_signing_identity=identity, codesign=codesign)

    def test_rejects_missing_apple_signature(self):
        identity = "Developer ID Application: Test (TEAM)"
        codesign = self.fixture.fake_codesign(identity, valid=False)
        with self.assertRaisesRegex(AppcastValidationError, "Apple Developer ID"):
            self.fixture.validate(apple_signing_identity=identity, codesign=codesign)

    def test_rejects_wrong_apple_signing_identity(self):
        codesign = self.fixture.fake_codesign("Developer ID Application: Other (TEAM)")
        with self.assertRaisesRegex(AppcastValidationError, "签名身份不符合预期"):
            self.fixture.validate(
                apple_signing_identity="Developer ID Application: Test (TEAM)",
                codesign=codesign,
            )

    def test_build_must_increase(self):
        self.assert_invalid("必须大于上一正式 build", previous_build=10)

    def test_rejects_wrong_url(self):
        self.fixture.rewrite(PREFIX, "https://example.com/staging/")
        self.assert_invalid("下载地址")

    def test_rejects_missing_bundle_identifier(self):
        self.fixture.rewrite(f"    <sparkle:bundleIdentifier>{BUNDLE_ID}</sparkle:bundleIdentifier>\n", "")
        self.assert_invalid("bundleIdentifier")

    def test_rejects_delta(self):
        self.fixture.rewrite("      <enclosure ", "      <sparkle:delta url=\"https://example.com/delta\" />\n      <enclosure ")
        self.assert_invalid("delta")

    def test_rejects_wrong_length(self):
        self.fixture.rewrite(f'length="{self.fixture.archive.stat().st_size}"', 'length="1"')
        self.assert_invalid("length")

    def test_rejects_invalid_feed_signature(self):
        self.fixture.rewrite(FEED_SIGNATURE, "not-base64")
        self.assert_invalid("feed EdDSA")

    def test_rejects_missing_feed_signature(self):
        self.fixture.write(signed_feed=False)
        self.assert_invalid("整份 feed 签名")


@unittest.skipUnless(SIGN_UPDATE and Path(SIGN_UPDATE).is_file(), "需要 Sparkle sign_update")
class ValidateAppcastSignatureTests(unittest.TestCase):
    def setUp(self):
        self.temporary_directory = tempfile.TemporaryDirectory()
        self.private_key = base64.b64encode(os.urandom(32)).decode()
        self.public_key = derive_public_key(self.private_key)
        self.fixture = AppcastFixture(Path(self.temporary_directory.name), public_key=self.public_key)

    def tearDown(self):
        self.temporary_directory.cleanup()

    def sign(self, path: Path) -> str:
        result = subprocess.run(
            [SIGN_UPDATE, "--ed-key-file", "-", "-p", str(path)],
            input=self.private_key,
            text=True,
            capture_output=True,
            check=False,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout.strip()

    def make_signed_fixture(self, tamper_archive: bool = False):
        signature = base64.b64encode(bytes([3] * 64)).decode() if tamper_archive else self.sign(self.fixture.archive)
        self.fixture.write(signature=signature, signed_feed=False)
        result = subprocess.run(
            [SIGN_UPDATE, "--ed-key-file", "-", "--disable-signing-warning", str(self.fixture.appcast)],
            input=self.private_key,
            text=True,
            capture_output=True,
            check=False,
        )
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_valid_feed_and_archive_signatures(self):
        self.make_signed_fixture()
        self.fixture.validate(private_key=self.private_key)

    def test_rejects_modified_feed(self):
        self.make_signed_fixture()
        self.fixture.rewrite("<title>BeecordStudio</title>", "<title>BeecordStudiX</title>")
        with self.assertRaisesRegex(AppcastValidationError, "验签失败"):
            self.fixture.validate(private_key=self.private_key)

    def test_rejects_invalid_archive_signature(self):
        self.make_signed_fixture(tamper_archive=True)
        with self.assertRaisesRegex(AppcastValidationError, "验签失败"):
            self.fixture.validate(private_key=self.private_key)


if __name__ == "__main__":
    unittest.main()
