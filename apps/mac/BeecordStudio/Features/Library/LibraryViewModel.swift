import AppKit
import BuzzLinkAudio
import BuzzLinkSync
import BuzzLinkTranscription
import CryptoKit
import Foundation
import os

/// 录音库视图模型（T6 Phase B）：消费 LibraryCatalog 变更流驱动列表；
/// 转码任务串行队列（入库即转 + 存量补转最小接线，完整验证 Phase D）；
/// 重命名/手动录制时间/删除/显示于 Finder 意图。
///
/// 线程模型：@MainActor；catalog 为 actor，changes 为 Sendable 值流。
@MainActor
@Observable
final class LibraryViewModel {

    /// 转码态（行内徽标；详情播放器占位联动）
    enum TranscodeState: Equatable, Sendable {
        case pending
        case running
        case failed(String)
        case ready
    }

    enum TranscriptionState: Equatable {
        case idle
        case preparing
        case running(progress: TranscriptionProgress, segments: [TranscriptSegment])
        case completed(TranscriptDocument)
        case failed(String)
        case cancelled
    }

    /// 录音条目（meta + 转码态）
    struct Item: Identifiable, Equatable {
        let meta: RecordingMeta
        var transcode: TranscodeState
        var id: String { meta.id }
    }

    struct BatchDeleteProgress: Equatable, Sendable {
        let index: Int
        let total: Int
        let title: String
        let fraction: Double
    }

    struct BatchDeleteFailure: Equatable, Sendable {
        let id: String
        let title: String
        let message: String
    }

    struct BatchDeleteResult: Equatable, Sendable {
        let deletedIDs: [String]
        let failures: [BatchDeleteFailure]
    }

    private enum DeleteMode {
        case single
        case batch
    }

    private struct DeleteTarget: Sendable {
        let id: String
        let title: String
        let transcode: TranscodeState
    }

    private(set) var items: [Item] = []
    private(set) var selectedID: String?
    private(set) var isScanning = false

    // MARK: - 本地多选与批量删除

    private(set) var isSelectionMode = false
    private(set) var checkedIDs: Set<String> = []
    private(set) var isDeleting = false
    private(set) var deleteProgress: BatchDeleteProgress?
    private(set) var deleteResult: BatchDeleteResult?

    // MARK: - 播放器（Phase C：仅 m4a 已就绪条目）
    private(set) var playerState: PlayerEngine.State = .idle
    private(set) var playerProgress = PlayerEngine.Progress(position: 0, duration: 0, fraction: 0, isPlaying: false)
    private(set) var waveformPyramid: WaveformPyramid?
    private(set) var waveformColumns: [WaveformExtractor.Column] = []
    private(set) var waveformOverviewColumns: [WaveformExtractor.Column] = []
    private(set) var waveformViewport = WaveformViewport(duration: 0)
    private var waveformTask: Task<Void, Never>?
    private var playerPreparationTask: Task<Void, Never>?
    private var loadedPlayerID: String?
    private var playerSelectionGeneration = UUID()
    private(set) var playerRate: Float = 1
    private var playerEngine: PlayerEngine?
    nonisolated private let playerConsumption = ConsumptionHandle()

    let libraryRoot: URL

    private let appModel: AppModel
    private let activityCoordinator: AppActivityCoordinator
    private let store: FileLibraryStore
    private let catalog: LibraryCatalog
    private let transcoder = Transcoder()
    let transcriptionController: TranscriptionController
    private(set) var transcriptionState: TranscriptionState = .idle
    private let transcriptionCoordinator = TranscriptionCoordinator()
    private var transcriptionTask: Task<Void, Never>?
    private var transcriptionRecordingID: String?
    private var transcriptionGenerations: [String: UUID] = [:]
    private let logger = Logger(subsystem: "com.beeuc.beecord.studio", category: "library")

    /// 流消费句柄：nonisolated，deinit 直接取消（@Observable 不允许 nonisolated 可变存储）
    nonisolated private let catalogConsumption = ConsumptionHandle()
    private var transcodeTask: Task<Void, Never>?
    private var transcodeQueue: [String] = []
    private var cancelledIDs: Set<String> = []
    /// 每次重新入库都换代，阻止同 ID 的旧转码回写新录音。
    private var transcodeGenerations: [String: UUID] = [:]
    /// UITest 删除失败注入（每个 ID 仅首次失败一次；生产为空）
    private var injectedDeleteFaultIDs: Set<String> = LaunchOptions.libraryDeleteFaultIDs

