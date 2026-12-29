import AppKit
import AVFoundation
import BuzzLinkCore
import BuzzLinkSimCore
import XCTest

/// 设备流端到端 UI 测试（T5 阶段 D；TESTING.md §4：AX 树驱动）。
/// 设备源 = 测试进程内 UITestSimServer（loopback 40404）；每用例独立库根（-libraryRoot），
/// 端口被本机 Sim app 占用时 XCTSkip。全部判定走有界轮询，禁固定 sleep。
@MainActor
final class DeviceSyncUITests: XCTestCase {

    /// 与 Sim 内置样本一致的 3 个合成文件（确定性伪数据：协议层只关心长度与 CRC）
    private static let sampleIDs = ["REC_20260103_074500", "REC_20260102_093000", "REC_20260101_120000"]
    private static let deleteIDs = [
        "REC_20260103_074500.OGG", "REC_20260102_093000.OGG", "REC_20260101_120000.OGG"
    ]

    private var app: XCUIApplication!

    /// teardown 用共享态：tearDownWithError 为非隔离上下文，跨线程数据放 Sendable 盒
    nonisolated private let state = TestState()

    private final class TestState: @unchecked Sendable {
        var server: UITestSimServer?
        var libraryRoot: URL?
    }

    override func tearDownWithError() throws {
        state.server?.stop()
        state.server = nil
        // app 由 XCUITest 在用例结束后自动终止
        if let libraryRoot = state.libraryRoot {
            try? FileManager.default.removeItem(at: libraryRoot)
            state.libraryRoot = nil
        }
    }

    // MARK: - 基础设施

    /// 类型无关的 AX id 查询
    private func element(_ identifier: String) -> XCUIElement {
        app.descendants(matching: .any).matching(identifier: identifier).firstMatch
    }

    /// 有界等待元素满足谓词（XCTNSPredicateExpectation 求值：元素缺失/消失不抛快照错误）
    @discardableResult
    private func waitForElement(_ identifier: String, predicate: NSPredicate, timeout: TimeInterval = 30) -> Bool {
        let expectation = XCTNSPredicateExpectation(predicate: predicate, object: element(identifier))
        return XCTWaiter().wait(for: [expectation], timeout: timeout) == .completed
    }

    private func text(_ element: XCUIElement) -> String {
        (element.value as? String) ?? element.label
    }



    /// 行状态徽标文本等待（R4：状态为可读文本；SwiftUI StaticText 文本在 AXValue）
    @discardableResult
    private func waitForStatus(_ id: String, equal text: String, timeout: TimeInterval = 30) -> Bool {
        waitForElement(
            "device.fileTable.row.\(id).status",
            predicate: NSPredicate(format: "value == %@", text),
            timeout: timeout
        )
    }

    /// 行状态前缀等待（下载中 xx% 等动态文本）
    @discardableResult
    private func waitForStatusPrefix(_ id: String, _ prefix: String, timeout: TimeInterval = 30) -> Bool {
        waitForElement(
            "device.fileTable.row.\(id).status",
            predicate: NSPredicate(format: "value BEGINSWITH %@", prefix),
            timeout: timeout
        )
    }

    /// 元素出现有界轮询（0.2s 步进；短驻留 toast 用）
    private func pollElementExists(_ identifier: String, timeout: TimeInterval) -> Bool {
        let deadline = Date().addingTimeInterval(timeout)
        while Date() < deadline {
            if element(identifier).exists { return true }
            Thread.sleep(forTimeInterval: 0.2)
        }
        return element(identifier).exists
    }

    /// 文件出现有界轮询（1s 步进）
    private func pollFileExists(_ url: URL, timeout: TimeInterval) -> Bool {
        let deadline = Date().addingTimeInterval(timeout)
        while Date() < deadline {
            if FileManager.default.fileExists(atPath: url.path) { return true }
            Thread.sleep(forTimeInterval: 1)
        }
        return FileManager.default.fileExists(atPath: url.path)
    }

    /// 元素存在性等待
    @discardableResult
    private func waitForExistence(_ identifier: String, timeout: TimeInterval = 30) -> Bool {
        waitForElement(identifier, predicate: NSPredicate(format: "exists == true"), timeout: timeout)
    }

    /// 设备卡等待；失败时探测页面关键元素 + 启动探针写进失败信息（CI 无 xcresult 时的现场快照）
    private func requireDeviceCard(timeout: TimeInterval = 30, file: StaticString = #filePath, line: UInt = #line) {
        if waitForExistence("device.deviceCard", timeout: timeout) { return }
        let probes = [
            "device.emptyState", "device.scanButton", "device.bluetoothOverlay",
            "sidebar.navItem.devices", "sidebar.navItem.library", "common.toast"
        ]
        let present = probes.filter { element($0).exists }
        var message = "设备信息卡 \(Int(timeout))s 内未出现；在场元素：\(present.isEmpty ? "（均无）" : present.joined(separator: ", "))"
        if let trace = launchTraceTail() {
            message += "\n启动探针：\n\(trace)"
        }
        XCTFail(message, file: file, line: line)
    }

    /// 元素消失等待
    @discardableResult
    private func waitForDisappearance(_ identifier: String, timeout: TimeInterval = 30) -> Bool {
        waitForElement(identifier, predicate: NSPredicate(format: "exists == false"), timeout: timeout)
    }

    /// 启动被测 App：独立临时库根 + 重置设置（可选关自动同步）
    private func launchApp(
        autoSyncOff: Bool = false,
        reuseLibraryRoot: Bool = false,
        additionalArguments: [String] = []
    ) throws {
        let root: URL
        if reuseLibraryRoot, let existing = state.libraryRoot {
            root = existing
        } else {
            root = FileManager.default.temporaryDirectory
                .appendingPathComponent("beecord-uitest-\(UUID().uuidString)", isDirectory: true)
            try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
            state.libraryRoot = root
        }
        let app = XCUIApplication()
        dismissSystemBluetoothAlert()
        var arguments = ["-resetSettings", "-libraryRoot", root.path, "-uiTestWindow"]
        if autoSyncOff {
            arguments.append("-autoSyncOff")
        }
        arguments.append(contentsOf: additionalArguments)
        app.launchArguments = arguments
        app.launch()
        app.activate()
        self.app = app
        diag("after-launch")
        // 兜底：主窗口未随启动出现（无恢复态冷启动等）时，activate + ⌘N 强制新建主窗口。
        // 2026-10-18 Window 单例场景改造后：主窗由 AppDelegate.applicationDidBecomeActive
        // 检测零窗口自动补建（openWindow），本兜底实际不再触发——保留作防御
        // （Window 场景下 ⌘N 无 New 命令，为无害 no-op；若未来场景回退 WindowGroup 仍有效）。
        if !waitForExistence("sidebar.navItem.devices", timeout: 15) {
            app.activate()
            app.typeKey("n", modifierFlags: .command)
            _ = waitForExistence("sidebar.navItem.devices", timeout: 5)
        }
        // 前序设置用例可能被 macOS 恢复到本轮启动，遮住主窗控件（CI 复选框 Not hittable）。
        // 设备流只使用主窗；关闭辅助设置窗并重新聚焦，保证用例间窗口状态隔离。
        let restoredSettings = app.windows.matching(
            NSPredicate(format: "identifier == 'settings' OR title CONTAINS '设置' OR title CONTAINS 'Settings'")
        ).firstMatch
        if restoredSettings.exists {
            restoredSettings.buttons.element(boundBy: 0).click()
            app.activate()
        }
        diag("after-window-recovery")
    }

    /// CI 取证诊断：打印 runner 侧屏幕与 app 窗口实况到测试日志（print 直达 CI log）。
    /// 定位"CI 早期侧栏缺席/控件缺席"用（本地无害），收敛后可移除。
    private func diag(_ tag: String) {
        let full = NSScreen.main?.frame ?? .zero
        let vis = NSScreen.main?.visibleFrame ?? .zero
        let winCount = app?.windows.count ?? -1
        var winFrame = CGRect.zero
        if winCount > 0 {
            winFrame = app.windows.firstMatch.frame
        }
        let sidebar = app?.descendants(matching: .any).matching(identifier: "sidebar.navItem.devices").firstMatch.exists ?? false
        print("UITEST-DIAG[\(tag)] screen=\(full) visible=\(vis) state=\(String(describing: app?.state)) windows=\(winCount) winFrame=\(winFrame) sidebarDevices=\(sidebar)")
    }

    /// 启动探针尾段（app 侧 LaunchTrace 写入库根；失败信息现场的一部分）
    private func launchTraceTail() -> String? {
        guard let root = state.libraryRoot else { return nil }
        let url = root.appendingPathComponent("uitest-launch-trace.log")
        guard let text = try? String(contentsOf: url, encoding: .utf8) else { return nil }
        return String(text.suffix(600))
    }

    /// 启动进程内 Sim server；端口占用（本机 Sim app 在跑）→ 重试后 XCTSkip
    private func startServerOrSkip(faults: SimFaults = SimFaults(), files: [SimFile]? = nil) throws {
        let server = UITestSimServer(engine: SimEngine(files: files ?? Self.makeSampleFiles(), faults: faults))
        for attempt in 1...3 {
            do {
                try server.start()
                self.state.server = server
                return
            } catch {
                if attempt < 3 {
                    RunLoop.current.run(until: Date().addingTimeInterval(0.5))
                } else {
                    throw XCTSkip("UITestSimServer 无法启动：\(error.localizedDescription)")
                }
            }
        }
    }

    /// 合成 ogg 样本：进程内生成真实 Ogg/Opus 静音流（WebRTC 静音帧 0xF8FFFE/20ms，
    /// 零文件依赖——UITest runner 有沙箱继承，读仓库 Fixtures 会被 TCC 拒绝）。
    private static func makeSampleFiles() -> [SimFile] {
        [
            SimFile(id: "REC_20260101_120000", durationMs: 5_000, data: SyntheticOgg.silence(durationSeconds: 5)),
            SimFile(id: "REC_20260102_093000", durationMs: 30_000, data: SyntheticOgg.silence(durationSeconds: 30)),
            SimFile(id: "REC_20260103_074500", durationMs: 120_000, data: SyntheticOgg.silence(durationSeconds: 120))
        ]
    }

    private static func makeDeleteSampleFiles() -> [SimFile] {
        deleteIDs.enumerated().map { index, id in
            SimFile(id: id, durationMs: UInt32(index + 1) * 1_000,
                    data: SyntheticOgg.silence(durationSeconds: index + 1))
        }
    }

    @discardableResult
    private func waitForDeleteCount(_ count: Int, timeout: TimeInterval = 10) -> Bool {
        waitForElement("device.deleteButton",
                       predicate: NSPredicate(format: "label == %@", "删除手表文件（\(count)）"),
                       timeout: timeout)
    }

    @discardableResult
    private func waitForDownloadCount(_ count: Int, timeout: TimeInterval = 10) -> Bool {
        waitForElement("device.downloadButton",
                       predicate: NSPredicate(format: "label == %@", "下载所选（\(count)）"),
                       timeout: timeout)
    }

    /// 库内某录音目录的入库产物是否齐备（audio.ogg + meta.json）
    private func libraryContainsRecording(_ id: String) -> Bool {
        guard let libraryRoot = state.libraryRoot else { return false }
        let dir = libraryRoot.appendingPathComponent("Library/\(id)")
        return FileManager.default.fileExists(atPath: dir.appendingPathComponent("audio.ogg").path)
            && FileManager.default.fileExists(atPath: dir.appendingPathComponent("meta.json").path)
    }

