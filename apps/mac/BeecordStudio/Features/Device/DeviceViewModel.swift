import AppKit
import BuzzLink
import BuzzLinkCore
import BuzzLinkSync
import Foundation
import os

/// 设备页视图模型（T5 阶段 C）：装配 transport/client/SyncEngine，消费快照与
/// 事件流驱动 UI；权限面罩只在 BLE 模式出现（loopback 完全不触 CB 栈）。
///
/// 线程模型：@MainActor；两个流消费 Task 随 VM 生命周期（deinit 取消），
/// engine 为 actor，快照/事件均为 Sendable 值。
@MainActor
@Observable
final class DeviceViewModel {

    /// 权限面罩原因（蓝牙未授权 / 蓝牙未开启）。
    enum PermissionReason: Equatable {
        case bluetoothDenied
        case bluetoothOff

        var title: String {
            switch self {
            case .bluetoothDenied: "没有蓝牙访问权限"
            case .bluetoothOff: "蓝牙未开启"
            }
        }

        var message: String {
            switch self {
            case .bluetoothDenied: "Beecord Studio 需要蓝牙权限才能连接录音设备。"
            case .bluetoothOff: "请在系统设置中打开蓝牙后重试。"
            }
        }
    }

    /// 引擎快照（流驱动；初始值不回放，由 VM 自建同形初值）
    private(set) var snapshot: SyncSnapshot
    /// 下载／删除共用的文件行勾选集；下载中行不可选。
    private(set) var selectedIDs: Set<String> = []
    /// 独立设备删除确认上下文；与录音库删除状态无关。
    private(set) var pendingDeleteIDs: [String]?
    /// 非 nil = 显示蓝牙权限面罩
    private(set) var permissionOverlay: PermissionReason?

    /// 当前实际使用的传输方式（启动或运行时重建时确定；不直接读取可变的设置值）。
    let activeTransportMode: TransportMode

    let settings: SettingsModel

    /// T7 帧旁听数据源（协议控制台订阅其 events；装配点 = init 的 tap 包装）
    let frameTap: FrameTapTransport

    private let client: BuzzLinkClient
    let firmwareController: FirmwareUpdateController
    /// 用药提醒本地存储与对账服务（用时页共用；W1 T4.2/T4.3）。
    let medicationStore: MedicationStore
    let medicationSync: MedicationSync

    private let appModel: AppModel
    private let activityCoordinator: AppActivityCoordinator
    nonisolated private let engine: SyncEngine
    private let logger = Logger(subsystem: "com.beeuc.beecord.studio", category: "device")

    /// 流消费句柄：nonisolated，VM 释放时统一取消（@Observable 不允许 nonisolated 可变存储）
    nonisolated private let consumption: ConsumptionHandle

    private var didAutoConnect = false
    private var syncActivityToken: UUID?
    private var firmwareActivityToken: UUID?
    /// 首轮自动连接（失败时 loopback 模式不弹错误 toast，避免日常空转噪音）
    private var isAutoConnectAttempt = false

