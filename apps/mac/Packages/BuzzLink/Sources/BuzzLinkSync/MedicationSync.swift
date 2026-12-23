import BuzzLink
import BuzzLinkCore
import Foundation

/// 计划版本冲突（§5.3/§5.5）：停止下发，等待用户在“采用设备计划／以本机覆盖”中选择。
public struct MedicationPlanConflict: Sendable, Equatable {
    public var localPlan: BuzzLinkMedicationPlan?
    public var devicePlan: BuzzLinkMedicationPlanSnapshot?
    public var deviceVersion: UInt32
    public var deviceDigest: String
    /// "device_newer" / "digest_mismatch" / "local_older" / "device_changed"
    public var reason: String

    public init(
        localPlan: BuzzLinkMedicationPlan?,
        devicePlan: BuzzLinkMedicationPlanSnapshot?,
        deviceVersion: UInt32,
        deviceDigest: String,
        reason: String
    ) {
        self.localPlan = localPlan
        self.devicePlan = devicePlan
        self.deviceVersion = deviceVersion
        self.deviceDigest = deviceDigest
        self.reason = reason
    }
}

/// 一轮用药对账结果（供 UI 状态机与测试断言）。
public struct MedicationSyncOutcome: Sendable, Equatable {
    public var supported: Bool
    public var deviceID: String?
    public var synced: Bool
    public var timeValid: Bool
    public var timeSuspect: Bool
    public var localDate: String
    public var storeEpochChanged: Bool
    /// 设备序号回退且 storeEpoch 未变时触发游标归零重拉
    public var cursorRewound: Bool
    /// 设备报告的累计未确认记录淘汰计数（协议字段，非本轮新增）。
    public var dropped: UInt32
    /// 本轮对账新增的未确认记录淘汰条数（告警文案展示用）。
    public var droppedDelta: UInt32
    public var droppedWarning: Bool
    public var conflict: MedicationPlanConflict?
    public var pulledEvents: Int
    public var pushedEvents: Int
    public var pendingPushCount: Int
    public var lastAckedSeq: UInt32
    public var lastSyncedAtEpochMs: Int64?
    public var errorMessage: String?

    public init(
        supported: Bool,
        deviceID: String? = nil,
        synced: Bool = false,
        timeValid: Bool = false,
        timeSuspect: Bool = false,
        localDate: String = "",
        storeEpochChanged: Bool = false,
        cursorRewound: Bool = false,
        dropped: UInt32 = 0,
        droppedDelta: UInt32 = 0,
        droppedWarning: Bool = false,
        conflict: MedicationPlanConflict? = nil,
        pulledEvents: Int = 0,
        pushedEvents: Int = 0,
        pendingPushCount: Int = 0,
        lastAckedSeq: UInt32 = 0,
        lastSyncedAtEpochMs: Int64? = nil,
        errorMessage: String? = nil
    ) {
        self.supported = supported
        self.deviceID = deviceID
        self.synced = synced
        self.timeValid = timeValid
        self.timeSuspect = timeSuspect
        self.localDate = localDate
        self.storeEpochChanged = storeEpochChanged
        self.cursorRewound = cursorRewound
        self.dropped = dropped
        self.droppedDelta = droppedDelta
        self.droppedWarning = droppedWarning
        self.conflict = conflict
        self.pulledEvents = pulledEvents
        self.pushedEvents = pushedEvents
        self.pendingPushCount = pendingPushCount
        self.lastAckedSeq = lastAckedSeq
        self.lastSyncedAtEpochMs = lastSyncedAtEpochMs
        self.errorMessage = errorMessage
    }

    public static func unsupported() -> MedicationSyncOutcome {
        MedicationSyncOutcome(supported: false)
    }
}

