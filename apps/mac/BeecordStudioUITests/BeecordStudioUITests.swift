import AppKit
import XCTest

@MainActor
func expandMainWindowForContent(_ app: XCUIApplication) {
    let window = app.windows["main"]
    guard window.frame.height < 700 else { return }
    let button = window.buttons["_XCUI:FullScreenWindow"]
    XCTAssertTrue(button.exists, "主窗口全屏按钮存在")
    guard button.exists else { return }
    let initialHeight = window.frame.height
    button.click()
    let expanded = XCTNSPredicateExpectation(
        predicate: NSPredicate { _, _ in window.frame.height > initialHeight + 20 },
        object: window
    )
    XCTAssertTrue(XCTWaiter().wait(for: [expanded], timeout: 10) == .completed, "主窗口进入全屏")
}

/// App 骨架 UI 测试（TESTING.md §4：AX 树驱动，禁坐标/截图；R1 id 命名）。
@MainActor
final class BeecordStudioUITests: XCTestCase {

    let app = XCUIApplication()

    override func setUp() async throws {
        continueAfterFailure = false
        // 确定性空库：隔离默认容器残留数据（本机曾手动同步过录音，空态断言会受污染）
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("studio-shell-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        app.launchArguments = [
            "-resetSettings",
            "-libraryRoot", root.path,
            "-modelRoot", root.appendingPathComponent("Models", isDirectory: true).path,
            "-transcriptionProvider", "local",
            "-uiTestWindow"
        ]
    }

    /// 启动并保障主窗口存在 + 侧栏可见。
    private func launchWithSidebar() {
        dismissSystemBluetoothAlert()
        app.launch()
        app.activate()
        diag("after-launch")
        // 恢复态可能只带回设置窗（本机连续跑批实录：主窗缺席、侧栏断言失败）：
        // 先关恢复的设置窗，再走零窗口补窗重试。
        let restoredSettings = app.windows["settings"]
        if restoredSettings.exists {
            restoredSettings.buttons["_XCUI:CloseWindow"].click()
            XCTAssertTrue(restoredSettings.waitForNonExistence(timeout: 5))
        }
        if !element("sidebar.navItem.devices").waitForExistence(timeout: 10) {
            reopenMainWindowWithRetries()
        }
        diag("after-window-recovery")
        ensureSidebarVisible()
    }

    /// 零窗口补窗重试：优先 Dock 图标点击——applicationShouldHandleReopen 真实用户
    /// 路径，实测可确定性重建主窗（重建后为窗口态）；Dock 图标缺席时退回 Finder 中转
    /// 激活跃迁（触发 AppDelegate 零窗口补建，实测不稳定，仅作兜底）。
    /// 注意本机零窗口时系统可能自动开出设置场景窗（启动“只还原设置窗”与关主窗后
    /// 实录均见此），故每轮先清设置窗再补主窗；被关闭窗口的释放是异步的，逐轮有界等待。
    /// ⌘N 对 Window 场景为 no-op 且本机键盘注入不进事件循环，已弃用。
    private func reopenMainWindowWithRetries(attempts: Int = 3) {
        let dock = XCUIApplication(bundleIdentifier: "com.apple.dock")
        let dockIcon = dock.dockItems.matching(
            NSPredicate(format: "label CONTAINS 'Beecord' OR title CONTAINS 'Beecord'")
        ).firstMatch
        for attempt in 1...attempts {
            let settings = app.windows["settings"]
            if settings.exists {
                settings.buttons["_XCUI:CloseWindow"].click()
                _ = settings.waitForNonExistence(timeout: 5)
            }
            if dockIcon.waitForExistence(timeout: 3) {
                dockIcon.click()
            } else {
                let finder = XCUIApplication(bundleIdentifier: "com.apple.finder")
                finder.activate()
                _ = finder.wait(for: .runningForeground, timeout: 5)
                Thread.sleep(forTimeInterval: TimeInterval(attempt))
                app.activate()
                _ = app.wait(for: .runningForeground, timeout: 5)
            }
            if element("sidebar.navItem.devices").waitForExistence(timeout: 8) {
                diag("reopen-main-attempt-\(attempt)-ok")
                return
            }
            diag("reopen-main-attempt-\(attempt)-miss")
        }
    }