    init(
        appModel: AppModel,
        settings: SettingsModel,
        activityCoordinator: AppActivityCoordinator = AppActivityCoordinator(),
        transcriptionController: TranscriptionController? = nil
    ) {
        self.appModel = appModel
        self.activityCoordinator = activityCoordinator
        self.libraryRoot = LibraryRootResolver.resolve(settings: settings, appModel: appModel)
        self.store = FileLibraryStore(rootURL: libraryRoot)
        self.catalog = LibraryCatalog(store: store)
        self.transcriptionController = transcriptionController ?? TranscriptionController(
            settings: settings,
            activityCoordinator: activityCoordinator
        )

        catalogConsumption.add(Task { [weak self] in
            guard let self else { return }
            for await change in self.catalog.changes {
                await self.applyCatalogChange(change)
            }
        })
        // 同步完成广播：入库即转不依赖库页可见（手动下载完成时人通常在设备页；
        // 仅视图 onChange 会在库页未出现时漏派发，见 CI run 39040395432 复盘）
        catalogConsumption.add(Task { [weak self] in
            guard let self else { return }
            for await _ in self.appModel.syncCompletedStream {
                self.refresh()
            }
        })
        // 启动：全量扫描（存量录音进入列表；缺 m4a 的由变更事件触发补转）
        isScanning = true
        Task { [weak self] in
            guard let self else { return }
            await self.catalog.scanAll()
            self.isScanning = false
        }
    }

    deinit {
        catalogConsumption.cancelAll()
    }

    // MARK: - 派生状态

    /// 按录制时间新→旧（nil recordedAt 排最后，importedAt 兜底）
    var sortedItems: [Item] {
        items.sorted { lhs, rhs in
            let l = lhs.meta.recordedAt?.timeIntervalSince1970 ?? lhs.meta.importedAt.timeIntervalSince1970 - 1e12
            let r = rhs.meta.recordedAt?.timeIntervalSince1970 ?? rhs.meta.importedAt.timeIntervalSince1970 - 1e12
            if l != r { return l > r }
            return lhs.meta.id > rhs.meta.id
        }
    }

    var selectedItem: Item? {
        sortedItems.first { $0.id == selectedID }
    }

    var isEmpty: Bool { items.isEmpty }

    var checkedCount: Int { checkedIDs.count }

    var isAllSelected: Bool {
        let allIDs = Set(items.map(\.id))
        return !allIDs.isEmpty && allIDs.isSubset(of: checkedIDs)
    }

    var canDeleteSelected: Bool {
        isSelectionMode && !isDeleting && !checkedIDs.isEmpty
            && items.contains { checkedIDs.contains($0.id) }
    }

    var checkedItems: [Item] {
        sortedItems.filter { checkedIDs.contains($0.id) }
    }

    var failedDeleteIDs: [String] {
        guard let deleteResult else { return [] }
        let failedIDs = Set(deleteResult.failures.map(\.id))
        return sortedItems.map(\.id).filter { failedIDs.contains($0) }
    }

    var deleteResultTitle: String? {
        guard let deleteResult, !deleteResult.failures.isEmpty else { return nil }
        return "已删除 \(deleteResult.deletedIDs.count) 条，\(deleteResult.failures.count) 条未删除"
    }

    var deleteResultDetail: String? {
        guard let deleteResult, !deleteResult.failures.isEmpty else { return nil }
        let titles = deleteResult.failures.map(\.title).joined(separator: "、")
        return "未删除：\(titles)。文件仍保留在录音库，可重试。"
    }

    func canExportTranscript(for id: String) -> Bool {
        guard let meta = items.first(where: { $0.id == id })?.meta,
              meta.transcribe.status == "done", meta.transcription != nil else { return false }
        guard selectedID == id else { return true }
        switch transcriptionState {
        case .idle, .completed:
            return true
        case .preparing, .running, .failed, .cancelled:
            return false
        }
    }

    // MARK: - 意图方法

    func select(_ id: String) {
        guard !isDeleting else { return }
        if selectedID != id {
            if let previousID = selectedID {
                transcriptionGenerations.removeValue(forKey: previousID)
                Task { await cancelTranscription(recordingID: previousID) }
            }
        }
        selectedID = id
        preparePlayer()
        Task { await loadTranscription(id: id) }
    }

    // MARK: - 本地多选意图

    func handleRowTap(_ id: String) {
        if isSelectionMode {
            toggleSelection(id: id)
        } else {
            select(id)
        }
    }

