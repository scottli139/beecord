import BuzzLink
import BuzzLinkCore
import BuzzLinkSync
import Foundation
import Observation

// MARK: - 展示模型（用药页视图使用）

enum MedicationBadgeKind: Equatable {
    case neutral
    case accent
    case success
    case warning
    case danger
}

enum MedicationHistoryMode: String, CaseIterable, Hashable {
    case day
    case range7
    case range30

    var rangeLength: Int? {
        switch self {
        case .day: return nil
        case .range7: return 7
        case .range30: return 30
        }
    }
}

struct MedicationBanner: Identifiable, Equatable {
    enum Kind: Equatable {
        case info
        case warning
        case danger
        case success
    }

    enum Action: Equatable {
        case syncNow
        case reopenConflict
    }

    let id: String
    let kind: Kind
    let text: String
    var action: Action? = nil
}

struct MedicationPlanStatusDisplay: Equatable {
    let badgeText: String
    let badgeKind: MedicationBadgeKind
    let subtitle: String
}

enum MedicationConflictAction: Equatable {
    case adopt
    case overwrite
}

/// 计划编辑器工作副本（时段顺序 + 正在编辑的时段）。
struct EditableMedicationItem: Equatable, Identifiable {
    var itemId: String
    var name: String
    var dose: String
    var id: String { itemId }
}

struct EditableMedicationSlot: Equatable, Identifiable {
    var slotId: String
    var label: String
    var minutes: Int
    var daysMask: Int
    var enabled: Bool
    var items: [EditableMedicationItem]
    var id: String { slotId }

    var localTime: String {
        String(format: "%02d:%02d", (minutes / 60) % 24, minutes % 60)
    }

    static func minutes(fromLocalTime value: String) -> Int {
        let parts = value.split(separator: ":")
        guard parts.count == 2, let hour = Int(parts[0]), let minute = Int(parts[1]) else { return 0 }
        return min(max(hour, 0), 23) * 60 + min(max(minute, 0), 59)
    }
}

struct MedicationEditorSession: Equatable {
    var slots: [EditableMedicationSlot]
    var editingSlotID: String
    var isNew: Bool
    var attemptedSave = false
}

struct MedicationEditorErrors: Equatable {
    var labelError: String?
    var daysError: String?
    var itemsError: String?
    var slotCountError: String?
    var sizeError: String?
    var itemNameErrors: [String?] = []
    var itemDoseErrors: [String?] = []
    var totalBytes: Int = 0
    var hasLengthOverflow: Bool = false

    var hasIssues: Bool {
        labelError != nil || daysError != nil || itemsError != nil || slotCountError != nil
            || sizeError != nil || itemNameErrors.contains { $0 != nil } || itemDoseErrors.contains { $0 != nil }
    }
}

enum MedicationRowStatus: Equatable {
    case taken
    case skipped
    case missed
    case unrecorded
    case notdue

    var isFinal: Bool { self == .taken || self == .skipped || self == .missed }
}

struct HistoryItemRow: Identifiable, Equatable {
    let id: String
    let slotId: String
    let itemId: String
    let slotTime: String
    let slotLabel: String
    let name: String
    let dose: String
    let status: MedicationRowStatus
    let statusText: String
    let badgeKind: MedicationBadgeKind
    let metaText: String
    let actionTitle: String?
    let actionEnabled: Bool
    let originalStatus: BuzzLinkMedStatus?
    let originalAuto: Bool
}

struct HistorySlotGroup: Identifiable, Equatable {
    let slotId: String
    let time: String
    let label: String
    let note: String?
    let aggregateText: String
    let aggregateKind: MedicationBadgeKind
    let items: [HistoryItemRow]
    var id: String { slotId }
}

struct HistoryDayModel: Identifiable, Equatable {
    let date: String
    let title: String
    let summaryText: String
    let isEmpty: Bool
    let emptyTitle: String
    let emptyMessage: String
    let planNote: String?
    let slotGroups: [HistorySlotGroup]
    var id: String { date }
}

/// 补登／回改确认上下文。
struct MedicationActionRequest: Equatable, Identifiable {
    let date: String
    let slotId: String
    let itemId: String
    let slotTime: String
    let slotLabel: String
    let itemName: String
    let itemDose: String
    let originalStatus: BuzzLinkMedStatus?
    let originalAuto: Bool

    var id: String { "\(date)|\(slotId)|\(itemId)" }
    var isBackfill: Bool { originalStatus == nil }
    var originalText: String {
        switch originalStatus {
        case .taken: return "已服用"
        case .skipped: return "已跳过"
        case .missed: return originalAuto ? "错过 · 自动" : "错过"
        case nil: return "未记录"
        }
    }
}

struct MedicationClearDialogModel: Equatable {
    let title: String
    let message: String
    let bullets: [String]
    let clearOneTitle: String
    let canClearOne: Bool
    let canClearAll: Bool
}

// MARK: - 视图模型

/// Studio 用药提醒页视图模型（W1 T4.3，MEDICATION_PLAN §5）：
/// 本机存储镜像（`MedicationStore`）+ 设备快照镜像（`SyncSnapshot.medicationOutcome`）→
/// 计划状态、历史三层层级、补登/回改、冲突与清除流程。所有写入先完整校验，绝不写非法计划。
@MainActor
@Observable
final class MedicationViewModel {

    let deviceViewModel: DeviceViewModel
    private let appModel: AppModel

    // MARK: 本机存储镜像

    private(set) var draft: MedicationDraft?
    private(set) var deviceStates: [String: MedicationDeviceState] = [:]
    private(set) var loadErrorDescription: String?
    private(set) var didLoad = false

    // MARK: 设备快照镜像（同步供 Observation 追踪）

    private(set) var deviceSnapshot: SyncSnapshot

    // MARK: 界面状态

    var selectedDate: String
    private(set) var historyMode: MedicationHistoryMode = .day
    private(set) var editor: MedicationEditorSession?
    var pendingAction: MedicationActionRequest?
    var actionTarget: BuzzLinkMedStatus = .taken
    var conflictPrompt: MedicationConflictAction?
    private(set) var clearDialogVisible = false
    private(set) var flash: String?
    private(set) var operationError: String?
    private(set) var isBusy = false
    private(set) var dismissedConflictKey: String?
    /// 冲突动作已确认、正在等待新对账结果（避免旧冲突卡在刷新间隙残留）
    private(set) var conflictResolutionInFlight = false

    init(appModel: AppModel, deviceViewModel: DeviceViewModel) {
        self.appModel = appModel
        self.deviceViewModel = deviceViewModel
        self.deviceSnapshot = deviceViewModel.snapshot
        self.selectedDate = MedicationDateMath.localTodayString()
    }

    // MARK: - 生命周期

    func onAppear() {
        deviceSnapshot = deviceViewModel.snapshot
        clampSelectedDate()
        Task { await reload() }
    }

    /// 设备快照变化（视图 `.onChange(of: deviceViewModel.snapshot)` 调用）。
    func deviceSnapshotDidChange() {
        let new = deviceViewModel.snapshot
        let oldOutcome = deviceSnapshot.medicationOutcome
        let oldDeviceID = deviceSnapshot.deviceInfo?.deviceID
        let oldSupported = deviceSnapshot.deviceInfo?.supportsMedication
        let oldConnected = isConnected
        let oldListing = deviceSnapshot.state == .listing
        deviceSnapshot = new
        let outcomeChanged = new.medicationOutcome != oldOutcome
        let deviceChanged = new.deviceInfo?.deviceID != oldDeviceID
            || new.deviceInfo?.supportsMedication != oldSupported
        let connectionChanged = isConnected != oldConnected
            || (new.state == .listing) != oldListing
        if let outcome = new.medicationOutcome, outcome.conflict == nil {
            dismissedConflictKey = nil
            conflictResolutionInFlight = false
        }
        clampSelectedDate()
        if outcomeChanged || deviceChanged || connectionChanged {
            Task { await reload() }
        }
    }

    /// 重新读取本机存储镜像（actor hop）。
    func reload() async {
        let store = deviceViewModel.medicationStore
        let currentDraft = await store.currentDraft()
        let ids = await store.allDeviceIDs()
        var states: [String: MedicationDeviceState] = [:]
        for id in ids {
            if let state = await store.deviceState(id) {
                states[id] = state
            }
        }
        let loadError = await store.loadErrorDescription
        draft = currentDraft
        deviceStates = states
        loadErrorDescription = loadError
        didLoad = true
        clampSelectedDate()
    }

