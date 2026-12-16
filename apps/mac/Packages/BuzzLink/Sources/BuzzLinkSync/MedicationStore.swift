import BuzzLinkCore
import Foundation

/// 用药提醒本地存储错误。
public enum MedicationStoreError: Error, LocalizedError, Sendable, Equatable {
    case writeFailed(String)
    case invalidPlan(String)
    case deviceNotFound(String)
    case loadFailed(String)

    public var errorDescription: String? {
        switch self {
        case .writeFailed(let message): return "用药数据写入失败：\(message)"
        case .invalidPlan(let message): return "用药计划无效：\(message)"
        case .deviceNotFound(let id): return "未找到设备 \(id) 的用药数据"
        case .loadFailed(let message): return "用药数据读取失败：\(message)"
        }
    }
}

/// 本机保存的一条打卡事件（最终状态 + 本机同步标记）。
public struct StoredMedicationEvent: Codable, Sendable, Equatable {
    public var event: BuzzLinkMedicationEvent
    /// 本机修改尚未下发设备
    public var pendingPush: Bool
    /// 仅保存在本机历史（过去日期或设备已越过的日期，不下发设备）
    public var localOnly: Bool

    public init(event: BuzzLinkMedicationEvent, pendingPush: Bool = false, localOnly: Bool = false) {
        self.event = event
        self.pendingPush = pendingPush
        self.localOnly = localOnly
    }

    static func key(slotId: String, itemId: String, localDate: String) -> String {
        "\(slotId)|\(itemId)|\(localDate)"
    }

    var key: String {
        Self.key(slotId: event.slotId, itemId: event.itemId, localDate: event.localDate)
    }
}

/// 计划版本历史快照（§5.2：仅 planDigest 变化时新增，上限 500）。
public struct MedicationPlanHistoryEntry: Codable, Sendable, Equatable {
    public var plan: BuzzLinkMedicationPlan
    public var savedAtEpochMs: Int64
    public var savedUtcOffsetMin: Int
    public var planDigest: String

    public init(plan: BuzzLinkMedicationPlan, savedAtEpochMs: Int64, savedUtcOffsetMin: Int, planDigest: String) {
        self.plan = plan
        self.savedAtEpochMs = savedAtEpochMs
        self.savedUtcOffsetMin = savedUtcOffsetMin
        self.planDigest = planDigest
    }
}

/// 每台 2.16 设备一份的用药状态（设备 ID = INFO.deviceID）。
public struct MedicationDeviceState: Codable, Sendable, Equatable {
    public var deviceID: String
    public var deviceName: String?
    /// 本机当前计划（nil = 无计划）
    public var plan: BuzzLinkMedicationPlan?
    public var planDigest: String
    /// 本机计划尚未成功下发到设备
    public var planPendingPush: Bool
    public var planHistory: [MedicationPlanHistoryEntry]
    /// 计划历史被截断的起始日期（YYYY-MM-DD；该日期之前只按事件展示）
    public var planHistoryTruncatedFromDate: String?
    public var events: [StoredMedicationEvent]
    /// 已拉取到的设备事件游标
    public var sinceSeq: UInt32
    /// 设备已确认水位
    public var lastAckedSeq: UInt32
    public var lastStoreEpoch: UInt32
    public var lastSyncedAtEpochMs: Int64?
    public var lastDropped: UInt32
    public var boundAtEpochMs: Int64?

    public init(
        deviceID: String,
        deviceName: String? = nil,
        plan: BuzzLinkMedicationPlan? = nil,
        planDigest: String = "00000000",
        planPendingPush: Bool = false,
        planHistory: [MedicationPlanHistoryEntry] = [],
        planHistoryTruncatedFromDate: String? = nil,
        events: [StoredMedicationEvent] = [],
        sinceSeq: UInt32 = 0,
        lastAckedSeq: UInt32 = 0,
        lastStoreEpoch: UInt32 = 0,
        lastSyncedAtEpochMs: Int64? = nil,
        lastDropped: UInt32 = 0,
        boundAtEpochMs: Int64? = nil
    ) {
        self.deviceID = deviceID
        self.deviceName = deviceName
        self.plan = plan
        self.planDigest = planDigest
        self.planPendingPush = planPendingPush
        self.planHistory = planHistory
        self.planHistoryTruncatedFromDate = planHistoryTruncatedFromDate
        self.events = events
        self.sinceSeq = sinceSeq
        self.lastAckedSeq = lastAckedSeq
        self.lastStoreEpoch = lastStoreEpoch
        self.lastSyncedAtEpochMs = lastSyncedAtEpochMs
        self.lastDropped = lastDropped
        self.boundAtEpochMs = boundAtEpochMs
    }
}