    func enterSelectionMode() {
        guard !isDeleting, !isEmpty else { return }
        isSelectionMode = true
        checkedIDs.removeAll()
        deleteResult = nil
        deleteProgress = nil
    }

    func exitSelectionMode() {
        guard !isDeleting else { return }
        isSelectionMode = false
        checkedIDs.removeAll()
        deleteResult = nil
        deleteProgress = nil
    }

    /// 离开库页：清空选择与结果；删除进行中保持状态，返回时继续展示进度/结果。
    func leaveLibraryPage() {
        guard !isDeleting else { return }
        isSelectionMode = false
        checkedIDs.removeAll()
        deleteResult = nil
        deleteProgress = nil
    }

    func toggleSelection(id: String) {
        guard isSelectionMode, !isDeleting, items.contains(where: { $0.id == id }) else { return }
        if checkedIDs.contains(id) {
            checkedIDs.remove(id)
        } else {
            checkedIDs.insert(id)
        }
        deleteResult = nil
    }

    func toggleSelectAll() {
        guard isSelectionMode, !isDeleting else { return }
        let allIDs = Set(items.map(\.id))
        guard !allIDs.isEmpty else { return }
        if allIDs.isSubset(of: checkedIDs) {
            checkedIDs.removeAll()
        } else {
            checkedIDs.formUnion(allIDs)
        }
        deleteResult = nil
    }

    func clearSelection() {
        guard isSelectionMode, !isDeleting else { return }
        checkedIDs.removeAll()
        deleteResult = nil
    }

    // MARK: - 播放器意图

    func togglePlay() async {
        await playerEngine?.togglePlay()
    }

    func skip(by delta: TimeInterval) async {
        await playerEngine?.skip(by: delta)
    }

    /// 倍速循环 1 → 1.5 → 2
    func cycleRate() async {
        let next: Float = playerRate == 1 ? 1.5 : (playerRate == 1.5 ? 2 : 1)
        playerRate = next
        await playerEngine?.setRate(next)
    }

    func seek(fraction: Double) async {
        guard playerProgress.duration > 0 else { return }
        await seek(to: fraction * playerProgress.duration)
    }

    func seek(to seconds: TimeInterval) async {
        guard playerProgress.duration > 0, seconds.isFinite else { return }
        await playerEngine?.seek(to: min(max(seconds, 0), playerProgress.duration))
    }

    func zoomWaveform(by factor: Double) {
        let duration = waveformViewport.duration
        guard duration > 0, factor.isFinite, factor > 0 else { return }
        let minimum = min(3, duration)
        let maximum = min(10, duration)
        setWaveformSpan(min(max(waveformViewport.span * factor, minimum), maximum))
    }

    func resetWaveformViewport() {
        setWaveformSpan(min(6, waveformViewport.duration))
    }

    private func setWaveformSpan(_ requestedSpan: Double) {
        let duration = waveformViewport.duration
        guard duration > 0, requestedSpan.isFinite, requestedSpan > 0 else { return }
        let nextSpan = min(requestedSpan, duration)
        let position = min(max(playerProgress.position, 0), duration)
        waveformViewport.setSpan(nextSpan, centeredAt: position)
    }

    private func ensureEngine() -> PlayerEngine {
        if let engine = playerEngine { return engine }
        let engine = PlayerEngine(backend: AVAudioEngineBackend(), progressInterval: 0.1)
        playerEngine = engine
        playerConsumption.add(Task { [weak self] in
            guard let self else { return }
            for await progress in engine.progress {
                await self.applyPlayerProgress(progress)
            }
        })
        return engine
    }

    private func applyPlayerProgress(_ progress: PlayerEngine.Progress) async {
        playerProgress = progress
        playerState = progress.isPlaying ? .playing : (progress.duration > 0 ? .paused : .idle)
        let position = min(max(progress.position, 0), waveformViewport.duration)
        _ = waveformViewport.centerPlayhead(position, anchorFraction: 0.5)
    }

