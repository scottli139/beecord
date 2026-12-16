import Foundation

/// 用药计划共享摘要（BUZZLINK.md §8.8.2，v0.6）。
/// `planDigest` = 32 位 FNV-1a（offset basis 0x811c9dc5，prime 0x01000193）覆盖规范二进制串，
/// 输出 8 位小写 hex；不计入 `planVersion`。与固件 `med_model.c` 共用
/// `med-model-vectors.json` 向量锁定逐字节一致。
public enum MedicationPlanDigest {

    /// FNV-1a 32 位（逐字节异或后乘 0x01000193，模 2^32）。
    public static func fnv1a32(_ data: Data) -> UInt32 {
        var hash: UInt32 = 0x811C_9DC5
        for byte in data {
            hash ^= UInt32(byte)
            hash = hash &* 0x0100_0193
        }
        return hash
    }

    /// 8 位小写 hex
    public static func hex(_ digest: UInt32) -> String {
        String(format: "%08x", digest)
    }

    /// 规范二进制序列化（§8.8.2）：时段数 u8，随后每时段
    /// slotId(16) + labelLen u8 + label + 本地时间分钟 u16 LE + daysMask u8 + enabled u8
    /// + 条目数 u8，随后每条目 itemId(16) + nameLen u8 + name + doseLen u8 + dose。
    /// 计划非法（ID/字符串/上限）返回 nil。
    public static func canonicalBytes(for plan: BuzzLinkMedicationPlan) -> Data? {
        do {
            try plan.validate()
        } catch {
            return nil
        }
        var out = Data()
        out.append(UInt8(plan.slots.count))
        for slot in plan.slots {
            appendID(slot.slotId, to: &out)
            appendLengthPrefixed(Array(slot.label.utf8), to: &out)
            let minutes = localMinutes(slot.localTime) ?? 0
            out.append(UInt8(minutes & 0xFF))
            out.append(UInt8((minutes >> 8) & 0xFF))
            out.append(UInt8(slot.daysMask))
            out.append(slot.enabled ? 1 : 0)
            out.append(UInt8(slot.items.count))
            for item in slot.items {
                appendID(item.itemId, to: &out)
                appendLengthPrefixed(Array(item.name.utf8), to: &out)
                appendLengthPrefixed(Array(item.dose.utf8), to: &out)
            }
        }
        return out
    }

    /// 计划摘要值（§8.8.2）；计划非法返回 nil。
    public static func digest(of plan: BuzzLinkMedicationPlan) -> UInt32? {
        guard let bytes = canonicalBytes(for: plan) else { return nil }
        return fnv1a32(bytes)
    }

    /// 8 位小写 hex 摘要；计划非法返回 nil。
    public static func planDigestHex(of plan: BuzzLinkMedicationPlan) -> String? {
        guard let digest = digest(of: plan) else { return nil }
        return hex(digest)
    }

    static func localMinutes(_ value: String) -> Int? {
        let bytes = Array(value.utf8)
        guard bytes.count == 5, bytes[2] == 0x3A else { return nil }
        let hour = Int(bytes[0] - 0x30) * 10 + Int(bytes[1] - 0x30)
        let minute = Int(bytes[3] - 0x30) * 10 + Int(bytes[4] - 0x30)
        guard hour >= 0, hour <= 23, minute >= 0, minute <= 59 else { return nil }
        return hour * 60 + minute
    }

    static func appendID(_ hex: String, to out: inout Data) {
        let bytes = Array(hex.utf8)
        guard bytes.count == 32 else { return }
        var index = 0
        while index < 32 {
            let hi = hexNibble(bytes[index])
            let lo = hexNibble(bytes[index + 1])
            out.append((hi << 4) | lo)
            index += 2
        }
    }

    static func hexNibble(_ byte: UInt8) -> UInt8 {
        if byte >= 0x30 && byte <= 0x39 { return byte - 0x30 }
        if byte >= 0x61 && byte <= 0x66 { return byte - 0x61 + 10 }
        return 0
    }

    static func appendLengthPrefixed(_ bytes: [UInt8], to out: inout Data) {
        out.append(UInt8(bytes.count))
        out.append(contentsOf: bytes)
    }
}
