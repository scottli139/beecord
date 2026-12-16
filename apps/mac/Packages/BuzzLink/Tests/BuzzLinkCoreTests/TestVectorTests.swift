import XCTest
@testable import BuzzLinkCore

/// 会话测试向量（TESTING.md §3）
final class TestVectorTests: XCTestCase {

    private func loadFixture(_ name: String = "basic-session") throws -> BuzzLinkTestVector {
        let url = try XCTUnwrap(
            Bundle.module.url(forResource: name, withExtension: "json")
        )
        return try JSONDecoder().decode(BuzzLinkTestVector.self, from: Data(contentsOf: url))
    }

    func testFixtureParses() throws {
        let vector = try loadFixture()
        XCTAssertEqual(vector.schema, BuzzLinkTestVector.currentSchema)
        XCTAssertEqual(vector.entries.count, 6)
        let first = vector.entries[0]
        XCTAssertEqual(first.direction, .tx)
        XCTAssertEqual(first.type, BuzzLinkFrameType.ping.rawValue)
        XCTAssertEqual(first.channel, BuzzLinkChannel.link.rawValue)
        XCTAssertEqual(first.session, 0x2A)
        XCTAssertEqual(try first.decodedPayload(), Data())
    }

    /// 会话向量逐条回放：entry → 帧 → 编码 → 字节流解析 → 与 entry 一致
    func testFixtureEntriesRoundTripThroughParser() throws {
        let vector = try loadFixture()
        var parser = BuzzLinkFrameParser()
        var reassembler = BuzzLinkMessageReassembler()
        var decoded: [BuzzLinkFrame] = []
        for entry in vector.entries {
            let frame = try entry.makeFrame(defaultSession: 0)
            parser.append(try frame.encoded())
            while let parsed = parser.nextFrame() {
                if let message = try reassembler.accept(parsed) {
                    decoded.append(message)
                }
            }
        }
        XCTAssertEqual(parser.discardedFrameCount, 0)
        XCTAssertEqual(decoded.count, vector.entries.count)
        for (frame, entry) in zip(decoded, vector.entries) {
            XCTAssertEqual(frame.type, entry.type)
            XCTAssertEqual(frame.channel, entry.channel)
            XCTAssertEqual(frame.session, entry.session)
            XCTAssertEqual(frame.payload, try entry.decodedPayload())
        }
    }

    func testINFOEntryPayloadIsExpectedJSON() throws {
        let vector = try loadFixture()
        let info = vector.entries[3]
        XCTAssertEqual(info.type, BuzzLinkFrameType.info.rawValue)
        let json = try JSONSerialization.jsonObject(with: info.decodedPayload()) as? [String: Any]
        XCTAssertEqual(json?["deviceName"] as? String, "BCD-DEMO")
        XCTAssertEqual(json?["protocol"] as? Int, 1)
    }

    func testHexStringFieldsAccepted() throws {
        // type/channel 接受 "0x30"、"30"、数字三种写法
        let json = """
        {
          "schema": "buzzlink-vector/1",
          "entries": [
            { "direction": "tx", "type": "0x30", "channel": "0x0002", "payloadHex": "" },
            { "direction": "rx", "type": "31", "channel": "0002", "payloadHex": "" },
            { "direction": "tx", "type": 50, "channel": 2, "payloadHex": "" }
          ]
        }
        """
        let vector = try JSONDecoder().decode(BuzzLinkTestVector.self, from: Data(json.utf8))
        XCTAssertEqual(vector.entries[0].type, 0x30)
        XCTAssertEqual(vector.entries[0].channel, 0x0002)
        XCTAssertEqual(vector.entries[1].type, 0x31)
        XCTAssertEqual(vector.entries[2].type, 50)
        XCTAssertNil(vector.entries[0].session)
    }

    func testPayloadHexToleratesWhitespaceAndCase() throws {
        let entry = BuzzLinkTestVector.Entry(
            direction: .rx, type: 0x11, channel: 0x0001,
            payloadHex: "BE EC 01 02"
        )
        XCTAssertEqual(try entry.decodedPayload(), dataFromHex("be ec 01 02"))
    }

