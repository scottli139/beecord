import BuzzLink
import BuzzLinkCore
import BuzzLinkSimCore
import Foundation
import XCTest

/// Sim 引擎用药提醒命令（W1 T1.6，BUZZLINK.md §8.8）：全命令、合并/分页/ACK 纪律与故障注入。
final class SimMedicationTests: XCTestCase {

    private let slot1 = "0123456789abcdef0123456789abcdef"
    private let item1 = "fedcba9876543210fedcba9876543210"
    private let item2 = "00112233445566778899aabbccddeeff"
    private let eid1 = "11111111111111111111111111111111"
    private let eid2 = "22222222222222222222222222222222"
    private let baseTS: Int64 = 1_797_350_700_000

    // MARK: - 辅助

    private func makeEngine(faults: SimFaults = SimFaults()) -> SimEngine {
        var profile = SimDeviceProfile()
        profile.medicationSupported = true
        return SimEngine(profile: profile, faults: faults)
    }

    private func makePlan(version: UInt32, label: String = "A", localTime: String = "08:00") -> BuzzLinkMedicationPlan {
        BuzzLinkMedicationPlan(
            planVersion: version,
            slots: [BuzzLinkMedicationSlot(
                slotId: slot1, label: label, localTime: localTime, daysMask: 127, enabled: true,
                items: [BuzzLinkMedicationItem(itemId: item1, name: "B", dose: "")]
            )]
        )
    }

    private func planJSON(_ plan: BuzzLinkMedicationPlan) -> String {
        String(decoding: try! plan.canonicalJSONData(), as: UTF8.self)
    }

    private func makeEvent(
        eventId: String? = nil,
        itemId: String? = nil,
        date: String = "2026-12-16",
        status: BuzzLinkMedStatus = .taken,
        auto: Bool = false,
        revision: UInt32 = 1,
        updatedAt: Int64? = nil,
        offset: Int = 480,
        origin: BuzzLinkMedOrigin = .studio
    ) -> BuzzLinkMedicationEvent {
        BuzzLinkMedicationEvent(
            eventId: eventId ?? eid1, slotId: slot1, itemId: itemId ?? item1,
            localDate: date, status: status, auto: auto, revision: revision,
            updatedAtEpochMs: updatedAt ?? baseTS, updatedUtcOffsetMin: offset, origin: origin
        )
    }

    private func putJSON(_ events: [BuzzLinkMedicationEvent]) -> String {
        var data = Data("{\"events\":[".utf8)
        for (index, event) in events.enumerated() {
            if index > 0 { data.append(0x2C) }
            data.append(event.jsonData(includeSeq: false))
        }
        data.append(contentsOf: "]}".utf8)
        return String(decoding: data, as: UTF8.self)
    }

    private func handle(_ engine: inout SimEngine, _ type: BuzzLinkFrameType, json: String = "", session: UInt8 = 0x50) throws -> [BuzzLinkFrame] {
        let out = engine.handle(SimTestSupport.controlRequest(type: type, session: session, json: json), now: 0)
        return try ClientHarness().receive(out)
    }

    @discardableResult
    private func call(_ engine: inout SimEngine, _ type: BuzzLinkFrameType, json: String = "", session: UInt8 = 0x50) throws -> [String: Any] {
        let messages = try handle(&engine, type, json: json, session: session)
        XCTAssertEqual(messages.count, 1, "\(type) 应产生恰好一条消息")
        guard let message = messages.first else { return [:] }
        return try SimTestSupport.decodeJSONObject(message)
    }

    private func expectError(
        _ engine: inout SimEngine, _ type: BuzzLinkFrameType, json: String,
        code: Int, message: String? = nil, file: StaticString = #filePath, line: UInt = #line
    ) throws {
        let response = try call(&engine, type, json: json)
        XCTAssertEqual(response["status"] as? String, "error", file: file, line: line)
        XCTAssertEqual(response["code"] as? Int, code, file: file, line: line)
        if let message {
            XCTAssertEqual(response["message"] as? String, message, file: file, line: line)
        }
    }

    // MARK: - 能力与静默忽略

