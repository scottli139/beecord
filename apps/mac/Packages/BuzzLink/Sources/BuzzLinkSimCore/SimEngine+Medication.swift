import BuzzLinkCore
import Foundation

/// Sim 用药提醒存储状态（BUZZLINK.md §8.8，v0.6）。
/// 与设备固件 `med_store` 语义对齐：storeEpoch / seq / ACK 水位 / 按日分片保留。
public struct SimMedicationStore: Equatable, Sendable {
    public var storeEpoch: UInt32
    public var plan: BuzzLinkMedicationPlan?
    public var planDigest: String
    /// 下一个要分配的 seq（≥1）；maxSeq = nextSeq - 1
    public var nextSeq: UInt32
    public var ackedSeq: UInt32
    public var dropped: UInt32
    /// 当前记录（均带 seq）
    public var events: [BuzzLinkMedicationEvent]

    public init(
        storeEpoch: UInt32 = 1,
        plan: BuzzLinkMedicationPlan? = nil,
        planDigest: String = "00000000",
        nextSeq: UInt32 = 1,
        ackedSeq: UInt32 = 0,
        dropped: UInt32 = 0,
        events: [BuzzLinkMedicationEvent] = []
    ) {
        self.storeEpoch = storeEpoch
        self.plan = plan
        self.planDigest = planDigest
        self.nextSeq = nextSeq
        self.ackedSeq = ackedSeq
        self.dropped = dropped
        self.events = events
    }

    public var maxSeq: UInt32 { nextSeq > 0 ? nextSeq - 1 : 0 }
    public var oldestSeq: UInt32 { events.compactMap(\.seq).min() ?? 0 }
}

extension SimEngine {

    private static let medMaxDays = 4 // 今日 + 3 个历史日分片
    private static let medMaxEventsPerDay = 24
    private static let medResponseCap = 4096

    // MARK: - 入口

    /// 处理 MED_* 请求（0x60/0x62/0x64/0x66/0x68/0x6A）。
    /// 未宣告能力（`profile.medicationSupported == false`）或 `faults.ignoreMedication` 时
    /// 静默忽略（旧固件的实际行为：解析层丢弃未知 type）。
    mutating func handleMedication(_ frame: BuzzLinkFrame) -> [SimOutboundFrame] {
        guard profile.medicationSupported, !faults.ignoreMedication else { return [] }
        guard frame.channel == BuzzLinkChannel.control.rawValue else { return [] }
        guard let type = BuzzLinkFrameType(rawValue: frame.type) else { return [] }
        switch type {
        case .medStateReq:
            return medicationStateResponse(frame)
        case .medPlanSetReq:
            return medicationPlanSet(frame)
        case .medPlanGetReq:
            return medicationPlanGet(frame)
        case .medEventsReq:
            return medicationEvents(frame)
        case .medEventsAckReq:
            return medicationEventsAck(frame)
        case .medEventPutReq:
            return medicationEventPut(frame)
        default:
            return []
        }
    }

    /// 模拟设备事件存储被重置（损坏/清除）：`storeEpoch + 1`，计数归零、事件清空；
    /// 计划保留（与设备"清除事件"语义一致）。
    public mutating func simResetMedicationStore() {
        medication.storeEpoch &+= 1
        medication.nextSeq = 1
        medication.ackedSeq = 0
        medication.dropped = 0
        medication.events = []
    }

    // MARK: - 状态与计划

    private var medicationTimeOK: Bool {
        faults.medicationTimeValid && !faults.medicationTimeSuspect
            && !faults.medicationCurrentDate.isEmpty
    }

    private func medicationTodayCount() -> UInt32 {
        guard medicationTimeOK else { return 0 }
        return UInt32(medication.events.filter { $0.localDate == faults.medicationCurrentDate }.count)
    }