    func testOddLengthHexThrows() {
        let entry = BuzzLinkTestVector.Entry(
            direction: .rx, type: 0x11, channel: 0x0001, payloadHex: "abc"
        )
        XCTAssertThrowsError(try entry.decodedPayload()) {
            XCTAssertEqual($0 as? BuzzLinkVectorError, .malformedHex("abc"))
        }
    }

    func testInvalidHexCharacterThrows() {
        let entry = BuzzLinkTestVector.Entry(
            direction: .rx, type: 0x11, channel: 0x0001, payloadHex: "zz"
        )
        XCTAssertThrowsError(try entry.decodedPayload()) {
            XCTAssertEqual($0 as? BuzzLinkVectorError, .malformedHex("zz"))
        }
    }

    func testUnknownSchemaRejected() {
        let json = """
        { "schema": "buzzlink-vector/99", "entries": [] }
        """
        XCTAssertThrowsError(try JSONDecoder().decode(BuzzLinkTestVector.self, from: Data(json.utf8))) {
            XCTAssertEqual($0 as? BuzzLinkVectorError, .unsupportedSchema("buzzlink-vector/99"))
        }
    }

    func testVectorEncodeRoundTrip() throws {
        let vector = try loadFixture()
        let encoded = try JSONEncoder().encode(vector)
        let decoded = try JSONDecoder().decode(BuzzLinkTestVector.self, from: encoded)
        XCTAssertEqual(decoded, vector)
    }

    func testFirmwareUpdateSessionVector() throws {
        let vector = try loadFixture("firmware-update-session")
        XCTAssertEqual(vector.entries.count, 16)
        var parser = BuzzLinkFrameParser()
        var reassembler = BuzzLinkMessageReassembler()
        var decoded: [BuzzLinkFrame] = []
        for entry in vector.entries {
            parser.append(try entry.makeFrame().encoded())
            while let frame = parser.nextFrame() {
                if let message = try reassembler.accept(frame) {
                    decoded.append(message)
                }
            }
        }
        XCTAssertEqual(parser.discardedFrameCount, 0)
        XCTAssertEqual(decoded.count, vector.entries.count)
        for (frame, entry) in zip(decoded, vector.entries) {
            XCTAssertEqual(frame.type, entry.type)
            XCTAssertEqual(frame.channel, entry.channel)
            XCTAssertEqual(frame.session, entry.session)
            XCTAssertEqual(frame.payload, try entry.decodedPayload())
        }
        XCTAssertEqual(vector.entries[4].type, BuzzLinkFrameType.fwChunkReq.rawValue)
        XCTAssertEqual(vector.entries[4].channel, BuzzLinkChannel.firmware.rawValue)
        XCTAssertEqual(try vector.entries[5].makeFrame().encoded().suffix(2), Data([0x98, 0xBC]))
        let wrongBoard = try JSONSerialization.jsonObject(with: vector.entries[15].decodedPayload()) as? [String: Any]
        XCTAssertEqual(wrongBoard?["code"] as? Int, 4_401)
    }