    func testInfoDeclaresMedCapabilityOnlyWhenSupported() throws {
        var supported = makeEngine()
        let infoFrames = try ClientHarness().receive(supported.makeInfoPush())
        let info = try SimTestSupport.decodeJSONObject(try XCTUnwrap(infoFrames.first))
        let med = info["med"] as? [String: Any]
        XCTAssertEqual(med?["supported"] as? Bool, true)

        var plain = SimEngine(profile: SimDeviceProfile()) // 默认不支持
        let plainFrames = try ClientHarness().receive(plain.makeInfoPush())
        XCTAssertEqual(plainFrames.count, 1)
        let plainInfo = try SimTestSupport.decodeJSONObject(try XCTUnwrap(plainFrames.first))
        XCTAssertNil(plainInfo["med"])
        XCTAssertTrue(plain.faults.ignoreMedication == false)

        // 不支持的设备对 MED_* 静默忽略（旧固件行为）
        let ignored = plain.handle(SimTestSupport.controlRequest(type: .medStateReq, session: 1, json: ""), now: 0)
        XCTAssertTrue(ignored.isEmpty)
        // 支持但注入 ignoreMedication 同样静默
        supported.faults.ignoreMedication = true
        XCTAssertTrue(supported.handle(SimTestSupport.controlRequest(type: .medStateReq, session: 1, json: ""), now: 0).isEmpty)
        supported.faults.ignoreMedication = false
        // 非控制通道的 med 请求忽略
        let wrongChannel = BuzzLinkFrame(
            type: BuzzLinkFrameType.medStateReq.rawValue, session: 1,
            channel: BuzzLinkChannel.file.rawValue
        )
        XCTAssertTrue(supported.handle(wrongChannel, now: 0).isEmpty)
    }

    // MARK: - 状态与计划

    func testInitialStateResponse() throws {
        var engine = makeEngine()
        let state = try call(&engine, .medStateReq)
        XCTAssertEqual(state["status"] as? String, "ok")
        XCTAssertEqual(state["storeEpoch"] as? Int, 1)
        XCTAssertEqual(state["planVersion"] as? Int, 0)
        XCTAssertEqual(state["planDigest"] as? String, "00000000")
        XCTAssertEqual(state["timeValid"] as? Bool, true)
        XCTAssertEqual(state["timeSuspect"] as? Bool, false)
        XCTAssertEqual(state["localDate"] as? String, "2026-12-16")
        XCTAssertEqual(state["localTime"] as? String, "08:05")
        XCTAssertEqual(state["slotCount"] as? Int, 0)
        XCTAssertEqual(state["bufferedCount"] as? Int, 0)
        XCTAssertEqual(state["todayCount"] as? Int, 0)
        XCTAssertEqual(state["unsavedCount"] as? Int, 0)
        XCTAssertEqual(state["maxSeq"] as? Int, 0)
        XCTAssertEqual(state["ackedSeq"] as? Int, 0)
        XCTAssertEqual(state["oldestSeq"] as? Int, 0)
        XCTAssertEqual(state["dropped"] as? Int, 0)

        // 时间无效/可疑：localDate/localTime 为空串
        engine.faults.medicationTimeValid = false
        let invalid = try call(&engine, .medStateReq)
        XCTAssertEqual(invalid["timeValid"] as? Bool, false)
        XCTAssertEqual(invalid["localDate"] as? String, "")
        XCTAssertEqual(invalid["localTime"] as? String, "")
        engine.faults.medicationTimeValid = true
        engine.faults.medicationTimeSuspect = true
        engine.faults.medicationUnsavedCount = 3
        let suspect = try call(&engine, .medStateReq)
        XCTAssertEqual(suspect["timeSuspect"] as? Bool, true)
        XCTAssertEqual(suspect["localDate"] as? String, "")
        XCTAssertEqual(suspect["unsavedCount"] as? Int, 3)
    }