    // MARK: - 派生：连接与能力

    var isConnected: Bool {
        switch deviceSnapshot.state {
        case .idle, .connecting: return false
        default: return true
        }
    }

    var isListing: Bool { deviceSnapshot.state == .listing }

    var connectedInfo: BuzzLinkDeviceInfo? {
        isConnected ? deviceSnapshot.deviceInfo : nil
    }

    /// nil = 未连接或 INFO 尚未到手；true = 支持；false = 2.06／旧固件。
    var connectedSupportsMedication: Bool? {
        guard isConnected, let info = connectedInfo else { return nil }
        return info.supportsMedication
    }

    var isUnsupportedDevice: Bool { connectedSupportsMedication == false }

    var connectedSupportedDeviceID: String? {
        guard let info = connectedInfo, info.supportsMedication else { return nil }
        return info.deviceID ?? info.deviceName
    }

    var connectedDeviceName: String? { connectedInfo?.deviceName }

    var boundDeviceCount: Int { deviceStates.count }

    /// 仅已连接且支持用药时采用的最近一轮对账结果。
    var effectiveOutcome: MedicationSyncOutcome? {
        guard isConnected, connectedSupportsMedication == true else { return nil }
        return deviceSnapshot.medicationOutcome
    }

    // MARK: - 派生：设备绑定目标

    enum Target: Equatable {
        case draft
        case device(String)
    }

    var mostRecentDeviceID: String? {
        deviceStates.values.max { lhs, rhs in
            let lk = lhs.lastSyncedAtEpochMs ?? lhs.boundAtEpochMs ?? 0
            let rk = rhs.lastSyncedAtEpochMs ?? rhs.boundAtEpochMs ?? 0
            if lk != rk { return lk < rk }
            return lhs.deviceID < rhs.deviceID
        }?.deviceID
    }

    /// 当前页面展示/编辑的目标：已连接支持设备 → 该设备；不支持/未连接 → 草稿，
    /// 无草稿时回退最近一次绑定的设备（仍可本地编辑与查看历史）。
    var resolvedTarget: Target {
        if let id = connectedSupportedDeviceID {
            return deviceStates[id] != nil ? .device(id) : .draft
        }
        if draft != nil { return .draft }
        if let recent = mostRecentDeviceID { return .device(recent) }
        return .draft
    }

    var targetDeviceID: String? {
        if case .device(let id) = resolvedTarget { return id }
        return nil
    }

    var targetDeviceState: MedicationDeviceState? {
        guard let id = targetDeviceID else { return nil }
        return deviceStates[id]
    }

    var currentPlan: BuzzLinkMedicationPlan? {
        switch resolvedTarget {
        case .device(let id): return deviceStates[id]?.plan
        case .draft: return draft?.plan
        }
    }

    var currentPlanVersion: UInt32 { currentPlan?.planVersion ?? 0 }

    var hasAnyDeviceData: Bool { !deviceStates.isEmpty || draft != nil }

    // MARK: - 派生：同步状态与冲突

    var activeConflict: MedicationPlanConflict? {
        effectiveOutcome?.conflict
    }

    var conflictKey: String? {
        guard let conflict = activeConflict else { return nil }
        return "\(conflict.reason)|\(conflict.deviceVersion)|\(conflict.deviceDigest)|\(conflict.localPlan?.planVersion ?? 0)"
    }

    var showsConflictView: Bool {
        guard let key = conflictKey, !conflictResolutionInFlight, !isListing else { return false }
        return dismissedConflictKey != key
    }

    var isSyncingNow: Bool {
        isConnected && connectedSupportsMedication == true && isListing
    }

    var pendingPlanChange: Bool {
        guard case .device(let id) = resolvedTarget, let state = deviceStates[id] else { return false }
        return state.planPendingPush
    }

    var pendingEventCount: Int {
        guard case .device(let id) = resolvedTarget, let state = deviceStates[id] else { return 0 }
        return state.events.filter(\.pendingPush).count
    }

    var planStatusDisplay: MedicationPlanStatusDisplay {
        let version = currentPlanVersion
        let hasPlan = currentPlan != nil
        if isUnsupportedDevice {
            return .init(
                badgeText: hasPlan ? "本机 v\(version)" : "空",
                badgeKind: hasPlan ? .warning : .neutral,
                subtitle: hasPlan ? "本机计划 · 未同步到当前设备" : "本机尚无用药计划"
            )
        }
        if isConnected && connectedSupportsMedication == true {
            if isListing || conflictResolutionInFlight {
                return .init(
                    badgeText: hasPlan ? "v\(version)" : "空",
                    badgeKind: .warning,
                    subtitle: "正在同步计划与打卡记录…"
                )
            }
            if let error = effectiveOutcome?.errorMessage, !error.isEmpty {
                return .init(
                    badgeText: hasPlan ? "v\(version)" : "空",
                    badgeKind: .danger,
                    subtitle: "本机 v\(version) · 同步失败"
                )
            }
            if activeConflict != nil {
                return .init(
                    badgeText: hasPlan ? "v\(version)" : "空",
                    badgeKind: .warning,
                    subtitle: "计划待处理 · 尚未同步"
                )
            }
            if pendingPlanChange || pendingEventCount > 0 {
                return .init(
                    badgeText: hasPlan ? "v\(version)" : "空",
                    badgeKind: .warning,
                    subtitle: "本机 v\(version) · 待同步"
                )
            }
            if !hasPlan {
                return .init(badgeText: "空", badgeKind: .neutral, subtitle: "设备暂无用药计划")
            }
            var subtitle = "设备版本 v\(version) · 已同步"
            if let outcome = effectiveOutcome {
                if outcome.timeSuspect {
                    subtitle += " · 设备时间可疑"
                } else if !outcome.timeValid {
                    subtitle += " · 设备时间未确认"
                }
            }
            return .init(badgeText: "v\(version)", badgeKind: .success, subtitle: subtitle)
        }
        if case .draft = resolvedTarget, hasPlan {
            return .init(badgeText: "草稿", badgeKind: .warning, subtitle: "草稿计划 · 尚未绑定设备")
        }
        if hasPlan {
            return .init(badgeText: "本机 v\(version)", badgeKind: .warning, subtitle: "本机计划 · 待连接设备同步")
        }
        return .init(badgeText: "空", badgeKind: .neutral, subtitle: "尚无用药计划")
    }

    // MARK: - 派生：状态横幅

