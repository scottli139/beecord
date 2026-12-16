@testable import BuzzLink
import BuzzLinkCore
import Foundation
import XCTest

/// 客户端用药协议层（W1 T1.5，BUZZLINK.md §8.8）：分片发送、按命令超时、in-payload 错误、
/// 未知字段容忍、旧固件静默超时与 INFO.med 可选解码。
final class ClientMedicationTests: XCTestCase {

    // MARK: - 辅助

    private func makeConnected(
        commandTimeout: TimeInterval = 2,
        medicationPlanSetTimeout: TimeInterval = 2,
        script: (@Sendable (BuzzLinkFrame, MockTransport) -> Void)? = nil
    ) async throws -> (BuzzLinkClient, MockTransport) {
        let box = WeakBox<MockTransport>()
        let transport = MockTransport { bytes in
            guard let transport = box.value,
                  let frame = try? BuzzLinkFrame.decoded(from: bytes) else { return }
            script?(frame, transport)
        }
        box.value = transport
        let client = BuzzLinkClient(
            transport: transport,
            commandTimeout: commandTimeout,
            medicationPlanSetTimeout: medicationPlanSetTimeout
        )
        try await client.connect()
        return (client, transport)
    }

    private func makeSmallPlan() -> BuzzLinkMedicationPlan {
        BuzzLinkMedicationPlan(
            planVersion: 1,
            slots: [BuzzLinkMedicationSlot(
                slotId: "0123456789abcdef0123456789abcdef",
                label: "A",
                localTime: "08:00",
                daysMask: 127,
                enabled: true,
                items: [BuzzLinkMedicationItem(
                    itemId: "fedcba9876543210fedcba9876543210", name: "B", dose: ""
                )]
            )]
        )
    }

    private func makeBigPlan() -> BuzzLinkMedicationPlan {
        BuzzLinkMedicationPlan(
            planVersion: 7,
            slots: [
                BuzzLinkMedicationSlot(
                    slotId: "0123456789abcdef0123456789abcdef",
                    label: "早餐后",
                    localTime: "08:00",
                    daysMask: 127,
                    enabled: true,
                    items: [
                        BuzzLinkMedicationItem(
                            itemId: "fedcba9876543210fedcba9876543210", name: "维生素 D3", dose: "1 粒"
                        ),
                        BuzzLinkMedicationItem(
                            itemId: "00112233445566778899aabbccddeeff", name: "二甲双胍", dose: "500 mg"
                        ),
                    ]
                ),
                BuzzLinkMedicationSlot(
                    slotId: "11223344556677889900aabbccddeeff",
                    label: "睡前",
                    localTime: "22:30",
                    daysMask: 31,
                    enabled: false,
                    items: [BuzzLinkMedicationItem(
                        itemId: "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", name: "阿托伐他汀", dose: "20 mg"
                    )]
                ),
            ]
        )
    }

    private static func readLE16(_ data: Data, at offset: Int) -> UInt16 {
        UInt16(data[data.startIndex + offset]) | (UInt16(data[data.startIndex + offset + 1]) << 8)
    }

    /// 收集某 type 的分片帧并在消息拼齐时回调（在 MockTransport onSend 同步回调内执行）
    private final class FragmentAssembler: @unchecked Sendable {
        private let lock = NSLock()
        private var frames: [BuzzLinkFrame] = []
        private(set) var messages: [Data] = []

        /// 追加一帧；返回本次是否凑齐一条完整消息（按 fragCount 与 data 顺序直接拼接）
        func accept(_ frame: BuzzLinkFrame) -> Data? {
            lock.lock()
            defer { lock.unlock() }
            frames.append(frame)
            guard let first = frames.first else { return nil }
            if !first.isFragment {
                frames.removeAll()
                messages.append(frame.payload)
                return frame.payload
            }
            let count = Int(Self.readLE16(first.payload, at: 2))
            let indices = frames.map { Int(Self.readLE16($0.payload, at: 0)) }
            guard frames.count == count, Set(indices) == Set(0..<count) else { return nil }
            var message = Data()
            for index in 0..<count {
                guard let f = frames.first(where: { Int(Self.readLE16($0.payload, at: 0)) == index }) else {
                    return nil
                }
                message.append(f.payload.dropFirst(4))
            }
            frames.removeAll()
            messages.append(message)
            return message
        }