/// 未连接设备时的待绑定计划草稿。
public struct MedicationDraft: Codable, Sendable, Equatable {
    public var plan: BuzzLinkMedicationPlan
    public var planDigest: String
    public var updatedAtEpochMs: Int64
    public var updatedUtcOffsetMin: Int

    public init(plan: BuzzLinkMedicationPlan, planDigest: String, updatedAtEpochMs: Int64, updatedUtcOffsetMin: Int) {
        self.plan = plan
        self.planDigest = planDigest
        self.updatedAtEpochMs = updatedAtEpochMs
        self.updatedUtcOffsetMin = updatedUtcOffsetMin
    }
}

struct MedicationStoreFile: Codable, Sendable, Equatable {
    var schemaVersion: Int = 1
    var devices: [String: MedicationDeviceState] = [:]
    var draft: MedicationDraft?
}

/// Studio 用药提醒本地存储（§5.2）：Application Support/Beecord/Medication/state.json，
/// 临时文件 + 原子替换；按设备 ID 分键，永久保留本机历史。
public actor MedicationStore {

    public static let maxPlanHistory = 500

    private let fileURL: URL
    private let historyLimit: Int
    private var storage = MedicationStoreFile()
    private let encoder: JSONEncoder
    private let decoder: JSONDecoder

    /// 启动装载失败描述（损坏文件不阻断启动；状态从空开始）。
    public private(set) var loadErrorDescription: String?

    public init(fileURL: URL? = nil, historyLimit: Int = MedicationStore.maxPlanHistory) {
        self.fileURL = fileURL ?? Self.defaultFileURL()
        self.historyLimit = max(1, historyLimit)
        let enc = JSONEncoder()
        enc.outputFormatting = [.sortedKeys]
        enc.dateEncodingStrategy = .iso8601
        self.encoder = enc
        self.decoder = JSONDecoder()
        self.decoder.dateDecodingStrategy = .iso8601
        if let data = try? Data(contentsOf: self.fileURL) {
            do {
                self.storage = try self.decoder.decode(MedicationStoreFile.self, from: data)
            } catch {
                self.loadErrorDescription = error.localizedDescription
                self.storage = MedicationStoreFile()
            }
        }
    }

    public static func defaultFileURL() -> URL {
        let base = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask).first
            ?? URL(fileURLWithPath: NSTemporaryDirectory())
        return base.appendingPathComponent("Beecord/Medication/state.json")
    }

    public var storageURL: URL { fileURL }

    // MARK: - 查询

    public func deviceState(_ deviceID: String) -> MedicationDeviceState? {
        storage.devices[deviceID]
    }

    public func allDeviceIDs() -> [String] {
        storage.devices.keys.sorted()
    }

    public func deviceCount() -> Int {
        storage.devices.count
    }

    public func currentDraft() -> MedicationDraft? {
        storage.draft
    }

    public func events(deviceID: String, localDate: String? = nil) -> [StoredMedicationEvent] {
        guard let state = storage.devices[deviceID] else { return [] }
        if let localDate {
            return state.events.filter { $0.event.localDate == localDate }
        }
        return state.events
    }

    public func pendingPushEvents(deviceID: String) -> [StoredMedicationEvent] {
        guard let state = storage.devices[deviceID] else { return [] }
        return state.events.filter { $0.pendingPush }.sorted {
            if $0.event.updatedAtEpochMs != $1.event.updatedAtEpochMs {
                return $0.event.updatedAtEpochMs < $1.event.updatedAtEpochMs
            }
            return $0.event.eventId < $1.event.eventId
        }
    }

    // MARK: - 原子写入

    private func write(_ file: MedicationStoreFile) throws {
        let manager = FileManager.default
        let dir = fileURL.deletingLastPathComponent()
        do {
            try manager.createDirectory(at: dir, withIntermediateDirectories: true)
            let data = try encoder.encode(file)
            let tmp = dir.appendingPathComponent("state.json.tmp-\(UUID().uuidString)")
            try data.write(to: tmp, options: .atomic)
            if manager.fileExists(atPath: fileURL.path) {
                _ = try manager.replaceItemAt(fileURL, withItemAt: tmp)
            } else {
                try manager.moveItem(at: tmp, to: fileURL)
            }
        } catch {
            throw MedicationStoreError.writeFailed(error.localizedDescription)
        }
    }

    private func commit(_ next: MedicationStoreFile) throws {
        try write(next)
        storage = next
    }

    // MARK: - 设备绑定

    /// 首次连接 2.16：把待绑定草稿绑定到该 deviceID；第二台设备创建独立空计划；
    /// 不覆盖已有设备数据。
    @discardableResult
    public func bindDeviceIfNeeded(
        deviceID: String,
        deviceName: String?,
        nowMs: Int64,
        offsetMin: Int
    ) throws -> MedicationDeviceState {
        var next = storage
        if var existing = next.devices[deviceID] {
            if let deviceName, existing.deviceName != deviceName {
                existing.deviceName = deviceName
                next.devices[deviceID] = existing
                try commit(next)
            }
            return existing
        }
        var device = MedicationDeviceState(deviceID: deviceID, deviceName: deviceName)
        if next.devices.isEmpty, let draft = next.draft {
            var plan = draft.plan
            if plan.planVersion == 0 { plan.planVersion = 1 }
            guard let digest = MedicationPlanDigest.planDigestHex(of: plan) else {
                throw MedicationStoreError.invalidPlan("草稿计划不合法")
            }
            device.plan = plan
            device.planDigest = digest
            device.planPendingPush = true
            device.boundAtEpochMs = nowMs
            var history: [MedicationPlanHistoryEntry] = []
            appendHistory(&history, truncatedFromDate: &device.planHistoryTruncatedFromDate,
                          plan: plan, digest: digest, nowMs: nowMs, offsetMin: offsetMin)
            device.planHistory = history
            next.draft = nil
        } else {
            device.boundAtEpochMs = nowMs
        }
        next.devices[deviceID] = device
        try commit(next)
        return device
    }

    // MARK: - 计划编辑 / 版本历史

    private func appendHistory(
        _ history: inout [MedicationPlanHistoryEntry],
        truncatedFromDate: inout String?,
        plan: BuzzLinkMedicationPlan,
        digest: String,
        nowMs: Int64,
        offsetMin: Int
    ) {
        if history.last?.planDigest == digest { return }
        history.append(MedicationPlanHistoryEntry(
            plan: plan, savedAtEpochMs: nowMs, savedUtcOffsetMin: offsetMin, planDigest: digest
        ))
        while history.count > historyLimit {
            let removed = history.removeFirst()
            truncatedFromDate = localDateString(epochMs: removed.savedAtEpochMs,
                                                offsetMin: removed.savedUtcOffsetMin)
        }
    }

    private func appendHistory(
        _ device: inout MedicationDeviceState,
        plan: BuzzLinkMedicationPlan,
        digest: String,
        nowMs: Int64,
        offsetMin: Int
    ) {
        appendHistory(&device.planHistory,
                      truncatedFromDate: &device.planHistoryTruncatedFromDate,
                      plan: plan, digest: digest, nowMs: nowMs, offsetMin: offsetMin)
    }

    /// 保存本机计划（自动校验；内容不变不新增版本/历史）。
    /// deviceID == nil 时写入待绑定草稿。
    @discardableResult
    public func savePlan(
        deviceID: String?,
        slots: [BuzzLinkMedicationSlot],
        nowMs: Int64,
        offsetMin: Int
    ) throws -> BuzzLinkMedicationPlan {
        var next = storage
        let previous: BuzzLinkMedicationPlan?
        if let deviceID {
            guard let dev = next.devices[deviceID] else {
                throw MedicationStoreError.deviceNotFound(deviceID)
            }
            previous = dev.plan
        } else {
            previous = next.draft?.plan
        }
        let version = (previous?.planVersion ?? 0) + 1
        let plan = BuzzLinkMedicationPlan(planVersion: version, slots: slots)
        guard let digest = MedicationPlanDigest.planDigestHex(of: plan) else {
            throw MedicationStoreError.invalidPlan("计划校验失败")
        }
        if let previous, let prevDigest = MedicationPlanDigest.planDigestHex(of: previous),
           prevDigest == digest {
            return previous // 内容未变：不递增版本、不写历史
        }
        if let deviceID {
            var dev = next.devices[deviceID]!
            dev.plan = plan
            dev.planDigest = digest
            dev.planPendingPush = true
            appendHistory(&dev, plan: plan, digest: digest, nowMs: nowMs, offsetMin: offsetMin)
            next.devices[deviceID] = dev
        } else {
            next.draft = MedicationDraft(
                plan: plan, planDigest: digest, updatedAtEpochMs: nowMs, updatedUtcOffsetMin: offsetMin
            )
        }
        try commit(next)
        return plan
    }

    /// 采用设备计划（冲突处理）：写入设备版本与摘要；本机原计划保留在版本历史中，
    /// 不修改已有打卡事件。
    @discardableResult
    public func adoptDevicePlan(
        deviceID: String,
        planVersion: UInt32,
        slots: [BuzzLinkMedicationSlot],
        nowMs: Int64,
        offsetMin: Int
    ) throws -> BuzzLinkMedicationPlan? {
        var next = storage
        guard var dev = next.devices[deviceID] else {
            throw MedicationStoreError.deviceNotFound(deviceID)
        }
        if planVersion == 0 {
            dev.plan = nil
            dev.planDigest = "00000000"
            dev.planPendingPush = false
            dev.boundAtEpochMs = dev.boundAtEpochMs ?? nowMs
            next.devices[deviceID] = dev
            try commit(next)
            return nil
        }
        let plan = BuzzLinkMedicationPlan(planVersion: planVersion, slots: slots)
        guard let digest = MedicationPlanDigest.planDigestHex(of: plan) else {
            throw MedicationStoreError.invalidPlan("设备计划不合法")
        }
        dev.plan = plan
        dev.planDigest = digest
        dev.planPendingPush = false
        dev.boundAtEpochMs = dev.boundAtEpochMs ?? nowMs
        appendHistory(&dev, plan: plan, digest: digest, nowMs: nowMs, offsetMin: offsetMin)
        next.devices[deviceID] = dev
        try commit(next)
        return plan
    }

    /// 冲突“以本机覆盖”：把本机计划提升到高于设备版本的新版本号（不改内容）。
    @discardableResult
    public func bumpPlanForOverwrite(
        deviceID: String,
        minimumVersion: UInt32,
        nowMs: Int64,
        offsetMin: Int
    ) throws -> BuzzLinkMedicationPlan {
        var next = storage
        guard var dev = next.devices[deviceID], let current = dev.plan else {
            throw MedicationStoreError.deviceNotFound(deviceID)
        }
        let newVersion = max(current.planVersion, minimumVersion) + 1
        let bumped = BuzzLinkMedicationPlan(planVersion: newVersion, slots: current.slots)
        guard let digest = MedicationPlanDigest.planDigestHex(of: bumped) else {
            throw MedicationStoreError.invalidPlan("本机计划不合法")
        }
        dev.plan = bumped
        dev.planDigest = digest
        dev.planPendingPush = true
        next.devices[deviceID] = dev
        _ = nowMs
        _ = offsetMin
        try commit(next)
        return bumped
    }

    /// 设备已确认保存当前计划（摘要一致时才清除 pendingPlan）。
    public func markPlanSynced(deviceID: String, planVersion: UInt32, planDigest: String, nowMs: Int64) throws {
        var next = storage
        guard var dev = next.devices[deviceID] else { return }
        guard let plan = dev.plan, plan.planVersion == planVersion, dev.planDigest == planDigest else {
            return
        }
        dev.planPendingPush = false
        dev.boundAtEpochMs = dev.boundAtEpochMs ?? nowMs
        next.devices[deviceID] = dev
        try commit(next)
    }

    // MARK: - 设备事件合并 / 本机编辑

    /// 合并设备拉取的事件（按逻辑键 + 合并全序；幂等）。
    @discardableResult
    public func mergeDeviceEvents(
        deviceID: String,
        events incoming: [BuzzLinkMedicationEvent]
    ) throws -> Int {
        var next = storage
        guard var dev = next.devices[deviceID] else {
            throw MedicationStoreError.deviceNotFound(deviceID)
        }
        var changed = 0
        var seqTouched = false
        for ev in incoming {
            if let idx = dev.events.firstIndex(where: { $0.event.hasSameKey(as: ev) }) {
                let existing = dev.events[idx]
                let cmp = ev.mergeCompare(to: existing.event)
                if cmp > 0 {
                    dev.events[idx] = StoredMedicationEvent(event: ev, pendingPush: false, localOnly: false)
                    changed += 1
                } else if cmp == 0, ev.seq != existing.event.seq {
                    dev.events[idx].event.seq = ev.seq
                    seqTouched = true
                }
            } else {
                dev.events.append(StoredMedicationEvent(event: ev, pendingPush: false, localOnly: false))
                changed += 1
            }
        }
        if changed > 0 || seqTouched {
            next.devices[deviceID] = dev
            try commit(next)
        }
        return changed
    }

    /// 本机补登／回改（单项；revision 递增，eventId 稳定）。
    @discardableResult
    public func recordLocalEdit(
        deviceID: String,
        localDate: String,
        slotId: String,
        itemId: String,
        status: BuzzLinkMedStatus,
        nowMs: Int64,
        offsetMin: Int,
        deviceToday: String? = nil
    ) throws -> StoredMedicationEvent {
        var next = storage
        guard var dev = next.devices[deviceID] else {
            throw MedicationStoreError.deviceNotFound(deviceID)
        }
        let key = StoredMedicationEvent.key(slotId: slotId, itemId: itemId, localDate: localDate)
        let existingIndex = dev.events.firstIndex { $0.key == key }
        let existing = existingIndex.map { dev.events[$0] }
        if let existing, existing.event.status == status, !existing.event.auto {
            return existing
        }
        let eventId = existing?.event.eventId
            ?? UUID().uuidString.replacingOccurrences(of: "-", with: "").lowercased()
        let revision = (existing?.event.revision ?? 0) + 1
        let event = BuzzLinkMedicationEvent(
            eventId: eventId,
            slotId: slotId,
            itemId: itemId,
            localDate: localDate,
            status: status,
            auto: false,
            revision: revision,
            updatedAtEpochMs: nowMs,
            updatedUtcOffsetMin: offsetMin,
            origin: .studio,
            seq: existing?.event.seq
        )
        var pendingPush = true
        var localOnly = false
        if let deviceToday, localDate < deviceToday {
            pendingPush = false
            localOnly = true
        }
        let stored = StoredMedicationEvent(event: event, pendingPush: pendingPush, localOnly: localOnly)
        if let existingIndex {
            dev.events[existingIndex] = stored
        } else {
            dev.events.append(stored)
        }
        next.devices[deviceID] = dev
        try commit(next)
        return stored
    }

    /// 连接设备时清理早于设备当前本地日的待下发记录（改标记为“仅保存在本机历史”）。
    @discardableResult
    public func markPastPendingEditsLocalOnly(deviceID: String, deviceToday: String) throws -> Int {
        var next = storage
        guard var dev = next.devices[deviceID] else { return 0 }
        var changed = 0
        for i in dev.events.indices where dev.events[i].pendingPush {
            if dev.events[i].event.localDate < deviceToday {
                dev.events[i].pendingPush = false
                dev.events[i].localOnly = true
                changed += 1
            }
        }
        if changed > 0 {
            next.devices[deviceID] = dev
            try commit(next)
        }
        return changed
    }

    /// PUT 响应落库：胜者记录写入（保留 seq），清除对应请求的 pendingPush。
    public func applyPutResult(
        deviceID: String,
        requests: [BuzzLinkMedicationEvent],
        winners: [BuzzLinkMedicationEvent]
    ) throws {
        guard requests.count == winners.count else {
            throw MedicationStoreError.invalidPlan("PUT 响应与请求数量不一致")
        }
        var next = storage
        guard var dev = next.devices[deviceID] else {
            throw MedicationStoreError.deviceNotFound(deviceID)
        }
        for (request, winner) in zip(requests, winners) {
            let key = StoredMedicationEvent.key(
                slotId: request.slotId, itemId: request.itemId, localDate: request.localDate
            )
            if let idx = dev.events.firstIndex(where: { $0.key == key }) {
                if winner.mergeCompare(to: dev.events[idx].event) >= 0 {
                    dev.events[idx] = StoredMedicationEvent(event: winner, pendingPush: false, localOnly: false)
                } else if dev.events[idx].event.eventId == request.eventId,
                          dev.events[idx].event.revision <= request.revision {
                    // 本机记录未被更新编辑覆盖：清除待推送标记
                    dev.events[idx].pendingPush = false
                }
            } else {
                dev.events.append(StoredMedicationEvent(event: winner, pendingPush: false, localOnly: false))
            }
        }
        next.devices[deviceID] = dev
        try commit(next)
    }

    // MARK: - 同步游标

    public func updatePullCursor(
        deviceID: String,
        sinceSeq: UInt32,
        storeEpoch: UInt32,
        dropped: UInt32,
        syncedAtEpochMs: Int64?
    ) throws {
        var next = storage
        guard var dev = next.devices[deviceID] else { return }
        dev.sinceSeq = sinceSeq
        dev.lastStoreEpoch = storeEpoch
        dev.lastDropped = dropped
        if let syncedAtEpochMs { dev.lastSyncedAtEpochMs = syncedAtEpochMs }
        next.devices[deviceID] = dev
        try commit(next)
    }

    public func updateAckedSeq(deviceID: String, ackedSeq: UInt32) throws {
        var next = storage
        guard var dev = next.devices[deviceID] else { return }
        dev.lastAckedSeq = max(dev.lastAckedSeq, ackedSeq)
        next.devices[deviceID] = dev
        try commit(next)
    }

    /// 设备记录重置（storeEpoch 变化）：保留本机历史，游标归零准备全量重拉。
    public func resetCursorForStoreEpoch(deviceID: String, newEpoch: UInt32) throws {
        var next = storage
        guard var dev = next.devices[deviceID] else { return }
        dev.sinceSeq = 0
        dev.lastAckedSeq = 0
        dev.lastStoreEpoch = newEpoch
        next.devices[deviceID] = dev
        try commit(next)
    }

    public func updateSyncedAt(deviceID: String, epochMs: Int64) throws {
        var next = storage
        guard var dev = next.devices[deviceID] else { return }
        dev.lastSyncedAtEpochMs = epochMs
        next.devices[deviceID] = dev
        try commit(next)
    }

    // MARK: - 清除

    public func clearDevice(_ deviceID: String) throws {
        var next = storage
        next.devices.removeValue(forKey: deviceID)
        try commit(next)
    }

    public func clearAll() throws {
        var next = storage
        next.devices.removeAll()
        next.draft = nil
        try commit(next)
    }
}

func localDateString(epochMs: Int64, offsetMin: Int) -> String {
    var calendar = Calendar(identifier: .gregorian)
    calendar.timeZone = TimeZone(secondsFromGMT: offsetMin * 60) ?? TimeZone(identifier: "UTC")!
    let date = Date(timeIntervalSince1970: Double(epochMs) / 1000)
    let c = calendar.dateComponents([.year, .month, .day], from: date)
    return String(format: "%04d-%02d-%02d", c.year ?? 1970, c.month ?? 1, c.day ?? 1)
}