    var banners: [MedicationBanner] {
        var result: [MedicationBanner] = []
        if isUnsupportedDevice {
            result.append(MedicationBanner(
                id: "unsupported", kind: .warning,
                text: "当前设备不支持用药提醒（需 2.16 桌面设备与新固件）。已暂停同步；本机计划与历史仍可查看和编辑。"
            ))
            appendCommonBanners(to: &result)
            return result
        }
        if !isConnected {
            let hasLocal = currentPlan != nil || !deviceStates.isEmpty
            let text = hasLocal
                ? "未连接设备 · 计划与修改保存在本机；待连接设备同步（在设备「同步」页开启蓝牙后自动对账）。"
                : "未连接设备 · 计划与修改保存在本机草稿；首次连接 2.16 时绑定设备并自动同步。按需设备需先在设备「同步」页开启蓝牙。"
            result.append(MedicationBanner(id: "connection", kind: .info, text: text))
            appendCommonBanners(to: &result)
            return result
        }
        if connectedSupportsMedication == nil || isListing {
            result.append(MedicationBanner(
                id: "syncing", kind: .info, text: "正在同步计划与打卡记录，请保持设备连接。"
            ))
            appendCommonBanners(to: &result)
            return result
        }
        if let conflict = activeConflict, !conflictResolutionInFlight {
            _ = conflict
            if showsConflictView {
                result.append(MedicationBanner(
                    id: "conflict", kind: .warning,
                    text: "计划版本冲突：设备上的计划版本较新（或同版本摘要不一致）。已停止下发，本机与设备数据均未改动。"
                ))
            } else {
                result.append(MedicationBanner(
                    id: "conflict-later", kind: .warning,
                    text: "计划版本冲突尚未处理：本机与设备计划不一致，尚未下发或覆盖。",
                    action: .reopenConflict
                ))
            }
            appendCommonBanners(to: &result)
            return result
        }
        if let outcome = effectiveOutcome {
            if let error = outcome.errorMessage, !error.isEmpty {
                result.append(MedicationBanner(id: "failed", kind: .danger, text: Self.friendlySyncError(error)))
            }
            if outcome.timeSuspect {
                result.append(MedicationBanner(
                    id: "suspect", kind: .warning,
                    text: "设备时间异常，提醒已暂停。连接 Studio 重新对时后恢复；已记录状态不会被改写。"
                ))
            } else if !outcome.timeValid {
                result.append(MedicationBanner(
                    id: "unset", kind: .warning,
                    text: "设备时间未确认，提醒已暂停。重新连接 Studio 后将自动对时；计划与打卡记录保持完整。"
                ))
            }
            if outcome.storeEpochChanged || outcome.cursorRewound {
                result.append(MedicationBanner(
                    id: "reset", kind: .warning,
                    text: "设备上的用药记录被重置过：已重新从设备导入可用记录，本机历史不受影响；设备上丢失的记录会显示为“未记录”。"
                ))
            }
            if outcome.droppedWarning {
                let text: String
                if outcome.droppedDelta > 0 {
                    text = "设备存储空间不足，\(outcome.droppedDelta) 条较早记录未能同步到本机，内容无法恢复。请核对最近记录。"
                } else {
                    text = "部分较早记录未能在设备上保留到同步完成，内容无法恢复。请核对历史记录。"
                }
                result.append(MedicationBanner(id: "dropped", kind: .danger, text: text))
            }
        }
        let pendingPlan = pendingPlanChange ? 1 : 0
        let pendingEvents = pendingEventCount
        let hasError = !(effectiveOutcome?.errorMessage ?? "").isEmpty
        if pendingPlan + pendingEvents > 0 && !hasError {
            result.append(MedicationBanner(
                id: "pending", kind: .info,
                text: "本机有 \(pendingPlan) 个计划修改与 \(pendingEvents) 条打卡记录等待同步。连接 2.16 并完成对时后会自动对账；也可立即同步。",
                action: .syncNow
            ))
        }
        appendCommonBanners(to: &result)
        return result
    }

    private func appendCommonBanners(to result: inout [MedicationBanner]) {
        if let flash {
            result.append(MedicationBanner(id: "flash", kind: .success, text: flash))
        }
        if let operationError {
            result.append(MedicationBanner(id: "error", kind: .danger, text: operationError))
        }
        if let loadErrorDescription {
            _ = loadErrorDescription
            result.append(MedicationBanner(
                id: "load-error", kind: .warning,
                text: "本机用药数据读取异常，已从空白开始；原数据文件未被改写。"
            ))
        }
    }

    /// 连接设备页绑定信息（“本机共有 N 台设备的用药数据”）。
    var bindingInfoText: String? {
        guard isConnected, connectedSupportsMedication == true, let name = connectedDeviceName else { return nil }
        return "当前设备 \(name)（\(connectedSupportedDeviceID ?? "")) · 本机共有 \(boundDeviceCount) 台设备的用药数据"
    }

    var bindingInfoWithSecondHint: String? {
        guard let bindingInfoText else { return nil }
        if boundDeviceCount > 1 {
            return bindingInfoText + "；连接第二台 2.16 会为它创建独立计划，不覆盖当前设备。"
        }
        return bindingInfoText
    }

    // MARK: - 日期与历史导航

    var deviceLocalDate: String? {
        guard isConnected, connectedSupportsMedication == true,
              let outcome = effectiveOutcome, !outcome.localDate.isEmpty else { return nil }
        return outcome.localDate
    }

    var maxDate: String { deviceLocalDate ?? MedicationDateMath.localTodayString() }

    var historyRangeLength: Int { historyMode.rangeLength ?? 1 }

    var historyBadgeText: String {
        switch historyMode {
        case .day: return MedicationDateMath.dayTitle(selectedDate, today: maxDate)
        case .range7: return "最近 7 天"
        case .range30: return "最近 30 天"
        }
    }

    var canGoNextDay: Bool {
        historyMode == .day && selectedDate < maxDate
    }

    var canGoPrevDay: Bool { historyMode == .day }

    var canTapToday: Bool {
        historyMode == .day && selectedDate != maxDate
    }

    var historyFooterNote: String {
        let prefix = isConnected ? "" : "未连接设备，按本机日期展示。"
        switch historyMode {
        case .range7, .range30:
            return prefix + "按天倒序展示；点日期或「单日」可回到单天视图，「今天」回到今天。"
        case .day:
            if selectedDate < maxDate {
                return prefix + "过去日期的修改只保存在本机，不会发送到设备。"
            }
            return prefix + "今天的修改会在连接设备时自动同步。"
        }
    }

    var historyTruncationNote: String? {
        guard let state = targetDeviceState, state.planHistoryTruncatedFromDate != nil else { return nil }
        return "更早的计划版本已清理，较早日期仅按已有记录展示。"
    }

    var historyCardVisible: Bool {
        targetDeviceState != nil
    }

    private func clampSelectedDate() {
        if selectedDate > maxDate {
            selectedDate = maxDate
        }
    }

    func setHistoryMode(_ mode: MedicationHistoryMode) {
        historyMode = mode
        flash = nil
        operationError = nil
        clampSelectedDate()
    }

    func selectDayFromHeader(_ date: String) {
        historyMode = .day
        selectedDate = min(date, maxDate)
        flash = nil
        operationError = nil
    }

    func goPrevDay() {
        guard historyMode == .day else { return }
        selectedDate = MedicationDateMath.addDays(selectedDate, -1)
        flash = nil
        operationError = nil
    }

    func goNextDay() {
        guard canGoNextDay else { return }
        selectedDate = MedicationDateMath.addDays(selectedDate, 1)
        flash = nil
        operationError = nil
    }

    func goToday() {
        historyMode = .day
        selectedDate = maxDate
        flash = nil
        operationError = nil
    }

    func setHistoryDateFromPicker(_ date: String) {
        guard !date.isEmpty else { return }
        historyMode = .day
        selectedDate = min(date, maxDate)
        flash = nil
        operationError = nil
    }

    // MARK: - 历史构建（日期 → 时段组 → 药品行）

    func historyDays() -> [HistoryDayModel] {
        switch historyMode {
        case .day:
            return [historyDay(selectedDate)]
        case .range7, .range30:
            let length = historyMode.rangeLength ?? 7
            let anchor = maxDate
            return (0..<length).map { offset in
                historyDay(MedicationDateMath.addDays(anchor, -offset))
            }
        }
    }