        private static func readLE16(_ data: Data, at offset: Int) -> UInt16 {
            UInt16(data[data.startIndex + offset]) | (UInt16(data[data.startIndex + offset + 1]) << 8)
        }
    }

    // MARK: - MED_STATE

    func testMedStateParsesFragmentedResponseAndIgnoresUnknownFields() async throws {
        let stateJSON = """
        {"status":"ok","storeEpoch":1,"planVersion":6,"planDigest":"e3aaa135",\
        "timeValid":true,"timeSuspect":false,"localDate":"2026-12-16","localTime":"08:05",\
        "slotCount":1,"bufferedCount":1,"todayCount":1,"unsavedCount":0,\
        "maxSeq":12,"ackedSeq":10,"oldestSeq":1,"dropped":0,\
        "futureField":{"nested":[1,2,3]}}
        """
        let (client, transport) = try await makeConnected { frame, transport in
            guard frame.type == BuzzLinkFrameType.medStateReq.rawValue else { return }
            XCTAssertEqual(frame.channel, BuzzLinkChannel.control.rawValue)
            XCTAssertTrue(frame.payload.isEmpty)
            // 响应分片下行（>232 B），验证客户端入向重组
            let frames = try? BuzzLinkFragmenter.fragment(
                type: BuzzLinkFrameType.medStateResp.rawValue,
                session: frame.session,
                channel: BuzzLinkChannel.control.rawValue,
                message: Data(stateJSON.utf8)
            )
            for out in frames ?? [] {
                if let bytes = try? out.encoded() { transport.emitInbound(bytes) }
            }
        }
        let state = try await client.medState()
        XCTAssertEqual(state.storeEpoch, 1)
        XCTAssertEqual(state.planVersion, 6)
        XCTAssertEqual(state.planDigest, "e3aaa135")
        XCTAssertTrue(state.timeValid)
        XCTAssertFalse(state.timeSuspect)
        XCTAssertEqual(state.localDate, "2026-12-16")
        XCTAssertEqual(state.localTime, "08:05")
        XCTAssertEqual(state.slotCount, 1)
        XCTAssertEqual(state.bufferedCount, 1)
        XCTAssertEqual(state.todayCount, 1)
        XCTAssertEqual(state.unsavedCount, 0)
        XCTAssertEqual(state.maxSeq, 12)
        XCTAssertEqual(state.ackedSeq, 10)
        XCTAssertEqual(state.oldestSeq, 1)
        XCTAssertEqual(state.dropped, 0)
        XCTAssertTrue(transport.sentFrames.allSatisfy { $0.type == BuzzLinkFrameType.medStateReq.rawValue })
        await client.disconnect()
    }

    func testMedStateInPayloadError() async throws {
        let (client, _) = try await makeConnected { frame, transport in
            guard frame.type == BuzzLinkFrameType.medStateReq.rawValue else { return }
            let json = "{\"status\":\"error\",\"code\":4009,\"message\":\"busy\"}"
            if let bytes = try? BuzzLinkFrame(
                type: BuzzLinkFrameType.medStateResp.rawValue, session: frame.session,
                channel: BuzzLinkChannel.control.rawValue, payload: Data(json.utf8)
            ).encoded() {
                transport.emitInbound(bytes)
            }
        }
        do {
            _ = try await client.medState()
            XCTFail("应抛 busy")
        } catch let error as BuzzLinkError {
            XCTAssertEqual(error, .busy)
        }
        await client.disconnect()
    }

    // MARK: - MED_PLAN_SET / MED_PLAN_GET