    private func libraryMeta(_ id: String) -> [String: Any]? {
        guard let libraryRoot = state.libraryRoot else { return nil }
        let url = libraryRoot.appendingPathComponent("Library/\(id)/meta.json")
        guard let data = try? Data(contentsOf: url) else { return nil }
        return try? JSONSerialization.jsonObject(with: data) as? [String: Any]
    }

    private func relaunchApp(additionalArguments: [String] = []) throws {
        app.terminate()
        _ = app.wait(for: .notRunning, timeout: 5)
        try launchApp(reuseLibraryRoot: true, additionalArguments: additionalArguments)
    }

    private func seedTranscript(for id: String) throws {
        guard let libraryRoot = state.libraryRoot, var meta = libraryMeta(id) else {
            throw NSError(domain: "DeviceSyncUITests", code: 1, userInfo: [
                NSLocalizedDescriptionKey: "缺少录音元数据：\(id)"
            ])
        }
        let createdAt = "2026-12-14T02:30:00Z"
        let provenance: [String: Any] = [
            "providerID": "mock",
            "modelID": "Markdown-Test-Model",
            "modelRevision": "v1",
            "runtimeVersion": "test",
            "pipelineVersion": "test"
        ]
        meta["schemaVersion"] = 3
        if var audio = meta["audio"] as? [String: Any] {
            audio["m4a"] = "audio.m4a"
            meta["audio"] = audio
        }
        meta["transcribe"] = ["status": "done"]
        meta["transcription"] = [
            "provenance": provenance,
            "inputFingerprint": "markdown-ui-fingerprint",
            "transcriptFile": "transcript.json",
            "createdAt": createdAt
        ]
        let directory = libraryRoot.appendingPathComponent("Library/\(id)", isDirectory: true)
        try JSONSerialization.data(withJSONObject: meta, options: [.prettyPrinted, .sortedKeys])
            .write(to: directory.appendingPathComponent("meta.json"), options: .atomic)
        let transcript: [String: Any] = [
            "schemaVersion": 1,
            "recordingID": id,
            "segments": [
                ["id": "segment-1", "startMs": 0, "endMs": 2_000, "text": "第一段 Markdown UI 测试。", "words": []],
                ["id": "segment-2", "startMs": 4_000, "endMs": 6_000, "text": "Second segment.", "words": []]
            ],
            "language": "zh",
            "provenance": provenance,
            "inputFingerprint": "markdown-ui-fingerprint",
            "createdAt": createdAt
        ]
        try JSONSerialization.data(withJSONObject: transcript, options: [.prettyPrinted, .sortedKeys])
            .write(to: directory.appendingPathComponent("transcript.json"), options: .atomic)
    }

    /// Library 下的录音目录数（不含 .partial）
    private func libraryRecordingCount() -> Int {
        guard let libraryRoot = state.libraryRoot,
              let entries = try? FileManager.default.contentsOfDirectory(
                  at: libraryRoot.appendingPathComponent("Library"),
                  includingPropertiesForKeys: nil
              ) else {
            return 0
        }
        // 排除 .partial 与 catalog manifest（.catalog.json）等隐藏文件
        return entries.filter { !$0.lastPathComponent.hasPrefix(".") }.count
    }

    /// .partial 残留文件数
    private func partialFileCount() -> Int {
        guard let libraryRoot = state.libraryRoot,
              let entries = try? FileManager.default.contentsOfDirectory(
                  at: libraryRoot.appendingPathComponent("Library/.partial"),
                  includingPropertiesForKeys: nil
              ) else {
            return 0
        }
        return entries.count
    }

    // MARK: - 1. 连接：设备卡 + 文件列表

    func testConnectShowsDeviceCardAndFileList() throws {
        try startServerOrSkip()
        try launchApp(autoSyncOff: true)
        requireDeviceCard()
        XCTAssertTrue(waitForExistence("device.infoCard.battery", timeout: 10))
        XCTAssertTrue(waitForExistence("device.infoCard.storage", timeout: 10))
        for id in Self.sampleIDs {
            XCTAssertTrue(
                waitForExistence("device.fileTable.row.\(id)", timeout: 10),
                "文件行 \(id) 存在"
            )
            XCTAssertTrue(
                waitForStatus(id, equal: "未下载", timeout: 10),
                "行 \(id) 初始未下载（自动同步已关）"
            )
        }
    }

    // MARK: - 2. 勾选下载：行校验 + toast + 库产物

    func testDownloadSelectedVerifiesAndWritesLibrary() throws {
        try startServerOrSkip()
        try launchApp(autoSyncOff: true)
        let target = Self.sampleIDs[2]  // 最小文件
        requireDeviceCard()
        XCTAssertTrue(waitForExistence("device.fileTable.row.\(target).status", timeout: 10))

        element("device.fileTable.row.\(target).checkbox").click()
        let downloadButton = element("device.downloadButton")
        XCTAssertTrue(waitForExistence("device.downloadButton", timeout: 5))
        let title = downloadButton.label
        XCTAssertTrue(title.contains("下载所选") && title.contains("1"), "按钮标题含选中数，实际：\(title)")
        downloadButton.click()

        XCTAssertTrue(
            waitForStatus(target, equal: "✓ 已校验"),
            "行状态变为 ✓ 已校验"
        )
        // toast 驻留 2s：0.2s 步进轮询，避免 XCTWaiter 1s 轮询错过窗口
        XCTAssertTrue(pollElementExists("common.toast", timeout: 15), "同步完成 toast 出现")
        XCTAssertTrue(libraryContainsRecording(target), "库目录出现 audio.ogg + meta.json")
        XCTAssertEqual(libraryRecordingCount(), 1, "仅所选文件入库")
    }

    // MARK: - 3. 自动同步：全部校验 + 进度推进至终态后消失 + 库内 3 目录

    func testAutoSyncDownloadsAll() throws {
        // 中度限速：853KB 总量 @100KB/s ≈ 8.5s 进度可见窗口，50ms 轮询稳定采到 ≥0.9 峰值
        // （全速 loopback 下窗口仅数百毫秒，0.9 阈值本质是采样抖动；提前 break 避开
        // 元素消失瞬间的 .value 竞态——该竞态 XCUITest 记为失败且不可捕获）
        // 静音 ogg 总量仅 ~24KB：4KB/s 限速 ≈ 6s 进度窗口（100KB/s 会亚秒完成无窗口）
        var faults = SimFaults()
        faults.throttleBytesPerSecond = 4_096
        try startServerOrSkip(faults: faults)
        try launchApp()
        requireDeviceCard()
        // 进度条仅在同步期存在（完成即收敛 nil）：先确认出现并推进到近满，
        // 再确认其随完成消失（终态 1 的快照同 runloop 收敛，AX 不可稳定捕捉等值）
        // AXValue 实测为 NSNumber 0-1；XCTNSPredicateExpectation 对 value 谓词不可靠，
        // 故直接轮询 .value 取峰值（完成前 progress 即收敛 nil，1.0 渲染窗不可采样）
        let deadline = Date().addingTimeInterval(30)
        var peak = 0.0
        while Date() < deadline {
            let progress = element("device.downloadProgress")
            if progress.exists, let value = progress.value as? NSNumber {
                peak = max(peak, value.doubleValue)
                if peak >= 0.9 { break }
            }
            RunLoop.current.run(until: Date().addingTimeInterval(0.05))
        }
        XCTAssertGreaterThanOrEqual(peak, 0.9, "整体进度推进 ≥ 90%（实际峰值 \(peak)）")
        XCTAssertTrue(
            waitForDisappearance("device.downloadProgress", timeout: 30),
            "完成后进度条收敛消失"
        )
        for id in Self.sampleIDs {
            XCTAssertTrue(
                waitForStatus(id, equal: "✓ 已校验"),
                "自动同步完成：行 \(id) 已校验"
            )
        }
        for id in Self.sampleIDs {
            XCTAssertTrue(libraryContainsRecording(id), "库内存在 \(id)")
        }
        XCTAssertEqual(libraryRecordingCount(), 3, "库内 3 个录音目录")
    }

    // MARK: - 4. 限速下载中取消：进度消失 + 行回未下载 + .partial 清理

    func testCancelDuringDownload() throws {
        var faults = SimFaults()
        faults.throttleBytesPerSecond = 4_096
        try startServerOrSkip(faults: faults)
        try launchApp()

        requireDeviceCard()
        let firstRow = Self.sampleIDs[0]  // 最新文件最大（660KB @4KB/s，下载可持续数十秒）
        XCTAssertTrue(
            waitForStatusPrefix(firstRow, "下载中"),
            "下载已开始（行进入下载中）"
        )
        XCTAssertTrue(waitForExistence("device.downloadProgress", timeout: 10), "进度条出现")

        element("device.cancelButton").click()
        XCTAssertTrue(
            waitForDisappearance("device.downloadProgress", timeout: 10),
            "进度条消失"
        )
        XCTAssertTrue(
            waitForStatus(firstRow, equal: "未下载", timeout: 10),
            "行状态回未下载"
        )
        XCTAssertTrue(
            waitForElement(
                "device.fileTable",
                predicate: NSPredicate(block: { _, _ in self.partialFileCount() == 0 }),
                timeout: 10
            ),
            ".partial 残留已清理"
        )
        XCTAssertEqual(libraryRecordingCount(), 0, "取消后无入库目录")
    }

    // MARK: - 设备文件批量删除（FILE_DELETE v0.4）

    func testDeviceDeleteCancelPreservesMixedSelection() throws {
        try startServerOrSkip(files: Self.makeDeleteSampleFiles())
        try launchApp(autoSyncOff: true)
        requireDeviceCard()
        let verified = Self.deleteIDs[0]
        element("device.fileTable.row.\(verified).checkbox").click()
        element("device.downloadButton").click()
        XCTAssertTrue(waitForStatus(verified, equal: "✓ 已校验"))

        element("device.fileTable.row.\(verified).checkbox").click()
        element("device.fileTable.row.\(Self.deleteIDs[1]).checkbox").click()
        XCTAssertTrue(waitForDeleteCount(2))
        XCTAssertTrue(waitForDownloadCount(1), "已校验行参与删除，但不计入待下载")
        element("device.deleteButton").click()
        XCTAssertTrue(waitForExistence("device.deleteDialog"))
        XCTAssertTrue(app.staticTexts["从手表删除 2 条录音？"].exists)
        XCTAssertTrue(app.staticTexts["Mac 副本已校验"].exists)
        XCTAssertTrue(app.staticTexts["未下载或未校验"].exists)
        element("device.deleteCancelButton").click()
        XCTAssertTrue(waitForDisappearance("device.deleteDialog"))
        XCTAssertTrue(waitForDeleteCount(2), "取消不得清空混合选择")
        XCTAssertTrue(waitForDownloadCount(1))
        XCTAssertEqual(state.server?.deleteRequestCount, 0)
        XCTAssertEqual(libraryRecordingCount(), 1)
        for id in Self.deleteIDs {
            XCTAssertTrue(element("device.fileTable.row.\(id)").exists)
        }

        element("device.downloadButton").click()
        XCTAssertTrue(waitForStatus(Self.deleteIDs[1], equal: "✓ 已校验"))
        XCTAssertTrue(waitForDeleteCount(1), "下载后仅取消本次下载项，原先已校验选择保留")
        XCTAssertTrue(waitForDownloadCount(0))
        XCTAssertEqual(libraryRecordingCount(), 2)
        XCTAssertEqual(state.server?.deleteRequestCount, 0)
    }