    private mutating func medicationStateResponse(_ frame: BuzzLinkFrame) -> [SimOutboundFrame] {
        let timeOK = medicationTimeOK
        let state = SimMedStateJSON(
            status: "ok",
            storeEpoch: medication.storeEpoch,
            planVersion: medication.plan?.planVersion ?? 0,
            planDigest: medication.plan != nil ? medication.planDigest : "00000000",
            timeValid: faults.medicationTimeValid,
            timeSuspect: faults.medicationTimeSuspect,
            localDate: timeOK ? faults.medicationCurrentDate : "",
            localTime: timeOK ? faults.medicationCurrentTime : "",
            slotCount: UInt32(medication.plan?.slots.count ?? 0),
            bufferedCount: UInt32(medication.events.count),
            todayCount: medicationTodayCount(),
            unsavedCount: UInt32(max(0, faults.medicationUnsavedCount)),
            maxSeq: medication.maxSeq,
            ackedSeq: medication.ackedSeq,
            oldestSeq: medication.oldestSeq,
            dropped: medication.dropped
        )
        return emitMedJSON(state, type: .medStateResp, session: frame.session)
    }

    private mutating func medicationPlanSet(_ frame: BuzzLinkFrame) -> [SimOutboundFrame] {
        if faults.medicationBusy {
            return medError(.medPlanSetResp, frame.session, 4009, "busy")
        }
        if faults.medicationStorageError {
            return medError(.medPlanSetResp, frame.session, 4500, "storage_error")
        }
        guard frame.payload.count <= BuzzLinkConstants.medicationPlanMaxJSONBytes else {
            return medError(.medPlanSetResp, frame.session, 4000, "plan_too_large")
        }
        let plan: BuzzLinkMedicationPlan
        do {
            plan = try JSONDecoder().decode(BuzzLinkMedicationPlan.self, from: frame.payload)
            try plan.validate()
        } catch {
            return medError(.medPlanSetResp, frame.session, 4000, "invalid_plan")
        }
        guard let digest = MedicationPlanDigest.planDigestHex(of: plan) else {
            return medError(.medPlanSetResp, frame.session, 4000, "invalid_plan")
        }
        if let current = medication.plan {
            if plan.planVersion == current.planVersion {
                if digest == medication.planDigest {
                    return emitMedJSON(
                        SimMedPlanSetJSON(status: "ok", planVersion: plan.planVersion, planDigest: digest),
                        type: .medPlanSetResp, session: frame.session
                    )
                }
                return medError(.medPlanSetResp, frame.session, 4601, "plan_version_conflict")
            }
            if plan.planVersion < current.planVersion {
                return medError(.medPlanSetResp, frame.session, 4601, "plan_version_conflict")
            }
        }
        medication.plan = plan
        medication.planDigest = digest
        return emitMedJSON(
            SimMedPlanSetJSON(status: "ok", planVersion: plan.planVersion, planDigest: digest),
            type: .medPlanSetResp, session: frame.session
        )
    }

    private mutating func medicationPlanGet(_ frame: BuzzLinkFrame) -> [SimOutboundFrame] {
        let plan = medication.plan
        let response = SimMedPlanGetJSON(
            status: "ok",
            planVersion: plan?.planVersion ?? 0,
            planDigest: plan != nil ? medication.planDigest : "00000000",
            slots: plan?.slots ?? []
        )
        return emitMedJSON(response, type: .medPlanGetResp, session: frame.session)
    }

    // MARK: - 事件拉取 / ACK