    /// 选中项转码就绪则加载音频与波形；否则停止。
    private func preparePlayer() {
        guard let item = selectedItem, item.transcode == .ready else {
            stopPlayer()
            return
        }
        if loadedPlayerID == item.id, playerProgress.duration > 0 { return }
        let previous = playerPreparationTask
        let generation = UUID()
        playerSelectionGeneration = generation
        waveformTask?.cancel()
        waveformPyramid = nil
        waveformColumns = []
        waveformOverviewColumns = []
        waveformViewport = WaveformViewport(duration: 0)
        loadedPlayerID = nil
        let itemID = item.id
        let m4aURL = store.libraryURL.appendingPathComponent(itemID).appendingPathComponent("audio.m4a")
        playerPreparationTask = Task { [weak self] in
            await previous?.value
            guard let self, !Task.isCancelled,
                  self.playerSelectionGeneration == generation, self.selectedID == itemID else { return }
            let engine = self.ensureEngine()
            await engine.load(url: m4aURL)
            guard !Task.isCancelled,
                  self.playerSelectionGeneration == generation, self.selectedID == itemID else { return }
            self.loadedPlayerID = itemID
            self.waveformTask = Task { [weak self] in
                do {
                    let pyramid = try await WaveformExtractor.pyramid(m4aURL: m4aURL)
                    let presentation = await Task.detached(priority: .userInitiated) {
                        (
                            detail: pyramid.fixedTimeColumns(),
                            overview: pyramid.columns(timeRange: 0...pyramid.duration, targetCount: 720)
                        )
                    }.value
                    try Task.checkCancellation()
                    guard let self, self.playerSelectionGeneration == generation, self.selectedID == itemID else { return }
                    self.waveformPyramid = pyramid
                    self.waveformColumns = presentation.detail
                    self.waveformOverviewColumns = presentation.overview
                    var viewport = WaveformViewport(
                        duration: pyramid.duration,
                        minimumSpan: min(3, pyramid.duration)
                    )
                    let initialSpan = min(6, pyramid.duration)
                    let position = min(max(self.playerProgress.position, 0), pyramid.duration)
                    viewport.setSpan(initialSpan, centeredAt: position)
                    self.waveformViewport = viewport
                } catch {
                    guard !Task.isCancelled else { return }
                }
            }
        }
    }

    private func stopPlayer() {
        let previous = playerPreparationTask
        playerSelectionGeneration = UUID()
        waveformTask?.cancel()
        waveformTask = nil
        loadedPlayerID = nil
        waveformPyramid = nil
        waveformColumns = []
        waveformOverviewColumns = []
        waveformViewport = WaveformViewport(duration: 0)
        playerPreparationTask = Task { [weak self] in
            await previous?.value
            guard let self, !Task.isCancelled else { return }
            await self.playerEngine?.stop()
            self.playerProgress = PlayerEngine.Progress(position: 0, duration: 0, fraction: 0, isPlaying: false)
        }
    }

    func selectRecent() {
        if let first = sortedItems.first {
            select(first.id)
        }
    }

    /// 重命名：只改 meta.title（目录名=recording-id 不动，保幂等键）；空标题忽略。
    func rename(id: String, title: String) {
        let trimmed = title.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty,
              let index = items.firstIndex(where: { $0.id == id }),
              items[index].meta.title != trimmed else { return }
        var meta = items[index].meta
        meta.title = trimmed
        Task {
            do {
                try store.updateMeta(meta)
                await catalog.applyLocalUpdate(meta)
            } catch {
                appModel.showToast(ToastMessage(kind: .error, text: "重命名失败：\(error.localizedDescription)"))
            }
        }
    }

    func updateRecordedAt(id: String, date: Date) {
        guard let index = items.firstIndex(where: { $0.id == id }) else { return }
        var meta = items[index].meta
        let components = Calendar.current.dateComponents(
            [.year, .month, .day, .hour, .minute],
            from: date
        )
        let normalizedDate = Calendar.current.date(from: components) ?? date
        let utcOffsetMin = TimeZone.current.secondsFromGMT(for: normalizedDate) / 60
        meta.applyManualRecordedAt(normalizedDate, utcOffsetMin: utcOffsetMin)
        Task {
            do {
                try store.updateMeta(meta)
                await catalog.applyLocalUpdate(meta)
                appModel.showToast(ToastMessage(kind: .info, text: "已保存手动录制时间"))
            } catch {
                appModel.showToast(ToastMessage(kind: .error, text: "保存录制时间失败：\(error.localizedDescription)"))
            }
        }
    }

    /// 单条删除（详情入口）：与批量共用同一删除管线，失败不假成功。
    func deleteRecording(id: String) {
        guard !isDeleting, let item = items.first(where: { $0.id == id }) else { return }
        beginDeletion(targets: [item], mode: .single)
    }

    /// 删除当前勾选的录音（批量多选）。
    func deleteSelectedRecordings() {
        guard !isDeleting, isSelectionMode else { return }
        let targets = checkedItems
        guard !targets.isEmpty else { return }
        beginDeletion(targets: targets, mode: .batch)
    }

