import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

from validate_firmware_manifest import (
    BOARDS,
    FirmwareManifestValidationError,
    expected_urls,
    validate_firmware_manifest,
)

ROOT = Path(__file__).resolve().parents[1]
SIGNER = ROOT / "tools" / "sign_firmware_manifest.swift"


class FirmwareManifestFixture:
    def __init__(self, root: Path):
        self.root = root
        self.version = "0.5.0"
        self.build = 612
        self.root.mkdir(parents=True, exist_ok=True)
        self.images = []
        for index, (board_id, suffix) in enumerate(BOARDS.items(), start=1):
            filename = f"beecord-{self.version}-esp32-s3-touch-amoled-{suffix}.bin"
            data = bytes([index]) * (128 + index)
            (root / filename).write_bytes(data)
            self.images.append({
                "boardId": board_id,
                "version": self.version,
                "build": self.build,
                "partitionSchema": "ab-v1",
                "size": len(data),
                "sha256": hashlib.sha256(data).hexdigest(),
                "urls": expected_urls(self.version, filename),
                "minimumAppBuild": 5,
            })
        self.manifest_path = root / "firmware-manifest.json"
        self.write()

    def write(self):
        self.manifest_path.write_text(json.dumps({
            "schema": "beecord-firmware/1",
            "channel": "stable",
            "images": self.images,
        }, sort_keys=True))
        self.manifest_path.with_name(self.manifest_path.name + ".sig").write_bytes(bytes([7]) * 64)

    def validate(self):
        validate_firmware_manifest(self.manifest_path, self.version, self.build, self.root)


class ValidateFirmwareManifestTests(unittest.TestCase):
    def setUp(self):
        self.temporary_directory = tempfile.TemporaryDirectory()
        self.fixture = FirmwareManifestFixture(Path(self.temporary_directory.name))

    def tearDown(self):
        self.temporary_directory.cleanup()

    def assert_invalid(self, message: str):
        with self.assertRaisesRegex(FirmwareManifestValidationError, message):
            self.fixture.validate()

    def test_valid_double_board_manifest(self):
        self.fixture.validate()

    def test_rejects_wrong_url_order_and_hosts(self):
        invalid_urls = [
            list(reversed(self.fixture.images[0]["urls"])),
            ["https://example.com/image.bin"] + self.fixture.images[0]["urls"][1:],
            ["https://beecord.beeuc.com/dl/ms/v0.5.0/image.bin"] + self.fixture.images[0]["urls"][1:],
            self.fixture.images[0]["urls"][:2],
        ]
        for urls in invalid_urls:
            with self.subTest(urls=urls):
                original = self.fixture.images[0]["urls"]
                self.fixture.images[0]["urls"] = urls
                self.fixture.write()
                self.assert_invalid("urls")
                self.fixture.images[0]["urls"] = original
                self.fixture.write()

    def test_rejects_merged_image_in_manifest(self):
        self.fixture.images[0]["urls"][0] = self.fixture.images[0]["urls"][0].replace("2.06.bin", "2.06-merged.bin")
        self.fixture.write()
        self.assert_invalid("urls")

    def test_rejects_asset_digest_mismatch(self):
        asset = self.fixture.root / "beecord-0.5.0-esp32-s3-touch-amoled-2.06.bin"
        asset.write_bytes(b"changed")
        self.assert_invalid("字节数|SHA-256")

    def test_rejects_missing_board(self):
        self.fixture.images.pop()
        self.fixture.write()
        self.assert_invalid("双板镜像")

    def test_rejects_invalid_signature_length(self):
        self.fixture.manifest_path.with_name(self.fixture.manifest_path.name + ".sig").write_bytes(b"short")
        self.assert_invalid("64 字节")

    def test_signer_emits_three_ordered_urls(self):
        output = self.fixture.root / "signed"
        key = self.fixture.root / "manifest-test.key"
        key.write_bytes(bytes([9]) * 32)
        command = [
            "swift", str(SIGNER), str(key), str(output), self.fixture.version, str(self.fixture.build), "5",
            f"https://beecord.beeuc.com/dl/s/studio/ms/v{self.fixture.version}",
            f"https://www.modelscope.cn/models/zhongmou/beecord-releases/resolve/master/v{self.fixture.version}",
            f"https://github.com/scottli139/beecord/releases/download/v{self.fixture.version}",
        ]
        for board_id, suffix in BOARDS.items():
            filename = f"beecord-{self.fixture.version}-esp32-s3-touch-amoled-{suffix}.bin"
            command.append(f"{board_id}={self.fixture.root / filename}")
        result = subprocess.run(command, cwd=ROOT, text=True, capture_output=True, check=False)
        self.assertEqual(result.returncode, 0, result.stderr)
        validate_firmware_manifest(
            output / "firmware-manifest.json", self.fixture.version, self.fixture.build, output
        )
        manifest = json.loads((output / "firmware-manifest.json").read_text())
        for image in manifest["images"]:
            self.assertEqual(len(image["urls"]), 3)
            self.assertEqual(image["urls"], expected_urls(self.fixture.version, Path(image["urls"][0]).name))


if __name__ == "__main__":
    unittest.main()