    func testDeviceDeleteAllVerifiedKeepsMacLibraryByteForByte() throws {
        let files = Self.makeDeleteSampleFiles()
        try startServerOrSkip(files: files)
        try launchApp()
        requireDeviceCard()
        for id in Self.deleteIDs {
            XCTAssertTrue(waitForStatus(id, equal: "✓ 已校验", timeout: 30))
        }
        let originals = try Dictionary(uniqueKeysWithValues: files.map { file in
            (file.id, try Data(contentsOf: state.libraryRoot!
                .appendingPathComponent("Library/\(file.id)/audio.ogg")))
        })

        element("device.selectVerifiedButton").click()
        XCTAssertTrue(waitForDeleteCount(3))
        XCTAssertTrue(waitForDownloadCount(0))
        element("device.deleteButton").click()
        XCTAssertTrue(waitForExistence("device.deleteDialog"))
        XCTAssertTrue(app.staticTexts["所有选中录音均已在 Mac 录音库中校验，Mac 副本会保留。"].exists)
        element("device.deleteConfirmButton").click()
        XCTAssertTrue(waitForExistence("device.fileTable.emptyState"))
        XCTAssertTrue(waitForElement("device.deleteResult.title",
                                     predicate: NSPredicate(format: "value == %@", "已从手表删除 3 条录音")))
        XCTAssertFalse(element("device.deleteRetryButton").exists)
        XCTAssertEqual(state.server?.deleteRequestCount, 3)
        XCTAssertEqual(libraryRecordingCount(), 3)
        for file in files {
            let current = try Data(contentsOf: state.libraryRoot!
                .appendingPathComponent("Library/\(file.id)/audio.ogg"))
            XCTAssertEqual(current, originals[file.id])
        }
    }

    func testDeviceDeletePartialFailureSelectsRemainingAndRequiresConfirmation() throws {
        var faults = SimFaults()
        faults.deleteStorageErrorIDs = [Self.deleteIDs[1]]
        try startServerOrSkip(faults: faults, files: Self.makeDeleteSampleFiles())
        try launchApp(autoSyncOff: true)
        requireDeviceCard()
        XCTAssertTrue(waitForExistence("device.fileTable.row.\(Self.deleteIDs[2])"))
        element("device.selectAllCheckbox").click()
        XCTAssertTrue(waitForDeleteCount(3))
        element("device.deleteButton").click()
        element("device.deleteConfirmButton").click()
        XCTAssertTrue(waitForExistence("device.deleteRetryButton"))
        XCTAssertEqual(text(element("device.deleteResult.title")), "已删除 1 条，2 条未处理")
        XCTAssertTrue(text(element("device.deleteResult.copy")).contains("失败 1 条"))
        XCTAssertTrue(text(element("device.deleteResult.copy")).contains("未执行 1 条"))
        XCTAssertEqual(state.server?.deleteRequestCount, 2)

        state.server?.updateFaults { $0.deleteStorageErrorIDs = [] }
        element("device.deleteRetryButton").click()
        XCTAssertTrue(waitForDisappearance("device.deleteResult"))
        XCTAssertTrue(waitForDeleteCount(2), "只重选原批次中仍存在的两项")
        element("device.deleteButton").click()
        XCTAssertTrue(waitForExistence("device.deleteDialog"), "重试仍须整批确认")
        element("device.deleteConfirmButton").click()
        XCTAssertTrue(waitForElement("device.deleteResult.title",
                                     predicate: NSPredicate(format: "value == %@", "已从手表删除 2 条录音")))
        XCTAssertEqual(state.server?.deleteRequestCount, 4)
        XCTAssertTrue(waitForExistence("device.fileTable.emptyState"))
    }

    func testDeviceDeleteUnsupportedRestoresSelection() throws {
        var faults = SimFaults()
        faults.deleteUnsupported = true
        try startServerOrSkip(faults: faults, files: Self.makeDeleteSampleFiles())
        try launchApp(autoSyncOff: true)
        requireDeviceCard()
        XCTAssertTrue(waitForExistence("device.fileTable.row.\(Self.deleteIDs[2])"))
        element("device.selectAllCheckbox").click()
        element("device.deleteButton").click()
        element("device.deleteConfirmButton").click()
        XCTAssertTrue(waitForElement(
            "device.deleteResult.copy",
            predicate: NSPredicate(format: "value CONTAINS %@", "当前固件不支持删除手表文件")
        ))
        XCTAssertTrue(waitForDeleteCount(3), "4003 后恢复原批次选择")
        XCTAssertEqual(state.server?.deleteRequestCount, 1)
        for id in Self.deleteIDs {
            XCTAssertTrue(element("device.fileTable.row.\(id)").exists)
        }
    }

    func testDeviceDeleteDisconnectNeverContinuesWithoutNewConfirmation() throws {
        var faults = SimFaults()
        faults.disconnectAfterDelete = 1
        try startServerOrSkip(faults: faults, files: Self.makeDeleteSampleFiles())
        try launchApp(autoSyncOff: true)
        requireDeviceCard()
        XCTAssertTrue(waitForExistence("device.fileTable.row.\(Self.deleteIDs[2])"))
        element("device.selectAllCheckbox").click()
        element("device.deleteButton").click()
        element("device.deleteConfirmButton").click()

        XCTAssertTrue(waitForExistence("device.deleteRetryButton", timeout: 30))
        XCTAssertEqual(text(element("device.deleteResult.title")), "已删除 1 条，2 条未处理")
        XCTAssertTrue(text(element("device.deleteResult.copy")).contains("未自动续删"))
        XCTAssertEqual(state.server?.deleteRequestCount, 1)
        XCTAssertTrue(waitForDisappearance("device.fileTable.row.\(Self.deleteIDs[0])"))
        XCTAssertTrue(element("device.fileTable.row.\(Self.deleteIDs[1])").exists)
        XCTAssertTrue(element("device.fileTable.row.\(Self.deleteIDs[2])").exists)

        state.server?.updateFaults { $0.disconnectAfterDelete = nil }
        element("device.deleteRetryButton").click()
        XCTAssertTrue(waitForDeleteCount(2))
        element("device.deleteButton").click()
        XCTAssertTrue(waitForExistence("device.deleteDialog"))
        element("device.deleteCancelButton").click()
        XCTAssertTrue(waitForDisappearance("device.deleteDialog"))
        XCTAssertTrue(waitForDeleteCount(2))
        XCTAssertEqual(state.server?.deleteRequestCount, 1, "重连和取消确认均未续删")
    }

    func testDeviceDeleteTimeoutShowsProgressAndReconciledResult() throws {
        var faults = SimFaults()
        faults.deleteSilentAt = 1
        try startServerOrSkip(faults: faults, files: Self.makeDeleteSampleFiles())
        try launchApp(autoSyncOff: true)
        requireDeviceCard()
        XCTAssertTrue(waitForExistence("device.fileTable.row.\(Self.deleteIDs[2])"))
        element("device.selectAllCheckbox").click()
        element("device.deleteButton").click()
        element("device.deleteConfirmButton").click()
        XCTAssertTrue(waitForExistence("device.deleteProgress"))
        let deleteProgressValue = element("device.deleteProgress").value
        XCTAssertTrue(
            (deleteProgressValue as? NSNumber)?.doubleValue == 0 || (deleteProgressValue as? String) == "0.000",
            "删除进度初始应为 0：\(String(describing: deleteProgressValue))"
        )
        XCTAssertFalse(element("device.refreshButton").isEnabled)
        XCTAssertFalse(element("device.selectAllCheckbox").isEnabled)
        XCTAssertFalse(element("device.deleteButton").isEnabled)

        XCTAssertTrue(waitForExistence("device.deleteRetryButton", timeout: 15))
        XCTAssertEqual(text(element("device.deleteResult.title")), "已删除 1 条，2 条未处理")
        XCTAssertTrue(text(element("device.deleteResult.copy")).contains("未自动重发"))
        XCTAssertEqual(state.server?.deleteRequestCount, 1)
    }

    // MARK: - 6. 库流：同步入列 + 选择出现播放器（Phase C）

    /// 库流前置：供源 + 启动 + 切库页 + 首行转码完成（有界等待）
    /// 侧栏可见性保障（同骨架类）：小屏折叠时 ⌃⌘S 展开后再导航。
    private func ensureSidebarVisible() {
        let sidebar = element("sidebar.navItem.devices")
        if sidebar.waitForExistence(timeout: 3) { return }
        app.typeKey("s", modifierFlags: [.control, .command])
        _ = sidebar.waitForExistence(timeout: 5)
    }

    private func prepareLibraryWithReadyRows() throws {
        try startServerOrSkip()
        try launchApp()
        ensureSidebarVisible()
        element("sidebar.navItem.library").click()
        let first = Self.sampleIDs[0]
        XCTAssertTrue(
            waitForExistence("library.recordingTable.row.\(first)", timeout: 60),
            "同步后库列表行出现"
        )
        // 就绪以 test 侧 m4a 产物为准（自建 tmp 目录 runner 可读；避免徽标值轮询的 AX 时序脆性）
        let m4aURL = state.libraryRoot!.appendingPathComponent("Library/\(first)/audio.m4a")
        XCTAssertTrue(
            pollFileExists(m4aURL, timeout: 60),
            "首行转码完成（audio.m4a 产物出现）"
        )
    }

    private func showLibraryRecording(id: String) {
        ensureSidebarVisible()
        element("sidebar.navItem.library").click()
        XCTAssertTrue(waitForExistence("library.recordingTable.row.\(id)", timeout: 30))
        if element("library.selectRecentButton").waitForExistence(timeout: 3) {
            element("library.selectRecentButton").click()
        }
        XCTAssertTrue(waitForExistence("library.player.playButton", timeout: 30))
    }