    func testPlanSetRulesAndGet() throws {
        var engine = makeEngine()
        let plan1 = makePlan(version: 1)
        let digest1 = MedicationPlanDigest.planDigestHex(of: plan1)
        let set1 = try call(&engine, .medPlanSetReq, json: planJSON(plan1))
        XCTAssertEqual(set1["status"] as? String, "ok")
        XCTAssertEqual(set1["planVersion"] as? Int, 1)
        XCTAssertEqual(set1["planDigest"] as? String, digest1)
        // 幂等
        let again = try call(&engine, .medPlanSetReq, json: planJSON(plan1))
        XCTAssertEqual(again["status"] as? String, "ok")
        XCTAssertEqual(again["planDigest"] as? String, digest1)
        // 同版本不同摘要 → 4601
        let modified = makePlan(version: 1, label: "B")
        try expectError(&engine, .medPlanSetReq, json: planJSON(modified), code: 4601, message: "plan_version_conflict")
        // 更高版本生效；旧版本冲突
        let plan2 = makePlan(version: 2, label: "B")
        let digest2 = MedicationPlanDigest.planDigestHex(of: plan2)
        let set2 = try call(&engine, .medPlanSetReq, json: planJSON(plan2))
        XCTAssertEqual(set2["planVersion"] as? Int, 2)
        XCTAssertEqual(set2["planDigest"] as? String, digest2)
        XCTAssertNotEqual(digest1, digest2)
        try expectError(&engine, .medPlanSetReq, json: planJSON(plan1), code: 4601, message: "plan_version_conflict")

        // PLAN_GET 返回当前计划
        let got = try call(&engine, .medPlanGetReq)
        XCTAssertEqual(got["status"] as? String, "ok")
        XCTAssertEqual(got["planVersion"] as? Int, 2)
        XCTAssertEqual(got["planDigest"] as? String, digest2)
        let slots = got["slots"] as? [[String: Any]]
        XCTAssertEqual(slots?.count, 1)
        XCTAssertEqual(slots?.first?["label"] as? String, "B")
        XCTAssertEqual(slots?.first?["slotId"] as? String, slot1)
        let items = slots?.first?["items"] as? [[String: Any]]
        XCTAssertEqual(items?.first?["itemId"] as? String, item1)
        XCTAssertEqual(items?.first?["name"] as? String, "B")

        // 状态计数
        let state = try call(&engine, .medStateReq)
        XCTAssertEqual(state["planVersion"] as? Int, 2)
        XCTAssertEqual(state["planDigest"] as? String, digest2)
        XCTAssertEqual(state["slotCount"] as? Int, 1)

        // 空计划 GET
        var fresh = makeEngine()
        let empty = try call(&fresh, .medPlanGetReq)
        XCTAssertEqual(empty["planVersion"] as? Int, 0)
        XCTAssertEqual(empty["planDigest"] as? String, "00000000")
        XCTAssertEqual((empty["slots"] as? [Any])?.count, 0)

        // 非法计划
        try expectError(&engine, .medPlanSetReq, json: "{", code: 4000, message: "invalid_plan")
        let badMask = "{\"planVersion\":3,\"slots\":[{\"slotId\":\"\(slot1)\",\"label\":\"A\",\"localTime\":\"08:00\",\"daysMask\":0,\"enabled\":true,\"items\":[{\"itemId\":\"\(item1)\",\"name\":\"B\",\"dose\":\"\"}]}]}"
        try expectError(&engine, .medPlanSetReq, json: badMask, code: 4000, message: "invalid_plan")
        // > 3600 字节
        let huge = String(repeating: " ", count: 3601)
        try expectError(&engine, .medPlanSetReq, json: huge, code: 4000, message: "plan_too_large")

        // OTA 忙 / 存储错误
        engine.faults.medicationBusy = true
        try expectError(&engine, .medPlanSetReq, json: planJSON(makePlan(version: 3)), code: 4009, message: "busy")
        engine.faults.medicationBusy = false
        engine.faults.medicationStorageError = true
        try expectError(&engine, .medPlanSetReq, json: planJSON(makePlan(version: 3)), code: 4500, message: "storage_error")
        engine.faults.medicationStorageError = false
        XCTAssertEqual(engine.medication.plan?.planVersion, 2)
    }

    // MARK: - 事件合并 / 分页 / ACK

