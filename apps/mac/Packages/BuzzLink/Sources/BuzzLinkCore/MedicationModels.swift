import Foundation

/// 用药提醒共享模型（BUZZLINK.md §8.8.2，v0.6）。
/// BuzzLinkCore 只提供纯数据、规范 JSON/二进制编码与合并全序；存储与同步在 BuzzLinkSync。

/// INFO.med 能力宣告（BUZZLINK.md §8.1/§8.8.1，v0.6）：字段缺失或 `supported=false`
/// 时客户端不得发送任何 `MED_*`。
public struct BuzzLinkMedCapability: Codable, Sendable, Equatable {
    public var supported: Bool

    public init(supported: Bool) {
        self.supported = supported
    }
}

public enum BuzzLinkMedStatus: String, Codable, Sendable, Equatable {
    case taken
    case skipped
    case missed
}

public enum BuzzLinkMedOrigin: String, Codable, Sendable, Equatable {
    case device
    case studio
}

public struct BuzzLinkMedicationItem: Codable, Equatable, Sendable {
    public var itemId: String
    public var name: String
    public var dose: String

    public init(itemId: String, name: String, dose: String = "") {
        self.itemId = itemId
        self.name = name
        self.dose = dose
    }

    private enum CodingKeys: String, CodingKey {
        case itemId, name, dose
    }

    public init(from decoder: Decoder) throws {
        let container = try decoder.container(keyedBy: CodingKeys.self)
        itemId = try container.decode(String.self, forKey: .itemId)
        name = try container.decode(String.self, forKey: .name)
        dose = try container.decodeIfPresent(String.self, forKey: .dose) ?? ""
    }
}

public struct BuzzLinkMedicationSlot: Codable, Equatable, Sendable {
    public var slotId: String
    public var label: String
    public var localTime: String
    public var daysMask: Int
    public var enabled: Bool
    public var items: [BuzzLinkMedicationItem]

    public init(
        slotId: String,
        label: String,
        localTime: String,
        daysMask: Int,
        enabled: Bool,
        items: [BuzzLinkMedicationItem]
    ) {
        self.slotId = slotId
        self.label = label
        self.localTime = localTime
        self.daysMask = daysMask
        self.enabled = enabled
        self.items = items
    }
}

public struct BuzzLinkMedicationPlan: Codable, Equatable, Sendable {
    public var planVersion: UInt32
    public var slots: [BuzzLinkMedicationSlot]

    public init(planVersion: UInt32, slots: [BuzzLinkMedicationSlot]) {
        self.planVersion = planVersion
        self.slots = slots
    }
}

public struct BuzzLinkMedicationEvent: Codable, Equatable, Sendable {
    public var eventId: String
    public var slotId: String
    public var itemId: String
    public var localDate: String
    public var status: BuzzLinkMedStatus
    public var auto: Bool
    public var revision: UInt32
    public var updatedAtEpochMs: Int64
    public var updatedUtcOffsetMin: Int
    public var origin: BuzzLinkMedOrigin
    /// 仅设备响应携带；客户端输入为 nil
    public var seq: UInt32?

    public init(
        eventId: String,
        slotId: String,
        itemId: String,
        localDate: String,
        status: BuzzLinkMedStatus,
        auto: Bool = false,
        revision: UInt32,
        updatedAtEpochMs: Int64,
        updatedUtcOffsetMin: Int,
        origin: BuzzLinkMedOrigin,
        seq: UInt32? = nil
    ) {
        self.eventId = eventId
        self.slotId = slotId
        self.itemId = itemId
        self.localDate = localDate
        self.status = status
        self.auto = auto
        self.revision = revision
        self.updatedAtEpochMs = updatedAtEpochMs
        self.updatedUtcOffsetMin = updatedUtcOffsetMin
        self.origin = origin
        self.seq = seq
    }
}

// MARK: - 校验与规范编码