    /// 仅重试部分失败中仍未删除的录音（再次确认后调用）。
    func deleteFailedRecordings() {
        guard !isDeleting, isSelectionMode, let deleteResult else { return }
        let failedIDs = Set(deleteResult.failures.map(\.id))
        let targets = sortedItems.filter { failedIDs.contains($0.id) }
        guard !targets.isEmpty else { return }
        beginDeletion(targets: targets, mode: .batch)
    }

    private func beginDeletion(targets: [Item], mode: DeleteMode) {
        guard !isDeleting, !targets.isEmpty else { return }
        isDeleting = true
        deleteProgress = nil
        deleteResult = nil

        let snapshots = targets.map {
            DeleteTarget(
                id: $0.id,
                title: $0.meta.title,
                transcode: $0.transcode
            )
        }
        let targetIDs = Set(snapshots.map(\.id))
        for id in targetIDs {
            cancelledIDs.insert(id)
            transcodeGenerations.removeValue(forKey: id)
            transcriptionGenerations.removeValue(forKey: id)
            transcodeQueue.removeAll { $0 == id }
        }
        if let activeTranscriptionID = transcriptionRecordingID,
           targetIDs.contains(activeTranscriptionID) {
            Task { [weak self] in
                await self?.cancelTranscription(recordingID: activeTranscriptionID)
            }
        }
        Task { [weak self] in
            await self?.performDeletion(targets: snapshots, mode: mode)
        }
    }

    private func performDeletion(targets: [DeleteTarget], mode: DeleteMode) async {
        let total = targets.count
        var deletedIDs: [String] = []
        var failures: [BatchDeleteFailure] = []

        for (offset, target) in targets.enumerated() {
            if mode == .batch {
                deleteProgress = BatchDeleteProgress(
                    index: offset + 1,
                    total: total,
                    title: target.title,
                    fraction: Double(offset) / Double(max(total, 1))
                )
            }
            let errorMessage = await deleteDirectoryOnDisk(id: target.id)
            if let errorMessage {
                failures.append(BatchDeleteFailure(id: target.id, title: target.title, message: errorMessage))
                restoreAfterDeleteFailure(
                    id: target.id,
                    originalTranscode: target.transcode
                )
            } else {
                deletedIDs.append(target.id)
                checkedIDs.remove(target.id)
                items.removeAll { $0.id == target.id }
                if selectedID == target.id {
                    selectedID = nil
                    stopPlayer()
                }
            }
        }

        if !deletedIDs.isEmpty {
            await catalog.applyLocalRemovals(ids: deletedIDs)
        }
        deleteProgress = nil
        isDeleting = false

        switch mode {
        case .single:
            if let failure = failures.first {
                appModel.showToast(ToastMessage(kind: .error, text: "删除失败：\(failure.message)"))
            } else {
                appModel.showToast(ToastMessage(kind: .info, text: "已删除"))
            }
            pruneSelectionState()
        case .batch:
            if failures.isEmpty {
                checkedIDs.removeAll()
                deleteResult = nil
                isSelectionMode = false
                appModel.showToast(ToastMessage(kind: .info, text: "已删除 \(deletedIDs.count) 条录音"))
            } else {
                let itemIDs = Set(items.map(\.id))
                checkedIDs = Set(failures.map(\.id)).intersection(itemIDs)
                deleteResult = BatchDeleteResult(deletedIDs: deletedIDs, failures: failures)
                if checkedIDs.isEmpty {
                    isSelectionMode = false
                    deleteResult = nil
                }
            }
        }
    }

    private func deleteDirectoryOnDisk(id: String) async -> String? {
        if injectedDeleteFaultIDs.remove(id) != nil {
            return "无法移除录音文件，请稍后重试"
        }
        let store = self.store
        return await Task.detached(priority: .userInitiated) {
            do {
                try store.deleteRecording(id: id)
                return nil
            } catch {
                return error.localizedDescription
            }
        }.value
    }

    private func restoreAfterDeleteFailure(
        id: String,
        originalTranscode: TranscodeState
    ) {
        cancelledIDs.remove(id)
        guard let index = items.firstIndex(where: { $0.id == id }) else { return }
        if items[index].meta.audio.m4a != nil {
            items[index].transcode = .ready
        } else if case .failed = originalTranscode {
            items[index].transcode = originalTranscode
        } else {
            items[index].transcode = .pending
            transcodeGenerations[id] = UUID()
            enqueueTranscode(id: id)
        }
    }