    func testEventPutMergeAndAckDiscipline() throws {
        var engine = makeEngine()
        // 1) 新建（auto=true 被强制为 false）
        let first = makeEvent(auto: true)
        let put1 = try call(&engine, .medEventPutReq, json: putJSON([first]))
        XCTAssertEqual(put1["status"] as? String, "ok")
        XCTAssertEqual(put1["maxSeq"] as? Int, 1)
        XCTAssertEqual(put1["storeEpoch"] as? Int, 1)
        let winners1 = put1["events"] as? [[String: Any]]
        XCTAssertEqual(winners1?.count, 1)
        XCTAssertEqual(winners1?.first?["seq"] as? Int, 1)
        XCTAssertEqual(winners1?.first?["auto"] as? Bool, false)
        XCTAssertEqual(winners1?.first?["origin"] as? String, "studio")
        XCTAssertEqual(engine.medication.ackedSeq, 0, "PUT 不得隐式推进确认水位")

        // 2) 完全相同：幂等，不消耗 seq
        let put2 = try call(&engine, .medEventPutReq, json: putJSON([first]))
        XCTAssertEqual((put2["events"] as? [[String: Any]])?.first?["seq"] as? Int, 1)
        XCTAssertEqual(put2["maxSeq"] as? Int, 1)

        // 3) 较新修改（同键 rev2 ts+1000 skipped）：新 seq
        let updated = makeEvent(eventId: eid2, status: .skipped, revision: 2, updatedAt: baseTS + 1000)
        let put3 = try call(&engine, .medEventPutReq, json: putJSON([updated]))
        let winners3 = put3["events"] as? [[String: Any]]
        XCTAssertEqual(winners3?.first?["seq"] as? Int, 2)
        XCTAssertEqual(winners3?.first?["status"] as? String, "skipped")
        XCTAssertEqual(put3["maxSeq"] as? Int, 2)

        // 4) 较旧输入：本地胜出、不消耗 seq
        let stale = makeEvent(status: .taken, revision: 1, updatedAt: baseTS + 500)
        let put4 = try call(&engine, .medEventPutReq, json: putJSON([stale]))
        let winners4 = put4["events"] as? [[String: Any]]
        XCTAssertEqual(winners4?.first?["seq"] as? Int, 2)
        XCTAssertEqual(winners4?.first?["status"] as? String, "skipped")
        XCTAssertEqual(put4["maxSeq"] as? Int, 2)

        // 5) 拉取：只返回当前记录（旧 seq 成空洞）
        let page1 = try call(&engine, .medEventsReq, json: "{\"sinceSeq\":0,\"limit\":12}")
        XCTAssertEqual(page1["storeEpoch"] as? Int, 1)
        XCTAssertEqual(page1["maxSeq"] as? Int, 2)
        XCTAssertEqual(page1["oldestSeq"] as? Int, 2)
        XCTAssertEqual(page1["nextSinceSeq"] as? Int, 2)
        XCTAssertEqual(page1["dropped"] as? Int, 0)
        let events1 = page1["events"] as? [[String: Any]]
        XCTAssertEqual(events1?.count, 1)
        XCTAssertEqual(events1?.first?["eventId"] as? String, eid2)
        XCTAssertEqual(events1?.first?["revision"] as? Int, 2)
        XCTAssertEqual(events1?.first?["seq"] as? Int, 2)
        XCTAssertEqual(engine.medication.ackedSeq, 0, "拉取不隐式推进确认水位，须显式 ACK")

        // 6) ACK 纪律：只在显式 ACK 前进，不平移不回退
        let ack2 = try call(&engine, .medEventsAckReq, json: "{\"throughSeq\":2}")
        XCTAssertEqual(ack2["ackedSeq"] as? Int, 2)
        let ackLow = try call(&engine, .medEventsAckReq, json: "{\"throughSeq\":1}")
        XCTAssertEqual(ackLow["ackedSeq"] as? Int, 2)
        let ackHigh = try call(&engine, .medEventsAckReq, json: "{\"throughSeq\":99}")
        XCTAssertEqual(ackHigh["ackedSeq"] as? Int, 2) // 截断到 maxSeq

        // 7) 新事件（不同 itemId）→ seq3；sinceSeq=2 只取新事件
        let secondItem = makeEvent(eventId: "33333333333333333333333333333333", itemId: item2, updatedAt: baseTS)
        let put5 = try call(&engine, .medEventPutReq, json: putJSON([secondItem]))
        XCTAssertEqual((put5["events"] as? [[String: Any]])?.first?["seq"] as? Int, 3)
        let page2 = try call(&engine, .medEventsReq, json: "{\"sinceSeq\":2,\"limit\":12}")
        let events2 = page2["events"] as? [[String: Any]]
        XCTAssertEqual(events2?.count, 1)
        XCTAssertEqual(events2?.first?["seq"] as? Int, 3)
        XCTAssertEqual(page2["nextSinceSeq"] as? Int, 3)
        XCTAssertEqual(page2["oldestSeq"] as? Int, 2)
        let page3 = try call(&engine, .medEventsReq, json: "{\"sinceSeq\":3,\"limit\":12}")
        XCTAssertEqual((page3["events"] as? [Any])?.count, 0)
        XCTAssertEqual(page3["nextSinceSeq"] as? Int, 3)

        // 8) 请求校验错误
        try expectError(&engine, .medEventsReq, json: "{\"sinceSeq\":0,\"limit\":0}", code: 4000, message: "bad_request")
        try expectError(&engine, .medEventsReq, json: "{\"sinceSeq\":0,\"limit\":13}", code: 4000, message: "bad_request")
        try expectError(&engine, .medEventsReq, json: "[]", code: 4000, message: "bad_request")
        try expectError(&engine, .medEventsAckReq, json: "{}", code: 4000, message: "bad_request")
        // 未知字段容忍 + 缺省值
        let tolerant = try call(&engine, .medEventsReq, json: "{\"future\":{\"x\":[1,2]}}")
        XCTAssertEqual(tolerant["status"] as? String, "ok")
        XCTAssertEqual((tolerant["events"] as? [[String: Any]])?.count, 2)
        // ACK 忙 / 存储错误：水位不变
        engine.faults.medicationBusy = true
        try expectError(&engine, .medEventsAckReq, json: "{\"throughSeq\":3}", code: 4009, message: "busy")
        engine.faults.medicationBusy = false
        engine.faults.medicationStorageError = true
        try expectError(&engine, .medEventsAckReq, json: "{\"throughSeq\":3}", code: 4500, message: "storage_error")
        engine.faults.medicationStorageError = false
        XCTAssertEqual(engine.medication.ackedSeq, 2)
    }