    init(
        appModel: AppModel,
        settings: SettingsModel,
        activityCoordinator: AppActivityCoordinator = AppActivityCoordinator()
    ) {
        self.appModel = appModel
        self.settings = settings
        self.activityCoordinator = activityCoordinator
        self.snapshot = SyncSnapshot(
            state: .idle, rows: [], progress: nil, deviceInfo: nil, isStorageNearlyFull: false
        )
        // transport 工厂：loopback / BLE（P0 单设备直连）；生效值由设置统一解析
        // （未保存偏好时 Debug 默认 loopback、Release 默认 BLE，见 TransportModeDefault）
        let transportMode = settings.transportModeValue
        self.activeTransportMode = transportMode
        let baseTransport: any BuzzLinkTransport
        switch transportMode {
        case .ble:
            baseTransport = BLETransport()
        case .loopback:
            baseTransport = LoopbackTransport()
        }
        LaunchTrace.mark("deviceVM.transport.\(transportMode.rawValue)")
        logger.info("设备传输层已初始化：\(transportMode.rawValue, privacy: .public)")
        // T7 编辑点①：包 tap 装饰器——控制台帧旁听数据源；同步路径仅 copy + 增量重组
        // （FrameTapTransport 头注释），BLE/loopback 行为一致。
        let tap = FrameTapTransport(wrapping: baseTransport)
        self.frameTap = tap
        let client = BuzzLinkClient(transport: tap)
        self.client = client
        self.firmwareController = FirmwareUpdateController(client: client)
        let store = FileLibraryStore(rootURL: Self.makeLibraryRoot(settings: settings, appModel: appModel))
        let config = SyncConfig(autoSyncEnabled: settings.autoSyncEnabled)
        let medicationStore = MedicationStore(
            fileURL: LaunchOptions.medicationStorePath.map { URL(fileURLWithPath: $0) }
        )
        let medicationSync = MedicationSync(client: client, store: medicationStore)
        self.medicationStore = medicationStore
        self.medicationSync = medicationSync
        let engine = SyncEngine(
            client: client, store: store, config: config, medicationSync: medicationSync
        )
        self.engine = engine
        firmwareController.onBegin = { [engine] in
            await engine.cancelSync()
        }
        firmwareController.onReconnect = { [engine] in
            await engine.connectForFirmware()
        }
        let consumption = ConsumptionHandle()
        self.consumption = consumption
        consumption.add(makeSnapshotTask(engine: engine))
        consumption.add(makeEventTask(engine: engine))
        firmwareController.onActiveChange = { [weak self, engine, settings] active in
            if let self {
                self.activityCoordinator.reconcile(&self.firmwareActivityToken, active: active, kind: .deviceFirmware)
            }
            Task {
                await engine.setFirmwareActive(active)
                await engine.setAutoSyncEnabled(!active && settings.autoSyncEnabled)
            }
        }
        LaunchTrace.mark("deviceVM.init")
    }

    deinit {
        consumption.cancelAll()
    }

    /// 快照流消费（nonisolated：闭包内经 await 回主 actor）
    private nonisolated func makeSnapshotTask(engine: SyncEngine) -> Task<Void, Never> {
        Task { [weak self] in
            for await latest in engine.snapshots {
                guard let self else { return }
                await self.applySnapshot(latest)
            }
        }
    }

    /// 事件流消费（toast 触发）
    private nonisolated func makeEventTask(engine: SyncEngine) -> Task<Void, Never> {
        Task { [weak self] in
            for await event in engine.events {
                guard let self else { return }
                await self.handleEvent(event)
            }
        }
    }

    // MARK: - 派生状态

    /// 是否已连接（含连接后流程中的各态）
    var isConnected: Bool {
        switch snapshot.state {
        case .idle, .connecting:
            return false
        default:
            return true
        }
    }

    /// 除下载中以外的全部状态均可勾选，包括 Mac 副本已校验行。
    var selectableRows: [DeviceFileRow] {
        snapshot.rows.filter { !$0.status.isDownloading }
    }

    var canEditSelection: Bool {
        (snapshot.state == .ready || isFailedState) && !firmwareController.isActive
    }

    var canRefresh: Bool { canEditSelection }

    var isOperationBusy: Bool {
        isConnected && !canEditSelection
    }

    var isSelectAll: Bool {
        let selectable = selectableRows
        return !selectable.isEmpty && selectable.allSatisfy { selectedIDs.contains($0.id) }
    }

    var selectedRows: [DeviceFileRow] {
        snapshot.rows.filter { selectedIDs.contains($0.id) && !$0.status.isDownloading }
    }

    var downloadableIDs: [String] {
        selectedRows.filter { $0.status != .verified }.map(\.id)
    }

    var deletableIDs: [String] { selectedRows.map(\.id) }

    var downloadButtonTitle: String { "下载所选（\(downloadableIDs.count)）" }
    var deleteButtonTitle: String { "删除手表文件（\(deletableIDs.count)）" }
    var selectedByteCount: Int { selectedRows.reduce(0) { $0 + $1.size } }