/// 用药对账服务（§5.3，W1 T4.2）：
/// 能力门禁 → 状态 → 拉取事件（逐页合并→持久化→ACK）→ 计划对账（冲突不写）
/// → 下发本机待同步事件（仅设备当前本地日）→ 再拉空 ACK。
/// 控制通道由调用方（SyncEngine 会话流程）串行驱动，与 INFO/LIST/FILE_DELETE 不交错。
public actor MedicationSync {

    private let client: BuzzLinkClient
    private let store: MedicationStore
    public var nowSource: @Sendable () -> (epochMs: Int64, offsetMin: Int)

    public init(
        client: BuzzLinkClient,
        store: MedicationStore,
        nowSource: @escaping @Sendable () -> (epochMs: Int64, offsetMin: Int) = {
            let now = Date()
            return (Int64(now.timeIntervalSince1970 * 1000),
                    TimeZone.current.secondsFromGMT(for: now) / 60)
        }
    ) {
        self.client = client
        self.store = store
        self.nowSource = nowSource
    }

    public func setNowSource(_ source: @escaping @Sendable () -> (epochMs: Int64, offsetMin: Int)) {
        nowSource = source
    }

    private struct PullResult {
        var sinceSeq: UInt32
        var ackedSeq: UInt32
        var pulled: Int
        var dropped: UInt32
        var droppedWarning: Bool
    }

    private func pullAll(
        deviceID: String,
        since: UInt32,
        expectedEpoch: UInt32,
        initialDropped: UInt32,
        initialDroppedWarning: Bool,
        nowMs: Int64
    ) async throws -> PullResult {
        var cursor = since
        var pulled = 0
        var dropped = initialDropped
        var droppedWarning = initialDroppedWarning
        var acked: UInt32 = 0
        var firstPage = true
        var epochMismatch = false
        for _ in 0..<256 {
            let page = try await client.listMedEvents(
                sinceSeq: cursor, limit: BuzzLinkConstants.medicationEventsPageLimit
            )
            dropped = page.dropped
            if page.storeEpoch != expectedEpoch {
                // 对账期间设备存储被重置：由下一轮对账按新 storeEpoch 全量重拉，不静默接受
                epochMismatch = true
                break
            }
            if page.dropped > initialDropped {
                droppedWarning = true
            }
            if firstPage {
                firstPage = false
                let stored = try await store.deviceState(deviceID)
                if let stored, page.oldestSeq > 0,
                   page.oldestSeq > max(stored.lastAckedSeq, cursor) + 1,
                   page.maxSeq >= page.oldestSeq {
                    droppedWarning = true
                }
            }
            _ = try await store.mergeDeviceEvents(deviceID: deviceID, events: page.events)
            pulled += page.events.count
            let previous = cursor
            if page.nextSinceSeq > cursor {
                cursor = page.nextSinceSeq
            }
            // 先持久化拉取结果与游标，再显式 ACK（ACK 纪律）
            try await store.updatePullCursor(
                deviceID: deviceID,
                sinceSeq: cursor,
                storeEpoch: page.storeEpoch,
                dropped: page.dropped,
                syncedAtEpochMs: nil
            )
            if page.events.isEmpty || cursor == previous {
                break
            }
            let confirmed = try await client.ackMedEvents(throughSeq: cursor)
            acked = max(acked, confirmed)
            try await store.updateAckedSeq(deviceID: deviceID, ackedSeq: confirmed)
        }
        // ACK 响应丢失等中断后，游标可能已持久化但设备水位未前进：拉空后补确认已落库的游标
        if !epochMismatch, cursor > 0 {
            let stored = try await store.deviceState(deviceID)
            if cursor > (stored?.lastAckedSeq ?? 0) {
                let confirmed = try await client.ackMedEvents(throughSeq: cursor)
                acked = max(acked, confirmed)
                try await store.updateAckedSeq(deviceID: deviceID, ackedSeq: confirmed)
            }
        }
        return PullResult(
            sinceSeq: cursor,
            ackedSeq: acked,
            pulled: pulled,
            dropped: dropped,
            droppedWarning: droppedWarning
        )
    }

    /// 一轮完整对账。能力不支持时不发送任何 MED_*；计划冲突时不改计划、返回冲突。
    public func sync(deviceInfo: BuzzLinkDeviceInfo) async throws -> MedicationSyncOutcome {
        guard deviceInfo.supportsMedication else {
            return .unsupported()
        }
        let now = nowSource()
        let deviceID = deviceInfo.deviceID ?? deviceInfo.deviceName
        _ = try await store.bindDeviceIfNeeded(
            deviceID: deviceID,
            deviceName: deviceInfo.deviceName,
            nowMs: now.epochMs,
            offsetMin: now.offsetMin
        )
        var devState = try await store.deviceState(deviceID)
            ?? MedicationDeviceState(deviceID: deviceID)

        let state = try await client.medState()
        let previousSince = devState.sinceSeq
        let previousAcked = devState.lastAckedSeq
        let previousDropped = devState.lastDropped
        var epochChanged = false
        var cursorRewound = false
        if devState.lastStoreEpoch == 0 {
            try await store.updatePullCursor(
                deviceID: deviceID, sinceSeq: devState.sinceSeq,
                storeEpoch: state.storeEpoch, dropped: state.dropped, syncedAtEpochMs: nil
            )
            devState.lastStoreEpoch = state.storeEpoch
        } else if devState.lastStoreEpoch != state.storeEpoch {
            epochChanged = true
            try await store.resetCursorForStoreEpoch(deviceID: deviceID, newEpoch: state.storeEpoch)
            devState = try await store.deviceState(deviceID) ?? devState
        } else if state.maxSeq < devState.sinceSeq {
            // 设备从旧备份恢复/序号回退但 storeEpoch 未变：游标已超前，归零重拉可恢复记录。
            cursorRewound = true
            try await store.resetCursorForStoreEpoch(deviceID: deviceID, newEpoch: state.storeEpoch)
            devState = try await store.deviceState(deviceID) ?? devState
        }

        var droppedWarning = state.dropped > previousDropped
        let initialSince: UInt32
        if epochChanged {
            initialSince = 0
        } else if cursorRewound {
            initialSince = state.oldestSeq > 0 ? state.oldestSeq - 1 : 0
        } else if state.oldestSeq > 0, state.oldestSeq > previousSince + 1 {
            // 游标落入已被淘汰的区间：从仍保留的最小序号之前重拉并告警。
            initialSince = state.oldestSeq - 1
            droppedWarning = true
        } else {
            if state.oldestSeq > 0, state.oldestSeq > previousAcked + 1 {
                droppedWarning = true
            }
            initialSince = previousSince
        }
        let pull = try await pullAll(
            deviceID: deviceID,
            since: initialSince,
            expectedEpoch: state.storeEpoch,
            initialDropped: state.dropped,
            initialDroppedWarning: droppedWarning,
            nowMs: now.epochMs
        )
        var pulledEvents = pull.pulled
        var dropped = pull.dropped
        droppedWarning = pull.droppedWarning

        // ---------- 计划对账（不自动覆盖冲突） ----------
        var conflict: MedicationPlanConflict?
        let refreshed = try await store.deviceState(deviceID) ?? devState
        let localPlan = refreshed.plan
        if let localPlan {
            let localDigest = MedicationPlanDigest.planDigestHex(of: localPlan) ?? refreshed.planDigest
            if localPlan.planVersion == state.planVersion {
                if localDigest == state.planDigest {
                    try await store.markPlanSynced(
                        deviceID: deviceID, planVersion: state.planVersion,
                        planDigest: state.planDigest, nowMs: now.epochMs
                    )
                } else {
                    let snap = try await client.getMedPlan()
                    conflict = MedicationPlanConflict(
                        localPlan: localPlan, devicePlan: snap,
                        deviceVersion: state.planVersion, deviceDigest: state.planDigest,
                        reason: "digest_mismatch"
                    )
                }
            } else if localPlan.planVersion > state.planVersion {
                do {
                    let result = try await client.setMedPlan(localPlan)
                    try await store.markPlanSynced(
                        deviceID: deviceID, planVersion: result.planVersion,
                        planDigest: result.planDigest, nowMs: now.epochMs
                    )
                } catch let error as BuzzLinkError where error == .planVersionConflict {
                    let snap = try await client.getMedPlan()
                    conflict = MedicationPlanConflict(
                        localPlan: localPlan, devicePlan: snap,
                        deviceVersion: snap.planVersion, deviceDigest: snap.planDigest,
                        reason: "device_changed"
                    )
                }
            } else {
                let snap = try await client.getMedPlan()
                conflict = MedicationPlanConflict(
                    localPlan: localPlan, devicePlan: snap,
                    deviceVersion: snap.planVersion, deviceDigest: snap.planDigest,
                    reason: "device_newer"
                )
            }
        } else if state.planVersion > 0 {
            let snap = try await client.getMedPlan()
            _ = try await store.adoptDevicePlan(
                deviceID: deviceID, planVersion: snap.planVersion, slots: snap.slots,
                nowMs: now.epochMs, offsetMin: now.offsetMin
            )
        }

        // ---------- 下发本机待同步记录 ----------
        var pushedEvents = 0
        if state.timeValid && !state.timeSuspect && !state.localDate.isEmpty {
            _ = try await store.markPastPendingEditsLocalOnly(
                deviceID: deviceID, deviceToday: state.localDate
            )
            let pending = try await store.pendingPushEvents(deviceID: deviceID)
                .filter { $0.event.localDate == state.localDate }
            var index = 0
            while index < pending.count {
                let upper = min(index + BuzzLinkConstants.medicationEventPutMaxCount, pending.count)
                let batch = Array(pending[index..<upper])
                let result = try await client.putMedEvents(batch.map(\.event))
                try await store.applyPutResult(
                    deviceID: deviceID,
                    requests: batch.map(\.event),
                    winners: result.events
                )
                pushedEvents += batch.count
                index = upper
            }
            if pushedEvents > 0 {
                // PUT 后从当前游标再拉一次并 ACK，确保新 seq 与合并结果落库
                let after = try await store.deviceState(deviceID) ?? refreshed
                let repull = try await pullAll(
                    deviceID: deviceID,
                    since: after.sinceSeq,
                    expectedEpoch: state.storeEpoch,
                    initialDropped: dropped,
                    initialDroppedWarning: droppedWarning,
                    nowMs: now.epochMs
                )
                pulledEvents += repull.pulled
                dropped = repull.dropped
                droppedWarning = repull.droppedWarning
            }
        }

        try await store.updateSyncedAt(deviceID: deviceID, epochMs: now.epochMs)
        let finalState = try await store.deviceState(deviceID) ?? refreshed
        let baselineDropped = epochChanged ? state.dropped : previousDropped
        let droppedDelta = dropped > baselineDropped ? dropped - baselineDropped : 0
        return MedicationSyncOutcome(
            supported: true,
            deviceID: deviceID,
            synced: conflict == nil,
            timeValid: state.timeValid,
            timeSuspect: state.timeSuspect,
            localDate: state.localDate,
            storeEpochChanged: epochChanged,
            cursorRewound: cursorRewound,
            dropped: dropped,
            droppedDelta: droppedDelta,
            droppedWarning: droppedWarning,
            conflict: conflict,
            pulledEvents: pulledEvents,
            pushedEvents: pushedEvents,
            pendingPushCount: finalState.events.filter { $0.pendingPush }.count,
            lastAckedSeq: finalState.lastAckedSeq,
            lastSyncedAtEpochMs: finalState.lastSyncedAtEpochMs
        )
    }

    // MARK: - 冲突处理动作（需用户显式确认）

    /// 采用设备计划：把设备计划写入本机（本机原计划保留在版本历史），不改历史事件。
    @discardableResult
    public func adoptDevicePlan(
        deviceID: String,
        snapshot: BuzzLinkMedicationPlanSnapshot
    ) async throws -> BuzzLinkMedicationPlan? {
        let now = nowSource()
        return try await store.adoptDevicePlan(
            deviceID: deviceID, planVersion: snapshot.planVersion, slots: snapshot.slots,
            nowMs: now.epochMs, offsetMin: now.offsetMin
        )
    }

    /// 以本机计划覆盖设备：必要时提升到高于设备的新版本号后下发。
    @discardableResult
    public func overwriteDevicePlan(deviceID: String) async throws -> BuzzLinkMedicationPlanSetResult {
        let now = nowSource()
        guard let local = try await store.deviceState(deviceID)?.plan else {
            throw MedicationStoreError.invalidPlan("本机没有可下发的计划")
        }
        let state = try await client.medState()
        let plan: BuzzLinkMedicationPlan
        if local.planVersion <= state.planVersion {
            plan = try await store.bumpPlanForOverwrite(
                deviceID: deviceID, minimumVersion: state.planVersion,
                nowMs: now.epochMs, offsetMin: now.offsetMin
            )
        } else {
            plan = local
        }
        let result = try await client.setMedPlan(plan)
        try await store.markPlanSynced(
            deviceID: deviceID, planVersion: result.planVersion,
            planDigest: result.planDigest, nowMs: now.epochMs
        )
        return result
    }
}
