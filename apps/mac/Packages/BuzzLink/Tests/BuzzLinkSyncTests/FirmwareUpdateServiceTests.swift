@testable import BuzzLinkSync
@testable import BuzzLink
import BuzzLinkCore
import BuzzLinkSimCore
import BuzzLinkTestSupport
import CryptoKit
import Foundation
import XCTest

private struct StubError: LocalizedError {
    let message: String
    var errorDescription: String? { message }
}

private struct StubFetcher: FirmwareArtifactFetching {
    let responses: [String: Result<Data, any Error>]

    func data(from url: URL, maxBytes: Int) async throws -> Data {
        guard let result = responses[url.absoluteString] else {
            throw StubError(message: "missing \(url.absoluteString)")
        }
        let data = try result.get()
        guard data.count <= maxBytes else {
            throw FirmwareUpdateError.imageMismatch
        }
        return data
    }
}

final class FirmwareUpdateServiceTests: XCTestCase {
    private let manifestURL = URL(string: "https://github.test/firmware-manifest.json")!
    private let signatureURL = URL(string: "https://github.test/firmware-manifest.json.sig")!
    private let mirrorURL = URL(string: "https://modelscope.test/stable.json")!
    private let mirrorSignatureURL = URL(string: "https://modelscope.test/stable.json.sig")!
    private let binaryURL = URL(string: "https://github.test/image.bin")!
    private let mirrorBinaryURL = URL(string: "https://modelscope.test/image.bin")!

    private func fixture(size: Int = 8) -> (image: FirmwareImageManifest, manifest: Data,
                                            signature: Data, publicKey: Data, bytes: Data) {
        let bytes = Data((0..<size).map { UInt8($0 & 0xFF) })
        let digest = SHA256.hash(data: bytes).map { String(format: "%02x", $0) }.joined()
        let image = FirmwareImageManifest(
            boardId: "esp32_s3_touch_amoled_2_06", version: "0.6.0-m6", build: 601,
            partitionSchema: "ab-v1", size: UInt32(size), sha256: digest,
            urls: [binaryURL.absoluteString, mirrorBinaryURL.absoluteString], minimumAppBuild: 5
        )
        let manifest = try! JSONEncoder().encode(FirmwareManifest(images: [image]))
        let key = Curve25519.Signing.PrivateKey()
        let signature = try! key.signature(for: manifest)
        return (image, manifest, signature, key.publicKey.rawRepresentation, bytes)
    }

    private func loader(publicKey: Data, fetcher: StubFetcher) -> FirmwareManifestLoader {
        FirmwareManifestLoader(primaryManifest: manifestURL, primarySignature: signatureURL,
                               mirrorManifest: mirrorURL, mirrorSignature: mirrorSignatureURL,
                               publicKey: publicKey, fetcher: fetcher)
    }

    private func temporaryDirectory() -> URL {
        let url = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try! FileManager.default.createDirectory(at: url, withIntermediateDirectories: true)
        return url
    }

    private func cleanup(_ url: URL) {
        try? FileManager.default.removeItem(at: url)
    }

    func testManifestSignatureAndPackageDownload() async throws {
        let fixture = fixture()
        let fetcher = StubFetcher(responses: [
            manifestURL.absoluteString: .success(fixture.manifest),
            signatureURL.absoluteString: .success(fixture.signature),
            binaryURL.absoluteString: .success(fixture.bytes)
        ])
        let manifest = try await loader(publicKey: fixture.publicKey, fetcher: fetcher).load()
        XCTAssertNotNil(manifest.candidate(boardId: fixture.image.boardId,
                                          partitionSchema: "ab-v1", currentBuild: 600, appBuild: 5))
        let directory = temporaryDirectory()
        defer { cleanup(directory) }
        let package = try await FirmwarePackageDownloader(fetcher: fetcher, cacheDirectory: directory)
            .download(fixture.image)
        XCTAssertEqual(package.data, fixture.bytes)
        XCTAssertTrue(FileManager.default.fileExists(atPath: package.fileURL.path))
        XCTAssertEqual(package.fileURL.lastPathComponent, "\(fixture.image.sha256).bin")
    }