    var selectionSummaryText: String {
        if selectedRows.isEmpty {
            return isOperationBusy ? "同步或删除中，完成后可操作" : "勾选文件后可下载或删除手表文件"
        }
        var text = "已选 \(selectedRows.count) 条 · \(Self.sizeText(selectedByteCount))"
        if isOperationBusy { text += " · 完成后可删除" }
        return text
    }

    var pendingDeleteRows: [DeviceFileRow] {
        guard let pendingDeleteIDs else { return [] }
        let ids = Set(pendingDeleteIDs)
        return snapshot.rows.filter { ids.contains($0.id) }
    }

    var pendingDeleteVerifiedCount: Int {
        pendingDeleteRows.filter { $0.status == .verified }.count
    }

    var pendingDeleteUnsafeCount: Int { pendingDeleteRows.count - pendingDeleteVerifiedCount }
    var pendingDeleteByteCount: Int { pendingDeleteRows.reduce(0) { $0 + $1.size } }

    var deleteResultTitle: String? {
        guard let result = snapshot.deleteResult else { return nil }
        if !result.isReconciled {
            return "已删除 \(result.deletedIDs.count) 条，其余结果需要重连刷新"
        }
        if result.remainingIDs.isEmpty {
            return "已从手表删除 \(result.deletedIDs.count) 条录音"
        }
        return "已删除 \(result.deletedIDs.count) 条，\(result.remainingIDs.count) 条未处理"
    }

    var deleteResultDetail: String? {
        guard let result = snapshot.deleteResult else { return nil }
        if !result.isReconciled {
            return "已停止发送，不会自动续删。请重新连接或刷新，按设备实际列表确认结果。"
        }
        let libraryNote = "Mac 录音库未发生变化"
        if result.remainingIDs.isEmpty {
            return "释放 \(Self.sizeText(result.releasedBytes))；\(libraryNote)。"
        }
        var parts: [String] = []
        switch result.reason {
        case .disconnected:
            parts.append("连接曾中断，现已重连并刷新；未自动续删")
        case .timeout:
            parts.append("删除响应曾丢失，已通过列表确认实际状态；未自动重发")
        case .unsupported:
            parts.append("当前固件不支持删除手表文件")
        case .busy:
            parts.append("设备忙，请稍后重试")
        case .storage:
            parts.append("设备存储错误")
        case .badRequest:
            parts.append("设备拒绝了删除请求")
        case .internalFailure:
            parts.append(contentsOf: result.failures.map(\.message).prefix(1))
        case .completed:
            break
        }
        if !result.failures.isEmpty { parts.append("失败 \(result.failures.count) 条") }
        if !result.unexecutedIDs.isEmpty { parts.append("未执行 \(result.unexecutedIDs.count) 条") }
        parts.append(libraryNote)
        return parts.joined(separator: "；") + "。"
    }

    static func sizeText(_ bytes: Int) -> String {
        ByteCountFormatter.string(fromByteCount: Int64(bytes), countStyle: .binary)
    }

    // MARK: - 意图方法

    /// 首次出现自动连接一次；失败停留空态（首连失败不自动重试，避免空态抖动）。
    func onAppear() {
        LaunchTrace.mark("deviceView.onAppear didAutoConnect=\(didAutoConnect)")
        guard !didAutoConnect else { return }
        didAutoConnect = true
        isAutoConnectAttempt = true
        connectTapped()
    }

    /// 连接（=扫描一体，P0 单设备直连）。BLE 模式先查授权；被拒出面罩。
    func connectTapped() {
        if isBLEMode {
            switch BuzzLinkBluetooth.currentStatus() {
            case .denied:
                permissionOverlay = .bluetoothDenied
                return
            case .notDetermined, .poweredOff, .ready:
                permissionOverlay = nil
            }
        } else {
            permissionOverlay = nil
        }
        Task { [engine] in
            await engine.connect()
            LaunchTrace.mark("engine.connect returned")
        }
    }

    func disconnectTapped() {
        firmwareController.cancel()
        pendingDeleteIDs = nil
        Task { [engine] in
            await engine.disconnect()
        }
    }