    private func historyDay(_ date: String) -> HistoryDayModel {
        let state = targetDeviceState
        let title = MedicationDateMath.dayTitle(date, today: maxDate)
        let eventsForDate: [StoredMedicationEvent] = (state?.events ?? [])
            .filter { $0.event.localDate == date }
            .sorted { Self.eventOrder($0.event, $1.event) }
        let dayEntry = dayPlanEntry(date: date, state: state)
        let truncated: Bool = {
            guard let cutoff = state?.planHistoryTruncatedFromDate else { return false }
            return date < cutoff
        }()
        let weekdayBit = 1 << MedicationDateMath.weekdayIndex(date)
        let clockTrusted = canUseClockForDue
        let nowMinutes = MedicationDateMath.localMinutesNow()
        let dateIsToday = date == maxDate

        var groups: [HistorySlotGroup] = []
        var consumedEventIDs = Set<String>()

        // 1) 当日计划版本：计划内时段（启用且匹配星期 → 全量条目；停用/非当日但有事件 → 仅事件行）
        let daySlots = dayEntry?.plan.slots ?? []
        for slot in daySlots {
            let slotEvents = eventsForDate.filter { $0.event.slotId == slot.slotId }
            let scheduled = slot.enabled && (slot.daysMask & weekdayBit) != 0
            if !scheduled && slotEvents.isEmpty { continue }
            var rows: [HistoryItemRow] = []
            var includedEventIDs = Set<String>()
            for item in slot.items {
                if let stored = slotEvents.first(where: { $0.event.itemId == item.itemId }) {
                    rows.append(recordedRow(
                        stored: stored, date: date, slotTime: slot.localTime, slotLabel: slot.label,
                        itemName: item.name, itemDose: item.dose
                    ))
                    includedEventIDs.insert(stored.event.eventId)
                    consumedEventIDs.insert(stored.event.eventId)
                } else if scheduled {
                    let notDue = dateIsToday && clockTrusted && Self.slotMinutes(slot.localTime) > nowMinutes
                    rows.append(unrecordedRow(
                        date: date, slot: slot, item: item, notDue: notDue
                    ))
                }
            }
            for stored in slotEvents where !includedEventIDs.contains(stored.event.eventId) {
                let resolved = resolveEvent(stored.event, state: state)
                rows.append(recordedRow(
                    stored: stored, date: date,
                    slotTime: resolved.slot?.localTime ?? slot.localTime,
                    slotLabel: resolved.slot?.label ?? slot.label,
                    itemName: resolved.item?.name ?? "未知药品 · \(Self.shortID(stored.event.itemId))",
                    itemDose: resolved.item?.dose ?? "",
                    itemMissing: resolved.item == nil
                ))
                consumedEventIDs.insert(stored.event.eventId)
            }
            if rows.isEmpty { continue }
            let slotNote = slot.enabled ? nil : "计划已停用"
            groups.append(makeGroup(slotId: slot.slotId, time: slot.localTime, label: slot.label, note: slotNote, rows: rows))
        }

        // 2) 剩余事件：时段已在任何计划版本中移除或不属于当日版本
        let remaining = eventsForDate.filter { !consumedEventIDs.contains($0.event.eventId) }
        var remainingBySlot: [String: [StoredMedicationEvent]] = [:]
        var remainingOrder: [String] = []
        for stored in remaining {
            if remainingBySlot[stored.event.slotId] == nil {
                remainingOrder.append(stored.event.slotId)
            }
            remainingBySlot[stored.event.slotId, default: []].append(stored)
        }
        for slotId in remainingOrder {
            let list = (remainingBySlot[slotId] ?? []).sorted { Self.eventOrder($0.event, $1.event) }
            var resolvedSlot: BuzzLinkMedicationSlot?
            var rows: [HistoryItemRow] = []
            for stored in list {
                let resolved = resolveEvent(stored.event, state: state)
                if resolvedSlot == nil { resolvedSlot = resolved.slot }
                rows.append(recordedRow(
                    stored: stored, date: date,
                    slotTime: resolved.slot?.localTime ?? "—",
                    slotLabel: resolved.slot?.label ?? "已移除时段 · \(Self.shortID(slotId))",
                    itemName: resolved.item?.name ?? "未知药品 · \(Self.shortID(stored.event.itemId))",
                    itemDose: resolved.item?.dose ?? "",
                    itemMissing: resolved.item == nil
                ))
            }
            if rows.isEmpty { continue }
            let note: String? = resolvedSlot == nil ? "计划中已不存在 · 短 ID \(Self.shortID(slotId))" : "计划已移除"
            groups.append(makeGroup(
                slotId: slotId, time: resolvedSlot?.localTime ?? "—",
                label: resolvedSlot?.label ?? "已移除时段 · \(Self.shortID(slotId))",
                note: note, rows: rows
            ))
        }

        // 当日说明（计划在该日之后被修改过）
        var planNote: String?
        if let dayEntry, let state, let current = state.plan {
            let currentDigest = state.planDigest
            if dayEntry.plan.planVersion != current.planVersion || dayEntry.planDigest != currentDigest {
                let when = MedicationDateMath.monthDayTime(
                    epochMs: dayEntry.savedAtEpochMs, offsetMin: dayEntry.savedUtcOffsetMin
                )
                planNote = "计划于 \(when) 修改（当时版本 v\(dayEntry.plan.planVersion)，当前版本 v\(current.planVersion)）"
            }
        }

        if groups.isEmpty {
            let noPlan = dayEntry == nil && eventsForDate.isEmpty
            let emptyTitle = noPlan ? "当日没有计划" : "当日没有记录"
            let emptyMessage: String
            if noPlan {
                emptyMessage = truncated
                    ? "更早的计划版本已清理，该日期没有可展示的计划与记录。"
                    : "该日期早于计划创建时间，没有计划时段与打卡记录；历史不会伪造“未记录”或“错过”。"
            } else {
                emptyMessage = "该日期没有计划时段或打卡事件。"
            }
            return HistoryDayModel(
                date: date, title: title,
                summaryText: noPlan ? "当日没有计划" : "无记录",
                isEmpty: true, emptyTitle: emptyTitle, emptyMessage: emptyMessage,
                planNote: nil, slotGroups: []
            )
        }

        let summary = daySummary(rows: groups.flatMap(\.items))
        return HistoryDayModel(
            date: date, title: title, summaryText: summary,
            isEmpty: false, emptyTitle: "", emptyMessage: "",
            planNote: planNote, slotGroups: groups
        )
    }

    private var canUseClockForDue: Bool {
        // 设备时间未确认/可疑时不判定“未到时”（无法信任设备时间）；未连接时用本机时钟。
        guard isConnected, connectedSupportsMedication == true else { return true }
        guard let outcome = effectiveOutcome else { return false }
        return outcome.timeValid && !outcome.timeSuspect
    }

    private func dayPlanEntry(date: String, state: MedicationDeviceState?) -> MedicationPlanHistoryEntry? {
        guard let state else { return nil }
        if let truncated = state.planHistoryTruncatedFromDate, date < truncated { return nil }
        let candidates = state.planHistory.filter { entry in
            MedicationDateMath.localDateOnly(
                epochMs: entry.savedAtEpochMs, offsetMin: entry.savedUtcOffsetMin
            ) <= date
        }
        return candidates.max { lhs, rhs in
            if lhs.savedAtEpochMs != rhs.savedAtEpochMs { return lhs.savedAtEpochMs < rhs.savedAtEpochMs }
            return lhs.plan.planVersion < rhs.plan.planVersion
        }
    }

    private struct ResolvedEvent {
        let slot: BuzzLinkMedicationSlot?
        let item: BuzzLinkMedicationItem?
    }

    /// 事件展示名称解析：先按事件时刻生效的计划版本；找不到则回退任意历史版本/当前计划；
    /// 全部版本都找不到时返回 nil（调用方显示短 ID，不伪造名称）。
    private func resolveEvent(_ event: BuzzLinkMedicationEvent, state: MedicationDeviceState?) -> ResolvedEvent {
        guard let state else { return ResolvedEvent(slot: nil, item: nil) }
        var orderedPlans: [BuzzLinkMedicationPlan] = []
        let effective = state.planHistory
            .filter { $0.savedAtEpochMs <= event.updatedAtEpochMs }
            .max { $0.savedAtEpochMs < $1.savedAtEpochMs }
        if let effective { orderedPlans.append(effective.plan) }
        orderedPlans.append(contentsOf: state.planHistory
            .sorted { $0.savedAtEpochMs > $1.savedAtEpochMs }
            .map(\.plan))
        if let current = state.plan { orderedPlans.append(current) }
        for plan in orderedPlans {
            if let slot = plan.slots.first(where: { $0.slotId == event.slotId }),
               let item = slot.items.first(where: { $0.itemId == event.itemId }) {
                return ResolvedEvent(slot: slot, item: item)
            }
        }
        for plan in orderedPlans {
            if let slot = plan.slots.first(where: { $0.slotId == event.slotId }) {
                return ResolvedEvent(slot: slot, item: nil)
            }
        }
        return ResolvedEvent(slot: nil, item: nil)
    }

    private func recordedRow(
        stored: StoredMedicationEvent,
        date: String,
        slotTime: String,
        slotLabel: String,
        itemName: String,
        itemDose: String,
        itemMissing: Bool = false
    ) -> HistoryItemRow {
        let event = stored.event
        let status: MedicationRowStatus
        let statusText: String
        let badgeKind: MedicationBadgeKind
        switch event.status {
        case .taken:
            status = .taken
            statusText = "已服用"
            badgeKind = .success
        case .skipped:
            status = .skipped
            statusText = "已跳过"
            badgeKind = .neutral
        case .missed:
            status = .missed
            statusText = event.auto ? "错过 · 自动" : "错过"
            badgeKind = .danger
        }
        let modified = MedicationDateMath.eventModifiedText(
            epochMs: event.updatedAtEpochMs, offsetMin: event.updatedUtcOffsetMin, today: maxDate
        )
        var meta = "修改于 \(modified) · 来源 \(event.origin == .device ? "设备" : "Studio")"
        if event.auto { meta += " · 自动记为错过" }
        if stored.localOnly || (event.origin == .studio && event.localDate < maxDate) {
            meta += " · 仅保存在本机历史"
        } else if stored.pendingPush {
            meta += " · 待同步"
        }
        if itemMissing {
            meta += " · 计划中已不存在"
        }
        return HistoryItemRow(
            id: "\(event.slotId)|\(event.itemId)|\(date)",
            slotId: event.slotId, itemId: event.itemId,
            slotTime: slotTime, slotLabel: slotLabel,
            name: itemName, dose: itemDose,
            status: status, statusText: statusText, badgeKind: badgeKind,
            metaText: meta,
            actionTitle: "回改", actionEnabled: true,
            originalStatus: event.status, originalAuto: event.auto
        )
    }