    func testEventPutValidationErrors() throws {
        var engine = makeEngine()
        let good = makeEvent()
        // 未来日期
        let future = makeEvent(date: "2026-12-17")
        try expectError(&engine, .medEventPutReq, json: putJSON([future]), code: 4603, message: "future_date")
        // 字段值非法 → 4603 invalid_event
        let invalidEvents: [BuzzLinkMedicationEvent] = [
            makeEvent(eventId: "FEDCBA9876543210FEDCBA9876543210"),
            makeEvent(eventId: "0123456789abcdef0123456789abcde"),
            makeEvent(date: "2026-02-30"),
            makeEvent(revision: 0),
            makeEvent(updatedAt: 12_345),
            makeEvent(offset: 900),
        ]
        for event in invalidEvents {
            var json = Data("{\"events\":[".utf8)
            json.append(event.jsonData(includeSeq: false))
            json.append(contentsOf: "]}".utf8)
            try expectError(&engine, .medEventPutReq, json: String(decoding: json, as: UTF8.self), code: 4603, message: "invalid_event")
        }
        // 状态枚举非法（原始 JSON，因为枚举解码会直接失败）
        let badStatus = "{\"events\":[{\"eventId\":\"\(eid1)\",\"slotId\":\"\(slot1)\",\"itemId\":\"\(item1)\",\"localDate\":\"2026-12-16\",\"status\":\"eaten\",\"auto\":false,\"revision\":1,\"updatedAtEpochMs\":1797350700000,\"updatedUtcOffsetMin\":480,\"origin\":\"studio\"}]}"
        try expectError(&engine, .medEventPutReq, json: badStatus, code: 4603, message: "invalid_event")
        // origin 非 studio
        let deviceOrigin = makeEvent(origin: .device)
        try expectError(&engine, .medEventPutReq, json: putJSON([deviceOrigin]), code: 4603, message: "origin_invalid")
        // 重复逻辑键
        let dupA = makeEvent(eventId: eid1)
        let dupB = makeEvent(eventId: eid2, revision: 2)
        try expectError(&engine, .medEventPutReq, json: putJSON([dupA, dupB]), code: 4603, message: "duplicate_key")
        // 结构错误 → 4000
        for bad in ["{", "{}", "{\"events\":[]}", "{\"events\":{}}", "{\"events\":[1]}",
                    "{\"events\":[{\"eventId\":\"\(eid1)\"}]}"] {
            try expectError(&engine, .medEventPutReq, json: bad, code: 4000, message: "bad_request")
        }
        // 9 条 → 4000
        let nine = (0..<9).map { index in
            makeEvent(eventId: String(format: "%032x", index + 1), itemId: String(format: "%032x", index + 0x10))
        }
        // 需要 9 个不同键；复用同一 itemId 会先触发 duplicate_key，故用不同 itemId
        let nineJSON = putJSON(nine)
        try expectError(&engine, .medEventPutReq, json: nineJSON, code: 4000, message: "bad_request")
        // 时间无效/可疑 → time_untrusted
        engine.faults.medicationTimeValid = false
        try expectError(&engine, .medEventPutReq, json: putJSON([good]), code: 4603, message: "time_untrusted")
        engine.faults.medicationTimeValid = true
        engine.faults.medicationTimeSuspect = true
        try expectError(&engine, .medEventPutReq, json: putJSON([good]), code: 4603, message: "time_untrusted")
        engine.faults.medicationTimeSuspect = false
        // 忙 / 存储错误 → 4009 / 4500，状态不变
        engine.faults.medicationBusy = true
        try expectError(&engine, .medEventPutReq, json: putJSON([good]), code: 4009, message: "busy")
        engine.faults.medicationBusy = false
        engine.faults.medicationStorageError = true
        try expectError(&engine, .medEventPutReq, json: putJSON([good]), code: 4500, message: "storage_error")
        engine.faults.medicationStorageError = false
        XCTAssertTrue(engine.medication.events.isEmpty)
        XCTAssertEqual(engine.medication.nextSeq, 1)

        // 更早日期被接受
        let earlier = makeEvent(date: "2026-12-15")
        let ok = try call(&engine, .medEventPutReq, json: putJSON([earlier]))
        XCTAssertEqual(ok["status"] as? String, "ok")
        let state = try call(&engine, .medStateReq)
        XCTAssertEqual(state["bufferedCount"] as? Int, 1)
        XCTAssertEqual(state["todayCount"] as? Int, 0)
    }