public enum BuzzLinkMedicationValidationError: Error, Equatable, Sendable {
    case emptyPlan
    case tooManySlots(Int)
    case invalidIdentifier(String)
    case duplicateIdentifier(String)
    case invalidText(field: String, reason: String)
    case invalidLocalTime(String)
    case invalidDaysMask(Int)
    case invalidItems(Int)
    case planTooLarge(bytes: Int, max: Int)

    public var message: String {
        switch self {
        case .emptyPlan: return "计划至少需要 1 个时段"
        case .tooManySlots: return "时段数超过上限 6"
        case .invalidIdentifier: return "ID 必须是 32 位小写十六进制"
        case .duplicateIdentifier: return "计划内 ID 重复"
        case .invalidText(let field, let reason): return "\(field) \(reason)"
        case .invalidLocalTime: return "时间格式必须为 HH:MM（00:00–23:59）"
        case .invalidDaysMask: return "重复星期掩码非法（必须 1–127）"
        case .invalidItems: return "每时段药品条目数必须为 1–4"
        case .planTooLarge: return "计划内容过长，请缩短"
        }
    }
}

extension BuzzLinkMedicationValidationError: LocalizedError {
    public var errorDescription: String? { message }
}

extension BuzzLinkMedicationPlan {

    /// 校验计划（§8.8.2 上限、ID、字符串字节与控制字符），非法抛
    /// ``BuzzLinkMedicationValidationError``。
    public func validate() throws {
        guard planVersion >= 1 else {
            throw BuzzLinkMedicationValidationError.invalidText(field: "planVersion", reason: "必须 ≥ 1")
        }
        guard !slots.isEmpty else { throw BuzzLinkMedicationValidationError.emptyPlan }
        guard slots.count <= 6 else { throw BuzzLinkMedicationValidationError.tooManySlots(slots.count) }
        var seen = Set<String>()
        for slot in slots {
            guard Self.isLowerHex32(slot.slotId) else {
                throw BuzzLinkMedicationValidationError.invalidIdentifier(slot.slotId)
            }
            guard seen.insert(slot.slotId).inserted else {
                throw BuzzLinkMedicationValidationError.duplicateIdentifier(slot.slotId)
            }
            try Self.validateText(slot.label, field: "时段名", minBytes: 1, maxBytes: 24)
            guard Self.isValidLocalTime(slot.localTime) else {
                throw BuzzLinkMedicationValidationError.invalidLocalTime(slot.localTime)
            }
            guard slot.daysMask >= 1, slot.daysMask <= 0x7F else {
                throw BuzzLinkMedicationValidationError.invalidDaysMask(slot.daysMask)
            }
            guard (1...4).contains(slot.items.count) else {
                throw BuzzLinkMedicationValidationError.invalidItems(slot.items.count)
            }
            for item in slot.items {
                guard Self.isLowerHex32(item.itemId) else {
                    throw BuzzLinkMedicationValidationError.invalidIdentifier(item.itemId)
                }
                guard seen.insert(item.itemId).inserted else {
                    throw BuzzLinkMedicationValidationError.duplicateIdentifier(item.itemId)
                }
                try Self.validateText(item.name, field: "药品名", minBytes: 1, maxBytes: 32)
                try Self.validateText(item.dose, field: "剂量", minBytes: 0, maxBytes: 16)
            }
        }
    }

