@testable import BuzzLink
import BuzzLinkCore
import Foundation
import XCTest

final class ClientFirmwareTests: XCTestCase {
    private func makeConnected(
        script: @Sendable @escaping (BuzzLinkFrame, MockTransport) -> Void
    ) async throws -> (BuzzLinkClient, MockTransport) {
        let box = WeakBox<MockTransport>()
        let transport = MockTransport { bytes in
            guard let transport = box.value,
                  let frame = try? BuzzLinkFrame.decoded(from: bytes) else { return }
            script(frame, transport)
        }
        box.value = transport
        let client = BuzzLinkClient(transport: transport, commandTimeout: 1)
        try await client.connect()
        return (client, transport)
    }

    private static func emit(_ response: BuzzLinkFirmwareResponse, type: BuzzLinkFrameType,
                      session: UInt8, transport: MockTransport) throws {
        let frame = BuzzLinkFrame(type: type.rawValue, session: session,
                                  channel: BuzzLinkChannel.control.rawValue,
                                  payload: try JSONEncoder().encode(response))
        transport.emitInbound(try! frame.encoded())
    }

    func testFirmwareCommandsUseExpectedChannelsAndResponses() async throws {
        let image = FirmwareImageManifest(
            boardId: "esp32_s3_touch_amoled_2_06", version: "0.6.0-m6", build: 601,
            partitionSchema: "ab-v1", size: 8, sha256: String(repeating: "0", count: 64),
            urls: [], minimumAppBuild: 5
        )
        let (client, _) = try await makeConnected { frame, transport in
            switch BuzzLinkFrameType(rawValue: frame.type) {
            case .fwStatusReq:
                let status = BuzzLinkFirmwareStatus(
                    status: "ok", boardId: image.boardId, fwVersion: image.version,
                    fwBuild: 600, partitionSchema: "ab-v1",
                    ota: BuzzLinkOTACapability(supported: true, state: "idle", activeSlot: "factory")
                )
                let response = BuzzLinkFrame(type: BuzzLinkFrameType.fwStatusResp.rawValue,
                                             session: frame.session, channel: BuzzLinkChannel.control.rawValue,
                                             payload: try! JSONEncoder().encode(status))
                transport.emitInbound(try! response.encoded())
            case .fwBeginReq:
                let request = try! JSONSerialization.jsonObject(with: frame.payload) as! [String: Any]
                XCTAssertEqual(request["boardId"] as? String, image.boardId)
                XCTAssertEqual(request["allowSameBuild"] as? Bool, false)
                try! Self.emit(BuzzLinkFirmwareResponse(
                    status: "ok", state: "receiving", targetSlot: "ota_0", nextOffset: 0, chunkSize: 224
                ), type: .fwBeginResp, session: frame.session, transport: transport)
            case .fwChunkReq:
                XCTAssertEqual(frame.channel, BuzzLinkChannel.firmware.rawValue)
                XCTAssertEqual(frame.payload, Data([0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8]))
                transport.emitInbound(try! BuzzLinkFrame(
                    type: BuzzLinkFrameType.fwChunkResp.rawValue, session: frame.session,
                    channel: BuzzLinkChannel.firmware.rawValue,
                    payload: Data([0, 8, 0, 0, 0])
                ).encoded())
            case .fwEndReq:
                try! Self.emit(BuzzLinkFirmwareResponse(
                    status: "ok", state: "ready", size: 8, sha256: image.sha256
                ), type: .fwEndResp, session: frame.session, transport: transport)
            case .fwApplyReq:
                try! Self.emit(BuzzLinkFirmwareResponse(
                    status: "ok", state: "pendingVerify", bootSlot: "ota_0"
                ), type: .fwApplyResp, session: frame.session, transport: transport)
            case .fwAbort:
                try! Self.emit(BuzzLinkFirmwareResponse(status: "ok", state: "idle"),
                               type: .fwAbortResp, session: frame.session, transport: transport)
            default:
                break
            }
        }
        let status = try await client.getFirmwareStatus()
        XCTAssertEqual(status.ota.supported, true)
        let begin = try await client.beginFirmwareUpdate(image)
        XCTAssertEqual(begin.nextOffset, 0)
        let next = try await client.writeFirmwareChunk(offset: 0, data: Data([1, 2, 3, 4, 5, 6, 7, 8]))
        XCTAssertEqual(next, 8)
        let end = try await client.endFirmwareUpdate()
        XCTAssertEqual(end.state, "ready")
        let apply = try await client.applyFirmwareUpdate()
        XCTAssertEqual(apply.bootSlot, "ota_0")
        try await client.abortFirmwareUpdate()
        await client.disconnect()
    }

    func testFirmwareErrorsAreMapped() async throws {
        let image = FirmwareImageManifest(
            boardId: "esp32_s3_touch_amoled_2_06", version: "0.6.0-m6", build: 601,
            partitionSchema: "ab-v1", size: 8, sha256: String(repeating: "0", count: 64),
            urls: [], minimumAppBuild: 5
        )
        let (client, _) = try await makeConnected { frame, transport in
            if frame.type == BuzzLinkFrameType.fwBeginReq.rawValue {
                let response = BuzzLinkFrame(
                    type: BuzzLinkFrameType.fwBeginResp.rawValue, session: frame.session,
                    channel: BuzzLinkChannel.control.rawValue,
                    payload: Data(#"{"status":"error","code":4401,"message":"wrong_board","state":"idle","nextOffset":0}"#.utf8)
                )
                transport.emitInbound(try! response.encoded())
            }
            if frame.type == BuzzLinkFrameType.fwChunkReq.rawValue {
                transport.emitInbound(try! BuzzLinkFrame(
                    type: BuzzLinkFrameType.fwChunkResp.rawValue, session: frame.session,
                    channel: BuzzLinkChannel.firmware.rawValue, payload: Data([3, 0, 0, 0, 0])
                ).encoded())
            }
        }
        do {
            _ = try await client.beginFirmwareUpdate(image)
            XCTFail("wrong_board 应抛错")
        } catch {
            guard case .internalFailure(let message) = error as? BuzzLinkError else {
                return XCTFail("错误类型不匹配：\(error)")
            }
            XCTAssertTrue(message.contains("4401"))
        }
        do {
            _ = try await client.writeFirmwareChunk(offset: 0, data: Data([1]))
            XCTFail("busy 应抛错")
        } catch {
            XCTAssertEqual(error as? BuzzLinkError, .busy)
        }
        await client.disconnect()
    }
}