    func testStateCountsTodayAndTotal() throws {
        var engine = makeEngine()
        let today = makeEvent()
        let yesterday = makeEvent(eventId: eid2, itemId: item2, date: "2026-12-15")
        _ = try call(&engine, .medEventPutReq, json: putJSON([today, yesterday]))
        let state = try call(&engine, .medStateReq)
        XCTAssertEqual(state["bufferedCount"] as? Int, 2)
        XCTAssertEqual(state["todayCount"] as? Int, 1)
        XCTAssertEqual(state["maxSeq"] as? Int, 2)
        XCTAssertEqual(state["oldestSeq"] as? Int, 1)
        engine.faults.medicationUnsavedCount = 4
        let unsaved = try call(&engine, .medStateReq)
        XCTAssertEqual(unsaved["unsavedCount"] as? Int, 4)
    }

    // MARK: - 按日保留淘汰与 storeEpoch 重置

    func testRetentionEvictionPrefersAckedAndProtectsToday() throws {
        var engine = makeEngine()
        // 先建 12-13、12-14、12-15 三个分片（seq 1..3）
        engine.faults.medicationCurrentDate = "2026-12-13"
        _ = try call(&engine, .medEventPutReq, json: putJSON([makeEvent(date: "2026-12-13")]))
        engine.faults.medicationCurrentDate = "2026-12-14"
        _ = try call(&engine, .medEventPutReq, json: putJSON([makeEvent(eventId: eid2, date: "2026-12-14")]))
        engine.faults.medicationCurrentDate = "2026-12-15"
        _ = try call(&engine, .medEventPutReq, json: putJSON([makeEvent(eventId: "33333333333333333333333333333333", date: "2026-12-15")]))
        // 建立 12-12（seq4），再 ack 到 4 → 四个分片均确认
        engine.faults.medicationCurrentDate = "2026-12-16"
        _ = try call(&engine, .medEventPutReq, json: putJSON([makeEvent(eventId: "44444444444444444444444444444444", date: "2026-12-12")]))
        _ = try call(&engine, .medEventsAckReq, json: "{\"throughSeq\":4}")
        // 更新 12-12 得 seq5（未确认）→ 12-13/14/15 已确认、12-12 未确认
        _ = try call(&engine, .medEventPutReq, json: putJSON([
            makeEvent(eventId: "55555555555555555555555555555555", date: "2026-12-12", revision: 2, updatedAt: baseTS + 1000),
        ]))
        XCTAssertEqual(engine.medication.ackedSeq, 4)
        XCTAssertEqual(engine.medication.events.count, 4)

        // 以 12-16 为今日新增事件（第 5 个分片）：优先淘汰已确认里最早的 12-13，而不是未确认的 12-12
        let added = makeEvent(eventId: "66666666666666666666666666666666", date: "2026-12-16")
        let put = try call(&engine, .medEventPutReq, json: putJSON([added]))
        XCTAssertEqual(put["status"] as? String, "ok")
        XCTAssertEqual(put["maxSeq"] as? Int, 6)
        let dates = Set(engine.medication.events.map(\.localDate))
        XCTAssertFalse(dates.contains("2026-12-13"), "已全确认的最早分片应被淘汰")
        XCTAssertTrue(dates.contains("2026-12-12"), "未确认的更早分片保留（只淘汰一片）")
        XCTAssertTrue(dates.contains("2026-12-14"))
        XCTAssertTrue(dates.contains("2026-12-15"))
        XCTAssertTrue(dates.contains("2026-12-16"))
        XCTAssertEqual(engine.medication.dropped, 0, "已全确认分片轮换不计入 dropped")
        let page = try call(&engine, .medEventsReq, json: "{\"sinceSeq\":0,\"limit\":12}")
        XCTAssertEqual((page["events"] as? [Any])?.count, 4)
        XCTAssertEqual(page["oldestSeq"] as? Int, 2) // 12-13 的 seq1 已被淘汰；剩余最小 seq=2
        XCTAssertEqual(page["dropped"] as? Int, 0)

        // 今日分片不被淘汰：把剩余确认后继续推进日期
        _ = try call(&engine, .medEventsAckReq, json: "{\"throughSeq\":6}")
        engine.faults.medicationCurrentDate = "2026-12-17"
        let next = makeEvent(eventId: "77777777777777777777777777777777", date: "2026-12-17")
        _ = try call(&engine, .medEventPutReq, json: putJSON([next]))
        let dates2 = Set(engine.medication.events.map(\.localDate))
        XCTAssertFalse(dates2.contains("2026-12-12"))
        XCTAssertTrue(dates2.contains("2026-12-14"))
        XCTAssertTrue(dates2.contains("2026-12-17"))
        XCTAssertEqual(engine.medication.dropped, 0)
    }