    private mutating func medicationEvents(_ frame: BuzzLinkFrame) -> [SimOutboundFrame] {
        let request: MedEventsReqWire
        do {
            request = try JSONDecoder().decode(MedEventsReqWire.self, from: frame.payload)
        } catch {
            return medError(.medEventsResp, frame.session, 4000, "bad_request")
        }
        let limit = request.limit ?? BuzzLinkConstants.medicationEventsPageLimit
        guard limit >= 1, limit <= BuzzLinkConstants.medicationEventsPageLimit else {
            return medError(.medEventsResp, frame.session, 4000, "bad_request")
        }
        let since = request.sinceSeq ?? 0
        let candidates = medication.events
            .filter { ($0.seq ?? 0) > since }
            .sorted { ($0.seq ?? 0) < ($1.seq ?? 0) }
        var chosen = Array(candidates.prefix(limit))
        var response = medEventsResponse(chosen, since: since)
        // 响应缓冲 4096 上限的动态截断（宁少不多；nextSinceSeq 反映实际最后一条）
        while !chosen.isEmpty {
            if let data = try? JSONEncoder().encode(response), data.count > Self.medResponseCap {
                chosen.removeLast()
                response = medEventsResponse(chosen, since: since)
                continue
            }
            break
        }
        return emitMedJSON(response, type: .medEventsResp, session: frame.session)
    }

    private func medEventsResponse(_ events: [BuzzLinkMedicationEvent], since: UInt32) -> SimMedEventsJSON {
        SimMedEventsJSON(
            status: "ok",
            storeEpoch: medication.storeEpoch,
            maxSeq: medication.maxSeq,
            oldestSeq: medication.oldestSeq,
            nextSinceSeq: events.last?.seq ?? since,
            dropped: medication.dropped,
            events: events
        )
    }

    private mutating func medicationEventsAck(_ frame: BuzzLinkFrame) -> [SimOutboundFrame] {
        if faults.medicationBusy {
            return medError(.medEventsAckResp, frame.session, 4009, "busy")
        }
        if faults.medicationStorageError {
            return medError(.medEventsAckResp, frame.session, 4500, "storage_error")
        }
        if faults.medicationDropAckOnce {
            return [] // 模拟响应丢失：设备侧是否已执行由测试场景决定，此处不回帧
        }
        guard let request = try? JSONDecoder().decode(MedAckReqWire.self, from: frame.payload),
              let through = request.throughSeq else {
            return medError(.medEventsAckResp, frame.session, 4000, "bad_request")
        }
        let clamped = min(through, medication.maxSeq)
        if clamped > medication.ackedSeq {
            medication.ackedSeq = clamped
        }
        return emitMedJSON(
            SimMedAckJSON(status: "ok", ackedSeq: medication.ackedSeq),
            type: .medEventsAckResp, session: frame.session
        )
    }

    // MARK: - 事件 PUT（合并全序 + 按日保留）