    /// 规范 JSON（§8.8.2：固定字段顺序、无多余空白、非 ASCII 原样 UTF-8）。
    /// 计划非法或超过 3600 字节时抛错。
    public func canonicalJSONData() throws -> Data {
        try validate()
        var out = Data()
        out.append(contentsOf: "{\"planVersion\":".utf8)
        out.append(contentsOf: String(planVersion).utf8)
        out.append(contentsOf: ",\"slots\":[".utf8)
        for (slotIndex, slot) in slots.enumerated() {
            if slotIndex > 0 { out.append(0x2C) }
            out.append(contentsOf: "{\"slotId\":".utf8)
            Self.appendJSONString(slot.slotId, to: &out)
            out.append(contentsOf: ",\"label\":".utf8)
            Self.appendJSONString(slot.label, to: &out)
            out.append(contentsOf: ",\"localTime\":".utf8)
            Self.appendJSONString(slot.localTime, to: &out)
            out.append(contentsOf: ",\"daysMask\":".utf8)
            out.append(contentsOf: String(slot.daysMask).utf8)
            out.append(contentsOf: ",\"enabled\":".utf8)
            out.append(contentsOf: (slot.enabled ? "true" : "false").utf8)
            out.append(contentsOf: ",\"items\":[".utf8)
            for (itemIndex, item) in slot.items.enumerated() {
                if itemIndex > 0 { out.append(0x2C) }
                out.append(contentsOf: "{\"itemId\":".utf8)
                Self.appendJSONString(item.itemId, to: &out)
                out.append(contentsOf: ",\"name\":".utf8)
                Self.appendJSONString(item.name, to: &out)
                out.append(contentsOf: ",\"dose\":".utf8)
                Self.appendJSONString(item.dose, to: &out)
                out.append(0x7D)
            }
            out.append(contentsOf: "]}".utf8)
        }
        out.append(contentsOf: "]}".utf8)
        guard out.count <= BuzzLinkConstants.medicationPlanMaxJSONBytes else {
            throw BuzzLinkMedicationValidationError.planTooLarge(
                bytes: out.count, max: BuzzLinkConstants.medicationPlanMaxJSONBytes
            )
        }
        return out
    }

    /// 32 位小写 hex（[0-9a-f]）
    public static func isLowerHex32(_ value: String) -> Bool {
        guard value.utf8.count == 32 else { return false }
        return value.utf8.allSatisfy { byte in
            (byte >= 0x30 && byte <= 0x39) || (byte >= 0x61 && byte <= 0x66)
        }
    }

    static func isValidLocalTime(_ value: String) -> Bool {
        let bytes = Array(value.utf8)
        guard bytes.count == 5, bytes[2] == 0x3A else { return false }
        guard bytes[0] >= 0x30, bytes[0] <= 0x39, bytes[1] >= 0x30, bytes[1] <= 0x39,
              bytes[3] >= 0x30, bytes[3] <= 0x39, bytes[4] >= 0x30, bytes[4] <= 0x39 else {
            return false
        }
        let hour = Int(bytes[0] - 0x30) * 10 + Int(bytes[1] - 0x30)
        let minute = Int(bytes[3] - 0x30) * 10 + Int(bytes[4] - 0x30)
        return hour <= 23 && minute <= 59
    }

    /// 文本校验：无 NUL/控制字符、字节上限、去首尾 ASCII 空白后非空（minBytes > 0 时）。
    static func validateText(_ text: String, field: String, minBytes: Int, maxBytes: Int) throws {
        let bytes = Array(text.utf8)
        if let bad = bytes.first(where: { $0 < 0x20 || $0 == 0x7F }) {
            let reason = bad == 0 ? "不能包含 NUL" : "不能包含控制字符"
            throw BuzzLinkMedicationValidationError.invalidText(field: field, reason: reason)
        }
        guard bytes.count <= maxBytes else {
            throw BuzzLinkMedicationValidationError.invalidText(
                field: field, reason: "超过 \(maxBytes) 字节"
            )
        }
        if minBytes > 0 {
            let trimmed = text.trimmingCharacters(in: CharacterSet(charactersIn: " \t\r\n"))
            guard !trimmed.isEmpty, bytes.count >= minBytes else {
                throw BuzzLinkMedicationValidationError.invalidText(field: field, reason: "不能为空")
            }
        }
    }