    func testSyncPopulatesLibraryAndShowsDetail() throws {
        try prepareLibraryWithReadyRows()
        element("library.selectRecentButton").click()
        XCTAssertTrue(waitForExistence("library.player.playButton", timeout: 15), "详情播放器出现")
        XCTAssertTrue(waitForExistence("library.waveform", timeout: 15), "波形出现")
        XCTAssertEqual(element("library.waveform").frame.height, 96, accuracy: 1, "原生轻量主波形固定 96pt")
        XCTAssertFalse(element("library.waveform.zoomIn").exists, "缩放入口保留在 AX action，不占常驻按钮")
        XCTAssertFalse(element("library.waveform.zoomOut").exists)
        XCTAssertFalse(element("library.waveform.reset").exists)
        XCTAssertFalse(element("library.waveform.overview").exists, "全程定位由走带进度承担，不重复显示总览")
        XCTAssertTrue(waitForExistence("library.waveform.rangeText", timeout: 5), "局部波形标明可见范围与总时长")
        XCTAssertTrue(text(element("library.waveform.rangeText")).contains("0:00–0:06 /"))
        XCTAssertGreaterThan(element("library.detailScrollView").frame.height, 180, "正文获得主要剩余高度")
        let libraryHeader = element("library.pageHeader").frame
        let detailHeader = element("library.detailHeader").frame
        XCTAssertEqual(libraryHeader.height, 52, accuracy: 1, "录音列表顶栏 52pt")
        XCTAssertEqual(detailHeader.height, 52, accuracy: 1, "详情顶栏 52pt")
        XCTAssertEqual(libraryHeader.minY, detailHeader.minY, accuracy: 1, "两栏顶栏横线同高")
        XCTAssertEqual(element("library.recordingList").frame.maxX, element("library.detail").frame.minX,
                       accuracy: 1.5, "列表右缘与详情左缘共用竖向分隔")
        XCTAssertEqual(element("sidebar.brand").frame.height, 52, accuracy: 1, "品牌头沿用原 52pt 顶栏")
        XCTAssertEqual(element("sidebar.brand").frame.maxY, libraryHeader.maxY, accuracy: 1, "品牌头底边与贯通横线对齐")
        XCTAssertGreaterThanOrEqual(element("sidebar.navItem.devices").frame.minY, element("sidebar.brand").frame.maxY)
        XCTAssertEqual(app.buttons.matching(identifier: "sidebar.toggleButton").count, 1, "折叠入口只有一个实例")
        XCTAssertEqual(element("sidebar.toggleButton").label, "折叠导航栏")
        XCTAssertLessThanOrEqual(element("sidebar.toggleButton").frame.maxX, element("sidebar").frame.maxX)
        XCTAssertEqual(element("library.pageTitle").frame.minX, element("library.recordingList").frame.minX + 20,
                       accuracy: 1.5, "展开时列表标题自然左对齐")
        let titleBeforeCollapse = element("library.renameField").value as? String
        element("sidebar.toggleButton").click()
        XCTAssertTrue(waitForElement("sidebar", predicate: NSPredicate(block: { element, _ in
            (element as? XCUIElement)?.frame.width == 72
        }), timeout: 5), "导航收起为 72pt 图标栏")
        XCTAssertEqual(element("library.renameField").value as? String, titleBeforeCollapse,
                       "折叠导航不重建或替换当前录音")
        XCTAssertTrue(element("library.player.playButton").exists)
        XCTAssertEqual(app.buttons.matching(identifier: "sidebar.toggleButton").count, 1, "收起后仍只有一个折叠入口")
        XCTAssertEqual(element("sidebar.toggleButton").label, "展开导航栏")
        XCTAssertLessThanOrEqual(element("sidebar.toggleButton").frame.maxX, element("sidebar").frame.maxX)
        XCTAssertEqual(element("library.pageTitle").frame.minX, element("library.recordingList").frame.minX + 20,
                       accuracy: 1.5, "收起后列表标题不为折叠按钮留位")
        element("sidebar.toggleButton").click()
        XCTAssertTrue(waitForElement("sidebar", predicate: NSPredicate(block: { element, _ in
            (element as? XCUIElement)?.frame.width == 216
        }), timeout: 5), "再次点击恢复 216pt 导航")
        XCTAssertEqual(element("sidebar.toggleButton").label, "折叠导航栏")
        XCTAssertLessThanOrEqual(element("sidebar.toggleButton").frame.maxX, element("sidebar").frame.maxX)
        // 方案 A 定案操作行：导出合并下拉——展开断言音频三项与转写项，点 m4a 触发 NSSavePanel（AX 取消）
        XCTAssertTrue(waitForExistence("library.exportButton", timeout: 5), "导出下拉存在")
        element("library.exportButton").click()
        let m4aItem = app.menuItems["library.exportMenuItem.m4a"]
        let wavItem = app.menuItems["library.exportMenuItem.wav"]
        let oggItem = app.menuItems["library.exportMenuItem.ogg"]
        let markdownItem = app.menuItems["library.exportMenuItem.transcriptMarkdown"]
        XCTAssertTrue(m4aItem.waitForExistence(timeout: 5), "导出菜单含 m4a")
        XCTAssertTrue(wavItem.waitForExistence(timeout: 5), "导出菜单含 wav")
        XCTAssertTrue(oggItem.waitForExistence(timeout: 5), "导出菜单含 ogg（原始）")
        XCTAssertTrue(markdownItem.waitForExistence(timeout: 5), "导出菜单含转写 Markdown")
        XCTAssertFalse(markdownItem.isEnabled, "未完成转写时 Markdown 导出禁用")
        m4aItem.click()
        // NSSavePanel 的 AX 形态是 AXWindow + subrole=AXDialog——XCUITest 按 subrole
        // 归类为 .dialog，不进 app.windows（CI run 39046000493 谓词打满 10s 实录）；
        // 点击后 app 长时间不 idle（等待 app idle 5.5s）即面板已模态弹出。
        let panelShown = waitForElement(
            "library.detailTabs",
            predicate: NSPredicate(block: { _, _ in
                (self.app?.dialogs.count ?? 0) >= 1 || (self.app?.sheets.count ?? 0) >= 1
            }),
            timeout: 10
        )
        XCTAssertTrue(panelShown, "导出 m4a 弹出 NSSavePanel（dialog/sheet 存在）")
        let savePanel = app.dialogs.count > 0 ? app.dialogs.firstMatch : app.sheets.firstMatch
        let cancel = savePanel.descendants(matching: .button)
            .matching(NSPredicate(format: "title IN {'Cancel', '取消'}"))
            .firstMatch
        XCTAssertTrue(cancel.waitForExistence(timeout: 5), "保存面板提供取消按钮")
        cancel.click()
        let panelClosed = XCTNSPredicateExpectation(
            predicate: NSPredicate(format: "exists == false"),
            object: savePanel
        )
        XCTAssertEqual(XCTWaiter().wait(for: [panelClosed], timeout: 5), .completed, "取消后保存面板关闭")
        XCTAssertTrue(waitForExistence("library.detailTabs", timeout: 5), "Tab 分段出现")
        element("library.detailTabs.summary").click()
        XCTAssertTrue(element("library.detailTabs.summary").isSelected, "AI 纪要页签可切换")
        XCTAssertTrue(app.staticTexts["生成会议纪要需要已配置的 AI 端点与完成转写"].waitForExistence(timeout: 5))
        element("library.detailTabs.transcript").click()
        XCTAssertTrue(element("library.detailTabs.transcript").isSelected)
    }

    func testTranscriptMarkdownExport() throws {
        try prepareLibraryWithReadyRows()
        let id = Self.sampleIDs[0]
        let title = try XCTUnwrap(libraryMeta(id)?["title"] as? String)
        try seedTranscript(for: id)
        try relaunchApp()
        showLibraryRecording(id: id)
        XCTAssertTrue(waitForExistence("library.transcript.restartButton", timeout: 10))

        element("library.exportButton").click()
        var markdownItem = app.menuItems["library.exportMenuItem.transcriptMarkdown"]
        XCTAssertTrue(markdownItem.waitForExistence(timeout: 5))
        XCTAssertTrue(markdownItem.isEnabled, "完成转写后 Markdown 导出可用")
        markdownItem.click()
        let panelShown = waitForElement(
            "library.detailTabs",
            predicate: NSPredicate(block: { _, _ in
                (self.app?.dialogs.count ?? 0) >= 1 || (self.app?.sheets.count ?? 0) >= 1
            }),
            timeout: 10
        )
        XCTAssertTrue(panelShown, "Markdown 导出使用系统保存面板")
        let savePanel = app.dialogs.count > 0 ? app.dialogs.firstMatch : app.sheets.firstMatch
        let cancel = savePanel.descendants(matching: .button)
            .matching(NSPredicate(format: "title IN {'Cancel', '取消'}"))
            .firstMatch
        XCTAssertTrue(cancel.waitForExistence(timeout: 5))
        cancel.click()
        XCTAssertTrue(waitForExistence("library.exportButton", timeout: 5))

        let exportURL = state.libraryRoot!.appendingPathComponent("transcript-export.md")
        try relaunchApp(additionalArguments: ["-transcriptExportPath", exportURL.path])
        showLibraryRecording(id: id)
        XCTAssertTrue(waitForExistence("library.transcript.restartButton", timeout: 10))
        element("library.exportButton").click()
        markdownItem = app.menuItems["library.exportMenuItem.transcriptMarkdown"]
        XCTAssertTrue(markdownItem.waitForExistence(timeout: 5))
        XCTAssertTrue(markdownItem.isEnabled)
        markdownItem.click()

        XCTAssertTrue(pollFileExists(exportURL, timeout: 10), "Markdown 文件实际写入目标路径")
        let data = try Data(contentsOf: exportURL)
        XCTAssertFalse(data.starts(with: [0xEF, 0xBB, 0xBF]))
        let markdown = try XCTUnwrap(String(data: data, encoding: .utf8))
        XCTAssertTrue(markdown.hasPrefix("# \(title)\n\n- 录制时间："))
        XCTAssertTrue(markdown.contains("- 时长：00:02:00\n"))
        XCTAssertTrue(markdown.contains("- 转写模型：Markdown-Test-Model（v1）\n"))
        XCTAssertTrue(markdown.contains("[00:00:00] 第一段 Markdown UI 测试。"))
        XCTAssertTrue(markdown.contains("[00:00:04] Second segment."))
    }