    func testEvictionDroppedCountsOnlyUnacked() throws {
        var engine = makeEngine()
        engine.faults.medicationCurrentDate = "2026-12-15"
        let item3 = "aabbccddeeff00112233445566778899"
        let days = ["2026-12-11", "2026-12-12", "2026-12-13", "2026-12-14"]
        for (i, day) in days.enumerated() {
            _ = try call(&engine, .medEventPutReq, json: putJSON([
                makeEvent(eventId: String(format: "%032x", i * 10 + 1), date: day),
            ]))
            if i == 0 {
                _ = try call(&engine, .medEventPutReq, json: putJSON([
                    makeEvent(eventId: "b1111111111111111111111111111111", itemId: item2, date: day),
                ]))
            }
        }
        _ = try call(&engine, .medEventsAckReq, json: "{\"throughSeq\":5}")
        XCTAssertEqual(engine.medication.ackedSeq, 5)

        // 12-15（seq6）触发第①档淘汰已全确认的 12-11（2 条）：dropped 保持 0
        _ = try call(&engine, .medEventPutReq, json: putJSON([
            makeEvent(eventId: "b2222222222222222222222222222222", date: "2026-12-15"),
        ]))
        XCTAssertEqual(engine.medication.dropped, 0)
        XCTAssertEqual(engine.medication.events.count, 4)

        // 12-16（seq7）触发第①档淘汰已全确认的 12-12：dropped 仍为 0
        engine.faults.medicationCurrentDate = "2026-12-16"
        _ = try call(&engine, .medEventPutReq, json: putJSON([
            makeEvent(eventId: "b3333333333333333333333333333333", date: "2026-12-16"),
        ]))
        XCTAssertEqual(engine.medication.dropped, 0)

        // 12-13、12-14 各加一条未确认记录，使非今日分片 12-13/12-14/12-15 全部未确认
        _ = try call(&engine, .medEventPutReq, json: putJSON([
            makeEvent(eventId: "b4444444444444444444444444444444", itemId: item3, date: "2026-12-13"),
            makeEvent(eventId: "b5555555555555555555555555555555", itemId: item3, date: "2026-12-14"),
        ]))
        XCTAssertEqual(engine.medication.dropped, 0)

        // 新建 12-12 第 5 片：无全确认候选，第②档淘汰最早未确认分片 12-13（2 条）→ dropped=2
        _ = try call(&engine, .medEventPutReq, json: putJSON([
            makeEvent(eventId: "b6666666666666666666666666666666", itemId: item3, date: "2026-12-12"),
        ]))
        XCTAssertEqual(engine.medication.dropped, 2)
        XCTAssertEqual(engine.medication.events.count, 5)
        let page = try call(&engine, .medEventsReq, json: "{\"sinceSeq\":0,\"limit\":12}")
        XCTAssertEqual(page["dropped"] as? Int, 2)
        XCTAssertEqual(page["oldestSeq"] as? Int, 5)
    }