    /// 主窗传输层标签断言：先直接等；主窗在启动后数秒内可能退出 AXWindows
    /// （窗口场景装配期抖动/恢复态 churn，实录见 §4），缺席时走零窗口补窗重试
    /// 后再等——断言目标与期望值不变，只是获取路径容错。
    private func assertDeviceTransportMode(_ modeID: String, _ message: String) {
        if element(modeID).waitForExistence(timeout: 10) { return }
        reopenMainWindowWithRetries()
        XCTAssertTrue(element(modeID).waitForExistence(timeout: 10), message)
    }

    /// CI 取证诊断：打印 runner 侧屏幕与 app 窗口实况到测试日志（print 直达 CI log）。
    /// 定位"CI 早期侧栏缺席"用（本地不触发也无害），收敛后可移除。
    private func diag(_ tag: String) {
        let full = NSScreen.main?.frame ?? .zero
        let vis = NSScreen.main?.visibleFrame ?? .zero
        let winCount = app.windows.count
        var winFrame = CGRect.zero
        if winCount > 0 {
            winFrame = app.windows.firstMatch.frame
        }
        let sidebar = element("sidebar.navItem.devices").exists
        print("UITEST-DIAG[\(tag)] screen=\(full) visible=\(vis) state=\(app.state.rawValue) windows=\(winCount) winFrame=\(winFrame) sidebarDevices=\(sidebar)")
    }

    /// 侧栏可见性保障：CI runner 早期小屏可能折叠 NavigationSplitView 侧栏（
    /// 窗口被 AppKit 收到屏宽以下）——缺席时按标准 ⌃⌘S 展开（SidebarCommands）。
    func ensureSidebarVisible() {
        if element("sidebar.navItem.devices").waitForExistence(timeout: 3) { return }
        app.typeKey("s", modifierFlags: [.control, .command])
        _ = element("sidebar.navItem.devices").waitForExistence(timeout: 5)
    }

    /// 类型无关的 AX id 查询（兼容 checkBox/switch/staticText 等角色差异）。
    private func element(_ identifier: String) -> XCUIElement {
        app.descendants(matching: .any).matching(identifier: identifier).firstMatch
    }

    /// 打开设置窗。原实现 typeKey(⌘,) 在本机失效（canary 对照实验：注入的
    /// 键事件全程未到达应用事件循环，macOS 26.5 + XCTest 环境问题，应用侧
    /// 无法接不存在的事件）；改用应用菜单"设置…"AX 点击——与真实用户
    /// 菜单路径一致，且不受键盘注入环境影响。⌘, 快捷键对真实键盘保留
    /// （AppDelegate 事件监视器 + 菜单等价，见 App 文件头注记）。
    private func openSettings() {
        let appMenu = app.menuBars.menuBarItems.element(boundBy: 1) // 应用菜单（0 是 Apple）
        appMenu.click()
        let item = appMenu.menuItems.matching(
            NSPredicate(format: "title CONTAINS '设置' OR title CONTAINS 'Settings'")
        ).firstMatch
        XCTAssertTrue(item.waitForExistence(timeout: 5), "应用菜单应含设置项")
        item.click()
    }

    /// 开关值断言：兼容 macOS AXValue 的 String/NSNumber 表示。
    private func assertToggleValue(_ element: XCUIElement, expected: Bool, _ message: String) {
        let actual: Bool? = switch element.value {
        case let text as String: text == "1" || text == "true"
        case let number as NSNumber: number.boolValue
        default: nil
        }
        XCTAssertEqual(actual, expected, message)
    }

    // MARK: - 1. 启动：侧栏 + 设备页空态，控制台默认隐藏

    func testLaunchShowsSidebarAndDevicePage() throws {
        launchWithSidebar()
        XCTAssertTrue(element("sidebar.navItem.devices").waitForExistence(timeout: 10))
        XCTAssertTrue(
            app.windows["Beecord Studio"].waitForExistence(timeout: 5),
            "隐藏标题栏仍须暴露真实窗口标题"
        )
        XCTAssertTrue(element("sidebar.navItem.library").exists)
        XCTAssertFalse(element("sidebar.navItem.console").exists)
        XCTAssertTrue(element("device.emptyState").exists)
    }

    // MARK: - 2. 侧栏导航切页 + ⌘1/⌘2 快捷键