    static func appendJSONString(_ value: String, to out: inout Data) {
        out.append(0x22)
        for byte in value.utf8 {
            switch byte {
            case 0x22: out.append(contentsOf: [0x5C, 0x22])
            case 0x5C: out.append(contentsOf: [0x5C, 0x5C])
            case 0x08: out.append(contentsOf: [0x5C, 0x62])
            case 0x0C: out.append(contentsOf: [0x5C, 0x66])
            case 0x0A: out.append(contentsOf: [0x5C, 0x6E])
            case 0x0D: out.append(contentsOf: [0x5C, 0x72])
            case 0x09: out.append(contentsOf: [0x5C, 0x74])
            case 0x00..<0x20:
                let escaped = String(format: "\\u%04x", Int(byte))
                out.append(contentsOf: escaped.utf8)
            default:
                out.append(byte)
            }
        }
        out.append(0x22)
    }
}

extension BuzzLinkMedicationEvent {

    /// 同一逻辑键 `(slotId, itemId, localDate)`（§8.8.2）
    public func hasSameKey(as other: BuzzLinkMedicationEvent) -> Bool {
        slotId == other.slotId && itemId == other.itemId && localDate == other.localDate
    }

    /// 合并全序（§8.8.2）比较：>0 self 胜，<0 other 胜，0 完全相等。
    public func mergeCompare(to other: BuzzLinkMedicationEvent) -> Int {
        if updatedAtEpochMs != other.updatedAtEpochMs {
            return updatedAtEpochMs > other.updatedAtEpochMs ? 1 : -1
        }
        if revision != other.revision {
            return revision > other.revision ? 1 : -1
        }
        let selfRank = origin == .studio ? 1 : 0
        let otherRank = other.origin == .studio ? 1 : 0
        if selfRank != otherRank {
            return selfRank > otherRank ? 1 : -1
        }
        if eventId != other.eventId {
            return eventId > other.eventId ? 1 : -1
        }
        return 0
    }

    public func isNewer(than other: BuzzLinkMedicationEvent) -> Bool {
        mergeCompare(to: other) > 0
    }

    /// 事件对象 JSON（字段顺序固定；PUT 请求 includeSeq=false，设备响应 includeSeq=true）
    public func jsonData(includeSeq: Bool = false) -> Data {
        var out = Data()
        out.append(contentsOf: "{\"eventId\":".utf8)
        BuzzLinkMedicationPlan.appendJSONString(eventId, to: &out)
        out.append(contentsOf: ",\"slotId\":".utf8)
        BuzzLinkMedicationPlan.appendJSONString(slotId, to: &out)
        out.append(contentsOf: ",\"itemId\":".utf8)
        BuzzLinkMedicationPlan.appendJSONString(itemId, to: &out)
        out.append(contentsOf: ",\"localDate\":".utf8)
        BuzzLinkMedicationPlan.appendJSONString(localDate, to: &out)
        out.append(contentsOf: ",\"status\":".utf8)
        BuzzLinkMedicationPlan.appendJSONString(status.rawValue, to: &out)
        out.append(contentsOf: ",\"auto\":".utf8)
        out.append(contentsOf: (auto ? "true" : "false").utf8)
        out.append(contentsOf: ",\"revision\":".utf8)
        out.append(contentsOf: String(revision).utf8)
        out.append(contentsOf: ",\"updatedAtEpochMs\":".utf8)
        out.append(contentsOf: String(updatedAtEpochMs).utf8)
        out.append(contentsOf: ",\"updatedUtcOffsetMin\":".utf8)
        out.append(contentsOf: String(updatedUtcOffsetMin).utf8)
        out.append(contentsOf: ",\"origin\":".utf8)
        BuzzLinkMedicationPlan.appendJSONString(origin.rawValue, to: &out)
        if includeSeq, let seq {
            out.append(contentsOf: ",\"seq\":".utf8)
            out.append(contentsOf: String(seq).utf8)
        }
        out.append(0x7D)
        return out
    }
}