    func testSetMedPlanSendsFragmentedCanonicalJSON() async throws {
        let plan = makeBigPlan()
        let canonical = try plan.canonicalJSONData()
        XCTAssertGreaterThan(canonical.count, 232, "测试计划需 > 232 字节以覆盖出向分片")
        let digest = try XCTUnwrap(MedicationPlanDigest.planDigestHex(of: plan))
        let assembler = FragmentAssembler()
        let sentFrames = FragmentCollector()
        let (client, _) = try await makeConnected { frame, transport in
            guard frame.type == BuzzLinkFrameType.medPlanSetReq.rawValue else { return }
            sentFrames.append(frame)
            guard let message = assembler.accept(frame) else { return }
            XCTAssertEqual(message, canonical, "重组后的消息必须等于规范 JSON 字节")
            let json = "{\"status\":\"ok\",\"planVersion\":\(plan.planVersion),\"planDigest\":\"\(digest)\"}"
            if let bytes = try? BuzzLinkFrame(
                type: BuzzLinkFrameType.medPlanSetResp.rawValue, session: frame.session,
                channel: BuzzLinkChannel.control.rawValue, payload: Data(json.utf8)
            ).encoded() {
                transport.emitInbound(bytes)
            }
        }
        let result = try await client.setMedPlan(plan)
        XCTAssertEqual(result.planVersion, plan.planVersion)
        XCTAssertEqual(result.planDigest, digest)

        let frames = sentFrames.snapshot
        XCTAssertGreaterThan(frames.count, 1)
        XCTAssertTrue(frames.allSatisfy { $0.isFragment })
        XCTAssertTrue(frames.allSatisfy { $0.type == BuzzLinkFrameType.medPlanSetReq.rawValue })
        XCTAssertTrue(frames.allSatisfy { $0.channel == BuzzLinkChannel.control.rawValue })
        XCTAssertEqual(Set(frames.map(\.session)).count, 1)
        await client.disconnect()
    }

    func testSetMedPlanInPayloadErrorsMapToBuzzLinkError() async throws {
        let plan = makeSmallPlan()
        let cases: [(Int, String, (BuzzLinkError) -> Bool)] = [
            (4000, "bad_request", { $0 == .badRequest }),
            (4009, "busy", { $0 == .busy }),
            (4500, "storage_error", { $0 == .storage }),
            (4601, "plan_version_conflict", { $0 == .planVersionConflict }),
            (4603, "future_date", { $0 == .eventInvalid("future_date") }),
            (4999, "internal", { $0 == .internalFailure("internal") }),
        ]
        for (code, message, matches) in cases {
            let (client, _) = try await makeConnected { frame, transport in
                guard frame.type == BuzzLinkFrameType.medPlanSetReq.rawValue else { return }
                let json = "{\"status\":\"error\",\"code\":\(code),\"message\":\"\(message)\"}"
                if let bytes = try? BuzzLinkFrame(
                    type: BuzzLinkFrameType.medPlanSetResp.rawValue, session: frame.session,
                    channel: BuzzLinkChannel.control.rawValue, payload: Data(json.utf8)
                ).encoded() {
                    transport.emitInbound(bytes)
                }
            }
            do {
                _ = try await client.setMedPlan(plan)
                XCTFail("code \(code) 应抛错")
            } catch let error as BuzzLinkError {
                XCTAssertTrue(matches(error), "code \(code) 映射为 \(error)")
            }
            await client.disconnect()
        }
    }

    func testSetMedPlanTimeoutUsesDedicatedTimeout() async throws {
        let plan = makeSmallPlan()
        // 普通命令超时 0.15 s；MED_PLAN_SET 独立 0.45 s；脚本不应答任何请求
        let (client, _) = try await makeConnected(commandTimeout: 0.15, medicationPlanSetTimeout: 0.45)
        let start = Date()
        do {
            _ = try await client.setMedPlan(plan)
            XCTFail("应超时")
        } catch let error as BuzzLinkError {
            guard case .commandTimeout = error else {
                XCTFail("期望 commandTimeout，实际 \(error)")
                return
            }
        }
        let elapsed = Date().timeIntervalSince(start)
        XCTAssertGreaterThanOrEqual(elapsed, 0.32, "MED_PLAN_SET 应使用独立的 0.45 s 超时")
        XCTAssertLessThan(elapsed, 1.5)

        let stateStart = Date()
        do {
            _ = try await client.medState()
            XCTFail("应超时")
        } catch let error as BuzzLinkError {
            guard case .commandTimeout = error else {
                XCTFail("期望 commandTimeout，实际 \(error)")
                return
            }
        }
        XCTAssertLessThan(Date().timeIntervalSince(stateStart), 0.32, "其余 MED_* 沿用普通命令超时")
        await client.disconnect()
    }

    func testOldFirmwareSilentTimeout() async throws {
        // 旧固件没有 MED_*：脚本不回任何响应 → 5 s 语义的 commandTimeout
        let (client, _) = try await makeConnected(commandTimeout: 0.12)
        do {
            _ = try await client.medState()
            XCTFail("应超时")
        } catch let error as BuzzLinkError {
            guard case .commandTimeout = error else {
                XCTFail("期望 commandTimeout，实际 \(error)")
                return
            }
        }
        await client.disconnect()
    }