    func testStoreResetBumpsEpochAndClearsEventsKeepsPlan() throws {
        var engine = makeEngine()
        _ = try call(&engine, .medPlanSetReq, json: planJSON(makePlan(version: 1)))
        _ = try call(&engine, .medEventPutReq, json: putJSON([makeEvent()]))
        _ = try call(&engine, .medEventsAckReq, json: "{\"throughSeq\":1}")
        var state = try call(&engine, .medStateReq)
        XCTAssertEqual(state["storeEpoch"] as? Int, 1)
        XCTAssertEqual(state["maxSeq"] as? Int, 1)

        engine.simResetMedicationStore()
        state = try call(&engine, .medStateReq)
        XCTAssertEqual(state["storeEpoch"] as? Int, 2)
        XCTAssertEqual(state["maxSeq"] as? Int, 0)
        XCTAssertEqual(state["ackedSeq"] as? Int, 0)
        XCTAssertEqual(state["bufferedCount"] as? Int, 0)
        XCTAssertEqual(state["oldestSeq"] as? Int, 0)
        XCTAssertEqual(state["dropped"] as? Int, 0)
        XCTAssertEqual(state["planVersion"] as? Int, 1, "事件存储重置不清计划")
        let page = try call(&engine, .medEventsReq, json: "{\"sinceSeq\":0,\"limit\":12}")
        XCTAssertEqual(page["storeEpoch"] as? Int, 2)
        XCTAssertEqual((page["events"] as? [Any])?.count, 0)
        XCTAssertEqual(page["nextSinceSeq"] as? Int, 0)
        // 重置后 seq 从 1 重新开始
        let put = try call(&engine, .medEventPutReq, json: putJSON([makeEvent()]))
        XCTAssertEqual((put["events"] as? [[String: Any]])?.first?["seq"] as? Int, 1)
        XCTAssertEqual(put["storeEpoch"] as? Int, 2)
    }

    func testReadCommandsStayAvailableWhileBusyOrStorageError() throws {
        var engine = makeEngine()
        _ = try call(&engine, .medPlanSetReq, json: planJSON(makePlan(version: 1)))
        _ = try call(&engine, .medEventPutReq, json: putJSON([makeEvent()]))

        for (busy, storage) in [(true, false), (false, true)] {
            engine.faults.medicationBusy = busy
            engine.faults.medicationStorageError = storage
            let state = try call(&engine, .medStateReq)
            XCTAssertEqual(state["status"] as? String, "ok")
            XCTAssertEqual(state["planVersion"] as? Int, 1)
            XCTAssertEqual(state["maxSeq"] as? Int, 1)
            let page = try call(&engine, .medEventsReq, json: "{\"sinceSeq\":0,\"limit\":12}")
            XCTAssertEqual(page["status"] as? String, "ok")
            XCTAssertEqual((page["events"] as? [Any])?.count, 1)
            let plan = try call(&engine, .medPlanGetReq)
            XCTAssertEqual(plan["status"] as? String, "ok")
            XCTAssertEqual(plan["planVersion"] as? Int, 1)
            // 写命令仍被拒绝且状态不变
            try expectError(&engine, .medEventsAckReq, json: "{\"throughSeq\":1}",
                            code: busy ? 4009 : 4500, message: busy ? "busy" : "storage_error")
        }
        XCTAssertEqual(engine.medication.ackedSeq, 0)
        XCTAssertEqual(engine.medication.events.count, 1)
    }
}
