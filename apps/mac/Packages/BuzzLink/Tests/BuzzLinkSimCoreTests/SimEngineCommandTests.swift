import BuzzLinkCore
import BuzzLinkSimCore
import XCTest

/// 控制通道与链路通道命令行为（BUZZLINK.md §5/§8）。
final class SimEngineCommandTests: XCTestCase {

    private func makeEngine(
        faults: SimFaults = SimFaults(),
        files: [SimFile]? = nil
    ) -> SimEngine {
        SimEngine(
            files: files ?? [
                SimTestSupport.makeFile(id: "REC_20260103_120000", durationMs: 5_000, size: 5_000, seed: 3),
                SimTestSupport.makeFile(id: "REC_20260102_120000", durationMs: 3_000, size: 1_000, seed: 2),
                SimTestSupport.makeFile(id: "REC_20260101_120000", durationMs: 1_000, size: 772, seed: 1)
            ],
            faults: faults
        )
    }

    // MARK: - PING / INFO

    func testPingEchoesPayloadAndSession() throws {
        var engine = makeEngine()
        let client = ClientHarness()
        let ping = BuzzLinkFrame(
            type: BuzzLinkFrameType.ping.rawValue,
            session: 0x2A,
            channel: BuzzLinkChannel.link.rawValue,
            payload: Data([0x01, 0x02])
        )
        let messages = try client.receive(engine.handle(ping, now: 0))
        XCTAssertEqual(messages.count, 1)
        XCTAssertEqual(messages[0].type, BuzzLinkFrameType.pong.rawValue)
        XCTAssertEqual(messages[0].session, 0x2A)
        XCTAssertEqual(messages[0].channel, BuzzLinkChannel.link.rawValue)
        XCTAssertEqual(messages[0].payload, Data([0x01, 0x02]))
    }

    func testInfoPushUsesSessionZero() throws {
        var engine = makeEngine()
        let client = ClientHarness()
        let messages = try client.receive(engine.makeInfoPush())
        XCTAssertEqual(messages.count, 1)
        XCTAssertEqual(messages[0].type, BuzzLinkFrameType.info.rawValue)
        XCTAssertEqual(messages[0].session, 0x00)
    }

    func testInfoGetReturnsProfileJSON() throws {
        var engine = makeEngine()
        let client = ClientHarness()
        let messages = try client.receive(engine.handle(
            SimTestSupport.controlRequest(type: .infoGet, session: 0x10, json: "{}"),
            now: 0
        ))
        XCTAssertEqual(messages.count, 1)
        XCTAssertEqual(messages[0].type, BuzzLinkFrameType.info.rawValue)
        XCTAssertEqual(messages[0].session, 0x10)
        let json = try SimTestSupport.decodeJSONObject(messages[0])
        XCTAssertEqual(json["model"] as? String, "beecord-sim")
        XCTAssertEqual(json["fwVersion"] as? String, "0.1.0")
        XCTAssertEqual(json["protocol"] as? Int, Int(BuzzLinkConstants.version))
        XCTAssertEqual(json["deviceName"] as? String, "BCD-DEMO")
        XCTAssertEqual(json["battery"] as? Int, 87)
        XCTAssertEqual(json["charging"] as? Bool, false)
        XCTAssertEqual(json["storageTotal"] as? UInt64, 31_000_000)
        XCTAssertNil(json["boardId"])
        XCTAssertNil(json["ota"])
        XCTAssertEqual(json["storageFree"] as? UInt64, 12_345_678)
    }