    /// 沙盒导出回归：必须启用 App Sandbox（带 entitlements 签名）运行才有效。
    /// 种子库放在 runner 容器 tmp（被测 App 具备只读权限且 m4a 已就绪、不回写库目录），
    /// 文件名框只填 UUID 唯一纯文件名，由面板在默认目录保存——默认目录在 App 容器外，
    /// 只能靠真实 NSSavePanel 的 Powerbox 授权写目标文件本身（与保存到 ~/Downloads 一致）。
    /// 路径经剪贴板 Cmd+V 粘贴而非 typeText，避免输入法 Unicode 注入权限弹窗。
    /// 防回归点：临时文件若建在目标目录会因沙盒拒绝创建而报
    /// `The file “.audio-export-…tmp” doesn’t exist.`（Code=4）。
    func testAudioExportViaSavePanel() throws {
        let id = "REC_20260103_074500"
        let root = URL(fileURLWithPath: NSHomeDirectory(), isDirectory: true)
            .appendingPathComponent("tmp/uitest-audio-seed-\(UUID().uuidString)", isDirectory: true)
        let recordDir = root.appendingPathComponent("Library/\(id)", isDirectory: true)
        try FileManager.default.createDirectory(at: recordDir, withIntermediateDirectories: true)
        let m4aURL = recordDir.appendingPathComponent("audio.m4a")
        try makeSeedM4A(at: m4aURL)
        let oggData = SyntheticOgg.silence(durationSeconds: 2)
        try oggData.write(to: recordDir.appendingPathComponent("audio.ogg"))
        let meta: [String: Any] = [
            "schemaVersion": 3,
            "id": id,
            "title": "导出沙盒测试录音",
            "source": [
                "fileID": id, "deviceName": "Beecord", "deviceModel": "Beecord", "fwVersion": "0.0.0"
            ],
            "durationMs": 2000,
            "sizeBytes": oggData.count,
            "crc16": 0,
            "format": "ogg-opus",
            "sampleRate": 16000,
            "channels": 1,
            "recordedAt": "2026-01-03T07:45:00Z",
            "importedAt": "2026-01-03T07:45:10Z",
            "audio": ["ogg": "audio.ogg", "m4a": "audio.m4a"],
            "transcribe": ["status": "none"],
            "summary": ["status": "none"]
        ]
        try JSONSerialization.data(withJSONObject: meta, options: [.sortedKeys])
            .write(to: recordDir.appendingPathComponent("meta.json"))
        state.libraryRoot = root

        let launched = XCUIApplication()
        launched.launchArguments = ["-resetSettings", "-autoSyncOff", "-libraryRoot", root.path, "-uiTestWindow"]
        launched.launch()
        launched.activate()
        app = launched
        ensureSidebarVisible()
        element("sidebar.navItem.library").click()
        XCTAssertTrue(waitForExistence("library.recordingTable.row.\(id)", timeout: 30), "本地种子录音出现在库列表")
        showLibraryRecording(id: id)
        XCTAssertTrue(waitForExistence("library.exportButton", timeout: 10), "导出按钮出现")

        let runToken = UUID().uuidString
        let newName = "beecord-uitest-\(runToken)-new.wav"
        let overwriteName = "beecord-uitest-\(runToken)-overwrite.wav"
        let m4aName = "beecord-uitest-\(runToken)-copy.m4a"
        defer {
            app.terminate()
        }

        let (newURL, newToasts, newError) = performExport(menuItemID: "library.exportMenuItem.wav", fileName: newName, minBytes: 44)
        XCTAssertNil(newError, "WAV 导出失败：\(newError ?? "")；toasts=\(newToasts)")
        guard let wavURL = newURL, newError == nil else { return }
        let wavData = try XCTUnwrap(try? Data(contentsOf: wavURL), "读取导出的 WAV")
        XCTAssertEqual(String(data: wavData.prefix(4), encoding: .ascii), "RIFF")
        XCTAssertEqual(String(data: wavData.subdata(in: 8..<12), encoding: .ascii), "WAVE")
        let sampleRate = UInt32(wavData[24]) | (UInt32(wavData[25]) << 8)
            | (UInt32(wavData[26]) << 16) | (UInt32(wavData[27]) << 24)
        XCTAssertEqual(sampleRate, 16000, "WAV 采样率取 ASBD 16 kHz")
        XCTAssertTrue(newToasts.contains("已导出"), "WAV 导出成功 toast 出现过；实际 toasts=\(newToasts)")

        let (seedOverwriteURL, _, seedErr) = performExport(
            menuItemID: "library.exportMenuItem.wav", fileName: overwriteName, minBytes: 44
        )
        XCTAssertNil(seedErr, "覆盖前首次导出失败：\(seedErr ?? "")")
        guard let overwriteURL = seedOverwriteURL else { return }
        let firstInode = (try? FileManager.default.attributesOfItem(atPath: overwriteURL.path))?[.systemFileNumber] as? NSNumber

        exportViaSavePanel(menuItemID: "library.exportMenuItem.wav", fileName: overwriteName, expectReplace: true)
        let overwriteDeadline = Date().addingTimeInterval(15)
        var replaced = false
        var overwriteToasts: [String] = []
        while Date() < overwriteDeadline {
            for t in [exportToastText()] where t != "none" && !overwriteToasts.contains(t) {
                overwriteToasts.append(t)
            }
            let currentInode = (try? FileManager.default.attributesOfItem(atPath: overwriteURL.path))?[.systemFileNumber] as? NSNumber
            let size = ((try? Data(contentsOf: overwriteURL)) ?? Data()).count
            if let currentInode, currentInode != firstInode, size > 44, overwriteToasts.contains("已导出") {
                replaced = true
                break
            }
            if overwriteToasts.contains(where: { $0.contains("导出失败") }) { break }
            Thread.sleep(forTimeInterval: 0.2)
        }
        XCTAssertTrue(replaced, "同名 WAV 经替换确认后覆盖原文件；toasts=\(overwriteToasts)")

        let (m4aCopyURL, m4aToasts, m4aErr) = performExport(menuItemID: "library.exportMenuItem.m4a", fileName: m4aName, minBytes: 1)
        XCTAssertNil(m4aErr, "m4a 导出失败：\(m4aErr ?? "")；toasts=\(m4aToasts)")
        guard let copiedM4AURL = m4aCopyURL, m4aErr == nil else { return }
        let copiedM4A = try XCTUnwrap(try? Data(contentsOf: copiedM4AURL), "读取导出的 m4a")
        let seedM4A = try XCTUnwrap(try? Data(contentsOf: m4aURL), "读取源 m4a")
        XCTAssertEqual(copiedM4A, seedM4A, "m4a 直拷内容一致")
        XCTAssertTrue(m4aToasts.contains("已导出"), "m4a 成功 toast 出现过")
    }

    private func makeSeedM4A(at url: URL) throws {
        let sampleRate: Double = 16_000
        let settings: [String: Any] = [
            AVFormatIDKey: kAudioFormatMPEG4AAC,
            AVSampleRateKey: sampleRate,
            AVNumberOfChannelsKey: 1,
            AVEncoderBitRateKey: 32_000
        ]
        let format = try XCTUnwrap(
            AVAudioFormat(commonFormat: .pcmFormatFloat32, sampleRate: sampleRate, channels: 1, interleaved: false)
        )
        let frames = AVAudioFrameCount(sampleRate * 2)
        let buffer = try XCTUnwrap(AVAudioPCMBuffer(pcmFormat: format, frameCapacity: frames))
        buffer.frameLength = frames
        if let channel = buffer.floatChannelData?[0] {
            for index in 0..<Int(frames) {
                channel[index] = Float(sin(Double(index) * 2 * Double.pi * 440 / sampleRate)) * 0.3
            }
        }
        do {
            let file = try AVAudioFile(forWriting: url, settings: settings, commonFormat: .pcmFormatFloat32, interleaved: false)
            try file.write(from: buffer)
        }
    }

    private func exportCandidateDirectories() -> [URL] {
        let realHome: URL = {
            if let pw = getpwuid(getuid()), let dir = pw.pointee.pw_dir {
                return URL(fileURLWithPath: String(cString: dir), isDirectory: true)
            }
            return FileManager.default.homeDirectoryForCurrentUser
        }()
        let appContainer = realHome.appendingPathComponent(
            "Library/Containers/com.beeuc.beecord.studio/Data", isDirectory: true
        )
        return [
            realHome.appendingPathComponent("Downloads", isDirectory: true),
            realHome.appendingPathComponent("Documents", isDirectory: true),
            realHome.appendingPathComponent("Desktop", isDirectory: true),
            appContainer.appendingPathComponent("Downloads", isDirectory: true),
            appContainer.appendingPathComponent("Documents", isDirectory: true),
            URL(fileURLWithPath: "/tmp", isDirectory: true),
            URL(fileURLWithPath: "/private/tmp", isDirectory: true)
        ]
    }

    private func findExportedFile(named fileName: String, minBytes: Int) -> URL? {
        for dir in exportCandidateDirectories() {
            let candidate = dir.appendingPathComponent(fileName)
            if ((try? Data(contentsOf: candidate))?.count ?? 0) >= minBytes {
                return candidate
            }
        }
        return nil
    }

    private func performExport(
        menuItemID: String, fileName: String, minBytes: Int
    ) -> (url: URL?, toasts: [String], error: String?) {
        exportViaSavePanel(menuItemID: menuItemID, fileName: fileName, expectReplace: false)
        var seenToasts: [String] = []
        let deadline = Date().addingTimeInterval(15)
        while Date() < deadline {
            let toast = exportToastText()
            if toast != "none", !seenToasts.contains(toast) { seenToasts.append(toast) }
            if let url = findExportedFile(named: fileName, minBytes: minBytes) {
                Thread.sleep(forTimeInterval: 0.2)
                let t2 = exportToastText()
                if t2 != "none", !seenToasts.contains(t2) { seenToasts.append(t2) }
                return (url, seenToasts, nil)
            }
            if let failure = seenToasts.first(where: { $0.contains("导出失败") }) {
                return (nil, seenToasts, failure)
            }
            Thread.sleep(forTimeInterval: 0.2)
        }
        return (nil, seenToasts, "导出超时且未找到目标文件；toasts=\(seenToasts)")
    }

    private func exportViaSavePanel(menuItemID: String, fileName: String, expectReplace: Bool) {
        element("library.exportButton").click()
        let item = app.menuItems[menuItemID]
        XCTAssertTrue(item.waitForExistence(timeout: 5), "导出菜单项 \(menuItemID) 出现")
        item.click()

        let panelDeadline = Date().addingTimeInterval(10)
        while Date() < panelDeadline, app.dialogs.count == 0, app.sheets.count == 0 {
            Thread.sleep(forTimeInterval: 0.2)
        }
        let panel = app.dialogs.count > 0 ? app.dialogs.firstMatch : app.sheets.firstMatch
        XCTAssertTrue(panel.exists, "导出弹出 NSSavePanel")

        let nameField = panel.textFields.matching(identifier: "saveAsNameTextField").firstMatch
        let field = nameField.exists ? nameField : panel.textFields.firstMatch
        XCTAssertTrue(field.waitForExistence(timeout: 5), "保存面板文件名输入框存在")
        let pasteboard = NSPasteboard.general
        pasteboard.clearContents()
        pasteboard.setString(fileName, forType: .string)
        field.click()
        field.typeKey("a", modifierFlags: .command)
        field.typeKey("v", modifierFlags: .command)
        XCTAssertTrue(
            (field.value as? String ?? "").contains((fileName as NSString).deletingPathExtension),
            "文件名框已设置目标文件名"
        )
        field.typeKey(.return, modifierFlags: [])

        if expectReplace {
            let replaceButton = app.buttons.matching(
                NSPredicate(format: "title IN {'Replace', '替换'}")
            ).firstMatch
            if replaceButton.waitForExistence(timeout: 4) {
                replaceButton.click()
            }
        }

        let panelClosed = XCTNSPredicateExpectation(
            predicate: NSPredicate(format: "exists == false"),
            object: nameField
        )
        XCTAssertEqual(XCTWaiter().wait(for: [panelClosed], timeout: 15), .completed, "保存面板关闭；提示=\(exportToastText())")
    }

    private func exportToastText() -> String {
        let toastText = app.staticTexts.matching(identifier: "common.toast").firstMatch
        guard toastText.exists else { return "none" }
        let value = (toastText.value as? String) ?? toastText.label
        return value.isEmpty ? "none" : value
    }

    func testPlayPauseSeekAndSpeed() throws {
        try prepareLibraryWithReadyRows()
        let first = Self.sampleIDs[0]
        element("library.selectRecentButton").click()
        XCTAssertTrue(waitForExistence("library.player.playButton", timeout: 15))
        XCTAssertTrue(
            waitForElement(
                "library.player.timeLabel",
                predicate: NSPredicate(format: "label != %@", "0:00 / 0:00"),
                timeout: 15
            ),
            "播放器音频加载完成"
        )

        element("library.player.playButton").click()
        XCTAssertTrue(
            waitForElement(
                "library.player.playButton",
                predicate: NSPredicate(format: "label == %@", "暂停"),
                timeout: 10
            ),
            "播放中按钮变「暂停」"
        )
        XCTAssertTrue(
            waitForElement(
                "library.player.progressSlider",
                predicate: NSPredicate(format: "value.doubleValue >= 0.02"),
                timeout: 30
            ),
            "进度增长"
        )
        // 慢 runner 时序加固（CI run 39094081688 实录）：播放中点 +15s 的期望窗口依赖
        // "观测进度→点击落地"之间的墙钟耗时，慢机上可漂到 0:14+15=0:29 打穿 "0:1x" 窗口。
        // 改为先暂停锁定时钟，-15s×3 钳回 0:00，再 +15s——暂停态下 label 稳定，与墙钟解耦。
        element("library.player.playButton").click()
        XCTAssertTrue(
            waitForElement(
                "library.player.playButton",
                predicate: NSPredicate(format: "label == %@", "播放"),
                timeout: 10
            ),
            "暂停后按钮变回「播放」"
        )
        element("library.player.back15Button").click()
        element("library.player.back15Button").click()
        element("library.player.back15Button").click()
        XCTAssertTrue(
            waitForElement(
                "library.player.timeLabel",
                predicate: NSPredicate(format: "value BEGINSWITH %@", "0:00"),
                timeout: 10
            ),
            "-15s×3 后钳回 0:00"
        )
        element("library.player.fwd15Button").click()
        let seekOK = waitForElement(
            "library.player.timeLabel",
            predicate: NSPredicate(format: "value BEGINSWITH %@", "0:15"),
            timeout: 10
        )
        if !seekOK {
            let actual = element("library.player.timeLabel").exists
                ? (element("library.player.timeLabel").value ?? "nil")
                : "<timeLabel 不存在>"
            XCTFail("暂停态 +15s 后应为 0:15，实际 label=\(actual)")
        }
        XCTAssertTrue(
            waitForElement(
                "library.waveform.rangeText",
                predicate: NSPredicate(format: "value BEGINSWITH %@", "0:12–0:18 /"),
                timeout: 10
            ),
            "+15s 后刻度、播放头和点击 seek 共用 12…18 秒可见范围"
        )
        element("library.player.speedButton").click()
        XCTAssertTrue(
            waitForElement(
                "library.player.speedButton",
                predicate: NSPredicate(format: "label == %@", "1.5×"),
                timeout: 5
            ),
            "倍速循环到 1.5×"
        )
    }