    func testSetMedPlanRejectsOversizedPlanWithoutSending() async throws {
        // 6 时段 × 4 项，全部字段取上限（ASCII）：规范 JSON 3618 B > 3600
        var slots: [BuzzLinkMedicationSlot] = []
        for slotIndex in 0..<6 {
            let items = (0..<4).map { itemIndex in
                BuzzLinkMedicationItem(
                    itemId: String(format: "%032x", 0x1000 + slotIndex * 10 + itemIndex),
                    name: String(repeating: "n", count: 32),
                    dose: String(repeating: "d", count: 16)
                )
            }
            slots.append(BuzzLinkMedicationSlot(
                slotId: String(format: "%032x", 0x2000 + slotIndex),
                label: String(repeating: "l", count: 24),
                localTime: "08:00",
                daysMask: 127,
                enabled: true,
                items: items
            ))
        }
        let oversized = BuzzLinkMedicationPlan(planVersion: 1, slots: slots)
        let (client, transport) = try await makeConnected()
        do {
            _ = try await client.setMedPlan(oversized)
            XCTFail("超 3600 字节应本地拒绝")
        } catch let error as BuzzLinkMedicationValidationError {
            guard case .planTooLarge = error else {
                XCTFail("期望 planTooLarge，实际 \(error)")
                return
            }
        }
        XCTAssertTrue(transport.sentFrames.isEmpty, "校验失败不得发送任何帧")
        await client.disconnect()
    }

    func testGetMedPlanEmptyAndPopulated() async throws {
        // 无计划
        let (client, _) = try await makeConnected { frame, transport in
            guard frame.type == BuzzLinkFrameType.medPlanGetReq.rawValue else { return }
            XCTAssertTrue(frame.payload.isEmpty)
            let json = "{\"status\":\"ok\",\"planVersion\":0,\"planDigest\":\"00000000\",\"slots\":[]}"
            if let bytes = try? BuzzLinkFrame(
                type: BuzzLinkFrameType.medPlanGetResp.rawValue, session: frame.session,
                channel: BuzzLinkChannel.control.rawValue, payload: Data(json.utf8)
            ).encoded() { transport.emitInbound(bytes) }
        }
        let empty = try await client.getMedPlan()
        XCTAssertEqual(empty.planVersion, 0)
        XCTAssertEqual(empty.planDigest, "00000000")
        XCTAssertTrue(empty.slots.isEmpty)
        await client.disconnect()

        // 有计划（2 时段含中文；响应帧分片由客户端重组）
        let plan = makeBigPlan()
        let planData = try plan.canonicalJSONData()
        let slotsData = planData.dropFirst("{\"planVersion\":7,\"slots\":".count).dropLast()
        let digest = try XCTUnwrap(MedicationPlanDigest.planDigestHex(of: plan))
        let (client2, _) = try await makeConnected { frame, transport in
            guard frame.type == BuzzLinkFrameType.medPlanGetReq.rawValue else { return }
            var payload = Data("{\"status\":\"ok\",\"planVersion\":7,\"planDigest\":\"\(digest)\",\"slots\":".utf8)
            payload.append(slotsData)
            payload.append(0x7D)
            let frames = try? BuzzLinkFragmenter.fragment(
                type: BuzzLinkFrameType.medPlanGetResp.rawValue, session: frame.session,
                channel: BuzzLinkChannel.control.rawValue, message: payload
            )
            for out in frames ?? [] {
                if let bytes = try? out.encoded() { transport.emitInbound(bytes) }
            }
        }
        let snapshot = try await client2.getMedPlan()
        XCTAssertEqual(snapshot.planVersion, 7)
        XCTAssertEqual(snapshot.planDigest, digest)
        XCTAssertEqual(snapshot.slots, plan.slots)
        await client2.disconnect()
    }

    // MARK: - MED_EVENTS / ACK / PUT

    private func makeEvent(
        eventId: String = "22222222222222222222222222222222",
        revision: UInt32 = 1,
        status: BuzzLinkMedStatus = .skipped,
        updatedAt: Int64 = 1_797_351_600_000
    ) -> BuzzLinkMedicationEvent {
        BuzzLinkMedicationEvent(
            eventId: eventId,
            slotId: "0123456789abcdef0123456789abcdef",
            itemId: "fedcba9876543210fedcba9876543210",
            localDate: "2026-12-16",
            status: status,
            auto: false,
            revision: revision,
            updatedAtEpochMs: updatedAt,
            updatedUtcOffsetMin: 480,
            origin: .studio
        )
    }