    func testSidebarNavigationSwitchesPages() throws {
        launchWithSidebar()
        element("sidebar.navItem.library").click()
        XCTAssertTrue(element("library.emptyState").waitForExistence(timeout: 5))
        app.typeKey("1", modifierFlags: .command)
        XCTAssertTrue(element("device.emptyState").waitForExistence(timeout: 5))
        app.typeKey("2", modifierFlags: .command)
        XCTAssertTrue(element("library.emptyState").waitForExistence(timeout: 5))
    }

    // MARK: - 3. 设置窗口（⌘,）：分组与默认值

    func testSettingsWindowOpensAndGroupsExist() throws {
        launchWithSidebar()
        openSettings()
        let autoSync = element("settings.autoSyncToggle")
        XCTAssertTrue(autoSync.waitForExistence(timeout: 10))
        assertToggleValue(autoSync, expected: true, "自动同步默认开")
        let developerMode = element("settings.developerModeToggle")
        XCTAssertTrue(developerMode.exists)
        assertToggleValue(developerMode, expected: false, "开发者模式默认关")
        XCTAssertTrue(element("settings.downloadDir").exists)
        XCTAssertTrue(element("settings.downloadDir.chooseButton").exists)
        XCTAssertTrue(element("settings.aiProviderPicker").exists)
        XCTAssertTrue(element("settings.aiBaseURL").exists)
        XCTAssertTrue(element("settings.aiAPIKey").exists)
        XCTAssertTrue(element("settings.aiModel").exists)
        XCTAssertTrue(element("settings.aiFeature.summary").exists)
        XCTAssertTrue(element("settings.aiFeature.meeting").exists)
        XCTAssertTrue(element("settings.aiFeature.todo").exists)
        XCTAssertTrue(element("settings.aiFeature.translate").exists)
        XCTAssertTrue(element("settings.aiTestButton").exists)
        XCTAssertTrue(element("settings.transcription.provider").exists)
        XCTAssertTrue(element("settings.transcription.modelStatus").exists)
        XCTAssertTrue(element("settings.transcription.language").exists)
        XCTAssertTrue(element("settings.about.version").exists)
        XCTAssertTrue(element("settings.about.protocolVersion").exists)
        XCTAssertTrue(element("settings.about.license").exists)
        XCTAssertTrue(element("settings.about.website").exists)
        XCTAssertTrue(element("settings.about.tagline").exists)
    }

    // MARK: - 4. 侧栏设置入口

    func testSidebarSettingsButtonOpensSettingsWindow() throws {
        launchWithSidebar()
        let settingsButton = element("sidebar.settingsButton")
        XCTAssertTrue(settingsButton.waitForExistence(timeout: 5), "侧栏应显示设置按钮")
        settingsButton.click()
        XCTAssertTrue(
            element("settings.autoSyncToggle").waitForExistence(timeout: 5),
            "点击侧栏设置按钮应打开设置窗口"
        )
    }

    // MARK: - 5. 切换连接方式后重建传输层

    func testTransportModeChangeRebuildsDeviceStack() throws {
        launchWithSidebar()
        openSettingsViaSidebar()
        let picker = element("settings.transportPicker")
        XCTAssertTrue(picker.waitForExistence(timeout: 5), "设置窗口应显示连接方式")
        picker.click()
        let bleItem = app.menuItems["蓝牙（BLE）"]
        XCTAssertTrue(bleItem.waitForExistence(timeout: 3), "连接方式菜单应包含蓝牙")
        bleItem.click()

        // 设置显示与实际 transport 创建一致：设置页显示蓝牙，且新传输栈已按 BLE 重建。
        // 重建事实断言走 app 侧 LaunchTrace（全屏 Space 下主窗会退出 AXWindows，
        // 主窗 label 断言在本机恢复态下不可靠，见 §4）。
        assertTransportPicker(picker, shows: "蓝牙", "切换蓝牙后设置页应显示蓝牙")
        XCTAssertTrue(
            waitForLaunchTrace(containing: "deviceVM.transport.ble", timeout: 10),
            "切换蓝牙后应按 BLE 重建传输栈"
        )
        // 首次实例化 CBCentralManager 触发系统授权弹窗（异步出现），有界等待并消除，
        // 避免滞留盖住后续用例控件
        dismissSystemBluetoothAlert(timeout: 15)
        closeSettingsWindow()
    }

    // MARK: - 6. 连接方式默认值与持久化（Debug 默认 loopback / Release 默认 BLE）