    private mutating func medicationEventPut(_ frame: BuzzLinkFrame) -> [SimOutboundFrame] {
        if faults.medicationBusy {
            return medError(.medEventPutResp, frame.session, 4009, "busy")
        }
        if faults.medicationStorageError {
            return medError(.medEventPutResp, frame.session, 4500, "storage_error")
        }
        guard let request = try? JSONDecoder().decode(MedPutReqWire.self, from: frame.payload),
              let rawEvents = request.events, !rawEvents.isEmpty,
              rawEvents.count <= BuzzLinkConstants.medicationEventPutMaxCount else {
            return medError(.medEventPutResp, frame.session, 4000, "bad_request")
        }

        var parsed: [BuzzLinkMedicationEvent] = []
        parsed.reserveCapacity(rawEvents.count)
        for raw in rawEvents {
            // 必填字段缺失 → 4000 bad_request（字段值/枚举非法 → 4603）
            guard let eventId = raw.eventId, let slotId = raw.slotId, let itemId = raw.itemId,
                  let localDate = raw.localDate, let statusRaw = raw.status, raw.auto != nil,
                  let revision = raw.revision, let updatedAt = raw.updatedAtEpochMs,
                  let offset = raw.updatedUtcOffsetMin, let origin = raw.origin else {
                return medError(.medEventPutResp, frame.session, 4000, "bad_request")
            }
            guard BuzzLinkMedicationPlan.isLowerHex32(eventId),
                  BuzzLinkMedicationPlan.isLowerHex32(slotId),
                  BuzzLinkMedicationPlan.isLowerHex32(itemId),
                  Self.isValidMedDate(localDate),
                  let status = BuzzLinkMedStatus(rawValue: statusRaw),
                  revision >= 1, revision <= Int64(UInt32.max),
                  updatedAt >= 1_704_067_200_000, updatedAt <= 4_102_444_799_999,
                  offset >= -720, offset <= 840 else {
                return medError(.medEventPutResp, frame.session, 4603, "invalid_event")
            }
            guard origin == "studio" else {
                return medError(.medEventPutResp, frame.session, 4603, "origin_invalid")
            }
            // origin=studio 强制 auto=false
            parsed.append(BuzzLinkMedicationEvent(
                eventId: eventId, slotId: slotId, itemId: itemId, localDate: localDate,
                status: status, auto: false, revision: UInt32(revision),
                updatedAtEpochMs: updatedAt, updatedUtcOffsetMin: Int(offset), origin: .studio
            ))
        }

        // 请求内逻辑键不得重复
        for i in 0..<parsed.count {
            for j in (i + 1)..<parsed.count where parsed[i].hasSameKey(as: parsed[j]) {
                return medError(.medEventPutResp, frame.session, 4603, "duplicate_key")
            }
        }
        guard medicationTimeOK else {
            return medError(.medEventPutResp, frame.session, 4603, "time_untrusted")
        }
        let currentDate = faults.medicationCurrentDate
        for event in parsed where event.localDate > currentDate {
            return medError(.medEventPutResp, frame.session, 4603, "future_date")
        }

        var events = medication.events
        var nextSeq = medication.nextSeq
        var winners: [BuzzLinkMedicationEvent] = []
        var pendingDates = Set<String>()
        for event in parsed {
            pendingDates.insert(event.localDate)
            if let index = events.firstIndex(where: { $0.hasSameKey(as: event) }) {
                let existing = events[index]
                if event.isNewer(than: existing) {
                    var winner = event
                    winner.seq = nextSeq
                    nextSeq &+= 1
                    events[index] = winner
                    winners.append(winner)
                } else {
                    winners.append(existing) // 本地胜出/完全相等：不消耗 seq
                }
            } else {
                let dayCount = events.filter { $0.localDate == event.localDate }.count
                guard dayCount < Self.medMaxEventsPerDay else {
                    return medError(.medEventPutResp, frame.session, 4500, "day_full")
                }
                var winner = event
                winner.seq = nextSeq
                nextSeq &+= 1
                events.append(winner)
                winners.append(winner)
            }
        }

        // 按日分片保留：今日分片与本批受影响日期不淘汰；先已全确认里最早，再最早
        var droppedAdd: UInt32 = 0
        var dates = Set(events.map(\.localDate))
        while dates.count > Self.medMaxDays {
            let candidates = dates.filter { $0 != currentDate && !pendingDates.contains($0) }
            guard !candidates.isEmpty else {
                return medError(.medEventPutResp, frame.session, 4500, "day_full")
            }
            let allAcked = candidates.filter { date in
                events.filter { $0.localDate == date }.allSatisfy { ($0.seq ?? 0) <= medication.ackedSeq }
            }
            let victim = allAcked.min() ?? candidates.min()!
            if !allAcked.contains(victim) {
                droppedAdd &+= UInt32(events.filter { $0.localDate == victim }.count)
            }
            events.removeAll { $0.localDate == victim }
            dates.remove(victim)
        }

        events.sort { ($0.seq ?? 0) < ($1.seq ?? 0) }
        medication.events = events
        medication.nextSeq = nextSeq
        medication.dropped &+= droppedAdd
        let response = SimMedPutJSON(
            status: "ok", events: winners,
            maxSeq: medication.maxSeq, storeEpoch: medication.storeEpoch
        )
        return emitMedJSON(response, type: .medEventPutResp, session: frame.session)
    }

    // MARK: - 私有辅助

    private mutating func medError(
        _ type: BuzzLinkFrameType, _ session: UInt8, _ code: Int, _ message: String
    ) -> [SimOutboundFrame] {
        emitJSON(SimMedErrorJSON.self, value: SimMedErrorJSON(status: "error", code: code, message: message),
                 type: type, session: session)
    }