    func testPauseResumeKeepsPositionAndDoesNotRewind() throws {
        try prepareLibraryWithReadyRows()
        element("library.selectRecentButton").click()
        XCTAssertTrue(waitForExistence("library.player.playButton", timeout: 15))
        XCTAssertTrue(
            waitForElement(
                "library.player.timeLabel",
                predicate: NSPredicate(format: "label != %@", "0:00 / 0:00"),
                timeout: 15
            ),
            "播放器音频加载完成"
        )

        element("library.player.playButton").click()
        XCTAssertTrue(
            waitForElement(
                "library.player.progressSlider",
                predicate: NSPredicate(format: "value.doubleValue >= 0.05"),
                timeout: 15
            ),
            "从零开始播放"
        )
        guard let playingValue = element("library.player.progressSlider").value as? NSNumber else {
            XCTFail("播放中应能读取播放进度")
            return
        }
        let playingFraction = playingValue.doubleValue
        element("library.player.playButton").click()
        XCTAssertTrue(waitForElement(
            "library.player.playButton",
            predicate: NSPredicate(format: "label == %@", "播放"),
            timeout: 10
        ))
        guard let pausedValue = element("library.player.progressSlider").value as? NSNumber else {
            XCTFail("暂停后应能读取播放进度")
            return
        }
        let pausedFraction = pausedValue.doubleValue
        XCTAssertGreaterThanOrEqual(pausedFraction, playingFraction, "暂停不应回到播放起点")
        XCTAssertLessThanOrEqual(
            pausedFraction,
            playingFraction + 0.04,
            "暂停位置不应双重计入已播放时长"
        )

        element("library.player.playButton").click()
        XCTAssertTrue(
            waitForElement(
                "library.player.progressSlider",
                predicate: NSPredicate(format: "value.doubleValue > %f", pausedFraction + 0.003),
                timeout: 10
            ),
            "继续播放应从暂停点前进，而不是跳变或回到起点"
        )
        XCTAssertTrue(waitForElement(
            "library.player.playButton",
            predicate: NSPredicate(format: "label == %@", "暂停"),
            timeout: 2
        ), "继续播放不应被误判为自然播完")
    }

    func testNaturalFinishCanReplayWithoutReselecting() throws {
        try prepareLibraryWithReadyRows()
        element("library.selectRecentButton").click()
        XCTAssertTrue(waitForExistence("library.player.playButton", timeout: 15))
        XCTAssertTrue(
            waitForElement(
                "library.player.timeLabel",
                predicate: NSPredicate(format: "label != %@", "0:00 / 0:00"),
                timeout: 15
            ),
            "播放器音频加载完成"
        )

        for _ in 0..<8 {
            element("library.player.fwd15Button").click()
        }
        XCTAssertTrue(
            waitForElement(
                "library.player.timeLabel",
                predicate: NSPredicate(format: "value BEGINSWITH %@", "2:00"),
                timeout: 10
            ),
            "定位到 120 秒样本末尾"
        )
        element("library.player.playButton").click()
        XCTAssertTrue(
            waitForElement(
                "library.player.playButton",
                predicate: NSPredicate(format: "label == %@", "播放"),
                timeout: 10
            ),
            "自然播完后回到可播放状态"
        )

        element("library.player.playButton").click()
        XCTAssertTrue(
            waitForElement(
                "library.player.playButton",
                predicate: NSPredicate(format: "label == %@", "暂停"),
                timeout: 10
            ),
            "不切换录音即可再次播放"
        )
        XCTAssertTrue(
            waitForElement(
                "library.player.progressSlider",
                predicate: NSPredicate(format: "value.doubleValue > 0"),
                timeout: 10
            ),
            "再次播放后进度从头增长"
        )
    }

    // MARK: - 7. 库流：删除确认对话框（取消保留 / 确认移除）

    func testDeleteConfirmsAndRemoves() throws {
        try prepareLibraryWithReadyRows()
        let first = Self.sampleIDs[0]
        element("library.selectRecentButton").click()
        XCTAssertTrue(waitForExistence("library.player.playButton", timeout: 15), "详情就绪")

        // 删除 → 自绘确认对话框出现 → 取消：行与库目录均保留
        element("library.deleteButton").click()
        XCTAssertTrue(waitForExistence("common.confirmDialog", timeout: 10), "删除确认对话框出现")
        element("library.deleteCancelButton").click()
        XCTAssertTrue(waitForDisappearance("common.confirmDialog", timeout: 10), "取消后对话框消失")
        XCTAssertTrue(element("library.recordingTable.row.\(first)").exists, "取消后行保留")
        XCTAssertTrue(libraryContainsRecording(first), "取消后库目录保留")

        // 再删 → 确认：先立即查 toast（驻留仅 2s，CI 上前置等待会吃掉窗口），
        // 再行消失/目录移除/未选中态
        element("library.deleteButton").click()
        XCTAssertTrue(waitForExistence("common.confirmDialog", timeout: 10), "再次删除确认对话框出现")
        element("library.deleteConfirmButton").click()
        XCTAssertTrue(pollElementExists("common.toast", timeout: 10), "已删除 toast 出现")
        XCTAssertTrue(
            waitForDisappearance("library.recordingTable.row.\(first)", timeout: 10),
            "确认后行消失"
        )
        XCTAssertFalse(libraryContainsRecording(first), "确认后库目录无该 recording")
        XCTAssertEqual(libraryRecordingCount(), 2, "库内剩 2 个录音目录")
        XCTAssertTrue(waitForExistence("library.noSelection", timeout: 10), "删除选中项后回未选中态")
    }

    // MARK: - 8. 删除后同 ID 重下：新任务必须重新转码

    func testDeleteAndRedownloadSameRecordingTranscodesAgain() throws {
        let id = "REC_0001.OGG"
        let file = SimFile(id: id, durationMs: 1_000, data: SyntheticOgg.silence(durationSeconds: 1))
        try startServerOrSkip(files: [file])
        try launchApp()
        ensureSidebarVisible()
        requireDeviceCard()
        XCTAssertTrue(waitForStatus(id, equal: "✓ 已校验", timeout: 30), "首次下载完成")
        let m4aURL = state.libraryRoot!.appendingPathComponent("Library/\(id)/audio.m4a")
        XCTAssertTrue(pollFileExists(m4aURL, timeout: 60), "首次转码生成 audio.m4a")

        element("sidebar.navItem.library").click()
        element("library.selectRecentButton").click()
        XCTAssertTrue(waitForExistence("library.player.playButton", timeout: 15), "首次详情就绪")
        element("library.deleteButton").click()
        XCTAssertTrue(waitForExistence("common.confirmDialog", timeout: 10))
        element("library.deleteConfirmButton").click()
        XCTAssertTrue(waitForDisappearance("library.recordingTable.row.\(id)", timeout: 10))
        XCTAssertFalse(libraryContainsRecording(id), "删除后库目录已移除")
        XCTAssertFalse(FileManager.default.fileExists(atPath: m4aURL.path), "删除后旧转码产物已移除")

        element("sidebar.navItem.devices").click()
        element("device.refreshButton").click()
        XCTAssertTrue(waitForStatus(id, equal: "✓ 已校验", timeout: 30), "同 ID 录音重新下载完成")
        XCTAssertTrue(
            pollFileExists(m4aURL, timeout: 30),
            "重新入库是新任务，必须重新转码，不能受旧删除标记影响"
        )
        let audio = libraryMeta(id)?["audio"] as? [String: Any]
        XCTAssertEqual(audio?["m4a"] as? String, "audio.m4a", "重下后的 meta 回填转码产物")
    }

    // MARK: - 9. 库流：空库空态 + 无选中态联动

    func testLibraryEmptyAndNoSelectionStates() throws {
        try startServerOrSkip()
        try launchApp(autoSyncOff: true)
        ensureSidebarVisible()

        // 空库：整页空态 + 按钮跳转设备页
        element("sidebar.navItem.library").click()
        XCTAssertTrue(waitForExistence("library.emptyState", timeout: 10), "空库显示空态")
        element("library.goToDeviceButton").click()
        XCTAssertTrue(
            waitForExistence("device.fileTable.row.\(Self.sampleIDs[0])", timeout: 15),
            "空态按钮跳转设备页"
        )

        // 手动下载 1 个文件（自动同步已关），转码就绪后切库页
        let target = Self.sampleIDs[0]
        element("device.fileTable.row.\(target).checkbox").click()
        XCTAssertTrue(waitForExistence("device.downloadButton", timeout: 5))
        element("device.downloadButton").click()
        XCTAssertTrue(waitForStatus(target, equal: "✓ 已校验", timeout: 30), "手动下载完成")
        let m4aURL = state.libraryRoot!.appendingPathComponent("Library/\(target)/audio.m4a")
        XCTAssertTrue(pollFileExists(m4aURL, timeout: 60), "转码完成（audio.m4a 产物出现）")

        // 有行未选中 → noSelection；选择最近录音 → 详情播放器出现
        element("sidebar.navItem.library").click()
        XCTAssertTrue(waitForExistence("library.recordingTable.row.\(target)", timeout: 15), "库列表行出现")
        XCTAssertTrue(waitForExistence("library.noSelection", timeout: 10), "未选中显示 noSelection")
        element("library.selectRecentButton").click()
        XCTAssertTrue(waitForExistence("library.player.playButton", timeout: 15), "选择最近录音后详情出现")
    }

    // MARK: - 5. 空文件列表：fileTable 空态

    func testEmptyListShowsEmptyState() throws {
        var faults = SimFaults()
        faults.emptyFileList = true
        try startServerOrSkip(faults: faults)
        try launchApp()
        requireDeviceCard()
        XCTAssertTrue(
            waitForExistence("device.fileTable.emptyState", timeout: 10),
            "空文件列表显示 fileTable 空态"
        )
        XCTAssertTrue(waitForDisappearance("device.fileTable", timeout: 5), "无文件表")
    }