    /// 当前构建配置的缺省连接方式 AX id（与 app 侧 TransportModeDefault.buildDefault
    /// 同源：UITest bundle 随 scheme 配置编译，Release 跑批时断言自动翻转）。
    private var buildDefaultTransportModeID: String {
        #if DEBUG
        return "device.transportMode.loopback"
        #else
        return "device.transportMode.ble"
        #endif
    }

    /// 连接方式选择器当前显示值断言（popup 的 value/title/label 承载选中项标题）。
    private func assertTransportPicker(_ picker: XCUIElement, shows text: String, _ message: String) {
        let shown = [picker.value as? String, picker.title, picker.label]
            .compactMap { $0 }
            .joined(separator: " ")
        XCTAssertTrue(shown.contains(text), "\(message)；实际显示：\(shown)")
    }

    /// 设置页连接方式切换到指定菜单项（调用前须已打开设置窗）。
    private func switchTransport(to itemTitle: String) {
        let picker = element("settings.transportPicker")
        XCTAssertTrue(picker.waitForExistence(timeout: 5), "设置窗口应显示连接方式")
        picker.click()
        let item = app.menuItems[itemTitle]
        XCTAssertTrue(item.waitForExistence(timeout: 3), "连接方式菜单应包含 \(itemTitle)")
        item.click()
    }

    /// 等待 app 侧 LaunchTrace 落盘指定事件行（<libraryRoot>/uitest-launch-trace.log，
    /// 仅 -libraryRoot 注入时激活）——主窗退出 AXWindows 时重建事实的确定性断言通道。
    private func waitForLaunchTrace(containing text: String, timeout: TimeInterval) -> Bool {
        guard let rootIndex = app.launchArguments.firstIndex(of: "-libraryRoot"),
              app.launchArguments.indices.contains(rootIndex + 1) else { return false }
        let url = URL(fileURLWithPath: app.launchArguments[rootIndex + 1], isDirectory: true)
            .appendingPathComponent("uitest-launch-trace.log")
        let deadline = Date().addingTimeInterval(timeout)
        while Date() < deadline {
            if let content = try? String(contentsOf: url, encoding: .utf8), content.contains(text) {
                return true
            }
            Thread.sleep(forTimeInterval: 0.3)
        }
        return false
    }

    /// 打开设置窗（侧栏齿轮 AX 路径）：本机菜单栏点击存在"菜单通知"环境抖动
    /// （TESTING.md §4 键盘注入与系统审计环境附记），本组用例验证的是连接方式
    /// 语义而非菜单路径，统一走窗口内 AX 路径降低环境敏感面。
    private func openSettingsViaSidebar() {
        let gear = element("sidebar.settingsButton")
        XCTAssertTrue(gear.waitForExistence(timeout: 5), "侧栏应显示设置按钮")
        gear.click()
        XCTAssertTrue(
            element("settings.transportPicker").waitForExistence(timeout: 5),
            "点击侧栏设置按钮应打开设置窗口"
        )
    }

    /// 关闭设置窗（窗口按钮 AX 路径，TESTING.md §4）。主窗全屏时独占 Space，
    /// 设置窗打开期间主窗可能退出 AXWindows——断言主窗内容前须先关设置窗。
    private func closeSettingsWindow() {
        let settingsWindow = app.windows["settings"]
        guard settingsWindow.exists else { return }
        settingsWindow.buttons["_XCUI:CloseWindow"].click()
        XCTAssertTrue(settingsWindow.waitForNonExistence(timeout: 5), "设置窗应可关闭")
    }

    /// 缺省值跟随构建配置：清设置启动后设备页与实际传输层显示构建默认
    /// （Debug/UITest = loopback 本机调试，不触蓝牙；Release = BLE）。
    func testDefaultTransportModeFollowsBuildConfiguration() throws {
        launchWithSidebar()
        assertDeviceTransportMode(
            buildDefaultTransportModeID,
            "未保存偏好时应显示构建配置默认传输层（\(buildDefaultTransportModeID)）"
        )
        #if !DEBUG
        // Release 默认 BLE：首连实例化 CBCentralManager 触发系统授权弹窗（异步出现），
        // 有界等待并消除，避免滞留盖住设置窗控件
        dismissSystemBluetoothAlert(timeout: 15)
        #endif
        openSettingsViaSidebar()
        let picker = element("settings.transportPicker")
        XCTAssertTrue(picker.waitForExistence(timeout: 5), "设置窗口应显示连接方式")
        assertTransportPicker(
            picker,
            shows: buildDefaultTransportModeID.contains("ble") ? "蓝牙" : "Loopback",
            "设置页连接方式显示应与实际传输层一致"
        )
        closeSettingsWindow()
    }