    private mutating func emitMedJSON<T: Encodable>(
        _ value: T, type: BuzzLinkFrameType, session: UInt8
    ) -> [SimOutboundFrame] {
        guard let data = try? JSONEncoder().encode(value) else {
            return emit([errorFrame(session: session, code: 4999, message: "encode failure")])
        }
        guard let frames = try? BuzzLinkFragmenter.fragment(
            type: type.rawValue, session: session,
            channel: BuzzLinkChannel.control.rawValue, message: data
        ) else {
            return emit([errorFrame(session: session, code: 4999, message: "encode failure")])
        }
        return emit(frames.map { SimOutboundFrame(frame: $0) })
    }

    private static func isValidMedDate(_ value: String) -> Bool {
        let bytes = Array(value.utf8)
        guard bytes.count == 10, bytes[4] == 0x2D, bytes[7] == 0x2D else { return false }
        func number(_ range: Range<Int>) -> Int? {
            var result = 0
            for index in range {
                let byte = bytes[index]
                guard byte >= 0x30, byte <= 0x39 else { return nil }
                result = result * 10 + Int(byte - 0x30)
            }
            return result
        }
        guard let year = number(0..<4), let month = number(5..<7), let day = number(8..<10) else {
            return false
        }
        guard year >= 2024, year <= 2099, month >= 1, month <= 12, day >= 1 else { return false }
        let daysInMonth: Int
        switch month {
        case 1, 3, 5, 7, 8, 10, 12: daysInMonth = 31
        case 4, 6, 9, 11: daysInMonth = 30
        default:
            let leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0
            daysInMonth = leap ? 29 : 28
        }
        return day <= daysInMonth
    }
}

// MARK: - 线上 JSON 模型（§8.8）

private struct SimMedErrorJSON: Encodable {
    let status: String
    let code: Int
    let message: String
}

private struct SimMedStateJSON: Encodable {
    let status: String
    let storeEpoch: UInt32
    let planVersion: UInt32
    let planDigest: String
    let timeValid: Bool
    let timeSuspect: Bool
    let localDate: String
    let localTime: String
    let slotCount: UInt32
    let bufferedCount: UInt32
    let todayCount: UInt32
    let unsavedCount: UInt32
    let maxSeq: UInt32
    let ackedSeq: UInt32
    let oldestSeq: UInt32
    let dropped: UInt32
}

private struct SimMedPlanSetJSON: Encodable {
    let status: String
    let planVersion: UInt32
    let planDigest: String
}

private struct SimMedPlanGetJSON: Encodable {
    let status: String
    let planVersion: UInt32
    let planDigest: String
    let slots: [BuzzLinkMedicationSlot]
}

private struct SimMedEventsJSON: Encodable {
    let status: String
    let storeEpoch: UInt32
    let maxSeq: UInt32
    let oldestSeq: UInt32
    let nextSinceSeq: UInt32
    let dropped: UInt32
    let events: [BuzzLinkMedicationEvent]
}

private struct SimMedAckJSON: Encodable {
    let status: String
    let ackedSeq: UInt32
}

private struct SimMedPutJSON: Encodable {
    let status: String
    let events: [BuzzLinkMedicationEvent]
    let maxSeq: UInt32
    let storeEpoch: UInt32
}

private struct MedEventsReqWire: Decodable {
    let sinceSeq: UInt32?
    let limit: Int?
}

private struct MedAckReqWire: Decodable {
    let throughSeq: UInt32?
}

private struct MedPutReqWire: Decodable {
    let events: [RawMedEvent]?
}

private struct RawMedEvent: Decodable {
    let eventId: String?
    let slotId: String?
    let itemId: String?
    let localDate: String?
    let status: String?
    let auto: Bool?
    let revision: Int64?
    let updatedAtEpochMs: Int64?
    let updatedUtcOffsetMin: Int64?
    let origin: String?
}