    func testInfoIncludesFirmwareIdentity() throws {
        var engine = makeEngine()
        engine.profile.boardId = "esp32_s3_touch_amoled_2_16"
        engine.profile.fwBuild = 600
        engine.profile.partitionSchema = "ab-v1"
        engine.profile.ota = BuzzLinkOTACapability(
            supported: true, state: "idle", activeSlot: "factory", nextOffset: 0
        )
        let client = ClientHarness()
        let messages = try client.receive(engine.handle(
            SimTestSupport.controlRequest(type: .infoGet, session: 0x12, json: "{}"), now: 0
        ))
        let json = try SimTestSupport.decodeJSONObject(try XCTUnwrap(messages.first))
        XCTAssertEqual(json["boardId"] as? String, "esp32_s3_touch_amoled_2_16")
        XCTAssertEqual(json["fwBuild"] as? UInt32, 600)
        XCTAssertEqual(json["partitionSchema"] as? String, "ab-v1")
        let ota = try XCTUnwrap(json["ota"] as? [String: Any])
        XCTAssertEqual(ota["supported"] as? Bool, true)
        XCTAssertEqual(ota["state"] as? String, "idle")
        XCTAssertEqual(ota["activeSlot"] as? String, "factory")
        XCTAssertEqual(ota["nextOffset"] as? UInt32, 0)
    }

    func testInfoStorageNearlyFullFault() throws {
        var faults = SimFaults()
        faults.storageNearlyFull = true
        var engine = makeEngine(faults: faults)
        let client = ClientHarness()
        let messages = try client.receive(engine.handle(
            SimTestSupport.controlRequest(type: .infoGet, session: 1, json: "{}"),
            now: 0
        ))
        let json = try SimTestSupport.decodeJSONObject(try XCTUnwrap(messages.first))
        // 剩余 5% → 占用 95% > 90% 阈值（TESTING.md §5）
        XCTAssertEqual(json["storageFree"] as? UInt64, 31_000_000 / 20)
        XCTAssertEqual(json["storageTotal"] as? UInt64, 31_000_000)
        XCTAssertNil(json["boardId"])
        XCTAssertNil(json["ota"])
    }

    // MARK: - LIST