    /// -transportDefault 注入 Release 默认（BLE）语义：验证该缺省路径真实创建
    /// BLE 传输层并进入蓝牙权限流程，Release 分支行为不靠人工推断。
    func testTransportDefaultOverrideCreatesBLETransport() throws {
        app.launchArguments += ["-transportDefault", "ble"]
        launchWithSidebar()
        assertDeviceTransportMode("device.transportMode.ble", "注入 BLE 默认后应创建并显示 BLE 传输层")
        XCTAssertFalse(element("device.transportMode.loopback").exists, "不应再显示 loopback 传输层")
        // 首连实例化 CBCentralManager 触发系统授权弹窗（异步出现），有界等待并消除
        dismissSystemBluetoothAlert(timeout: 15)
        openSettingsViaSidebar()
        let picker = element("settings.transportPicker")
        XCTAssertTrue(picker.waitForExistence(timeout: 5), "设置窗口应显示连接方式")
        assertTransportPicker(picker, shows: "蓝牙", "注入 BLE 默认后设置页应显示蓝牙")
        closeSettingsWindow()
    }

    /// 已保存 ble 偏好重启后不被默认值覆盖：先切 loopback 再切回 ble，保证无论
    /// 构建默认是什么都真实落盘 ble；二次启动（不带 -resetSettings）必须仍生效。
    /// 实际传输层断言放在二次启动开头（此时主窗必在 AXWindows——与侧栏断言同机位；
    /// 首启若主窗全屏独占 Space，设置窗交互期间主窗可能退出 AXWindows，见 §4）。
    func testSavedBLEPreferenceSurvivesRelaunch() throws {
        launchWithSidebar()
        openSettingsViaSidebar()
        switchTransport(to: "Loopback（本机调试）")
        switchTransport(to: "蓝牙（BLE）")
        let picker = element("settings.transportPicker")
        assertTransportPicker(picker, shows: "蓝牙", "切换后设置页应显示蓝牙")
        // 首连实例化 CBCentralManager 触发系统授权弹窗（异步出现），有界等待并消除
        dismissSystemBluetoothAlert(timeout: 15)
        closeSettingsWindow()
        app.terminate()

        app.launchArguments = app.launchArguments.filter { $0 != "-resetSettings" }
        launchWithSidebar()
        assertDeviceTransportMode("device.transportMode.ble", "已保存的 ble 偏好重启后不得被默认值覆盖")
        dismissSystemBluetoothAlert(timeout: 15)
        openSettingsViaSidebar()
        assertTransportPicker(
            element("settings.transportPicker"), shows: "蓝牙", "重启后设置页应显示已保存的蓝牙偏好"
        )
        closeSettingsWindow()
    }

    /// 已保存 loopback 偏好不被 BLE 默认覆盖：先切 ble 再切回 loopback 保证落盘；
    /// 二次启动注入 BLE 默认（等效 Release 构建默认），恢复出的偏好必须仍是 loopback。
    /// 实际传输层断言放在二次启动开头（同 testSavedBLEPreferenceSurvivesRelaunch）。
    func testSavedLoopbackPreferenceSurvivesBLEDefault() throws {
        launchWithSidebar()
        openSettingsViaSidebar()
        switchTransport(to: "蓝牙（BLE）")
        // 切 ble 触发首连授权弹窗（异步出现），消除后再切回，避免弹窗遮挡设置菜单
        dismissSystemBluetoothAlert(timeout: 15)
        switchTransport(to: "Loopback（本机调试）")
        assertTransportPicker(
            element("settings.transportPicker"), shows: "Loopback", "切回后设置页应显示 loopback"
        )
        closeSettingsWindow()
        app.terminate()

        app.launchArguments = app.launchArguments.filter { $0 != "-resetSettings" }
            + ["-transportDefault", "ble"]
        launchWithSidebar()
        assertDeviceTransportMode("device.transportMode.loopback", "已保存的 loopback 偏好不得被 BLE 默认值覆盖")
        openSettingsViaSidebar()
        assertTransportPicker(
            element("settings.transportPicker"), shows: "Loopback", "重启后设置页应显示已保存的 loopback 偏好"
        )
        closeSettingsWindow()
    }