    func testListMedEventsRequestAndResponse() async throws {
        let seenRequest = StringBox()
        let (client, _) = try await makeConnected { frame, transport in
            guard frame.type == BuzzLinkFrameType.medEventsReq.rawValue else { return }
            seenRequest.set(String(decoding: frame.payload, as: UTF8.self))
            let json = """
            {"status":"ok","storeEpoch":1,"maxSeq":12,"oldestSeq":1,"nextSinceSeq":9,"dropped":0,\
            "events":[{"eventId":"11111111111111111111111111111111",\
            "slotId":"0123456789abcdef0123456789abcdef","itemId":"fedcba9876543210fedcba9876543210",\
            "localDate":"2026-12-16","status":"taken","auto":false,"revision":1,\
            "updatedAtEpochMs":1797350700000,"updatedUtcOffsetMin":480,"origin":"device","seq":9}]}
            """
            if let bytes = try? BuzzLinkFrame(
                type: BuzzLinkFrameType.medEventsResp.rawValue, session: frame.session,
                channel: BuzzLinkChannel.control.rawValue, payload: Data(json.utf8)
            ).encoded() { transport.emitInbound(bytes) }
        }
        let page = try await client.listMedEvents(sinceSeq: 7, limit: 3)
        XCTAssertEqual(seenRequest.get, "{\"sinceSeq\":7,\"limit\":3}")
        XCTAssertEqual(page.storeEpoch, 1)
        XCTAssertEqual(page.maxSeq, 12)
        XCTAssertEqual(page.oldestSeq, 1)
        XCTAssertEqual(page.nextSinceSeq, 9)
        XCTAssertEqual(page.dropped, 0)
        XCTAssertEqual(page.events.count, 1)
        XCTAssertEqual(page.events.first?.seq, 9)
        XCTAssertEqual(page.events.first?.status, .taken)
        XCTAssertEqual(page.events.first?.origin, .device)
        await client.disconnect()

        // limit 越界：本地拒绝，不发帧
        let (client2, transport2) = try await makeConnected()
        for bad in [0, 13] {
            do {
                _ = try await client2.listMedEvents(sinceSeq: 0, limit: bad)
                XCTFail("limit \(bad) 应拒绝")
            } catch let error as BuzzLinkError {
                XCTAssertEqual(error, .invalidParameters)
            }
        }
        XCTAssertTrue(transport2.sentFrames.isEmpty)
        await client2.disconnect()
    }

    func testAckMedEventsRequestAndResponse() async throws {
        let seenRequest = StringBox()
        let (client, _) = try await makeConnected { frame, transport in
            guard frame.type == BuzzLinkFrameType.medEventsAckReq.rawValue else { return }
            seenRequest.set(String(decoding: frame.payload, as: UTF8.self))
            let json = "{\"status\":\"ok\",\"ackedSeq\":12}"
            if let bytes = try? BuzzLinkFrame(
                type: BuzzLinkFrameType.medEventsAckResp.rawValue, session: frame.session,
                channel: BuzzLinkChannel.control.rawValue, payload: Data(json.utf8)
            ).encoded() { transport.emitInbound(bytes) }
        }
        let acked = try await client.ackMedEvents(throughSeq: 12)
        XCTAssertEqual(seenRequest.get, "{\"throughSeq\":12}")
        XCTAssertEqual(acked, 12)
        await client.disconnect()
    }