    private func unrecordedRow(
        date: String,
        slot: BuzzLinkMedicationSlot,
        item: BuzzLinkMedicationItem,
        notDue: Bool
    ) -> HistoryItemRow {
        HistoryItemRow(
            id: "\(slot.slotId)|\(item.itemId)|\(date)",
            slotId: slot.slotId, itemId: item.itemId,
            slotTime: slot.localTime, slotLabel: slot.label,
            name: item.name, dose: item.dose,
            status: notDue ? .notdue : .unrecorded,
            statusText: notDue ? "未到时" : "未记录",
            badgeKind: .neutral,
            metaText: notDue
                ? "未到时间 · 尚未记录"
                : "计划 \(slot.localTime) · 无打卡记录（不自动记为错过）",
            actionTitle: notDue ? nil : "补登",
            actionEnabled: !notDue,
            originalStatus: nil, originalAuto: false
        )
    }

    private func makeGroup(
        slotId: String,
        time: String,
        label: String,
        note: String?,
        rows: [HistoryItemRow]
    ) -> HistorySlotGroup {
        let aggregate = Self.aggregate(rows: rows)
        return HistorySlotGroup(
            slotId: slotId, time: time, label: label, note: note,
            aggregateText: aggregate.text, aggregateKind: aggregate.kind, items: rows
        )
    }

    static func aggregate(rows: [HistoryItemRow]) -> (text: String, kind: MedicationBadgeKind) {
        let statuses = rows.map(\.status)
        guard !statuses.isEmpty else { return ("", .neutral) }
        let total = statuses.count
        let finalCount = statuses.filter(\.isFinal).count
        let missedCount = statuses.filter { $0 == .missed }.count
        if finalCount == total {
            if missedCount == total { return ("错过", .danger) }
            if missedCount > 0 { return ("含错过（\(finalCount)/\(total)）", .danger) }
            if statuses.allSatisfy({ $0 == .taken }) { return ("已服用", .success) }
            if statuses.allSatisfy({ $0 == .skipped }) { return ("已跳过", .success) }
            return ("部分记录（\(finalCount)/\(total)）", .warning)
        }
        if finalCount > 0 {
            return ("部分记录（\(finalCount)/\(total)）", missedCount > 0 ? .danger : .warning)
        }
        if statuses.contains(where: { $0 == .notdue }) { return ("未到时", .neutral) }
        return ("未记录", .neutral)
    }

    private func daySummary(rows: [HistoryItemRow]) -> String {
        var taken = 0, skipped = 0, missed = 0, unrecorded = 0
        for row in rows {
            switch row.status {
            case .taken: taken += 1
            case .skipped: skipped += 1
            case .missed: missed += 1
            case .unrecorded: unrecorded += 1
            case .notdue: break
            }
        }
        var parts: [String] = []
        if taken > 0 { parts.append("已服用 \(taken)") }
        if skipped > 0 { parts.append("已跳过 \(skipped)") }
        if missed > 0 { parts.append("错过 \(missed)") }
        if unrecorded > 0 { parts.append("未记录 \(unrecorded)") }
        return parts.isEmpty ? "无记录" : parts.joined(separator: " · ")
    }

    // MARK: - 补登／回改

    func openAction(date: String, group: HistorySlotGroup, row: HistoryItemRow) {
        guard targetDeviceState != nil, date <= maxDate, row.actionEnabled else { return }
        pendingAction = MedicationActionRequest(
            date: date, slotId: row.slotId, itemId: row.itemId,
            slotTime: row.slotTime, slotLabel: row.slotLabel,
            itemName: row.name, itemDose: row.dose,
            originalStatus: row.originalStatus, originalAuto: row.originalAuto
        )
        actionTarget = row.originalStatus == .taken ? .skipped : .taken
        flash = nil
        operationError = nil
    }

    func setActionTarget(_ status: BuzzLinkMedStatus) {
        guard status == .taken || status == .skipped else { return }
        actionTarget = status
    }

    func cancelAction() {
        if let action = pendingAction {
            historyMode = .day
            selectedDate = min(action.date, maxDate)
        }
        pendingAction = nil
    }

    func confirmAction() async {
        guard let action = pendingAction, let deviceID = targetDeviceID else { return }
        let target = actionTarget
        let now = Date()
        let epochMs = Int64(now.timeIntervalSince1970 * 1000)
        let offset = TimeZone.current.secondsFromGMT(for: now) / 60
        let deviceToday = deviceLocalDate
        let past = action.date < (deviceToday ?? MedicationDateMath.localTodayString())
        isBusy = true
        defer { isBusy = false }
        do {
            _ = try await deviceViewModel.medicationStore.recordLocalEdit(
                deviceID: deviceID, localDate: action.date, slotId: action.slotId, itemId: action.itemId,
                status: target, nowMs: epochMs, offsetMin: offset, deviceToday: deviceToday
            )
            pendingAction = nil
            historyMode = .day
            selectedDate = action.date
            await reload()
            operationError = nil
            flash = past ? "已保存到本机历史（过去日期不下发设备）" : "已保存，待连接设备时同步"
            if isConnected && connectedSupportsMedication == true {
                deviceViewModel.refreshForMedication()
            }
        } catch {
            operationError = "保存失败，请稍后重试。"
        }
    }

    // MARK: - 冲突处理

    func requestConflictAction(_ action: MedicationConflictAction) {
        conflictPrompt = action
        operationError = nil
    }

    func cancelConflictAction() {
        conflictPrompt = nil
    }

    func dismissConflict() {
        dismissedConflictKey = conflictKey
    }

    func reopenConflict() {
        dismissedConflictKey = nil
    }

    func confirmConflictAction() async {
        guard let action = conflictPrompt else { return }
        conflictPrompt = nil
        guard let conflict = activeConflict,
              let deviceID = effectiveOutcome?.deviceID ?? connectedSupportedDeviceID else { return }
        isBusy = true
        conflictResolutionInFlight = true
        defer { isBusy = false }
        do {
            switch action {
            case .adopt:
                guard let snapshot = conflict.devicePlan else {
                    operationError = "未能读取设备计划，请重试。"
                    return
                }
                let oldVersion = conflict.localPlan?.planVersion
                let adopted = try await deviceViewModel.medicationSync.adoptDevicePlan(
                    deviceID: deviceID, snapshot: snapshot
                )
                dismissedConflictKey = nil
                await reload()
                operationError = nil
                if let oldVersion, adopted != nil {
                    flash = "已采用设备计划 v\(snapshot.planVersion)：本机原 v\(oldVersion) 已替换并记入计划版本历史"
                } else if adopted != nil {
                    flash = "已采用设备计划 v\(snapshot.planVersion)"
                } else {
                    flash = "设备当前没有计划，已清空本机计划"
                }
                deviceViewModel.refreshForMedication()
            case .overwrite:
                let deviceVersion = conflict.deviceVersion
                let result = try await deviceViewModel.medicationSync.overwriteDevicePlan(deviceID: deviceID)
                dismissedConflictKey = nil
                await reload()
                operationError = nil
                flash = "已以本机计划覆盖设备（v\(result.planVersion)）：设备原 v\(deviceVersion) 计划已丢弃"
                deviceViewModel.refreshForMedication()
            }
        } catch {
            conflictResolutionInFlight = false
            operationError = "处理冲突失败：\(Self.userMessage(for: error))。请保持设备连接后重试。"
        }
    }

    // MARK: - 清除本机数据