    func testMirrorFallbackAndDigestRejection() async throws {
        let fixture = fixture()
        let fetcher = StubFetcher(responses: [
            manifestURL.absoluteString: .failure(StubError(message: "offline")),
            mirrorURL.absoluteString: .success(fixture.manifest),
            mirrorSignatureURL.absoluteString: .success(fixture.signature),
            binaryURL.absoluteString: .success(Data("bad".utf8)),
            mirrorBinaryURL.absoluteString: .success(fixture.bytes)
        ])
        _ = try await loader(publicKey: fixture.publicKey, fetcher: fetcher).load()
        let directory = temporaryDirectory()
        defer { cleanup(directory) }
        let package = try await FirmwarePackageDownloader(fetcher: fetcher, cacheDirectory: directory)
            .download(fixture.image)
        XCTAssertEqual(package.data, fixture.bytes)

        let wrongSignature = StubFetcher(responses: [
            manifestURL.absoluteString: .success(fixture.manifest),
            signatureURL.absoluteString: .success(fixture.signature),
            mirrorURL.absoluteString: .success(fixture.manifest),
            mirrorSignatureURL.absoluteString: .success(fixture.signature)
        ])
        do {
            _ = try await loader(publicKey: Data(repeating: 1, count: 32), fetcher: wrongSignature).load()
            XCTFail("错误公钥应拒绝")
        } catch {
            XCTAssertEqual(error as? FirmwareUpdateError, .signatureInvalid)
        }
    }

    func testPackageHashMismatchDoesNotInstall() async throws {
        let fixture = fixture()
        let fetcher = StubFetcher(responses: [
            binaryURL.absoluteString: .success(Data("bad".utf8)),
            mirrorBinaryURL.absoluteString: .success(Data("bad".utf8))
        ])
        let directory = temporaryDirectory()
        defer { cleanup(directory) }
        do {
            _ = try await FirmwarePackageDownloader(fetcher: fetcher, cacheDirectory: directory)
                .download(fixture.image)
            XCTFail("错误摘要应拒绝")
        } catch {
            guard case .downloadFailed = error as? FirmwareUpdateError else {
                return XCTFail("错误类型不匹配：\(error)")
            }
        }
        XCTAssertFalse(FileManager.default.fileExists(atPath: directory
            .appendingPathComponent(fixture.image.boardId)
            .appendingPathComponent(String(fixture.image.build))
            .appendingPathComponent("\(fixture.image.sha256).bin").path))
    }

    func testCandidateRequiresBoardLayoutAndNewerBuild() {
        let fixture = fixture()
        let manifest = FirmwareManifest(images: [fixture.image])
        XCTAssertNil(manifest.candidate(boardId: "esp32_s3_touch_amoled_2_16",
                                       partitionSchema: "ab-v1", currentBuild: 600, appBuild: 5))
        XCTAssertNil(manifest.candidate(boardId: fixture.image.boardId,
                                       partitionSchema: "factory-v1", currentBuild: 600, appBuild: 5))
        XCTAssertNil(manifest.candidate(boardId: fixture.image.boardId,
                                       partitionSchema: "ab-v1", currentBuild: 601, appBuild: 5))
        XCTAssertNil(manifest.candidate(boardId: fixture.image.boardId,
                                       partitionSchema: "ab-v1", currentBuild: 600, appBuild: 4))
    }

    func testEngineResumesTransfersAndConfirms() async throws {
        let fixture = fixture(size: 600)
        let fetcher = StubFetcher(responses: [
            manifestURL.absoluteString: .success(fixture.manifest),
            signatureURL.absoluteString: .success(fixture.signature),
            binaryURL.absoluteString: .success(fixture.bytes)
        ])
        var sim = SimEngine(profile: SimDeviceProfile(
            fwVersion: "0.5.4-m5", boardId: fixture.image.boardId, fwBuild: 600,
            partitionSchema: "ab-v1",
            ota: BuzzLinkOTACapability(supported: true, state: "idle", activeSlot: "factory")
        ))
        let beginJSON = #"{"boardId":"\#(fixture.image.boardId)","version":"\#(fixture.image.version)","build":601,"partitionSchema":"ab-v1","size":600,"sha256":"\#(fixture.image.sha256)","allowSameBuild":false}"#
        _ = sim.handle(BuzzLinkFrame(type: BuzzLinkFrameType.fwBeginReq.rawValue,
                                     session: 1, channel: BuzzLinkChannel.control.rawValue,
                                     payload: Data(beginJSON.utf8)), now: 0)
        _ = sim.handle(BuzzLinkFrame(type: BuzzLinkFrameType.fwChunkReq.rawValue,
                                     session: 1, channel: BuzzLinkChannel.firmware.rawValue,
                                     payload: Data([0, 0, 0, 0]) + fixture.bytes.prefix(224)), now: 1)
        let transport = SimEngineTransport(engine: sim)
        let client = BuzzLinkClient(transport: transport, commandTimeout: 1)
        try await client.connect()
        let directory = temporaryDirectory()
        defer { cleanup(directory) }
        let engine = FirmwareUpdateEngine(
            client: client, loader: loader(publicKey: fixture.publicKey, fetcher: fetcher),
            downloader: FirmwarePackageDownloader(fetcher: fetcher, cacheDirectory: directory), appBuild: 5
        )
        _ = try await engine.check()
        _ = try await engine.prepare()
        final class Progress: @unchecked Sendable { var values: [Double] = [] }
        let progress = Progress()
        try await engine.transfer { progress.values.append($0) }
        XCTAssertEqual(transport.firmwareReceivedCount, 600)
        XCTAssertEqual(progress.values.last, 1)
        _ = try await engine.apply()
        XCTAssertEqual(transport.firmwareOTAState, "pendingVerify")
        transport.completeFirmwareHealthCheck(passed: true)
        let confirmed = try await engine.confirm()
        XCTAssertTrue(confirmed)
        await client.disconnect()
    }