    /// 传输方式切换前停用旧连接栈：等待固件取消和断连收尾后再释放活动。
    func prepareForReplacement() async {
        firmwareController.cancel()
        consumption.cancelAll()
        await firmwareController.waitForIdle()
        await engine.disconnect()
        activityCoordinator.end(syncActivityToken)
        activityCoordinator.end(firmwareActivityToken)
        syncActivityToken = nil
        firmwareActivityToken = nil
    }

    func refreshTapped() {
        guard canRefresh else { return }
        pendingDeleteIDs = nil
        Task { [engine] in
            await engine.refresh()
        }
    }

    /// 用药页在保存计划、补登/回改或冲突处理后请求一轮设备对账：
    /// 复用设备页刷新路径（仅已连接且空闲时有效；内部含用药对账）。
    func refreshForMedication() {
        refreshTapped()
    }

    func toggleSelectAll() {
        guard canEditSelection else { return }
        let selectable = selectableRows
        if isSelectAll {
            selectedIDs.subtract(selectable.map(\.id))
        } else {
            selectedIDs.formUnion(selectable.map(\.id))
        }
    }

    func toggleSelection(_ fileID: String) {
        guard canEditSelection, selectableRows.contains(where: { $0.id == fileID }) else { return }
        if selectedIDs.contains(fileID) {
            selectedIDs.remove(fileID)
        } else {
            selectedIDs.insert(fileID)
        }
    }

    func selectVerifiedTapped() {
        guard canEditSelection else { return }
        selectedIDs = Set(snapshot.rows.filter { $0.status == .verified }.map(\.id))
    }

    func downloadSelectedTapped() {
        guard canEditSelection else { return }
        let ids = downloadableIDs
        guard !ids.isEmpty else { return }
        selectedIDs.subtract(ids)
        Task { [engine] in
            await engine.downloadSelected(ids)
        }
    }

    func deleteTapped() {
        guard canEditSelection, !deletableIDs.isEmpty else { return }
        pendingDeleteIDs = deletableIDs
    }

    func cancelDeleteTapped() {
        pendingDeleteIDs = nil
    }

    func confirmDeleteTapped() {
        guard canEditSelection, let ids = pendingDeleteIDs, !ids.isEmpty else { return }
        pendingDeleteIDs = nil
        selectedIDs.subtract(ids)
        Task { [engine] in
            await engine.deleteSelected(ids)
        }
    }

    func selectRemainingDeleteFilesTapped() {
        guard canEditSelection, let result = snapshot.deleteResult, result.isReconciled else { return }
        let remaining = Set(result.remainingIDs)
        selectedIDs = Set(snapshot.rows.filter { remaining.contains($0.id) }.map(\.id))
        Task { [engine] in
            await engine.clearDeleteResult()
        }
    }

    func cancelTapped() {
        Task { [engine] in
            await engine.cancelSync()
        }
    }

    func retryTapped(_ fileID: String) {
        guard !firmwareController.isActive else { return }
        Task { [engine] in
            await engine.retry(fileID)
        }
    }

    /// 自动同步开关：持久化 + 引擎即时生效（空闲且有待下载时立即触发一轮）。
    func setAutoSync(_ enabled: Bool) {
        guard !firmwareController.isActive else { return }
        settings.setAutoSyncEnabled(enabled)
        Task { [engine] in
            await engine.setAutoSyncEnabled(enabled)
        }
    }

    /// 打开系统蓝牙设置面板。
    func openBluetoothSettings() {
        guard let url = URL(string: "x-apple.systempreferences:com.apple.Bluetooth") else { return }
        NSWorkspace.shared.open(url)
    }

    // MARK: - T7 协议控制台

    /// 控制台原始命令通道：经 tap 包装的 client.sendRaw（session 分配见回调；
    /// 门控/超时语义同高层命令）。ConsoleViewModel 专用。
    func sendRawConsoleCommand(
        _ frame: BuzzLinkFrame,
        awaitResponse: Bool,
        allocatedSession: @Sendable (UInt8) -> Void = { _ in }
    ) async throws -> BuzzLinkFrame? {
        guard snapshot.state != .deleting, !firmwareController.isActive else { throw BuzzLinkError.invalidState }
        return try await client.sendRaw(frame, awaitResponse: awaitResponse, allocatedSession: allocatedSession)
    }