    var clearDialogModel: MedicationClearDialogModel {
        let state = targetDeviceState
        let today = deviceLocalDate ?? MedicationDateMath.localTodayString()
        let deviceLabel: String = {
            if case .device(let id) = resolvedTarget {
                if let name = state?.deviceName, !name.isEmpty { return "\(name)（\(id)）" }
                return id
            }
            return "尚未绑定设备"
        }()
        let message: String
        if case .device = resolvedTarget {
            message = "将删除这台 Mac 上当前设备（\(deviceLabel)）的用药计划、打卡历史与同步游标，用于隐私清理或重新开始。"
        } else {
            message = "将删除这台 Mac 上尚未绑定设备的用药草稿，用于隐私清理或重新开始。"
        }
        let pendingEvents = state?.events.filter(\.pendingPush) ?? []
        let pendingPlan = (state?.planPendingPush ?? false) ? 1 : 0
        let pastCount = pendingEvents.filter { $0.event.localDate < today }.count
        var bullets = ["不会清除设备上的计划和打卡记录"]
        if !pendingEvents.isEmpty {
            if pastCount > 0 {
                bullets.append("\(pendingEvents.count) 条尚未同步的记录将丢失（含 \(pastCount) 条过去日期的补登）")
            } else {
                bullets.append("\(pendingEvents.count) 条尚未同步的记录将丢失")
            }
        }
        if pendingPlan > 0 {
            bullets.append("1 个尚未同步的计划修改将丢失")
        }
        bullets.append("清除后再次连接会从设备重新导入计划与设备仍保留的记录")
        bullets.append("不会影响录音库、转写或 AI 纪要配置")
        let clearOneTitle: String
        if case .device = resolvedTarget {
            clearOneTitle = "清除当前设备数据"
        } else {
            clearOneTitle = boundDeviceCount == 0 ? "清除草稿数据" : "清除当前设备数据"
        }
        let canClearOne: Bool = {
            if case .device = resolvedTarget { return true }
            return boundDeviceCount == 0
        }()
        return MedicationClearDialogModel(
            title: "清除本机用药数据？",
            message: message,
            bullets: bullets,
            clearOneTitle: clearOneTitle,
            canClearOne: canClearOne,
            canClearAll: boundDeviceCount > 0 || draft != nil
        )
    }

    func openClearDialog() {
        clearDialogVisible = true
        operationError = nil
    }

    func cancelClearDialog() {
        clearDialogVisible = false
    }

    func confirmClear(allDevices: Bool) async {
        guard currentPlan != nil || draft != nil || !deviceStates.isEmpty else {
            clearDialogVisible = false
            return
        }
        let store = deviceViewModel.medicationStore
        isBusy = true
        defer { isBusy = false }
        do {
            if allDevices {
                try await store.clearAll()
            } else if case .device(let id) = resolvedTarget {
                try await store.clearDevice(id)
            } else if boundDeviceCount == 0 {
                try await store.clearAll()
            }
            clearDialogVisible = false
            await reload()
            operationError = nil
            flash = allDevices ? "已清除全部设备的本机用药数据" : "已清除当前设备的本机用药数据"
        } catch {
            operationError = "清除失败，请稍后重试。"
        }
    }

    // MARK: - 计划同步动作

    func syncNow() {
        guard isConnected, connectedSupportsMedication == true, !isListing else { return }
        operationError = nil
        deviceViewModel.refreshForMedication()
    }

    // MARK: - 计划编辑器

    var editorSlot: EditableMedicationSlot? {
        guard let editor else { return nil }
        return editor.slots.first { $0.slotId == editor.editingSlotID }
    }

    var editorSlotIndex: Int? {
        guard let editor else { return nil }
        return editor.slots.firstIndex { $0.slotId == editor.editingSlotID }
    }

    var editorErrors: MedicationEditorErrors {
        guard let editor else { return MedicationEditorErrors() }
        return Self.evaluateEditorErrors(session: editor, nextVersion: currentPlanVersion + 1)
    }

    var editorValidationBanner: String? {
        guard let editor, editor.attemptedSave else { return nil }
        let errors = editorErrors
        guard errors.hasIssues else { return nil }
        if errors.hasLengthOverflow || errors.sizeError != nil {
            return "有内容超出长度限制，未保存。请缩短标红的内容后再保存。"
        }
        return "有内容不符合要求，未保存。请按标红提示修改后再保存。"
    }

    var editorVersionPreview: String {
        if currentPlan == nil { return "新建计划" }
        let version = currentPlanVersion
        return "v\(version) → v\(version + 1)"
    }

    var canDeleteEditorSlot: Bool {
        guard let editor else { return false }
        return !editor.isNew && editor.slots.count > 1
    }

    var canAddEditorItem: Bool {
        (editorSlot?.items.count ?? 4) < 4
    }

    var editorSlotLimitReached: Bool {
        (currentPlan?.slots.count ?? 0) >= 6
    }

    func startEditingSlot(at index: Int) {
        guard let plan = currentPlan, plan.slots.indices.contains(index) else { return }
        startEditingSlot(plan.slots[index])
    }

    func startEditingSlot(_ slot: BuzzLinkMedicationSlot) {
        guard editor == nil else { return }
        var slots = (currentPlan?.slots ?? []).map(Self.editableSlot(from:))
        if !slots.contains(where: { $0.slotId == slot.slotId }) {
            slots.append(Self.editableSlot(from: slot))
        }
        editor = MedicationEditorSession(
            slots: slots, editingSlotID: slot.slotId, isNew: false
        )
        flash = nil
        operationError = nil
    }

    func startAddingSlot() {
        guard editor == nil else { return }
        let existing = currentPlan?.slots ?? []
        guard existing.count < 6 else { return }
        var slots = existing.map(Self.editableSlot(from:))
        let newSlot = Self.makeNewSlot(suggestedMinutes: Self.suggestedMinutes(for: existing))
        slots.append(newSlot)
        editor = MedicationEditorSession(
            slots: slots, editingSlotID: newSlot.slotId, isNew: true
        )
        flash = nil
        operationError = nil
    }

    func cancelEditing() {
        editor = nil
    }

    func updateEditorLabel(_ text: String) {
        mutateEditingSlot { $0.label = text }
    }

    func updateEditorTime(minutes: Int) {
        mutateEditingSlot { $0.minutes = min(max(minutes, 0), 23 * 60 + 59) }
    }

    func toggleEditorDay(bit: Int) {
        guard (0..<7).contains(bit) else { return }
        mutateEditingSlot { $0.daysMask ^= (1 << bit) }
    }

    func setEditorEnabled(_ enabled: Bool) {
        mutateEditingSlot { $0.enabled = enabled }
    }

    func updateEditorItemName(at index: Int, _ text: String) {
        mutateEditingSlot { slot in
            guard slot.items.indices.contains(index) else { return }
            slot.items[index].name = text
        }
    }

    func updateEditorItemDose(at index: Int, _ text: String) {
        mutateEditingSlot { slot in
            guard slot.items.indices.contains(index) else { return }
            slot.items[index].dose = text
        }
    }

    func addEditorItem() {
        mutateEditingSlot { slot in
            guard slot.items.count < 4 else { return }
            slot.items.append(EditableMedicationItem(itemId: Self.newID(), name: "", dose: ""))
        }
    }

    func deleteEditorItem(at index: Int) {
        mutateEditingSlot { slot in
            guard slot.items.indices.contains(index) else { return }
            slot.items.remove(at: index)
        }
    }

    func moveEditorSlot(id: String, direction: Int) {
        guard var session = editor,
              let index = session.slots.firstIndex(where: { $0.slotId == id }) else { return }
        let target = index + direction
        guard session.slots.indices.contains(target) else { return }
        session.slots.swapAt(index, target)
        editor = session
    }

    private func mutateEditingSlot(_ body: (inout EditableMedicationSlot) -> Void) {
        guard var session = editor,
              let index = session.slots.firstIndex(where: { $0.slotId == session.editingSlotID }) else { return }
        body(&session.slots[index])
        editor = session
    }

