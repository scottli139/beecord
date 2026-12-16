import BuzzLinkCore
import Foundation

/// BuzzLink 客户端用药提醒命令（BUZZLINK.md §8.8，v0.6）。
///
/// 能力门禁：调用方必须先确认 `INFO.med.supported == true`（`BuzzLinkDeviceInfo.supportsMedication`）
/// 才能发送任何 `MED_*`；旧固件对未知 type 静默忽略，表现为 `commandTimeout`。
/// 全部命令走控制通道，与 INFO/LIST/FILE_DELETE 串行（调用方保证同一时刻一个未完成命令）。
extension BuzzLinkClient {

    // MARK: - MED_STATE（0x60/0x61）

    /// 查询设备用药同步状态（§8.8.3）。
    public func medState() async throws -> BuzzLinkMedicationState {
        let response = try await runCommand(timeout: commandTimeout) { session in
            BuzzLinkFrame(
                type: BuzzLinkFrameType.medStateReq.rawValue,
                session: session,
                channel: BuzzLinkChannel.control.rawValue
            )
        }
        try throwIfErrorResponse(response)
        guard response.type == BuzzLinkFrameType.medStateResp.rawValue else {
            throw BuzzLinkError.protocolViolation(
                "期望 MED_STATE_RESP，实际 type=0x\(String(response.type, radix: 16))"
            )
        }
        let wire = try decodeMedJSON(MedStateWire.self, from: response.payload, context: "MED_STATE_RESP")
        try wire.throwIfError(context: "MED_STATE_RESP")
        return try wire.validatedState()
    }

    // MARK: - MED_PLAN_GET（0x6A/0x6B）

    /// 读取设备当前计划（§8.8.5；仅用于冲突处理与诊断）。
    public func getMedPlan() async throws -> BuzzLinkMedicationPlanSnapshot {
        let response = try await runCommand(timeout: commandTimeout) { session in
            BuzzLinkFrame(
                type: BuzzLinkFrameType.medPlanGetReq.rawValue,
                session: session,
                channel: BuzzLinkChannel.control.rawValue
            )
        }
        try throwIfErrorResponse(response)
        guard response.type == BuzzLinkFrameType.medPlanGetResp.rawValue else {
            throw BuzzLinkError.protocolViolation(
                "期望 MED_PLAN_GET_RESP，实际 type=0x\(String(response.type, radix: 16))"
            )
        }
        let wire = try decodeMedJSON(MedPlanGetWire.self, from: response.payload, context: "MED_PLAN_GET_RESP")
        try wire.throwIfError(context: "MED_PLAN_GET_RESP")
        guard let version = wire.planVersion, let digest = wire.planDigest, let slots = wire.slots else {
            throw BuzzLinkError.protocolViolation("MED_PLAN_GET_RESP 缺少 planVersion/planDigest/slots")
        }
        return BuzzLinkMedicationPlanSnapshot(planVersion: version, planDigest: digest, slots: slots)
    }

    // MARK: - MED_PLAN_SET（0x62/0x63）

    /// 下发完整计划（规范 JSON 出向分片，超时 10 s）。计划非法或 > 3600 字节时抛
    /// ``BuzzLinkMedicationValidationError``，不发送任何帧。
    public func setMedPlan(_ plan: BuzzLinkMedicationPlan) async throws -> BuzzLinkMedicationPlanSetResult {
        let message = try plan.canonicalJSONData()
        let response = try await runFragmentedCommand(
            timeout: medicationPlanSetTimeout,
            type: BuzzLinkFrameType.medPlanSetReq.rawValue,
            channel: BuzzLinkChannel.control.rawValue,
            message: message
        )
        try throwIfErrorResponse(response)
        guard response.type == BuzzLinkFrameType.medPlanSetResp.rawValue else {
            throw BuzzLinkError.protocolViolation(
                "期望 MED_PLAN_SET_RESP，实际 type=0x\(String(response.type, radix: 16))"
            )
        }
        let wire = try decodeMedJSON(MedPlanSetWire.self, from: response.payload, context: "MED_PLAN_SET_RESP")
        try wire.throwIfError(context: "MED_PLAN_SET_RESP")
        guard let version = wire.planVersion, let digest = wire.planDigest else {
            throw BuzzLinkError.protocolViolation("MED_PLAN_SET_RESP 缺少 planVersion/planDigest")
        }
        return BuzzLinkMedicationPlanSetResult(planVersion: version, planDigest: digest)
    }

    // MARK: - MED_EVENTS / ACK（0x64–0x67）

