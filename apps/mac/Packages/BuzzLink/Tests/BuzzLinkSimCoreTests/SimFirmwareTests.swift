import BuzzLink
import BuzzLinkCore
import BuzzLinkSimCore
import CryptoKit
import Foundation
import XCTest

final class SimFirmwareTests: XCTestCase {
    private func makeEngine() -> SimEngine {
        var profile = SimDeviceProfile()
        profile.fwVersion = "0.5.4-m5"
        profile.boardId = "esp32_s3_touch_amoled_2_06"
        profile.fwBuild = 600
        profile.partitionSchema = "ab-v1"
        profile.ota = BuzzLinkOTACapability(supported: true, state: "idle", activeSlot: "factory")
        return SimEngine(profile: profile)
    }

    private func makeImage() -> FirmwareImageManifest {
        let bytes = Data([0xE9, 1, 2, 3, 4, 5, 6, 7])
        let digest = SHA256.hash(data: bytes).map { String(format: "%02x", $0) }.joined()
        return FirmwareImageManifest(
            boardId: "esp32_s3_touch_amoled_2_06", version: "0.6.0-m6", build: 601,
            partitionSchema: "ab-v1", size: UInt32(bytes.count), sha256: digest,
            urls: [], minimumAppBuild: 5
        )
    }

    private func begin(_ image: FirmwareImageManifest, session: UInt8 = 0x40) -> BuzzLinkFrame {
        let json = #"{"boardId":"\#(image.boardId)","version":"\#(image.version)","build":\#(image.build),"partitionSchema":"\#(image.partitionSchema)","size":\#(image.size),"sha256":"\#(image.sha256)","allowSameBuild":false}"#
        return SimTestSupport.controlRequest(type: .fwBeginReq, session: session, json: json)
    }

    private func command(_ type: BuzzLinkFrameType, session: UInt8 = 0x41) -> BuzzLinkFrame {
        BuzzLinkFrame(type: type.rawValue, session: session, channel: BuzzLinkChannel.control.rawValue)
    }

    private func chunk(_ offset: UInt32, data: Data, session: UInt8 = 0x42) -> BuzzLinkFrame {
        var payload = Data([UInt8(offset & 0xFF), UInt8((offset >> 8) & 0xFF),
                            UInt8((offset >> 16) & 0xFF), UInt8((offset >> 24) & 0xFF)])
        payload.append(data)
        return BuzzLinkFrame(type: BuzzLinkFrameType.fwChunkReq.rawValue,
                             session: session, channel: BuzzLinkChannel.firmware.rawValue,
                             payload: payload)
    }

    private func json(_ frame: BuzzLinkFrame) throws -> [String: Any] {
        try SimTestSupport.decodeJSONObject(frame)
    }

    func testTransferDuplicateResumeAndHealthSuccess() throws {
        var engine = makeEngine()
        let client = ClientHarness()
        let image = makeImage()
        let started = try client.receive(engine.handle(begin(image), now: 0))
        XCTAssertEqual(try json(started[0])["targetSlot"] as? String, "ota_0")
        XCTAssertEqual(try json(started[0])["nextOffset"] as? UInt32, 0)

        let first = try client.receive(engine.handle(chunk(0, data: Data([0xE9, 1, 2, 3])), now: 1))
        XCTAssertEqual(first[0].payload, Data([0, 4, 0, 0, 0]))
        let duplicate = try client.receive(engine.handle(chunk(0, data: Data([0xE9, 1, 2, 3])), now: 2))
        XCTAssertEqual(duplicate[0].payload, Data([0, 4, 0, 0, 0]))
        XCTAssertEqual(engine.firmwareReceivedCount, 4)

        engine.reset()
        XCTAssertEqual(engine.profile.ota?.state, "paused")
        let resumed = try client.receive(engine.handle(begin(image, session: 0x43), now: 3))
        XCTAssertEqual(try json(resumed[0])["state"] as? String, "receiving")
        XCTAssertEqual(try json(resumed[0])["nextOffset"] as? UInt32, 4)
        let second = try client.receive(engine.handle(chunk(4, data: Data([4, 5, 6, 7])), now: 4))
        XCTAssertEqual(second[0].payload, Data([0, 8, 0, 0, 0]))

        let ended = try client.receive(engine.handle(command(.fwEndReq), now: 5))
        XCTAssertEqual(try json(ended[0])["state"] as? String, "ready")
        XCTAssertEqual(try json(ended[0])["sha256"] as? String, image.sha256)
        let applied = try client.receive(engine.handle(command(.fwApplyReq), now: 6))
        XCTAssertEqual(try json(applied[0])["bootSlot"] as? String, "ota_0")
        engine.completeFirmwareHealthCheck(passed: true)
        XCTAssertEqual(engine.profile.fwBuild, 601)
        XCTAssertEqual(engine.profile.fwVersion, "0.6.0-m6")
        XCTAssertEqual(engine.profile.ota?.state, "idle")
        XCTAssertEqual(engine.profile.ota?.activeSlot, "ota_0")
        XCTAssertFalse(engine.hasFirmwareSession)
    }