    private func pruneSelectionState() {
        let validIDs = Set(items.map(\.id))
        checkedIDs.formIntersection(validIDs)
        if let deleteResult {
            let remainingFailures = deleteResult.failures.filter { validIDs.contains($0.id) }
            if remainingFailures.isEmpty {
                self.deleteResult = nil
            } else if remainingFailures.count != deleteResult.failures.count {
                self.deleteResult = BatchDeleteResult(
                    deletedIDs: deleteResult.deletedIDs,
                    failures: remainingFailures
                )
            }
        }
        if isSelectionMode && items.isEmpty && !isDeleting {
            isSelectionMode = false
            checkedIDs.removeAll()
            deleteResult = nil
        }
    }

    /// 转码失败重试（人工触发）。
    func retryTranscode(id: String) {
        guard let index = items.firstIndex(where: { $0.id == id }),
              case .failed = items[index].transcode else { return }
        cancelledIDs.remove(id)
        items[index].transcode = .pending
        enqueueTranscode(id: id)
    }

    /// 刷新（页面 appear / 同步完成后调用）：增量对账 + 补转派发。
    func refresh() {
        Task { [catalog] in
            await catalog.refresh()
        }
    }

    /// 显示于 Finder。
    func revealInFinder(id: String) {
        let url = store.libraryURL.appendingPathComponent(id, isDirectory: true)
        NSWorkspace.shared.activateFileViewerSelecting([url])
    }

    // MARK: - 转写

    func startTranscription(id: String) {
        guard let item = items.first(where: { $0.id == id }), item.transcode == .ready else { return }
        let generation = UUID()
        transcriptionGenerations[id] = generation
        transcriptionState = .preparing
        transcriptionTask?.cancel()
        transcriptionRecordingID = id
        guard let activity = activityCoordinator.begin(.transcription, detail: item.meta.title) else {
            transcriptionState = .failed(AppActivityCoordinator.ActivityError.terminationInProgress.localizedDescription)
            return
        }
        transcriptionController.transcriptionDidStart()
        let task = Task {
            defer {
                activityCoordinator.end(activity)
                transcriptionController.transcriptionDidEnd()
            }
            do {
                let provider = try await transcriptionController.makeProvider()
                try Task.checkCancellation()
                let directory = store.libraryURL.appendingPathComponent(id, isDirectory: true)
                let audioURL = directory.appendingPathComponent("audio.m4a")
                let request = TranscriptionRequest(
                    recordingID: id,
                    audioURL: audioURL,
                    durationMs: item.meta.durationMs,
                    inputFingerprint: try Self.audioFingerprint(audioURL),
                    languageHint: transcriptionController.settings.transcriptionLanguage == "auto" ? nil : transcriptionController.settings.transcriptionLanguage,
                    workDirectoryURL: directory
                )
                try Task.checkCancellation()
                await transcriptionCoordinator.run(provider: provider, request: request) { [weak self] event in
                    await self?.handleTranscription(event, id: id, generation: generation)
                }
            } catch {
                guard transcriptionGenerations[id] == generation else { return }
                if error is CancellationError {
                    transcriptionState = .cancelled
                } else {
                    transcriptionState = .failed(error.localizedDescription)
                }
            }
        }
        transcriptionTask = task
    }

    func cancelTranscription(recordingID: String? = nil) async {
        if let recordingID {
            transcriptionGenerations.removeValue(forKey: recordingID)
        } else if let selectedID {
            transcriptionGenerations.removeValue(forKey: selectedID)
        }
        if recordingID == nil || transcriptionRecordingID == recordingID {
            transcriptionTask?.cancel()
            transcriptionTask = nil
            transcriptionRecordingID = nil
            await transcriptionCoordinator.cancelAll()
        }
        let affectsCurrentSelection = recordingID == nil || selectedID == recordingID
        if affectsCurrentSelection {
            switch transcriptionState {
            case .preparing, .running:
                transcriptionState = .cancelled
            default:
                break
            }
        }
    }

    func retryTranscription(id: String) {
        startTranscription(id: id)
    }

    private func loadTranscription(id: String) async {
        guard let meta = items.first(where: { $0.id == id })?.meta,
              let reference = meta.transcription else {
            transcriptionState = .idle
            return
        }
        let directory = store.libraryURL.appendingPathComponent(id, isDirectory: true)
        do {
            let document = try TranscriptStore(directoryURL: directory).read()
            transcriptionState = .completed(document)
        } catch {
            transcriptionState = .idle
        }
    }

