import BuzzLinkSimCore
import XCTest

@MainActor
final class FirmwareUpdateUITests: XCTestCase {
    private var app: XCUIApplication!
    nonisolated private let state = TestState()

    private final class TestState: @unchecked Sendable {
        var server: UITestSimServer?
        var libraryRoot: URL?
    }

    private var server: UITestSimServer! {
        get { state.server }
        set { state.server = newValue }
    }
    private var libraryRoot: URL! {
        get { state.libraryRoot }
        set { state.libraryRoot = newValue }
    }

    override func setUp() async throws {
        continueAfterFailure = false
        server = UITestSimServer(engine: SimEngine())
        try server.start()
        libraryRoot = FileManager.default.temporaryDirectory
            .appendingPathComponent("beecord-firmware-ui-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: libraryRoot, withIntermediateDirectories: true)
        app = XCUIApplication()
        app.launchArguments = [
            "-resetSettings", "-libraryRoot", libraryRoot.path,
            "-transportDefault", "loopback", "-uiTestWindow", "-firmwareDemo", "-autoSyncOff"
        ]
        dismissSystemBluetoothAlert()
        app.launch()
        app.activate()
        closeRestoredSettings()
        if !app.descendants(matching: .any).matching(identifier: "sidebar.navItem.devices").firstMatch
            .waitForExistence(timeout: 10) {
            reopenMainWindow()
        }
        let card = app.descendants(matching: .any).matching(identifier: "device.firmware.card").firstMatch
        let cardExists = card.waitForExistence(timeout: 12)
        if !cardExists {
            try? capture("setup-failure")
        }
        let visibleText = app.staticTexts.allElementsBoundByIndex.map(\.label).joined(separator: " | ")
        let context = (launchTraceTail() ?? "固件更新卡片未出现") + "\n可见文本：\(visibleText)"
        XCTAssertTrue(cardExists, context)
    }

    private func closeRestoredSettings() {
        let settings = app.windows["settings"]
        if settings.exists {
            settings.buttons["_XCUI:CloseWindow"].click()
            _ = settings.waitForNonExistence(timeout: 5)
            app.activate()
        }
    }

    private func reopenMainWindow() {
        let dock = XCUIApplication(bundleIdentifier: "com.apple.dock")
        let icon = dock.dockItems.matching(
            NSPredicate(format: "label CONTAINS 'Beecord' OR title CONTAINS 'Beecord'")
        ).firstMatch
        for _ in 1...3 {
            closeRestoredSettings()
            if icon.waitForExistence(timeout: 3) {
                icon.click()
            } else {
                XCUIApplication(bundleIdentifier: "com.apple.finder").activate()
                app.activate()
            }
            if app.descendants(matching: .any).matching(identifier: "sidebar.navItem.devices").firstMatch
                .waitForExistence(timeout: 8) {
                return
            }
        }
    }

    private func launchTraceTail() -> String? {
        guard let libraryRoot,
              let text = try? String(contentsOf: libraryRoot.appendingPathComponent("uitest-launch-trace.log"), encoding: .utf8) else {
            return nil
        }
        return String(text.suffix(600))
    }

    override func tearDownWithError() throws {
        state.server?.stop()
        state.server = nil
        if let libraryRoot = state.libraryRoot {
            try? FileManager.default.removeItem(at: libraryRoot)
            state.libraryRoot = nil
        }
    }

    private func startUpdate() throws {
        app.buttons["device.firmware.checkButton"].tap()
        XCTAssertTrue(app.buttons["device.firmware.reviewButton"].waitForExistence(timeout: 8))
        try capture("available")
        app.buttons["device.firmware.reviewButton"].tap()
        let confirm = app.buttons["device.firmware.confirmButton"]
        XCTAssertTrue(confirm.waitForExistence(timeout: 3))
        try capture("confirm")
        confirm.tap()
        XCTAssertTrue(app.buttons["device.firmware.applyButton"].waitForExistence(timeout: 10))
        try capture("ready")
        app.buttons["device.firmware.applyButton"].tap()
    }

    private func capture(_ name: String) throws {
        let screenshot = app.screenshot()
        let attachment = XCTAttachment(screenshot: screenshot)
        attachment.name = "firmware-\(name)"
        attachment.lifetime = .keepAlways
        add(attachment)
        let directory = URL(fileURLWithPath: ProcessInfo.processInfo.environment["BEECORD_UI_ARTIFACTS"] ?? "/tmp")
        try? FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        try? screenshot.pngRepresentation.write(to: directory.appendingPathComponent("firmware-\(name).png"))
    }

    func testFirmwareUpdateEndToEnd() throws {
        try startUpdate()
        let status = app.staticTexts["device.firmware.status"]
        XCTAssertTrue(status.waitForExistence(timeout: 8))
        let predicate = NSPredicate(format: "value CONTAINS '固件更新完成'")
        let expectation = XCTNSPredicateExpectation(predicate: predicate, object: status)
        XCTAssertEqual(XCTWaiter().wait(for: [expectation], timeout: 8), .completed)
        XCTAssertEqual(server.firmwareBuild, 601)
        XCTAssertEqual(server.firmwareState, "idle")
        try capture("success")
    }

    func testFirmwareFirstBootConfirmationWaitsForHealthCheck() throws {
        server.updateFaults { $0.firmwareAutoHealthResult = nil }
        try startUpdate()
        let status = app.staticTexts["device.firmware.status"]
        let waiting = XCTNSPredicateExpectation(
            predicate: NSPredicate(format: "value CONTAINS '等待设备完成首启健康检查'"), object: status
        )
        XCTAssertEqual(XCTWaiter().wait(for: [waiting], timeout: 8), .completed)
        server.completeFirmwareHealthCheck(passed: true)
        let succeeded = XCTNSPredicateExpectation(
            predicate: NSPredicate(format: "value CONTAINS '固件更新完成'"), object: status
        )
        XCTAssertEqual(XCTWaiter().wait(for: [succeeded], timeout: 8), .completed)
        XCTAssertEqual(server.firmwareBuild, 601)
        XCTAssertEqual(server.firmwareState, "idle")
        try capture("delayed-success")
    }

    func testFirmwareFirstBootReconnectsAfterDisconnect() async throws {
        server.updateFaults { $0.firmwareAutoHealthResult = nil }
        try startUpdate()
        let deadline = Date().addingTimeInterval(3)
        while server.firmwareState != "pendingVerify", Date() < deadline {
            try await Task.sleep(for: .milliseconds(20))
        }
        XCTAssertEqual(server.firmwareState, "pendingVerify")
        server.disconnectClients()
        try await Task.sleep(for: .seconds(1))
        server.completeFirmwareHealthCheck(passed: true)
        let status = app.staticTexts["device.firmware.status"]
        let succeeded = XCTNSPredicateExpectation(
            predicate: NSPredicate(format: "value CONTAINS '固件更新完成'"), object: status
        )
        XCTAssertEqual(XCTWaiter().wait(for: [succeeded], timeout: 15), .completed)
        XCTAssertEqual(server.firmwareBuild, 601)
        XCTAssertEqual(server.firmwareState, "idle")
        try capture("reconnect-success")
    }

    func testFirmwareFirstBootRollbackIsVisible() throws {
        server.updateFaults { $0.firmwareAutoHealthResult = false }
        try startUpdate()
        let status = app.staticTexts["device.firmware.error"]
        XCTAssertTrue(status.waitForExistence(timeout: 8))
        let predicate = NSPredicate(format: "value CONTAINS '已恢复旧版本'")
        let expectation = XCTNSPredicateExpectation(predicate: predicate, object: status)
        XCTAssertEqual(XCTWaiter().wait(for: [expectation], timeout: 8), .completed)
        XCTAssertEqual(server.firmwareBuild, 600)
        XCTAssertEqual(server.firmwareState, "rolledBack")
        try capture("rollback")
    }
}