    func testListReturnsFilesNewestFirst() throws {
        var engine = makeEngine()
        let client = ClientHarness()
        let messages = try client.receive(engine.handle(
            SimTestSupport.controlRequest(type: .listReq, session: 0x2B, json: #"{"offset":0}"#),
            now: 0
        ))
        XCTAssertEqual(messages.count, 1)
        XCTAssertEqual(messages[0].type, BuzzLinkFrameType.listResp.rawValue)
        XCTAssertEqual(messages[0].session, 0x2B)
        let json = try SimTestSupport.decodeJSONObject(messages[0])
        XCTAssertEqual(json["status"] as? String, "ok")
        XCTAssertEqual(json["total"] as? Int, 3)
        XCTAssertEqual(json["offset"] as? Int, 0)
        let files = try XCTUnwrap(json["files"] as? [[String: Any]])
        XCTAssertEqual(files.map { $0["id"] as? String }, [
            "REC_20260103_120000", "REC_20260102_120000", "REC_20260101_120000"
        ])
        XCTAssertEqual(files[0]["size"] as? Int, 5_000)
        XCTAssertEqual(files[0]["durationMs"] as? Int, 5_000)
    }

    func testListPagination() throws {
        var engine = makeEngine()
        let client = ClientHarness()

        // limit 超出 16 截断为 16（§5.1）；本例库小，返回全部
        var messages = try client.receive(engine.handle(
            SimTestSupport.controlRequest(type: .listReq, session: 1, json: #"{"offset":1,"limit":1}"#),
            now: 0
        ))
        var json = try SimTestSupport.decodeJSONObject(try XCTUnwrap(messages.first))
        XCTAssertEqual(json["total"] as? Int, 3)
        XCTAssertEqual(json["offset"] as? Int, 1)
        let page = try XCTUnwrap(json["files"] as? [[String: Any]])
        XCTAssertEqual(page.count, 1)
        XCTAssertEqual(page[0]["id"] as? String, "REC_20260102_120000")

        // offset 越界 → LIST_RESP 内错误 JSON（§8.2）
        messages = try client.receive(engine.handle(
            SimTestSupport.controlRequest(type: .listReq, session: 2, json: #"{"offset":99}"#),
            now: 0
        ))
        XCTAssertEqual(messages.first?.type, BuzzLinkFrameType.listResp.rawValue)
        json = try SimTestSupport.decodeJSONObject(try XCTUnwrap(messages.first))
        XCTAssertEqual(json["status"] as? String, "error")
        XCTAssertEqual(json["code"] as? Int, 4_000)

        // 非法 JSON → ERROR 帧（§9：4000 bad_request）
        messages = try client.receive(engine.handle(
            SimTestSupport.controlRequest(type: .listReq, session: 3, json: "not json"),
            now: 0
        ))
        XCTAssertEqual(messages.first?.type, BuzzLinkFrameType.error.rawValue)
        json = try SimTestSupport.decodeJSONObject(try XCTUnwrap(messages.first))
        XCTAssertEqual(json["code"] as? Int, 4_000)
        XCTAssertEqual(json["status"] as? String, "error")
    }

    func testListEmptyFault() throws {
        var faults = SimFaults()
        faults.emptyFileList = true
        var engine = makeEngine(faults: faults)
        let client = ClientHarness()
        let messages = try client.receive(engine.handle(
            SimTestSupport.controlRequest(type: .listReq, session: 1, json: #"{"offset":0}"#),
            now: 0
        ))
        let json = try SimTestSupport.decodeJSONObject(try XCTUnwrap(messages.first))
        XCTAssertEqual(json["status"] as? String, "ok")
        XCTAssertEqual(json["total"] as? Int, 0)
        XCTAssertEqual((json["files"] as? [Any])?.count, 0)

        // 空列表故障下 FILE_INFO / DL_BEGIN 一律 not_found（行为自洽）
        let infoMessages = try client.receive(engine.handle(
            SimTestSupport.controlRequest(type: .fileInfoReq, session: 2, json: #"{"id":"REC_20260103_120000"}"#),
            now: 0
        ))
        let infoJSON = try SimTestSupport.decodeJSONObject(try XCTUnwrap(infoMessages.first))
        XCTAssertEqual(infoJSON["code"] as? Int, 4_004)
    }

    func testListHostileFileNamesFault() throws {
        var faults = SimFaults()
        faults.hostileFileNames = true
        var engine = makeEngine(faults: faults)
        let client = ClientHarness()
        let messages = try client.receive(engine.handle(
            SimTestSupport.controlRequest(type: .listReq, session: 1, json: #"{"offset":0}"#),
            now: 0
        ))
        let json = try SimTestSupport.decodeJSONObject(try XCTUnwrap(messages.first))
        XCTAssertEqual(json["total"] as? Int, 5)
        let files = try XCTUnwrap(json["files"] as? [[String: Any]])
        let ids = files.compactMap { $0["id"] as? String }
        XCTAssertTrue(ids.contains("REC_2026/06:06*?"))
        XCTAssertTrue(ids.contains("REC_超长文件名截断测ABCD"))
        // 全部 id 都在协议上限内（§5.2：≤ 32 字节）
        for id in ids {
            XCTAssertLessThanOrEqual(id.utf8.count, BuzzLinkConstants.maxFileIDLength)
        }
    }

    func testListResponseFragmentsLargeList() throws {
        // 20 个文件的 LIST_RESP 远超单帧 232 字节上限 → 必须分片（§3.3）
        let files = (1...20).map {
            SimTestSupport.makeFile(id: String(format: "REC_202601%02d_120000", $0), size: 1_000 + $0, seed: UInt64($0))
        }
        var engine = makeEngine(files: files)
        let client = ClientHarness()
        let messages = try client.receive(engine.handle(
            SimTestSupport.controlRequest(type: .listReq, session: 0x40, json: #"{"offset":0}"#),
            now: 0
        ))
        // 客户端视角：分片经重组后恰好一条完整消息
        XCTAssertEqual(messages.count, 1)
        let json = try SimTestSupport.decodeJSONObject(messages[0])
        XCTAssertEqual(json["total"] as? Int, 20)
        XCTAssertEqual((json["files"] as? [Any])?.count, 16) // 每页上限 16（§5.2）
        XCTAssertEqual(messages[0].session, 0x40)
    }

    func testListResponseFragmentsOnTheWire() throws {
        // 不经过客户端重组，直接检查引擎输出的分片帧形态
        let files = (1...20).map {
            SimTestSupport.makeFile(id: String(format: "REC_202601%02d_120000", $0), size: 500, seed: UInt64($0))
        }
        var engine = makeEngine(files: files)
        let outbound = engine.handle(
            SimTestSupport.controlRequest(type: .listReq, session: 0x40, json: #"{"offset":0}"#),
            now: 0
        )
        XCTAssertGreaterThan(outbound.count, 1)
        for (index, item) in outbound.enumerated() {
            XCTAssertTrue(item.frame.isFragment)
            XCTAssertEqual(item.frame.type, BuzzLinkFrameType.listResp.rawValue)
            XCTAssertEqual(item.frame.session, 0x40)
            XCTAssertEqual(item.frame.channel, BuzzLinkChannel.control.rawValue)
            XCTAssertEqual(Int(item.frame.payload.readLE16ForTest(at: 0)), index)
            XCTAssertEqual(Int(item.frame.payload.readLE16ForTest(at: 2)), outbound.count)
            XCTAssertFalse(item.corruptCRC)
        }
    }

    // MARK: - FILE_INFO

    func testFileInfoFound() throws {
        var engine = makeEngine()
        let client = ClientHarness()
        let messages = try client.receive(engine.handle(
            SimTestSupport.controlRequest(type: .fileInfoReq, session: 9, json: #"{"id":"REC_20260101_120000"}"#),
            now: 0
        ))
        XCTAssertEqual(messages.first?.type, BuzzLinkFrameType.fileInfoResp.rawValue)
        let json = try SimTestSupport.decodeJSONObject(try XCTUnwrap(messages.first))
        XCTAssertEqual(json["status"] as? String, "ok")
        XCTAssertEqual(json["id"] as? String, "REC_20260101_120000")
        XCTAssertEqual(json["size"] as? Int, 772)
        XCTAssertEqual(json["format"] as? String, "ogg-opus")
        XCTAssertEqual(json["sampleRate"] as? Int, 16_000)
        XCTAssertEqual(json["channels"] as? Int, 1)
        // crc16 为十进制整数且与内容一致
        let file = SimTestSupport.makeFile(id: "REC_20260101_120000", durationMs: 1_000, size: 772, seed: 1)
        XCTAssertEqual(json["crc16"] as? Int, Int(file.crc16))
    }

    func testFileInfoNotFound() throws {
        var engine = makeEngine()
        let client = ClientHarness()
        let messages = try client.receive(engine.handle(
            SimTestSupport.controlRequest(type: .fileInfoReq, session: 9, json: #"{"id":"REC_29990101_000000"}"#),
            now: 0
        ))
        XCTAssertEqual(messages.first?.type, BuzzLinkFrameType.fileInfoResp.rawValue)
        let json = try SimTestSupport.decodeJSONObject(try XCTUnwrap(messages.first))
        XCTAssertEqual(json["status"] as? String, "error")
        XCTAssertEqual(json["code"] as? Int, 4_004)
    }

    // MARK: - 其他命令与异常

    func testDeleteIsIdempotentAndUpdatesList() throws {
        let files = [
            SimTestSupport.makeFile(id: "REC_0001.OGG", size: 100, seed: 1),
            SimTestSupport.makeFile(id: "REC_0002.WAV", size: 200, seed: 2)
        ]
        var engine = makeEngine(files: files)
        let client = ClientHarness()
        let freeBefore = engine.profile.storageFree
        for session in [UInt8(5), 6] {
            let messages = try client.receive(engine.handle(
                SimTestSupport.controlRequest(type: .fileDeleteReq, session: session,
                                              json: #"{"id":"REC_0001.OGG"}"#),
                now: 0
            ))
            XCTAssertEqual(messages.first?.type, BuzzLinkFrameType.fileDeleteResp.rawValue)
            let json = try SimTestSupport.decodeJSONObject(try XCTUnwrap(messages.first))
            XCTAssertEqual(json["status"] as? String, "ok")
            XCTAssertEqual(engine.files.map(\.id), ["REC_0002.WAV"])
        }
        XCTAssertEqual(engine.deleteRequestCount, 2)
        XCTAssertEqual(engine.profile.storageFree, freeBefore + 100, "只有首次删除释放空间")
        let list = try client.receive(engine.handle(
            SimTestSupport.controlRequest(type: .listReq, session: 7, json: #"{"offset":0}"#), now: 0
        ))
        let json = try SimTestSupport.decodeJSONObject(try XCTUnwrap(list.first))
        XCTAssertEqual(json["total"] as? Int, 1)
    }

    func testDeleteNotSupportedFaultUsesLegacyError() throws {
        var faults = SimFaults()
        faults.deleteUnsupported = true
        var engine = makeEngine(faults: faults)
        let client = ClientHarness()
        let messages = try client.receive(engine.handle(
            SimTestSupport.controlRequest(type: .fileDeleteReq, session: 5, json: #"{"id":"REC_0001.OGG"}"#),
            now: 0
        ))
        XCTAssertEqual(messages.first?.type, BuzzLinkFrameType.error.rawValue)
        let json = try SimTestSupport.decodeJSONObject(try XCTUnwrap(messages.first))
        XCTAssertEqual(json["code"] as? Int, 4_003)
        XCTAssertEqual(engine.files.count, 3)
    }

    func testDeleteRejectsInvalidIDs() throws {
        var engine = makeEngine(files: [SimTestSupport.makeFile(id: "REC_0001.OGG", size: 1, seed: 1)])
        let client = ClientHarness()
        for (index, id) in ["", "README.TXT", "REC_../0001.OGG", "REC_0001\\..OGG"].enumerated() {
            let json = try JSONSerialization.data(withJSONObject: ["id": id])
            let messages = try client.receive(engine.handle(
                BuzzLinkFrame(type: BuzzLinkFrameType.fileDeleteReq.rawValue,
                              session: UInt8(index + 1), channel: BuzzLinkChannel.control.rawValue,
                              payload: json),
                now: 0
            ))
            let response = try SimTestSupport.decodeJSONObject(try XCTUnwrap(messages.first))
            XCTAssertEqual(messages.first?.type, BuzzLinkFrameType.fileDeleteResp.rawValue)
            XCTAssertEqual(response["code"] as? Int, 4_000)
        }
        XCTAssertEqual(engine.files.map(\.id), ["REC_0001.OGG"])
        XCTAssertEqual(engine.deleteRequestCount, 0)
    }

    func testDeleteDuringDownloadReturnsBusyWithoutMutation() throws {
        let id = "REC_0001.OGG"
        var engine = makeEngine(files: [SimTestSupport.makeFile(id: id, size: 500, seed: 1)])
        var payload = Data([UInt8(id.utf8.count)])
        payload.append(Data(id.utf8))
        _ = engine.handle(BuzzLinkFrame(type: BuzzLinkFrameType.dlBeginReq.rawValue,
                                       session: 1, channel: BuzzLinkChannel.file.rawValue,
                                       payload: payload), now: 0)
        let messages = engine.handle(
            SimTestSupport.controlRequest(type: .fileDeleteReq, session: 2,
                                          json: #"{"id":"REC_0001.OGG"}"#), now: 0
        )
        let json = try SimTestSupport.decodeJSONObject(try XCTUnwrap(messages.first?.frame))
        XCTAssertEqual(json["code"] as? Int, 4_009)
        XCTAssertEqual(engine.files.count, 1)
        XCTAssertNotNil(engine.activeStream)
    }

    func testDeleteStorageErrorSilenceAndDisconnectFaults() throws {
        var faults = SimFaults()
        faults.deleteStorageErrorIDs = ["REC_0001.OGG"]
        faults.deleteSilentAt = 2
        faults.disconnectAfterDelete = 3
        var engine = makeEngine(faults: faults, files: [
            SimTestSupport.makeFile(id: "REC_0001.OGG", size: 10, seed: 1),
            SimTestSupport.makeFile(id: "REC_0002.OGG", size: 20, seed: 2),
            SimTestSupport.makeFile(id: "REC_0003.OGG", size: 30, seed: 3)
        ])
        XCTAssertEqual(engine.faults.deleteStorageErrorIDs, ["REC_0001.OGG"])
        XCTAssertEqual(engine.faults.deleteSilentAt, 2)
        XCTAssertEqual(engine.faults.disconnectAfterDelete, 3)
        let first = engine.handle(SimTestSupport.controlRequest(
            type: .fileDeleteReq, session: 1, json: #"{"id":"REC_0001.OGG"}"#), now: 0)
        XCTAssertEqual(first.first?.frame.type, BuzzLinkFrameType.fileDeleteResp.rawValue)
        let firstJSON = try SimTestSupport.decodeJSONObject(try XCTUnwrap(first.first?.frame))
        XCTAssertEqual(firstJSON["code"] as? Int, 4_500)
        XCTAssertEqual(engine.deleteRequestCount, 1)
        XCTAssertTrue(engine.files.contains { $0.id == "REC_0001.OGG" })
        let second = engine.handle(SimTestSupport.controlRequest(
            type: .fileDeleteReq, session: 2, json: #"{"id":"REC_0002.OGG"}"#), now: 0)
        XCTAssertEqual(engine.deleteRequestCount, 2)
        XCTAssertTrue(second.isEmpty, "第二次应静默，实际输出 \(second.map { String(describing: $0.frame.payload) })")
        XCTAssertFalse(engine.files.contains { $0.id == "REC_0002.OGG" })
        XCTAssertFalse(engine.consumeDisconnectRequest())
        let third = engine.handle(SimTestSupport.controlRequest(
            type: .fileDeleteReq, session: 3, json: #"{"id":"REC_0003.OGG"}"#), now: 0)
        XCTAssertEqual(engine.deleteRequestCount, 3)
        XCTAssertTrue(third.isEmpty)
        XCTAssertFalse(engine.files.contains { $0.id == "REC_0003.OGG" })
        XCTAssertTrue(engine.consumeDisconnectRequest())
        XCTAssertEqual(engine.files.map(\.id), ["REC_0001.OGG"])
    }

    func testUnknownFrameTypeGetsErrorFrame() throws {
        var engine = makeEngine()
        let client = ClientHarness()
        let weird = BuzzLinkFrame(type: 0x55, session: 6, channel: BuzzLinkChannel.control.rawValue)
        let messages = try client.receive(engine.handle(weird, now: 0))
        XCTAssertEqual(messages.first?.type, BuzzLinkFrameType.error.rawValue)
        let json = try SimTestSupport.decodeJSONObject(try XCTUnwrap(messages.first))
        XCTAssertEqual(json["code"] as? Int, 4_000)
        XCTAssertEqual(messages.first?.session, 6)
    }

    func testResponseOnlyTypesGetErrorFrame() throws {
        var engine = makeEngine()
        let client = ClientHarness()
        // PONG 是设备→客户端方向帧，客户端不应发来（§5.1）
        let pong = BuzzLinkFrame(type: BuzzLinkFrameType.pong.rawValue, session: 7, channel: BuzzLinkChannel.link.rawValue)
        let messages = try client.receive(engine.handle(pong, now: 0))
        XCTAssertEqual(messages.first?.type, BuzzLinkFrameType.error.rawValue)
    }

    func testFrameCounters() throws {
        var engine = makeEngine()
        // INFO 响应恒为单帧（约 140 字节 < 232 上限），计数确定
        _ = engine.handle(SimTestSupport.controlRequest(type: .infoGet, session: 1, json: "{}"), now: 0)
        _ = engine.handle(SimTestSupport.controlRequest(type: .infoGet, session: 2, json: "{}"), now: 0)
        XCTAssertEqual(engine.receivedFrameCount, 2)
        XCTAssertEqual(engine.sentFrameCount, 2)
    }
}

private extension Data {
    /// 测试内读取小端 UInt16（与生产代码的私有 helper 互不依赖）
    func readLE16ForTest(at offset: Int) -> UInt16 {
        UInt16(self[index(startIndex, offsetBy: offset)]) |
            (UInt16(self[index(startIndex, offsetBy: offset + 1)]) << 8)
    }
}