    func testWrongBoardLowBatteryAndUnsupportedAreRejected() throws {
        var engine = makeEngine()
        let client = ClientHarness()
        var image = makeImage()
        image.boardId = "esp32_s3_touch_amoled_2_16"
        let wrong = try client.receive(engine.handle(begin(image), now: 0))
        XCTAssertEqual(try json(wrong[0])["code"] as? Int, 4_401)
        XCTAssertFalse(engine.hasFirmwareSession)

        engine.profile.battery = 12
        image.boardId = "esp32_s3_touch_amoled_2_06"
        let low = try client.receive(engine.handle(begin(image), now: 1))
        XCTAssertEqual(try json(low[0])["code"] as? Int, 4_404)
        engine.profile.ota?.supported = false
        engine.profile.isCharging = true
        let unsupported = try client.receive(engine.handle(begin(image), now: 2))
        XCTAssertEqual(try json(unsupported[0])["code"] as? Int, 4_003)
    }

    func testHashSignatureAndEarlyEndFailures() throws {
        var engine = makeEngine()
        let client = ClientHarness()
        var image = makeImage()
        image.sha256 = String(repeating: "0", count: 64)
        _ = try client.receive(engine.handle(begin(image), now: 0))
        _ = try client.receive(engine.handle(chunk(0, data: Data([0xE9, 1, 2, 3])), now: 1))
        _ = try client.receive(engine.handle(chunk(4, data: Data([4, 5, 6, 7])), now: 2))
        let badHash = try client.receive(engine.handle(command(.fwEndReq), now: 3))
        XCTAssertEqual(try json(badHash[0])["code"] as? Int, 4_406)
        _ = try client.receive(engine.handle(command(.fwAbort), now: 4))

        image = makeImage()
        engine.faults.firmwareSignatureInvalid = true
        _ = try client.receive(engine.handle(begin(image), now: 5))
        _ = try client.receive(engine.handle(chunk(0, data: Data([0xE9, 1, 2, 3])), now: 6))
        _ = try client.receive(engine.handle(chunk(4, data: Data([4, 5, 6, 7])), now: 7))
        let badSignature = try client.receive(engine.handle(command(.fwEndReq), now: 8))
        XCTAssertEqual(try json(badSignature[0])["code"] as? Int, 4_407)
        let apply = try client.receive(engine.handle(command(.fwApplyReq), now: 9))
        XCTAssertEqual(try json(apply[0])["code"] as? Int, 4_408)

        _ = try client.receive(engine.handle(command(.fwAbort), now: 10))
        engine.faults.firmwareSignatureInvalid = false
        _ = try client.receive(engine.handle(begin(image), now: 11))
        _ = try client.receive(engine.handle(chunk(0, data: Data([0xE9, 1, 2, 3])), now: 12))
        let early = try client.receive(engine.handle(command(.fwEndReq), now: 13))
        XCTAssertEqual(try json(early[0])["code"] as? Int, 4_405)
        _ = try client.receive(engine.handle(command(.fwAbort), now: 14))
        XCTAssertFalse(engine.hasFirmwareSession)
    }

    func testRollbackRestoresPreviousFirmware() throws {
        var engine = makeEngine()
        let client = ClientHarness()
        let image = makeImage()
        _ = try client.receive(engine.handle(begin(image), now: 0))
        _ = try client.receive(engine.handle(chunk(0, data: Data([0xE9, 1, 2, 3])), now: 1))
        _ = try client.receive(engine.handle(chunk(4, data: Data([4, 5, 6, 7])), now: 2))
        _ = try client.receive(engine.handle(command(.fwEndReq), now: 3))
        _ = try client.receive(engine.handle(command(.fwApplyReq), now: 4))
        engine.completeFirmwareHealthCheck(passed: false)
        XCTAssertEqual(engine.profile.fwVersion, "0.5.4-m5")
        XCTAssertEqual(engine.profile.fwBuild, 600)
        XCTAssertEqual(engine.profile.ota?.state, "rolledBack")
        XCTAssertEqual(engine.profile.ota?.activeSlot, "factory")
        XCTAssertEqual(engine.profile.ota?.lastError, "self_test")
    }
}