    func testMedSessionVectorReassembles() throws {
        let vector = try loadFixture("med-session")
        XCTAssertEqual(vector.entries.count, 22)
        XCTAssertEqual(vector.entries.filter { $0.direction == .tx }.count, 9)
        XCTAssertEqual(vector.entries.filter { $0.direction == .rx }.count, 13)
        XCTAssertEqual(vector.entries.filter { $0.flags == 0x01 }.count, 14, "长消息以 FRAG 帧逐片列出")
        XCTAssertEqual(vector.entries.filter { $0.flags == nil || $0.flags == 0x00 }.count, 8)

        var parser = BuzzLinkFrameParser()
        var reassembler = BuzzLinkMessageReassembler()
        var messages: [BuzzLinkFrame] = []
        for entry in vector.entries {
            parser.append(try entry.makeFrame().encoded())
            while let frame = parser.nextFrame() {
                if let message = try reassembler.accept(frame) {
                    messages.append(message)
                }
            }
        }
        XCTAssertEqual(parser.discardedFrameCount, 0)
        XCTAssertEqual(messages.count, 14, "22 帧重组为 14 条完整消息（tx 6 + rx 8）")
        XCTAssertEqual(messages.map(\.type),
                       [0x60, 0x61, 0x62, 0x63, 0x6A, 0x6B, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x63, 0x69])
        XCTAssertTrue(messages.allSatisfy { !$0.isFragment })

        // MED_PLAN_SET_REQ（>232 B）重组后与规范 JSON 逐字节一致
        let planSetExpected = #"{"planVersion":7,"slots":[{"slotId":"0123456789abcdef0123456789abcdef","label":"早餐后","localTime":"08:00","daysMask":127,"enabled":true,"items":[{"itemId":"fedcba9876543210fedcba9876543210","name":"维生素 D3","dose":"1 粒"},{"itemId":"00112233445566778899aabbccddeeff","name":"二甲双胍","dose":"500 mg"}]},{"slotId":"11223344556677889900aabbccddeeff","label":"睡前","localTime":"22:30","daysMask":31,"enabled":false,"items":[{"itemId":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","name":"阿托伐他汀","dose":"20 mg"}]}]}"#
        XCTAssertEqual(messages[2].payload, Data(planSetExpected.utf8))

        // 错误响应 in-payload 错误码
        let conflict = try JSONSerialization.jsonObject(with: messages[12].payload) as? [String: Any]
        XCTAssertEqual(conflict?["code"] as? Int, 4_601)
        XCTAssertEqual(conflict?["message"] as? String, "plan_version_conflict")
        let future = try JSONSerialization.jsonObject(with: messages[13].payload) as? [String: Any]
        XCTAssertEqual(future?["code"] as? Int, 4_603)
        XCTAssertEqual(future?["message"] as? String, "future_date")

        // 带 flags 的条目编码往返仍相等
        let encoded = try JSONEncoder().encode(vector)
        XCTAssertEqual(try JSONDecoder().decode(BuzzLinkTestVector.self, from: encoded), vector)
    }

    func testDeleteSessionVector() throws {
        let vector = try loadFixture("delete-session")
        XCTAssertEqual(vector.entries.count, 15)
        XCTAssertEqual(vector.entries.filter { $0.direction == .tx }.count, 8)
        XCTAssertEqual(vector.entries.filter { $0.direction == .rx }.count, 7)

        let first = vector.entries[0]
        XCTAssertEqual(first.type, BuzzLinkFrameType.fileDeleteReq.rawValue)
        XCTAssertEqual(first.channel, BuzzLinkChannel.control.rawValue)
        XCTAssertEqual(first.session, 0x30)
        XCTAssertEqual(try first.decodedPayload(), Data(#"{"id":"REC_20261122_191221_A1B2.OGG"}"#.utf8))
        let firstFrame = try XCTUnwrap(try? first.makeFrame().encoded())
        XCTAssertEqual(firstFrame.suffix(2), Data([0x46, 0xD9]), "与 BUZZLINK §11 V9 CRC 对拍")

        let okFrame = try vector.entries[1].makeFrame().encoded()
        XCTAssertEqual(okFrame.suffix(2), Data([0xB7, 0xE0]), "与 V10 CRC 对拍")
        let busy = try JSONSerialization.jsonObject(with: vector.entries[5].decodedPayload()) as? [String: Any]
        XCTAssertEqual(busy?["code"] as? Int, 4_009)
        let storage = try JSONSerialization.jsonObject(with: vector.entries[7].decodedPayload()) as? [String: Any]
        XCTAssertEqual(storage?["code"] as? Int, 4_500)

        XCTAssertEqual(vector.entries[8].type, BuzzLinkFrameType.fileDeleteReq.rawValue)
        XCTAssertEqual(vector.entries[9].type, BuzzLinkFrameType.infoGet.rawValue)
        XCTAssertEqual(vector.entries[11].type, BuzzLinkFrameType.timeSetReq.rawValue)
        XCTAssertEqual(vector.entries[13].type, BuzzLinkFrameType.listReq.rawValue)
        let reconciled = try JSONSerialization.jsonObject(with: vector.entries[14].decodedPayload()) as? [String: Any]
        let files = reconciled?["files"] as? [[String: Any]]
        XCTAssertEqual(files?.count, 1)
        XCTAssertEqual(files?.first?["id"] as? String, "REC_20261122_191222_B3C4.WAV")
    }
}