    func testManualRecordedAtUnknownSaveAndRelaunch() throws {
        let id = "REC_0001.OGG"
        let file = SimFile(id: id, durationMs: 1_000, data: SyntheticOgg.silence(durationSeconds: 1))
        try startServerOrSkip(files: [file])
        try launchApp()
        ensureSidebarVisible()
        requireDeviceCard()
        XCTAssertTrue(waitForStatus(id, equal: "✓ 已校验", timeout: 30))
        element("sidebar.navItem.library").click()
        XCTAssertTrue(waitForExistence("library.recordingTable.row.\(id)", timeout: 30))
        element("library.selectRecentButton").click()
        XCTAssertTrue(waitForExistence("library.player.playButton", timeout: 15), "详情播放器就绪")
        expandMainWindowForContent(app)
        let scroll = element("library.detailScrollView")
        scroll.swipeUp()
        if !element("library.recordedAt.value").exists {
            element("library.metadataDisclosure").click()
            scroll.swipeUp()
        }
        XCTAssertTrue(waitForExistence("library.recordedAt.value", timeout: 10), "录制时间字段出现")
        let recordedAtText = element("library.recordedAt.value")
        XCTAssertTrue(waitForElement(
            "library.recordedAt.value",
            predicate: NSPredicate { _, _ in
                self.text(recordedAtText) == "未知"
            },
            timeout: 15
        ))
        XCTAssertTrue(waitForExistence("library.importedAt.value", timeout: 5))

        XCTAssertTrue(waitForElement(
            "library.recordedAt.editButton",
            predicate: NSPredicate(format: "hittable == true"),
            timeout: 5
        ), "时间编辑按钮必须可点击")
        element("library.recordedAt.editButton").click()
        XCTAssertTrue(waitForExistence("library.recordedAt.editor", timeout: 5))
        XCTAssertTrue(waitForExistence("library.recordedAt.dateField", timeout: 5))
        XCTAssertTrue(waitForExistence("library.recordedAt.timeField", timeout: 5))
        scroll.swipeUp()
        XCTAssertTrue(waitForElement(
            "library.recordedAt.cancelButton",
            predicate: NSPredicate(format: "hittable == true"),
            timeout: 5
        ), "取消按钮必须可点击")
        element("library.recordedAt.cancelButton").click()
        XCTAssertTrue(waitForDisappearance("library.recordedAt.editor", timeout: 5))
        XCTAssertEqual(text(recordedAtText), "未知")

        element("sidebar.navItem.devices").click()
        element("sidebar.navItem.library").click()
        XCTAssertTrue(waitForExistence("library.player.playButton", timeout: 15), "返回详情后播放器就绪")
        scroll.swipeUp()
        XCTAssertTrue(waitForElement(
            "library.recordedAt.editButton",
            predicate: NSPredicate(format: "hittable == true"),
            timeout: 5
        ), "时间编辑按钮必须可点击")
        element("library.recordedAt.editButton").click()
        XCTAssertTrue(waitForExistence("library.recordedAt.editor", timeout: 5))
        scroll.swipeUp()
        XCTAssertTrue(waitForElement(
            "library.recordedAt.saveButton",
            predicate: NSPredicate(format: "hittable == true"),
            timeout: 5
        ), "保存按钮必须可点击")
        element("library.recordedAt.saveButton").click()
        XCTAssertTrue(waitForElement(
            "library.recordedAt.value",
            predicate: NSPredicate { _, _ in
                self.text(recordedAtText).contains("（手动）")
            },
            timeout: 15
        ))
        let persisted = waitForElement(
            "library.recordedAt.value",
            predicate: NSPredicate { [weak self] _, _ in
                self?.libraryMeta(id)?["recordedAtSource"] as? String == "manual"
            },
            timeout: 15
        )
        XCTAssertTrue(persisted, "meta.json 写入手动时间")
        let meta = libraryMeta(id)
        XCTAssertNotNil(meta?["recordedAt"])
        XCTAssertNotNil(meta?["recordedAtUtcOffsetMin"])
        XCTAssertEqual(meta?["title"] as? String, id)
        XCTAssertEqual((meta?["source"] as? [String: Any])?["fileID"] as? String, id)

        app.terminate()
        app.launch()
        app.activate()
        ensureSidebarVisible()
        element("sidebar.navItem.library").click()
        XCTAssertTrue(waitForExistence("library.recordingTable.row.\(id)", timeout: 30))
        element("library.selectRecentButton").click()
        expandMainWindowForContent(app)
        scroll.swipeUp()
        XCTAssertTrue(waitForElement(
            "library.recordedAt.value",
            predicate: NSPredicate(format: "value CONTAINS %@", "（手动）"),
            timeout: 15
        ), "重启与自动同步后人工时间不被覆盖")
        XCTAssertTrue(waitForElement(
            "library.recordedAt.editButton",
            predicate: NSPredicate(format: "hittable == true"),
            timeout: 5
        ), "重启后时间编辑按钮可见")
        XCTAssertEqual(element("library.recordedAt.editButton").label, "修改")
    }

    // MARK: - 10. 本地录音库多选与批量删除

    private static let batchLibraryIDs = [
        "REC_20260203_100000", "REC_20260202_100000", "REC_20260201_100000"
    ]

    private static func makeBatchLibraryFiles() -> [SimFile] {
        batchLibraryIDs.enumerated().map { index, id in
            SimFile(
                id: id,
                durationMs: UInt32(index + 1) * 1_000,
                data: SyntheticOgg.silence(durationSeconds: index + 1)
            )
        }
    }

    private func prepareBatchLibrary(additionalArguments: [String] = []) throws {
        try startServerOrSkip(files: Self.makeBatchLibraryFiles())
        try launchApp(additionalArguments: additionalArguments)
        ensureSidebarVisible()
        element("sidebar.navItem.library").click()
        for id in Self.batchLibraryIDs {
            XCTAssertTrue(
                waitForExistence("library.recordingTable.row.\(id)", timeout: 60),
                "库行 \(id) 出现"
            )
        }
    }

    private func waitForText(_ identifier: String, equal expected: String, timeout: TimeInterval = 10) -> Bool {
        waitForElement(
            identifier,
            predicate: NSPredicate { _, _ in
                let target = self.element(identifier)
                return (target.value as? String) == expected || target.label == expected
            },
            timeout: timeout
        )
    }

    private func waitForButtonTitle(_ identifier: String, _ title: String, timeout: TimeInterval = 10) -> Bool {
        waitForElement(
            identifier,
            predicate: NSPredicate(format: "label == %@ OR title == %@ OR value == %@", title, title, title),
            timeout: timeout
        )
    }

    func testLibraryMultiSelectToolbarAndCancel() throws {
        try prepareBatchLibrary()
        let ids = Self.batchLibraryIDs
        let first = ids[0], second = ids[1], third = ids[2]

        let m4aURL = state.libraryRoot!.appendingPathComponent("Library/\(first)/audio.m4a")
        XCTAssertTrue(pollFileExists(m4aURL, timeout: 60), "首行转码完成")
        XCTAssertTrue(waitForExistence("library.noSelection", timeout: 10), "初始未选择")
        element("library.selectRecentButton").click()
        XCTAssertTrue(waitForExistence("library.player.playButton", timeout: 15), "详情播放器出现")
        let detailTitle = try XCTUnwrap(element("library.renameField").value as? String)

        XCTAssertTrue(waitForExistence("library.selectModeButton", timeout: 5), "常态选择入口出现")
        element("library.selectModeButton").click()
        XCTAssertTrue(waitForExistence("library.selectionToolbar", timeout: 5), "进入多选模式")
        XCTAssertTrue(waitForDisappearance("library.selectModeButton", timeout: 5), "常态工具行隐藏")
        XCTAssertTrue(waitForText("library.selectionSummary", equal: "已选 0 条"))
        XCTAssertTrue(waitForButtonTitle("library.deleteSelectedButton", "删除（0）"))
        XCTAssertFalse(element("library.deleteSelectedButton").isEnabled)

        // 选择模式下点击行只切换勾选，不改变当前详情/播放。
        element("library.recordingTable.row.\(second)").click()
        XCTAssertTrue(waitForText("library.selectionSummary", equal: "已选 1 条"))
        XCTAssertTrue(element("library.player.playButton").exists, "多选不改变当前详情与播放")
        XCTAssertEqual(element("library.renameField").value as? String, detailTitle)

        element("library.recordingTable.row.\(first).checkbox").click()
        XCTAssertTrue(waitForText("library.selectionSummary", equal: "已选 2 条"))
        XCTAssertTrue(waitForButtonTitle("library.deleteSelectedButton", "删除（2）"))

        element("library.selectAllButton").click()
        XCTAssertTrue(waitForText("library.selectionSummary", equal: "已选 3 条"))
        XCTAssertTrue(waitForButtonTitle("library.selectAllButton", "取消全选"))
        XCTAssertTrue(waitForButtonTitle("library.deleteSelectedButton", "删除（3）"))

        element("library.selectAllButton").click()
        XCTAssertTrue(waitForText("library.selectionSummary", equal: "已选 0 条"))
        XCTAssertTrue(waitForButtonTitle("library.selectAllButton", "全选"))

        element("library.recordingTable.row.\(third).checkbox").click()
        XCTAssertTrue(waitForText("library.selectionSummary", equal: "已选 1 条"))
        element("library.clearSelectionButton").click()
        XCTAssertTrue(waitForText("library.selectionSummary", equal: "已选 0 条"))
        XCTAssertTrue(element("library.selectionToolbar").exists, "清除后停留在选择模式")

        element("library.recordingTable.row.\(second).checkbox").click()
        element("library.recordingTable.row.\(third).checkbox").click()
        XCTAssertTrue(waitForText("library.selectionSummary", equal: "已选 2 条"))
        XCTAssertTrue(waitForElement(
            "library.deleteSelectedButton",
            predicate: NSPredicate(format: "isEnabled == true"),
            timeout: 5
        ))
        element("library.deleteSelectedButton").click()
        XCTAssertTrue(waitForExistence("library.batchDeleteDialog", timeout: 10), "批量删除确认框出现")
        XCTAssertTrue(app.staticTexts["从录音库删除 2 条录音？"].exists)
        element("library.batchDeleteCancelButton").click()
        XCTAssertTrue(waitForDisappearance("library.batchDeleteDialog", timeout: 10), "取消后确认框消失")
        XCTAssertTrue(element("library.recordingTable.row.\(second)").exists)
        XCTAssertTrue(element("library.recordingTable.row.\(third)").exists)
        XCTAssertEqual(libraryRecordingCount(), 3)
        XCTAssertTrue(waitForText("library.selectionSummary", equal: "已选 2 条"))

        element("library.selectDoneButton").click()
        XCTAssertTrue(waitForDisappearance("library.selectionToolbar", timeout: 10), "完成后退出多选")
        XCTAssertTrue(waitForExistence("library.selectModeButton", timeout: 5), "常态工具行恢复")
        XCTAssertEqual(libraryRecordingCount(), 3)
    }