    // MARK: - 7. 录音详情展开不改变窗口与侧栏几何

    func testLibrarySelectionKeepsWindowAndSidebarAnchored() throws {
        guard let rootIndex = app.launchArguments.firstIndex(of: "-libraryRoot"),
              app.launchArguments.indices.contains(rootIndex + 1) else {
            XCTFail("缺少测试库根参数")
            return
        }
        let root = URL(fileURLWithPath: app.launchArguments[rootIndex + 1], isDirectory: true)
        for index in 0..<1 {
            let id = String(format: "REC_LAYOUT_%02d", index)
            let recordingURL = root.appendingPathComponent("Library/\(id)", isDirectory: true)
            try FileManager.default.createDirectory(at: recordingURL, withIntermediateDirectories: true)
            let meta: [String: Any] = [
                "schemaVersion": 2,
                "id": id,
                "title": "布局回归录音 \(index + 1)",
                "source": [
                    "fileID": id, "deviceName": "布局设备",
                    "deviceModel": "BCD", "fwVersion": "1.0"
                ],
                "durationMs": 120_000,
                "sizeBytes": 0,
                "crc16": 0,
                "format": "ogg-opus",
                "sampleRate": 16_000,
                "channels": 1,
                "importedAt": String(format: "2026-11-25T09:%02d:00Z", index),
                "audio": ["ogg": "audio.ogg", "m4a": "audio.m4a"],
                "transcribe": ["status": "done"],
                "summary": ["status": "none"]
            ]
            try JSONSerialization.data(withJSONObject: meta, options: [.sortedKeys])
                .write(to: recordingURL.appendingPathComponent("meta.json"))
            XCTAssertTrue(FileManager.default.createFile(
                atPath: recordingURL.appendingPathComponent("audio.ogg").path, contents: Data()
            ))
            XCTAssertTrue(FileManager.default.createFile(
                atPath: recordingURL.appendingPathComponent("audio.m4a").path, contents: Data()
            ))
        }

        launchWithSidebar()
        element("sidebar.navItem.library").click()
        let row = element("library.recordingTable.row.REC_LAYOUT_00")
        XCTAssertTrue(row.waitForExistence(timeout: 15), "预置录音应出现在列表")
        XCTAssertTrue(row.label.contains("已转写"), "已完成转写的列表行应显示已转写状态")
        let windowBefore = app.windows["main"].frame
        let brandBefore = element("sidebar.brand").frame
        let headerBefore = element("library.pageHeader").frame
        element("library.selectRecentButton").click()
        XCTAssertTrue(element("library.player.playButton").waitForExistence(timeout: 10))
        XCTAssertEqual(
            element("library.detailHeader").label, "录音详情顶栏",
            "透明顶栏锚点必须保留可读标签"
        )

        let windowAfter = app.windows["main"].frame
        let brandAfter = element("sidebar.brand").frame
        let headerAfter = element("library.pageHeader").frame
        XCTAssertEqual(windowAfter.minY, windowBefore.minY, accuracy: 1, "主窗口不应上移")
        XCTAssertEqual(windowAfter.height, windowBefore.height, accuracy: 1, "主窗口高度不应被详情撑大")
        XCTAssertEqual(brandAfter.minY, brandBefore.minY, accuracy: 1, "侧栏品牌区不应上移")
        XCTAssertEqual(headerAfter.minY, headerBefore.minY, accuracy: 1, "录音库页头不应上移")
        XCTAssertTrue(element("sidebar.settingsButton").isHittable, "设置按钮应始终可见可点击")
    }

    // MARK: - 8. 本地模型状态与云端上传同意