    func saveEditor() async {
        guard let session = editor else { return }
        let errors = Self.evaluateEditorErrors(session: session, nextVersion: currentPlanVersion + 1)
        if errors.hasIssues {
            editor?.attemptedSave = true
            return
        }
        let modelSlots = session.slots.map(Self.modelSlot(from:))
        let deviceIDForSave: String? = {
            if case .device(let id) = resolvedTarget, deviceStates[id] != nil { return id }
            return nil
        }()
        let now = Date()
        let epochMs = Int64(now.timeIntervalSince1970 * 1000)
        let offset = TimeZone.current.secondsFromGMT(for: now) / 60
        isBusy = true
        defer { isBusy = false }
        do {
            let saved = try await deviceViewModel.medicationStore.savePlan(
                deviceID: deviceIDForSave, slots: modelSlots, nowMs: epochMs, offsetMin: offset
            )
            editor = nil
            await reload()
            operationError = nil
            if deviceIDForSave != nil && isConnected && connectedSupportsMedication == true {
                flash = "已保存计划 v\(saved.planVersion)，正在同步到设备"
                deviceViewModel.refreshForMedication()
            } else if deviceIDForSave == nil && draft != nil {
                flash = "已保存草稿计划 v\(saved.planVersion)，连接 2.16 后自动同步"
            } else {
                flash = "已保存计划 v\(saved.planVersion)"
            }
        } catch {
            editor?.attemptedSave = true
            operationError = "保存失败：本机数据未能写入，请检查磁盘空间后重试。"
        }
    }

    func deleteEditingSlot() async {
        guard var session = editor, !session.isNew, session.slots.count > 1 else { return }
        session.slots.removeAll { $0.slotId == session.editingSlotID }
        let modelSlots = session.slots.map(Self.modelSlot(from:))
        let deviceIDForSave: String? = {
            if case .device(let id) = resolvedTarget, deviceStates[id] != nil { return id }
            return nil
        }()
        let now = Date()
        let epochMs = Int64(now.timeIntervalSince1970 * 1000)
        let offset = TimeZone.current.secondsFromGMT(for: now) / 60
        isBusy = true
        defer { isBusy = false }
        do {
            let saved = try await deviceViewModel.medicationStore.savePlan(
                deviceID: deviceIDForSave, slots: modelSlots, nowMs: epochMs, offsetMin: offset
            )
            editor = nil
            await reload()
            operationError = nil
            if deviceIDForSave != nil && isConnected && connectedSupportsMedication == true {
                flash = "已删除时段并保存计划 v\(saved.planVersion)，正在同步到设备"
                deviceViewModel.refreshForMedication()
            } else {
                flash = "已删除时段并保存计划 v\(saved.planVersion)"
            }
        } catch {
            operationError = "保存失败：本机数据未能写入，请检查磁盘空间后重试。"
        }
    }

    // MARK: - 编辑器校验与转换

    static func evaluateEditorErrors(session: MedicationEditorSession, nextVersion: UInt32) -> MedicationEditorErrors {
        var errors = MedicationEditorErrors()
        errors.totalBytes = canonicalByteCount(planVersion: nextVersion, slots: session.slots)
        if session.slots.count > 6 {
            errors.slotCountError = "最多 6 个时段"
        }
        guard let slot = session.slots.first(where: { $0.slotId == session.editingSlotID }) else {
            return errors
        }
        let labelBytes = slot.label.utf8.count
        if labelBytes > 24 {
            errors.labelError = "过长，请缩短"
            errors.hasLengthOverflow = true
        } else if containsControlCharacter(slot.label) {
            errors.labelError = "包含不可用字符"
        } else if slot.label.trimmingCharacters(in: CharacterSet(charactersIn: " \t\r\n")).isEmpty {
            errors.labelError = "请填写时段名称"
        }
        if slot.daysMask == 0 {
            errors.daysError = "至少选择一天"
        }
        if slot.items.isEmpty {
            errors.itemsError = "至少添加 1 种药"
        } else if slot.items.count > 4 {
            errors.itemsError = "最多 4 种药"
        }
        var overflow = false
        var nameErrors: [String?] = []
        var doseErrors: [String?] = []
        for item in slot.items {
            if item.name.utf8.count > 32 {
                overflow = true
                nameErrors.append("过长，请缩短")
            } else if containsControlCharacter(item.name) {
                nameErrors.append("包含不可用字符")
            } else if item.name.trimmingCharacters(in: CharacterSet(charactersIn: " \t\r\n")).isEmpty {
                nameErrors.append("请填写药品名")
            } else {
                nameErrors.append(nil)
            }
            if item.dose.utf8.count > 16 {
                overflow = true
                doseErrors.append("过长，请缩短")
            } else if containsControlCharacter(item.dose) {
                doseErrors.append("包含不可用字符")
            } else {
                doseErrors.append(nil)
            }
        }
        errors.itemNameErrors = nameErrors
        errors.itemDoseErrors = doseErrors
        if overflow { errors.hasLengthOverflow = true }
        if errors.totalBytes > BuzzLinkConstants.medicationPlanMaxJSONBytes {
            errors.sizeError = "计划内容过长，请缩短后再保存"
            errors.hasLengthOverflow = true
        }
        return errors
    }

    static func containsControlCharacter(_ text: String) -> Bool {
        text.utf8.contains { $0 < 0x20 || $0 == 0x7F }
    }

    static func utf8ByteCount(_ text: String) -> Int { text.utf8.count }

    static func editableSlot(from slot: BuzzLinkMedicationSlot) -> EditableMedicationSlot {
        EditableMedicationSlot(
            slotId: slot.slotId,
            label: slot.label,
            minutes: EditableMedicationSlot.minutes(fromLocalTime: slot.localTime),
            daysMask: slot.daysMask,
            enabled: slot.enabled,
            items: slot.items.map { EditableMedicationItem(itemId: $0.itemId, name: $0.name, dose: $0.dose) }
        )
    }

    static func modelSlot(from slot: EditableMedicationSlot) -> BuzzLinkMedicationSlot {
        BuzzLinkMedicationSlot(
            slotId: slot.slotId,
            label: slot.label,
            localTime: slot.localTime,
            daysMask: slot.daysMask,
            enabled: slot.enabled,
            items: slot.items.map {
                BuzzLinkMedicationItem(itemId: $0.itemId, name: $0.name, dose: $0.dose)
            }
        )
    }

    static func makeNewSlot(suggestedMinutes: Int) -> EditableMedicationSlot {
        EditableMedicationSlot(
            slotId: newID(),
            label: "",
            minutes: suggestedMinutes,
            daysMask: 0x7F,
            enabled: true,
            items: [EditableMedicationItem(itemId: newID(), name: "", dose: "")]
        )
    }

    private static func suggestedMinutes(for existing: [BuzzLinkMedicationSlot]) -> Int {
        let used = Set(existing.map { EditableMedicationSlot.minutes(fromLocalTime: $0.localTime) })
        for candidate in stride(from: 8 * 60, through: 21 * 60, by: 60) where !used.contains(candidate) {
            return candidate
        }
        return 8 * 60
    }

    private static func newID() -> String {
        UUID().uuidString.replacingOccurrences(of: "-", with: "").lowercased()
    }

    /// 规范 JSON 字节数（与 `BuzzLinkMedicationPlan.canonicalJSONData()` 同构，但允许未通过校验的编辑中内容）。
    static func canonicalByteCount(planVersion: UInt32, slots: [EditableMedicationSlot]) -> Int {
        var out = Data()
        out.append(contentsOf: "{\"planVersion\":".utf8)
        out.append(contentsOf: String(planVersion).utf8)
        out.append(contentsOf: ",\"slots\":[".utf8)
        for (slotIndex, slot) in slots.enumerated() {
            if slotIndex > 0 { out.append(0x2C) }
            out.append(contentsOf: "{\"slotId\":".utf8)
            appendJSONString(slot.slotId, to: &out)
            out.append(contentsOf: ",\"label\":".utf8)
            appendJSONString(slot.label, to: &out)
            out.append(contentsOf: ",\"localTime\":".utf8)
            appendJSONString(slot.localTime, to: &out)
            out.append(contentsOf: ",\"daysMask\":".utf8)
            out.append(contentsOf: String(slot.daysMask).utf8)
            out.append(contentsOf: ",\"enabled\":".utf8)
            out.append(contentsOf: (slot.enabled ? "true" : "false").utf8)
            out.append(contentsOf: ",\"items\":[".utf8)
            for (itemIndex, item) in slot.items.enumerated() {
                if itemIndex > 0 { out.append(0x2C) }
                out.append(contentsOf: "{\"itemId\":".utf8)
                appendJSONString(item.itemId, to: &out)
                out.append(contentsOf: ",\"name\":".utf8)
                appendJSONString(item.name, to: &out)
                out.append(contentsOf: ",\"dose\":".utf8)
                appendJSONString(item.dose, to: &out)
                out.append(0x7D)
            }
            out.append(contentsOf: "]}".utf8)
        }
        out.append(contentsOf: "]}".utf8)
        return out.count
    }