    /// 拉取设备事件页（§8.8.6）。响应按设备缓冲动态截断，调用方不得假设返回满 limit 条。
    public func listMedEvents(
        sinceSeq: UInt32,
        limit: Int = BuzzLinkConstants.medicationEventsPageLimit
    ) async throws -> BuzzLinkMedicationEventsPage {
        guard limit >= 1, limit <= BuzzLinkConstants.medicationEventsPageLimit else {
            throw BuzzLinkError.invalidParameters
        }
        let payload = Data("{\"sinceSeq\":\(sinceSeq),\"limit\":\(limit)}".utf8)
        let response = try await runCommand(timeout: commandTimeout) { session in
            BuzzLinkFrame(
                type: BuzzLinkFrameType.medEventsReq.rawValue,
                session: session,
                channel: BuzzLinkChannel.control.rawValue,
                payload: payload
            )
        }
        try throwIfErrorResponse(response)
        guard response.type == BuzzLinkFrameType.medEventsResp.rawValue else {
            throw BuzzLinkError.protocolViolation(
                "期望 MED_EVENTS_RESP，实际 type=0x\(String(response.type, radix: 16))"
            )
        }
        let wire = try decodeMedJSON(MedEventsWire.self, from: response.payload, context: "MED_EVENTS_RESP")
        try wire.throwIfError(context: "MED_EVENTS_RESP")
        guard let storeEpoch = wire.storeEpoch, let maxSeq = wire.maxSeq,
              let oldestSeq = wire.oldestSeq, let nextSinceSeq = wire.nextSinceSeq,
              let dropped = wire.dropped, let events = wire.events else {
            throw BuzzLinkError.protocolViolation("MED_EVENTS_RESP 缺少必填字段")
        }
        guard events.allSatisfy({ $0.seq != nil }) else {
            throw BuzzLinkError.protocolViolation("MED_EVENTS_RESP 事件缺少 seq")
        }
        return BuzzLinkMedicationEventsPage(
            storeEpoch: storeEpoch,
            maxSeq: maxSeq,
            oldestSeq: oldestSeq,
            nextSinceSeq: nextSinceSeq,
            dropped: dropped,
            events: events
        )
    }

    /// 显式确认水位（§8.8.6）：只在本地持久化成功后调用；返回设备回显的 `ackedSeq`。
    public func ackMedEvents(throughSeq: UInt32) async throws -> UInt32 {
        let payload = Data("{\"throughSeq\":\(throughSeq)}".utf8)
        let response = try await runCommand(timeout: commandTimeout) { session in
            BuzzLinkFrame(
                type: BuzzLinkFrameType.medEventsAckReq.rawValue,
                session: session,
                channel: BuzzLinkChannel.control.rawValue,
                payload: payload
            )
        }
        try throwIfErrorResponse(response)
        guard response.type == BuzzLinkFrameType.medEventsAckResp.rawValue else {
            throw BuzzLinkError.protocolViolation(
                "期望 MED_EVENTS_ACK_RESP，实际 type=0x\(String(response.type, radix: 16))"
            )
        }
        let wire = try decodeMedJSON(MedAckWire.self, from: response.payload, context: "MED_EVENTS_ACK_RESP")
        try wire.throwIfError(context: "MED_EVENTS_ACK_RESP")
        guard let ackedSeq = wire.ackedSeq else {
            throw BuzzLinkError.protocolViolation("MED_EVENTS_ACK_RESP 缺少 ackedSeq")
        }
        return ackedSeq
    }

    // MARK: - MED_EVENT_PUT（0x68/0x69）

    /// 下发 Studio 回改／补登／新建事件（§8.8.7；1..8 条，出向分片）。
    /// 返回的胜者记录与请求顺序一一对应。
    public func putMedEvents(_ events: [BuzzLinkMedicationEvent]) async throws -> BuzzLinkMedicationPutResult {
        guard !events.isEmpty,
              events.count <= BuzzLinkConstants.medicationEventPutMaxCount else {
            throw BuzzLinkError.invalidParameters
        }
        var message = Data("{\"events\":[".utf8)
        for (index, event) in events.enumerated() {
            if index > 0 { message.append(0x2C) }
            message.append(event.jsonData(includeSeq: false))
        }
        message.append(contentsOf: "]}".utf8)
        let response = try await runFragmentedCommand(
            timeout: commandTimeout,
            type: BuzzLinkFrameType.medEventPutReq.rawValue,
            channel: BuzzLinkChannel.control.rawValue,
            message: message
        )
        try throwIfErrorResponse(response)
        guard response.type == BuzzLinkFrameType.medEventPutResp.rawValue else {
            throw BuzzLinkError.protocolViolation(
                "期望 MED_EVENT_PUT_RESP，实际 type=0x\(String(response.type, radix: 16))"
            )
        }
        let wire = try decodeMedJSON(MedPutWire.self, from: response.payload, context: "MED_EVENT_PUT_RESP")
        try wire.throwIfError(context: "MED_EVENT_PUT_RESP")
        guard let winners = wire.events, let maxSeq = wire.maxSeq, let storeEpoch = wire.storeEpoch else {
            throw BuzzLinkError.protocolViolation("MED_EVENT_PUT_RESP 缺少 events/maxSeq/storeEpoch")
        }
        guard winners.count == events.count else {
            throw BuzzLinkError.protocolViolation(
                "MED_EVENT_PUT_RESP 胜者记录数 \(winners.count) 与请求 \(events.count) 不一致"
            )
        }
        guard winners.allSatisfy({ $0.seq != nil }) else {
            throw BuzzLinkError.protocolViolation("MED_EVENT_PUT_RESP 胜者记录缺少 seq")
        }
        return BuzzLinkMedicationPutResult(events: winners, maxSeq: maxSeq, storeEpoch: storeEpoch)
    }