    private func handleTranscription(_ event: TranscriptionEvent, id: String, generation: UUID) async {
        guard transcriptionGenerations[id] == generation else { return }
        switch event {
        case .progress(let progress):
            var segments: [TranscriptSegment] = []
            if case .running(_, let existing) = transcriptionState { segments = existing }
            transcriptionState = .running(progress: progress, segments: segments)
        case .segment(let segment):
            var segments: [TranscriptSegment] = []
            if case .running(_, let existing) = transcriptionState {
                segments = existing
            } else if case .completed(let document) = transcriptionState {
                segments = document.segments
            }
            segments.append(segment)
            let progress = TranscriptionProgress(
                requestID: UUID(),
                processedDurationMs: segment.endMs,
                totalDurationMs: items.first(where: { $0.id == id })?.meta.durationMs ?? segment.endMs,
                segmentCount: segments.count
            )
            transcriptionState = .running(progress: progress, segments: segments)
        case .completed(let document):
            let directory = store.libraryURL.appendingPathComponent(id, isDirectory: true)
            do {
                try TranscriptStore(directoryURL: directory).write(document, overwrite: true)
                guard var meta = items.first(where: { $0.id == id })?.meta else { return }
                meta.applyTranscription(document, transcriptFile: "transcript.json")
                try store.updateMeta(meta)
                await catalog.applyLocalUpdate(meta)
                transcriptionState = .completed(document)
            } catch {
                transcriptionState = .failed(error.localizedDescription)
            }
        case .failed(let error):
            transcriptionState = .failed(error.localizedDescription)
        }
    }

    private static func audioFingerprint(_ url: URL) throws -> String {
        let handle = try FileHandle(forReadingFrom: url)
        defer { try? handle.close() }
        var hash = SHA256()
        while let chunk = try handle.read(upToCount: 1024 * 1024), !chunk.isEmpty {
            hash.update(data: chunk)
        }
        return hash.finalize().map { String(format: "%02x", $0) }.joined()
    }

    // MARK: - catalog 变更消费

    private func applyCatalogChange(_ change: LibraryCatalog.Change) async {
        switch change {
        case .added(let meta):
            // added 是新的入库生命周期：解除旧删除标记，并隔离同 ID 的在飞旧任务。
            cancelledIDs.remove(meta.id)
            transcriptionGenerations.removeValue(forKey: meta.id)
            if transcriptionRecordingID == meta.id {
                Task { await cancelTranscription(recordingID: meta.id) }
            }
            transcodeGenerations[meta.id] = UUID()
            transcodeQueue.removeAll { $0 == meta.id }
            items.removeAll { $0.id == meta.id }
            await upsert(meta: meta)
        case .updated(let meta):
            // 删除中/已标记取消的 ID 收到迟到更新时忽略，避免旧转码/转写把录音复活。
            if cancelledIDs.contains(meta.id) { return }
            if transcodeGenerations[meta.id] == nil {
                transcodeGenerations[meta.id] = UUID()
            }
            await upsert(meta: meta)
        case .removed(let id):
            transcodeGenerations.removeValue(forKey: id)
            items.removeAll { $0.id == id }
            checkedIDs.remove(id)
            if selectedID == id {
                selectedID = nil
                stopPlayer()
            }
            pruneSelectionState()
        }
    }

    private func upsert(meta: RecordingMeta) async {
        let needsTranscode = meta.audio.m4a == nil
        if let index = items.firstIndex(where: { $0.id == meta.id }) {
            let old = items[index]
            items[index] = Item(
                meta: meta,
                transcode: needsTranscode ? old.transcode : .ready
            )
        } else {
            items.append(Item(meta: meta, transcode: needsTranscode ? .pending : .ready))
        }
        if needsTranscode, !cancelledIDs.contains(meta.id) {
            let state = items.first(where: { $0.id == meta.id })?.transcode ?? .pending
            if state == .pending { enqueueTranscode(id: meta.id) }
        } else if selectedID == meta.id, meta.audio.m4a != nil, playerProgress.duration == 0 {
            preparePlayer()
        }
    }

    // MARK: - 导出

    func exportAudio(
        meta: RecordingMeta,
        directoryURL: URL,
        format: String,
        destination: URL,
        onExported: @escaping (Result<Void, Error>) -> Void
    ) {
        guard let activity = activityCoordinator.begin(.audioExport, detail: meta.title) else {
            onExported(.failure(AppActivityCoordinator.ActivityError.terminationInProgress))
            return
        }
        Task {
            defer { activityCoordinator.end(activity) }
            do {
                try await AudioExporter.export(sourceDirectory: directoryURL, format: format, destination: destination)
                onExported(.success(()))
            } catch {
                onExported(.failure(error))
            }
        }
    }