    func testLibraryBatchDeletePreservesUnselectedDetail() throws {
        try prepareBatchLibrary()
        let ids = Self.batchLibraryIDs
        let first = ids[0], second = ids[1], third = ids[2]

        let m4aURL = state.libraryRoot!.appendingPathComponent("Library/\(first)/audio.m4a")
        XCTAssertTrue(pollFileExists(m4aURL, timeout: 60), "首行转码完成")
        element("library.selectRecentButton").click()
        XCTAssertTrue(waitForExistence("library.player.playButton", timeout: 15), "详情播放器出现")
        let detailTitle = try XCTUnwrap(element("library.renameField").value as? String)

        element("library.selectModeButton").click()
        XCTAssertTrue(waitForExistence("library.selectionToolbar", timeout: 5))
        element("library.recordingTable.row.\(second).checkbox").click()
        element("library.recordingTable.row.\(third).checkbox").click()
        XCTAssertTrue(waitForText("library.selectionSummary", equal: "已选 2 条"))

        element("library.deleteSelectedButton").click()
        XCTAssertTrue(waitForExistence("library.batchDeleteDialog", timeout: 10))
        element("library.batchDeleteConfirmButton").click()
        XCTAssertTrue(pollElementExists("common.toast", timeout: 15), "已删除 toast 出现")
        XCTAssertTrue(waitForDisappearance("library.recordingTable.row.\(second)", timeout: 15))
        XCTAssertTrue(waitForDisappearance("library.recordingTable.row.\(third)", timeout: 15))
        XCTAssertTrue(waitForDisappearance("library.selectionToolbar", timeout: 15), "全部成功后退出多选")
        XCTAssertTrue(waitForExistence("library.selectModeButton", timeout: 5))

        XCTAssertTrue(element("library.recordingTable.row.\(first)").exists, "未选中行保留")
        XCTAssertTrue(element("library.player.playButton").exists, "未删除的当前详情与播放保留")
        XCTAssertEqual(element("library.renameField").value as? String, detailTitle)
        XCTAssertTrue(waitForText("library.recordingCount", equal: "1 条录音"))
        XCTAssertEqual(libraryRecordingCount(), 1)
        XCTAssertTrue(libraryContainsRecording(first))
        XCTAssertFalse(libraryContainsRecording(second))
        XCTAssertFalse(libraryContainsRecording(third))
        XCTAssertFalse(element("library.deleteResult").exists)
    }

    func testLibraryBatchDeleteRemovesCurrentDetailAndClearsSelection() throws {
        try prepareBatchLibrary()
        let ids = Self.batchLibraryIDs
        let first = ids[0], second = ids[1], third = ids[2]

        let m4aURL = state.libraryRoot!.appendingPathComponent("Library/\(first)/audio.m4a")
        XCTAssertTrue(pollFileExists(m4aURL, timeout: 60), "首行转码完成")
        element("library.selectRecentButton").click()
        XCTAssertTrue(waitForExistence("library.player.playButton", timeout: 15), "详情播放器出现")

        element("library.selectModeButton").click()
        XCTAssertTrue(waitForExistence("library.selectionToolbar", timeout: 5))
        element("library.recordingTable.row.\(first).checkbox").click()
        element("library.recordingTable.row.\(second).checkbox").click()
        XCTAssertTrue(waitForText("library.selectionSummary", equal: "已选 2 条"))

        element("library.deleteSelectedButton").click()
        XCTAssertTrue(waitForExistence("library.batchDeleteDialog", timeout: 10))
        element("library.batchDeleteConfirmButton").click()
        XCTAssertTrue(waitForDisappearance("library.recordingTable.row.\(first)", timeout: 15))
        XCTAssertTrue(waitForDisappearance("library.recordingTable.row.\(second)", timeout: 15))
        XCTAssertTrue(waitForExistence("library.noSelection", timeout: 10), "删除当前详情后回未选择态")
        XCTAssertTrue(waitForDisappearance("library.selectionToolbar", timeout: 10), "全部成功后退出多选")
        XCTAssertTrue(element("library.recordingTable.row.\(third)").exists, "剩余录音保留")
        XCTAssertTrue(waitForText("library.recordingCount", equal: "1 条录音"))
        XCTAssertEqual(libraryRecordingCount(), 1)
        XCTAssertTrue(libraryContainsRecording(third))
        XCTAssertFalse(libraryContainsRecording(first))
        XCTAssertFalse(libraryContainsRecording(second))
    }

    func testLibraryBatchDeletePartialFailureAndRetry() throws {
        let ids = Self.batchLibraryIDs
        let successID = ids[0]
        let failedID = ids[1]
        let remainingID = ids[2]
        try prepareBatchLibrary(additionalArguments: ["-libraryDeleteFaultIDs", failedID])

        element("library.selectModeButton").click()
        XCTAssertTrue(waitForExistence("library.selectionToolbar", timeout: 5))
        element("library.recordingTable.row.\(successID).checkbox").click()
        element("library.recordingTable.row.\(failedID).checkbox").click()
        XCTAssertTrue(waitForText("library.selectionSummary", equal: "已选 2 条"))

        element("library.deleteSelectedButton").click()
        XCTAssertTrue(waitForExistence("library.batchDeleteDialog", timeout: 10))
        element("library.batchDeleteConfirmButton").click()

        XCTAssertTrue(waitForExistence("library.deleteResult", timeout: 15), "部分失败结果条出现")
        XCTAssertTrue(waitForText("library.deleteResult.title", equal: "已删除 1 条，1 条未删除"))
        let failedTitle = (libraryMeta(failedID)?["title"] as? String) ?? failedID
        XCTAssertTrue(text(element("library.deleteResult.copy")).contains(failedTitle), "结果条定位未删除录音")
        XCTAssertTrue(waitForDisappearance("library.recordingTable.row.\(successID)", timeout: 10))
        XCTAssertTrue(element("library.recordingTable.row.\(failedID)").exists, "失败项保留在列表")
        XCTAssertTrue(waitForText("library.selectionSummary", equal: "已选 1 条"), "失败项保持勾选")
        XCTAssertTrue(waitForButtonTitle("library.deleteSelectedButton", "删除（1）"))
        XCTAssertTrue(element("library.deleteRetryButton").exists, "重试失败项按钮出现")
        XCTAssertEqual(libraryRecordingCount(), 2)
        XCTAssertTrue(libraryContainsRecording(failedID))

        // 重试仍需再次确认；取消无变更。
        element("library.deleteRetryButton").click()
        XCTAssertTrue(waitForExistence("library.batchDeleteDialog", timeout: 10))
        XCTAssertTrue(app.staticTexts["从录音库删除 1 条录音？"].exists)
        element("library.batchDeleteCancelButton").click()
        XCTAssertTrue(waitForDisappearance("library.batchDeleteDialog", timeout: 10))
        XCTAssertTrue(element("library.deleteResult").exists)
        XCTAssertEqual(libraryRecordingCount(), 2)

        // 再次确认重试：注入失败只生效一次，这次成功并退出多选。
        element("library.deleteRetryButton").click()
        XCTAssertTrue(waitForExistence("library.batchDeleteDialog", timeout: 10))
        element("library.batchDeleteConfirmButton").click()
        XCTAssertTrue(pollElementExists("common.toast", timeout: 15), "重试成功 toast 出现")
        XCTAssertTrue(waitForDisappearance("library.recordingTable.row.\(failedID)", timeout: 15))
        XCTAssertTrue(waitForDisappearance("library.deleteResult", timeout: 10))
        XCTAssertTrue(waitForDisappearance("library.selectionToolbar", timeout: 10), "重试成功后退出多选")
        XCTAssertTrue(element("library.recordingTable.row.\(remainingID)").exists)
        XCTAssertTrue(waitForText("library.recordingCount", equal: "1 条录音"))
        XCTAssertEqual(libraryRecordingCount(), 1)
        XCTAssertTrue(libraryContainsRecording(remainingID))
        XCTAssertFalse(libraryContainsRecording(failedID))
    }
}

/// 进程内 Ogg/Opus 静音流生成（测试设备源；真实封装 + WebRTC 静音帧，
/// 转码链（demux→AVAudioConverter）全路径可消费）。
enum SyntheticOgg {
    /// 静音帧：TOC 0xF8 + 0xFF 0xFE（48kHz 单声道 20ms，Opus 解码器广泛接受）
    private static let silencePacket: [UInt8] = [0xF8, 0xFF, 0xFE]

    static func silence(durationSeconds: Int) -> Data {
        var id = Data([0x4F, 0x70, 0x75, 0x73, 0x48, 0x65, 0x61, 0x64]) // "OpusHead"
        id.append(1)                       // version
        id.append(1)                       // channels
        appendLE16(&id, 312)               // pre-skip
        appendLE32(&id, 48_000)            // input rate
        appendLE16(&id, 0)                 // output gain
        id.append(0)                       // mapping
        var tags = Data([0x4F, 0x70, 0x75, 0x73, 0x54, 0x61, 0x67, 0x73]) // "OpusTags"
        appendLE32(&tags, 0)               // vendor len 0
        appendLE32(&tags, 0)               // user comment list len 0

        let packetsPerSecond = 50
        let audioPackets = (0..<(durationSeconds * packetsPerSecond)).map { _ in Data(silencePacket) }

        var out = Data()
        out.append(page(serial: 1, sequence: 0, headerType: 0x02, segments: [id]))
        out.append(page(serial: 1, sequence: 1, headerType: 0, segments: [tags]))
        var sequence: UInt32 = 2
        var offset = 0
        while offset < audioPackets.count {
            let end = Swift.min(offset + 50, audioPackets.count)
            let isLast = end == audioPackets.count
            out.append(page(serial: 1, sequence: sequence, headerType: isLast ? 0x04 : 0, segments: Array(audioPackets[offset..<end])))
            sequence += 1
            offset = end
        }
        return out
    }

    private static func page(serial: UInt32, sequence: UInt32, headerType: UInt8, segments: [Data]) -> Data {
        var segTable: [UInt8] = []
        var payload = Data()
        for segment in segments {
            precondition(segment.count <= 255)
            segTable.append(UInt8(segment.count))
            payload.append(segment)
        }
        var page = Data()
        page.append(contentsOf: [0x4F, 0x67, 0x67, 0x53])
        page.append(0)
        page.append(headerType)
        appendLE64(&page, 0)
        appendLE32(&page, serial)
        appendLE32(&page, sequence)
        page.append(contentsOf: [0, 0, 0, 0])
        page.append(UInt8(segTable.count))
        page.append(contentsOf: segTable)
        page.append(payload)
        let crc = oggCRC(page)
        page[22] = UInt8(crc & 0xFF)
        page[23] = UInt8((crc >> 8) & 0xFF)
        page[24] = UInt8((crc >> 16) & 0xFF)
        page[25] = UInt8((crc >> 24) & 0xFF)
        return page
    }

    private static func appendLE16(_ data: inout Data, _ value: UInt16) {
        data.append(UInt8(value & 0xFF)); data.append(UInt8((value >> 8) & 0xFF))
    }

    private static func appendLE32(_ data: inout Data, _ value: UInt32) {
        for shift in [0, 8, 16, 24] { data.append(UInt8((value >> shift) & 0xFF)) }
    }

    private static func appendLE64(_ data: inout Data, _ value: UInt64) {
        for shift in [0, 8, 16, 24, 32, 40, 48, 56] { data.append(UInt8((value >> shift) & 0xFF)) }
    }

    private static func oggCRC(_ data: Data) -> UInt32 {
        var crc: UInt32 = 0
        for (index, byte) in data.enumerated() {
            let value: UInt8 = (index >= 22 && index <= 25) ? 0 : byte
            crc = (crc << 8) ^ table[Int(UInt8((crc >> 24) ^ UInt32(value)))]
        }
        return crc
    }

    private static let table: [UInt32] = {
        (0..<256).map { index in
            var crc = UInt32(index) << 24
            for _ in 0..<8 {
                crc = (crc & 0x8000_0000) != 0 ? (crc << 1) ^ 0x04C1_1DB7 : crc << 1
            }
            return crc
        }
    }()
}

private extension Array {
    func chunked(into size: Int) -> [[Element]] {
        stride(from: 0, to: count, by: size).map { Array(self[$0..<Swift.min($0 + size, count)]) }
    }
}