    private static func appendJSONString(_ value: String, to out: inout Data) {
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
                out.append(contentsOf: String(format: "\\u%04x", Int(byte)).utf8)
            default: out.append(byte)
            }
        }
        out.append(0x22)
    }

    // MARK: - 小工具

    static func shortID(_ value: String) -> String {
        String(value.prefix(8))
    }

    static func eventOrder(_ lhs: BuzzLinkMedicationEvent, _ rhs: BuzzLinkMedicationEvent) -> Bool {
        if lhs.updatedAtEpochMs != rhs.updatedAtEpochMs {
            return lhs.updatedAtEpochMs < rhs.updatedAtEpochMs
        }
        return lhs.eventId < rhs.eventId
    }

    static func slotMinutes(_ localTime: String) -> Int {
        EditableMedicationSlot.minutes(fromLocalTime: localTime)
    }

    var deviceStatusText: String {
        if !isConnected {
            return deviceSnapshot.state == .connecting ? "正在连接设备…" : "未连接设备"
        }
        let name = connectedDeviceName ?? "已连接设备"
        if isUnsupportedDevice { return "\(name) · 已连接" }
        if isListing { return "\(name) · 已连接 · 同步中" }
        if activeConflict != nil { return "\(name) · 已连接" }
        return "\(name) · 已连接"
    }

    var deviceStatusKind: MedicationBadgeKind {
        if !isConnected { return .neutral }
        if isUnsupportedDevice || activeConflict != nil { return .warning }
        if let error = effectiveOutcome?.errorMessage, !error.isEmpty { return .danger }
        if isListing { return .warning }
        return .success
    }

    var pageSubtitle: String {
        if isUnsupportedDevice {
            return "当前设备不支持用药提醒；本机计划与历史仍可查看和编辑。"
        }
        if currentPlan == nil && !isConnected && !hasAnyDeviceData {
            return "先在本机准备用药计划，连接 2.16 后自动同步。"
        }
        return "管理时段、药品与历史；连接 2.16 后自动对账。"
    }

    static func friendlySyncError(_ raw: String) -> String {
        let lower = raw.lowercased()
        if raw.contains("4500") || lower.contains("storage") || raw.contains("保存失败") || raw.contains("存储") {
            return "设备保存失败：原计划仍然有效，本机修改已保留。请检查设备后重试。"
        }
        if raw.contains("超时") || lower.contains("timeout") {
            return "设备未响应：本机修改已保留，请保持设备连接后重试。"
        }
        if raw.contains("4601") || raw.contains("冲突") {
            return "计划版本冲突：已停止下发，请重新同步后处理。"
        }
        return "同步失败：本机修改已保留，请稍后重试。"
    }

    static func userMessage(for error: Error) -> String {
        if let link = error as? BuzzLinkError {
            switch link {
            case .storage: return "设备保存失败，原计划仍然有效"
            case .commandTimeout: return "设备未响应"
            case .busy: return "设备忙，请稍后重试"
            case .disconnected, .notConnected: return "设备已断开"
            case .planVersionConflict: return "计划版本已变化，请重新同步"
            default: return "操作未完成"
            }
        }
        if let storeError = error as? MedicationStoreError {
            switch storeError {
            case .writeFailed: return "本机保存失败"
            default: return "本机用药数据异常"
            }
        }
        return "操作未完成"
    }
}

// MARK: - 日期时间工具

enum MedicationDateMath {

    static func calendar(offsetMin: Int) -> Calendar {
        var calendar = Calendar(identifier: .gregorian)
        let clamped = min(max(offsetMin, -720), 840)
        calendar.timeZone = TimeZone(secondsFromGMT: clamped * 60) ?? TimeZone(identifier: "UTC")!
        return calendar
    }

    static func localTodayString(now: Date = Date()) -> String {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = .current
        let c = calendar.dateComponents([.year, .month, .day], from: now)
        return String(format: "%04d-%02d-%02d", c.year ?? 1970, c.month ?? 1, c.day ?? 1)
    }

    static func localMinutesNow(now: Date = Date()) -> Int {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = .current
        let c = calendar.dateComponents([.hour, .minute], from: now)
        return (c.hour ?? 0) * 60 + (c.minute ?? 0)
    }

    static func parseDate(_ value: String) -> Date? {
        let parts = value.split(separator: "-")
        guard parts.count == 3, let year = Int(parts[0]), let month = Int(parts[1]), let day = Int(parts[2]) else {
            return nil
        }
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = .current
        var components = DateComponents()
        components.year = year
        components.month = month
        components.day = day
        components.hour = 12
        return calendar.date(from: components)
    }

    static func string(from date: Date) -> String {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = .current
        let c = calendar.dateComponents([.year, .month, .day], from: date)
        return String(format: "%04d-%02d-%02d", c.year ?? 1970, c.month ?? 1, c.day ?? 1)
    }

    static func addDays(_ value: String, _ delta: Int) -> String {
        guard let date = parseDate(value) else { return value }
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = .current
        guard let next = calendar.date(byAdding: .day, value: delta, to: date) else { return value }
        return string(from: next)
    }

    /// 0 = 周一 … 6 = 周日（与 daysMask bit0=周一 对齐）。
    static func weekdayIndex(_ value: String) -> Int {
        guard let date = parseDate(value) else { return 0 }
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = .current
        let weekday = calendar.component(.weekday, from: date) // 1 = 周日 … 7 = 周六
        return (weekday + 5) % 7
    }

    static func weekdayChinese(_ value: String) -> String {
        let names = ["一", "二", "三", "四", "五", "六", "日"]
        return "周" + names[weekdayIndex(value)]
    }

    static func dayTitle(_ date: String, today: String) -> String {
        let short = String(date.dropFirst(5))
        var title = "\(short) · \(weekdayChinese(date))"
        if date == today {
            title += " · 今天"
        } else if date == addDays(today, -1) {
            title += " · 昨天"
        }
        return title
    }

    static func localDateOnly(epochMs: Int64, offsetMin: Int) -> String {
        let c = components(epochMs: epochMs, offsetMin: offsetMin)
        return String(format: "%04d-%02d-%02d", c.year, c.month, c.day)
    }

    static func monthDayTime(epochMs: Int64, offsetMin: Int) -> String {
        let c = components(epochMs: epochMs, offsetMin: offsetMin)
        return String(format: "%02d-%02d %02d:%02d", c.month, c.day, c.hour, c.minute)
    }

    static func eventModifiedText(epochMs: Int64, offsetMin: Int, today: String) -> String {
        let c = components(epochMs: epochMs, offsetMin: offsetMin)
        let date = String(format: "%04d-%02d-%02d", c.year, c.month, c.day)
        if date == today {
            return String(format: "今天 %02d:%02d", c.hour, c.minute)
        }
        return String(format: "%02d-%02d %02d:%02d", c.month, c.day, c.hour, c.minute)
    }

    private static func components(epochMs: Int64, offsetMin: Int) -> (year: Int, month: Int, day: Int, hour: Int, minute: Int) {
        let calendar = calendar(offsetMin: offsetMin)
        let date = Date(timeIntervalSince1970: Double(epochMs) / 1000)
        let c = calendar.dateComponents([.year, .month, .day, .hour, .minute], from: date)
        return (c.year ?? 1970, c.month ?? 1, c.day ?? 1, c.hour ?? 0, c.minute ?? 0)
    }

    /// 星期掩码中文描述（bit0=周一）。
    static func daysText(_ daysMask: Int) -> String {
        let mask = daysMask & 0x7F
        if mask == 0x7F { return "每天" }
        if mask == 0b001_1111 { return "周一至周五" }
        if mask == 0b110_0000 { return "周末" }
        let names = ["一", "二", "三", "四", "五", "六", "日"]
        let selected = (0..<7).filter { (mask & (1 << $0)) != 0 }.map { "周" + names[$0] }
        return selected.isEmpty ? "未选择" : selected.joined(separator: "、")
    }
}