    // MARK: - 流消费

    private func reconcileSyncActivity() {
        let kind: AppActivityCoordinator.Kind?
        switch snapshot.state {
        case .listing, .syncing, .cancelling:
            kind = .deviceSync
        case .deleting:
            kind = .deviceDelete
        case .idle, .connecting, .ready, .reconnecting, .failed:
            kind = nil
        }
        activityCoordinator.reconcile(
            &syncActivityToken,
            active: kind != nil,
            kind: kind ?? .deviceSync
        )
    }

    private func applySnapshot(_ latest: SyncSnapshot) {
        let previousResult = snapshot.deleteResult
        snapshot = latest
        reconcileSyncActivity()
        if latest.state == .ready {
            firmwareController.confirmIfNeeded()
        }
        // 列表只收缩已不存在或正在下载的 ID，不按“是否可下载”误删混合选择。
        let selectable = Set(selectableRows.map(\.id))
        selectedIDs.formIntersection(selectable)
        if let result = latest.deleteResult, result != previousResult,
           result.reason == .unsupported, result.isReconciled {
            // 旧固件 4003：整批未获执行，恢复原批次中仍存在的项。
            selectedIDs.formUnion(result.remainingIDs)
            selectedIDs.formIntersection(selectable)
        }
    }

    private func handleEvent(_ event: SyncEvent) {
        switch event {
        case .syncCompleted(let newFiles):
            isAutoConnectAttempt = false
            appModel.markSyncCompleted()
            appModel.showToast(ToastMessage(kind: .info, text: "同步完成，新增 \(newFiles) 个录音"))
        case .syncFailed(let message):
            // 只有传输层明确报告 bluetoothUnavailable 才显示电源/权限面罩；
            // 扫描超时、服务发现失败等必须保留原始错误，不能误报为“蓝牙未开启”。
            if isBLEMode, message == BuzzLinkError.bluetoothUnavailable.localizedDescription {
                permissionOverlay = BuzzLinkBluetooth.currentStatus() == .denied
                    ? .bluetoothDenied
                    : .bluetoothOff
            } else if !(isLoopbackMode && isAutoConnectAttempt) {
                appModel.showToast(ToastMessage(kind: .error, text: message))
            }
            isAutoConnectAttempt = false
        case .timeSetFailed:
            // 对时失败不阻断同步（SDK 已记 warning）；UI 不打扰，仅事件可观测
            break
        case .disconnected:
            isAutoConnectAttempt = false
            appModel.showToast(ToastMessage(kind: .info, text: "连接已断开，正在自动重连…"))
        case .deviceSleeping:
            isAutoConnectAttempt = false
            appModel.showToast(ToastMessage(kind: .info, text: "设备已休眠；需要时请在手表开启蓝牙后重新连接"))
        case .reconnectExhausted:
            appModel.showToast(ToastMessage(kind: .error, text: "自动重连失败，请检查设备后手动重试"))
        }
    }

    // MARK: - 杂项

    private var isFailedState: Bool {
        if case .failed = snapshot.state { return true }
        return false
    }

    private var isBLEMode: Bool {
        settings.transportModeValue == .ble
    }

    private var isLoopbackMode: Bool {
        !isBLEMode
    }

    /// 库根解析委托公共 resolver（行为不变）。
    private static func makeLibraryRoot(settings: SettingsModel, appModel: AppModel) -> URL {
        LibraryRootResolver.resolve(settings: settings, appModel: appModel)
    }
}

/// 流消费任务句柄：跨隔离域取消用（Task 存储为 Sendable 值，取消幂等）。
final class ConsumptionHandle: @unchecked Sendable {
    private let lock = NSLock()
    private var tasks: [Task<Void, Never>] = []

    func add(_ task: Task<Void, Never>) {
        lock.withLock { tasks.append(task) }
    }

    func cancelAll() {
        lock.withLock {
            for task in tasks { task.cancel() }
            tasks.removeAll()
        }
    }
}