    func testRealBLEFirmwareUpdate() async throws {
        guard let path = ProcessInfo.processInfo.environment["BLE_LIVE_FIRMWARE_CASE"] else {
            throw XCTSkip("未提供 BLE_LIVE_FIRMWARE_CASE；真实固件写入测试默认关闭")
        }
        let root = URL(fileURLWithPath: path, isDirectory: true)
        let manifest = try Data(contentsOf: root.appendingPathComponent("firmware-manifest.json"))
        let signature = try Data(contentsOf: root.appendingPathComponent("firmware-manifest.json.sig"))
        let publicKeyText = try String(contentsOf: root.appendingPathComponent("manifest-public-key.txt"), encoding: .utf8)
        let publicKey = try XCTUnwrap(Data(base64Encoded: publicKeyText.trimmingCharacters(in: .whitespacesAndNewlines)))
        let bytes = try Data(contentsOf: root.appendingPathComponent("firmware.bin"))
        let catalog = try JSONDecoder().decode(FirmwareManifest.self, from: manifest)
        var responses: [String: Result<Data, any Error>] = [
            manifestURL.absoluteString: .success(manifest),
            signatureURL.absoluteString: .success(signature)
        ]
        for url in Set(catalog.images.flatMap(\.urls)) {
            responses[url] = .success(bytes)
        }
        let fetcher = StubFetcher(responses: responses)
        let transport = await MainActor.run { BLETransport() }
        let client = BuzzLinkClient(transport: transport)
        try await client.connect()
        let original = try await client.getDeviceInfo()
        let directory = temporaryDirectory()
        defer { cleanup(directory) }
        let engine = FirmwareUpdateEngine(
            client: client, loader: loader(publicKey: publicKey, fetcher: fetcher),
            downloader: FirmwarePackageDownloader(fetcher: fetcher, cacheDirectory: directory), appBuild: 5
        )
        guard let candidate = try await engine.check() else {
            await client.disconnect()
            throw XCTSkip("设备 \(original.deviceName) 没有更高版本可写入；请提供更高 build 的测试包")
        }
        XCTAssertEqual(candidate.boardId, original.boardId)
        _ = try await engine.prepare()
        final class Interruption: @unchecked Sendable { var fired = false }
        let interruption = Interruption()
        let interruptAt = ProcessInfo.processInfo.environment["BLE_LIVE_FIRMWARE_DISCONNECT_AT"].flatMap(Double.init)
        do {
            try await engine.transfer(progress: { fraction in
                if let interruptAt, fraction >= interruptAt, !interruption.fired {
                    interruption.fired = true
                    Task { await client.disconnect() }
                }
            })
        } catch {
            guard interruption.fired else { throw error }
        }
        if interruption.fired {
            try await client.connect()
            let resumed = try await client.getFirmwareStatus()
            XCTAssertGreaterThan(resumed.ota.nextOffset, 0)
            XCTAssertLessThan(resumed.ota.nextOffset, candidate.size)
            try await engine.transfer(progress: { _ in })
        }
        _ = try await engine.apply()
        await client.disconnect()
        try await Task.sleep(for: .seconds(8))
        try await client.connect()
        let confirmed = try await engine.confirm()
        XCTAssertTrue(confirmed)
        let status = try await client.getFirmwareStatus()
        let expectedSlot = original.ota?.activeSlot == "ota_0" ? "ota_1" : "ota_0"
        XCTAssertEqual(status.fwBuild, candidate.build)
        XCTAssertEqual(status.ota.activeSlot, expectedSlot)
        XCTAssertEqual(status.ota.state, "idle")
        await client.disconnect()
    }
}