    func testPutMedEventsSendsFragmentedAndReturnsWinners() async throws {
        let event = makeEvent()
        let expectedMessage = Data("{\"events\":[".utf8) + event.jsonData(includeSeq: false) + Data("]}".utf8)
        XCTAssertGreaterThan(expectedMessage.count, 232)
        let assembler = FragmentAssembler()
        let collector = FragmentCollector()
        let (client, _) = try await makeConnected { frame, transport in
            guard frame.type == BuzzLinkFrameType.medEventPutReq.rawValue else { return }
            collector.append(frame)
            guard let message = assembler.accept(frame) else { return }
            XCTAssertEqual(message, expectedMessage)
            var winner = event
            winner.seq = 13
            var json = Data("{\"status\":\"ok\",\"events\":[".utf8)
            json.append(winner.jsonData(includeSeq: true))
            json.append(contentsOf: "],\"maxSeq\":13,\"storeEpoch\":1}".utf8)
            if let bytes = try? BuzzLinkFrame(
                type: BuzzLinkFrameType.medEventPutResp.rawValue, session: frame.session,
                channel: BuzzLinkChannel.control.rawValue, payload: json
            ).encoded() { transport.emitInbound(bytes) }
        }
        let result = try await client.putMedEvents([event])
        XCTAssertEqual(result.maxSeq, 13)
        XCTAssertEqual(result.storeEpoch, 1)
        var expectedWinner = event
        expectedWinner.seq = 13
        XCTAssertEqual(result.events, [expectedWinner])
        XCTAssertGreaterThan(collector.snapshot.count, 1)
        XCTAssertTrue(collector.snapshot.allSatisfy { $0.isFragment })
        await client.disconnect()

        // 数量校验：0 或 9 条本地拒绝，不发帧
        let (client2, transport2) = try await makeConnected()
        do {
            _ = try await client2.putMedEvents([])
            XCTFail("空事件应拒绝")
        } catch let error as BuzzLinkError {
            XCTAssertEqual(error, .invalidParameters)
        }
        do {
            _ = try await client2.putMedEvents(Array(repeating: event, count: 9))
            XCTFail("9 条应拒绝")
        } catch let error as BuzzLinkError {
            XCTAssertEqual(error, .invalidParameters)
        }
        XCTAssertTrue(transport2.sentFrames.isEmpty)
        await client2.disconnect()
    }

    func testPutMedEventsInPayloadError() async throws {
        let event = makeEvent()
        let (client, _) = try await makeConnected { frame, transport in
            guard frame.type == BuzzLinkFrameType.medEventPutReq.rawValue else { return }
            let json = "{\"status\":\"error\",\"code\":4603,\"message\":\"future_date\"}"
            if let bytes = try? BuzzLinkFrame(
                type: BuzzLinkFrameType.medEventPutResp.rawValue, session: frame.session,
                channel: BuzzLinkChannel.control.rawValue, payload: Data(json.utf8)
            ).encoded() { transport.emitInbound(bytes) }
        }
        do {
            _ = try await client.putMedEvents([event])
            XCTFail("应抛 eventInvalid")
        } catch let error as BuzzLinkError {
            XCTAssertEqual(error, .eventInvalid("future_date"))
        }
        await client.disconnect()
    }

    // MARK: - INFO.med 能力字段（可选解码）

    func testInfoMedCapabilityOptionalDecode() async throws {
        func infoJSON(med: String) -> String {
            "{\"model\":\"beecord-sim\",\"fwVersion\":\"0.6.0\",\"protocol\":1,\"deviceName\":\"BCD-TEST\","
                + "\"battery\":87,\"charging\":false,\"storageTotal\":31000000,\"storageFree\":12345678\(med)}"
        }
        let cases: [(String, Bool, Bool)] = [
            (",\"med\":{\"supported\":true}", true, true),
            (",\"med\":{\"supported\":false}", false, true),
            ("", false, false),
        ]
        for (suffix, expectedSupported, hasField) in cases {
            let json = infoJSON(med: suffix)
            let (client, _) = try await makeConnected { frame, transport in
                guard frame.type == BuzzLinkFrameType.infoGet.rawValue else { return }
                if let bytes = try? BuzzLinkFrame(
                    type: BuzzLinkFrameType.info.rawValue, session: frame.session,
                    channel: BuzzLinkChannel.control.rawValue, payload: Data(json.utf8)
                ).encoded() { transport.emitInbound(bytes) }
            }
            let info = try await client.getDeviceInfo()
            XCTAssertEqual(info.supportsMedication, expectedSupported)
            if hasField {
                XCTAssertNotNil(info.med)
            } else {
                XCTAssertNil(info.med)
            }
            await client.disconnect()
        }
    }
}

/// 线程安全的已发送帧收集器（MockTransport onSend 为同步回调）
private final class FragmentCollector: @unchecked Sendable {
    private let lock = NSLock()
    private var frames: [BuzzLinkFrame] = []

    func append(_ frame: BuzzLinkFrame) {
        lock.withLock { frames.append(frame) }
    }

    var snapshot: [BuzzLinkFrame] {
        lock.withLock { frames }
    }
}

private final class StringBox: @unchecked Sendable {
    private let lock = NSLock()
    private var value: String?

    func set(_ newValue: String) {
        lock.withLock { value = newValue }
    }

    var get: String? {
        lock.withLock { value }
    }
}