    // MARK: - 私有：解码

    private func decodeMedJSON<T: Decodable>(_ type: T.Type, from data: Data, context: String) throws -> T {
        do {
            return try JSONDecoder().decode(T.self, from: data)
        } catch {
            throw BuzzLinkError.protocolViolation("\(context) JSON 解析失败：\(error.localizedDescription)")
        }
    }
}

// MARK: - 线上 JSON 解码模型（未知字段自动忽略，§10）

private protocol MedErrorWire {
    var status: String { get }
    var code: Int? { get }
    var message: String? { get }
}

extension MedErrorWire {
    func throwIfError(context: String) throws {
        switch status {
        case "ok":
            return
        case "error":
            throw BuzzLinkError.mapErrorCode(code ?? 4_999, message: message ?? "unknown")
        default:
            throw BuzzLinkError.protocolViolation("\(context) status 非法：\(status)")
        }
    }
}

private struct MedStateWire: Decodable, MedErrorWire {
    let status: String
    let storeEpoch: UInt32?
    let planVersion: UInt32?
    let planDigest: String?
    let timeValid: Bool?
    let timeSuspect: Bool?
    let localDate: String?
    let localTime: String?
    let slotCount: UInt32?
    let bufferedCount: UInt32?
    let todayCount: UInt32?
    let unsavedCount: UInt32?
    let maxSeq: UInt32?
    let ackedSeq: UInt32?
    let oldestSeq: UInt32?
    let dropped: UInt32?
    let code: Int?
    let message: String?

    func validatedState() throws -> BuzzLinkMedicationState {
        guard let storeEpoch, let planVersion, let planDigest, let timeValid, let timeSuspect,
              let localDate, let localTime, let slotCount, let bufferedCount, let todayCount,
              let unsavedCount, let maxSeq, let ackedSeq, let oldestSeq, let dropped else {
            throw BuzzLinkError.protocolViolation("MED_STATE_RESP 缺少必填字段")
        }
        return BuzzLinkMedicationState(
            storeEpoch: storeEpoch,
            planVersion: planVersion,
            planDigest: planDigest,
            timeValid: timeValid,
            timeSuspect: timeSuspect,
            localDate: localDate,
            localTime: localTime,
            slotCount: slotCount,
            bufferedCount: bufferedCount,
            todayCount: todayCount,
            unsavedCount: unsavedCount,
            maxSeq: maxSeq,
            ackedSeq: ackedSeq,
            oldestSeq: oldestSeq,
            dropped: dropped
        )
    }
}

private struct MedPlanSetWire: Decodable, MedErrorWire {
    let status: String
    let planVersion: UInt32?
    let planDigest: String?
    let code: Int?
    let message: String?
}

private struct MedPlanGetWire: Decodable, MedErrorWire {
    let status: String
    let planVersion: UInt32?
    let planDigest: String?
    let slots: [BuzzLinkMedicationSlot]?
    let code: Int?
    let message: String?
}

private struct MedEventsWire: Decodable, MedErrorWire {
    let status: String
    let storeEpoch: UInt32?
    let maxSeq: UInt32?
    let oldestSeq: UInt32?
    let nextSinceSeq: UInt32?
    let dropped: UInt32?
    let events: [BuzzLinkMedicationEvent]?
    let code: Int?
    let message: String?
}

private struct MedAckWire: Decodable, MedErrorWire {
    let status: String
    let ackedSeq: UInt32?
    let code: Int?
    let message: String?
}

private struct MedPutWire: Decodable, MedErrorWire {
    let status: String
    let events: [BuzzLinkMedicationEvent]?
    let maxSeq: UInt32?
    let storeEpoch: UInt32?
    let code: Int?
    let message: String?
}