    func exportTranscript(
        meta: RecordingMeta,
        directoryURL: URL,
        destination: URL,
        onExported: @escaping (Result<Void, Error>) -> Void
    ) {
        guard let activity = activityCoordinator.begin(.transcriptExport, detail: meta.title) else {
            onExported(.failure(AppActivityCoordinator.ActivityError.terminationInProgress))
            return
        }
        let metadata = TranscriptMarkdownMetadata(
            recordingID: meta.id,
            title: meta.title,
            durationMs: meta.durationMs,
            recordedAt: meta.recordedAt,
            recordedAtUtcOffsetMin: meta.recordedAtUtcOffsetMin
        )
        Task {
            defer { activityCoordinator.end(activity) }
            do {
                try await Task.detached(priority: .userInitiated) {
                    try TranscriptMarkdownExporter.export(
                        sourceDirectory: directoryURL,
                        metadata: metadata,
                        destination: destination
                    )
                }.value
                onExported(.success(()))
            } catch {
                onExported(.failure(error))
            }
        }
    }

    // MARK: - 转码队列（串行）

    private func enqueueTranscode(id: String) {
        guard !transcodeQueue.contains(id) else { return }
        transcodeQueue.append(id)
        pumpTranscode()
    }

    private func pumpTranscode() {
        guard transcodeTask == nil, let id = transcodeQueue.first else { return }
        transcodeQueue.removeFirst()
        guard let activity = activityCoordinator.begin(.audioTranscode, detail: id) else {
            transcodeQueue.removeAll()
            return
        }
        let coordinator = activityCoordinator
        transcodeTask = Task { [weak self] in
            defer {
                coordinator.end(activity)
                self?.transcodeTask = nil
                self?.pumpTranscode()
            }
            await self?.runTranscode(id: id)
        }
    }

    private func runTranscode(id: String) async {
        guard !cancelledIDs.contains(id),
              let generation = transcodeGenerations[id],
              let index = items.firstIndex(where: { $0.id == id }) else { return }
        items[index].transcode = .running
        let directory = store.libraryURL.appendingPathComponent(id)
        let oggURL = directory.appendingPathComponent("audio.ogg")
        let m4aURL = directory.appendingPathComponent("audio.m4a")
        // 每次执行独占产物，旧任务即使在重下后才结束，也无法覆盖新任务的 audio.m4a。
        let temporaryURL = directory.appendingPathComponent(".transcode-\(UUID().uuidString).m4a")
        defer { try? FileManager.default.removeItem(at: temporaryURL) }

        let existingSize = (try? FileManager.default.attributesOfItem(atPath: m4aURL.path)[.size] as? Int) ?? 0
        let result: Result<Transcoder.Outcome, Transcoder.TranscodeError>
        if existingSize > 0 {
            result = .success(.alreadyExisted)
        } else {
            result = await transcoder.transcribe(oggURL: oggURL, m4aURL: temporaryURL)
        }

        // 任务期间可能已删除并以同 ID 重新入库：旧代次不得发布产物或修改新 UI。
        guard transcodeGenerations[id] == generation,
              !cancelledIDs.contains(id),
              let current = items.firstIndex(where: { $0.id == id }) else { return }
        switch result {
        case .success(.transcribed), .success(.alreadyExisted):
            if case .success(.transcribed) = result {
                do {
                    try FileManager.default.moveItem(at: temporaryURL, to: m4aURL)
                } catch {
                    items[current].transcode = .failed(error.localizedDescription)
                    logger.error("发布转码产物 \(id) 失败：\(error.localizedDescription)")
                    return
                }
            }
            var meta = items[current].meta
            meta.audio.m4a = "audio.m4a"
            try? store.updateMeta(meta)
            await catalog.applyLocalUpdate(meta)
            guard transcodeGenerations[id] == generation,
                  !cancelledIDs.contains(id),
                  let latest = items.firstIndex(where: { $0.id == id }),
                  items[latest].transcode == .running else { return }
            items[latest].transcode = .ready
        case .success(.cancelled):
            if items[current].transcode == .running { items[current].transcode = .pending }
        case .failure(let error):
            items[current].transcode = .failed(error.localizedDescription)
            logger.error("转码 \(id, privacy: .public) 失败：\(error.localizedDescription, privacy: .public)")
        }
    }
}