    func testCloudTranscriptionRequiresExplicitConsent() throws {
        guard let rootIndex = app.launchArguments.firstIndex(of: "-libraryRoot"),
              app.launchArguments.indices.contains(rootIndex + 1) else {
            XCTFail("缺少测试库根参数")
            return
        }
        let root = URL(fileURLWithPath: app.launchArguments[rootIndex + 1], isDirectory: true)
        let id = "REC_TRANSCRIPTION_CONSENT"
        let recordingURL = root.appendingPathComponent("Library/\(id)", isDirectory: true)
        try FileManager.default.createDirectory(at: recordingURL, withIntermediateDirectories: true)
        let meta: [String: Any] = [
            "schemaVersion": 3,
            "id": id,
            "title": "云端转写同意验收",
            "source": [
                "fileID": id, "deviceName": "测试设备",
                "deviceModel": "BCD", "fwVersion": "1.0"
            ],
            "durationMs": 10_000,
            "sizeBytes": 0,
            "crc16": 0,
            "format": "ogg-opus",
            "sampleRate": 16_000,
            "channels": 1,
            "importedAt": "2026-11-30T09:00:00Z",
            "audio": ["ogg": "audio.ogg", "m4a": "audio.m4a"],
            "transcribe": ["status": "none"],
            "summary": ["status": "none"]
        ]
        try JSONSerialization.data(withJSONObject: meta, options: [.sortedKeys])
            .write(to: recordingURL.appendingPathComponent("meta.json"))
        for filename in ["audio.ogg", "audio.m4a"] {
            XCTAssertTrue(FileManager.default.createFile(
                atPath: recordingURL.appendingPathComponent(filename).path, contents: Data()
            ))
        }

        launchWithSidebar()
        element("sidebar.navItem.library").click()
        let row = element("library.recordingTable.row.\(id)")
        XCTAssertTrue(row.waitForExistence(timeout: 15))
        element("library.selectRecentButton").click()
        XCTAssertTrue(element("library.transcript.downloadButton").waitForExistence(timeout: 10),
                      "本地 Provider 未安装模型时应引导下载")
        let useCloud = element("library.transcript.useCloudButton")
        XCTAssertTrue(useCloud.waitForExistence(timeout: 5))
        app.activate()
        XCTAssertTrue(app.wait(for: .runningForeground, timeout: 5))
        expandMainWindowForContent(app)
        let hittable = XCTNSPredicateExpectation(predicate: NSPredicate(format: "hittable == true"), object: useCloud)
        XCTAssertTrue(XCTWaiter().wait(for: [hittable], timeout: 5) == .completed, "使用云端按钮必须可点击")
        useCloud.click()
        let cancelConsent = element("library.transcript.cloudConsent.cancel")
        XCTAssertTrue(cancelConsent.waitForExistence(timeout: 5), "云端转写前必须明确同意上传")
        XCTAssertTrue(element("library.transcript.cloudConsent.allow").exists)
        cancelConsent.click()
        XCTAssertTrue(element("library.transcript.downloadButton").waitForExistence(timeout: 5),
                      "取消云端同意后应保留本地 Provider")
    }

    func testTranscriptionSettingsExposeCloudConfiguration() throws {
        launchWithSidebar()
        openSettings()
        let provider = element("settings.transcription.provider")
        XCTAssertTrue(provider.waitForExistence(timeout: 5))
        provider.click()
        let cloudItem = app.menuItems["云端 · OpenAI 兼容音频转写"]
        XCTAssertTrue(cloudItem.waitForExistence(timeout: 3))
        cloudItem.click()
        XCTAssertTrue(element("settings.transcription.cloudBaseURL").waitForExistence(timeout: 5))
        XCTAssertTrue(element("settings.transcription.cloudAPIKey").exists)
        XCTAssertTrue(element("settings.transcription.cloudModel").exists)
    }

    // MARK: - 9. 开发者模式门控控制台

    func testDeveloperModeRevealsConsole() throws {
        launchWithSidebar()
        XCTAssertFalse(element("sidebar.navItem.console").exists)
        openSettings()
        let toggle = element("settings.developerModeToggle")
        XCTAssertTrue(toggle.waitForExistence(timeout: 10))
        toggle.click()
        app.typeKey("w", modifierFlags: .command)
        let consoleItem = element("sidebar.navItem.console")
        XCTAssertTrue(consoleItem.waitForExistence(timeout: 5))
        consoleItem.click()
        XCTAssertTrue(element("console.emptyState").waitForExistence(timeout: 5))
        // 复位：关开发者模式，侧栏入口消失
        openSettings()
        element("settings.developerModeToggle").click()
        app.typeKey("w", modifierFlags: .command)
        XCTAssertFalse(element("sidebar.navItem.console").waitForExistence(timeout: 5))
    }
}
