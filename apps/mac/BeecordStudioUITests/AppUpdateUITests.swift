import XCTest

@MainActor
final class AppUpdateUITests: XCTestCase {
    private var app: XCUIApplication!
    private var libraryRoot: URL!

    override func setUpWithError() throws {
        continueAfterFailure = false
        libraryRoot = URL(fileURLWithPath: "/tmp/beecord-app-update-ui-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: libraryRoot, withIntermediateDirectories: true)
        app = XCUIApplication()
        app.launchArguments = [
            "-resetSettings", "-resetAppUpdateSettings",
            "-libraryRoot", libraryRoot.path,
            "-transportDefault", "loopback", "-autoSyncOff", "-uiTestWindow"
        ]
    }

    override func tearDownWithError() throws {
        app.terminate()
        try? FileManager.default.removeItem(at: libraryRoot)
    }

    private func element(_ identifier: String) -> XCUIElement {
        app.descendants(matching: .any).matching(identifier: identifier).firstMatch
    }

    private func launchApp(additionalArguments: [String] = []) {
        app.launchArguments.append(contentsOf: additionalArguments)
        app.launch()
        app.activate()
        let settings = app.windows["settings"]
        if settings.exists {
            settings.buttons["_XCUI:CloseWindow"].click()
        }
        XCTAssertTrue(element("sidebar.navItem.devices").waitForExistence(timeout: 12), "主窗未建立")
    }

    private func openSettings() {
        if app.windows["settings"].exists {
            XCTAssertTrue(element("settings.about.checkAppUpdatesButton").waitForExistence(timeout: 8))
            return
        }
        let settingsButton = element("sidebar.settingsButton")
        if settingsButton.exists {
            settingsButton.click()
        } else {
            let appMenu = app.menuBars.menuBarItems.element(boundBy: 1)
            appMenu.click()
            let item = appMenu.menuItems.matching(
                NSPredicate(format: "title CONTAINS '设置' OR title CONTAINS 'Settings'")
            ).firstMatch
            XCTAssertTrue(item.waitForExistence(timeout: 5))
            item.click()
        }
        XCTAssertTrue(element("settings.about.checkAppUpdatesButton").waitForExistence(timeout: 8))
    }

    private func closeSettings() {
        let settings = app.windows["settings"]
        if settings.exists {
            settings.buttons["_XCUI:CloseWindow"].click()
            XCTAssertTrue(settings.waitForNonExistence(timeout: 5))
        }
    }

    private func assertToggle(_ element: XCUIElement, expected: Bool) {
        var actual: Bool?
        let deadline = Date().addingTimeInterval(4)
        while Date() < deadline {
            actual = switch element.value {
            case let text as String: text == "1" || text == "true"
            case let number as NSNumber: number.boolValue
            default: nil
            }
            if actual == expected { return }
            usleep(100_000)
        }
        XCTAssertEqual(actual, expected)
    }

    func testDefaultAutomaticChecksAndManualCheck() {
        launchApp()
        openSettings()
        let toggle = element("settings.about.automaticAppUpdateChecksToggle")
        assertToggle(toggle, expected: true)
        XCTAssertTrue(element("settings.about.lastAppUpdateCheck").exists)
        XCTAssertEqual(element("settings.about.lastAppUpdateCheck").value as? String, "从未检查")
        XCTAssertTrue((element("settings.about.version").value as? String)?.contains("build") == true)

        element("settings.about.checkAppUpdatesButton").click()
        let latest = element("app.update.latest")
        XCTAssertTrue(latest.waitForExistence(timeout: 5))
        latest.buttons["好"].click()
        XCTAssertTrue(latest.waitForNonExistence(timeout: 5))
    }

    func testAutomaticCheckPreferencePersistsAcrossRelaunch() {
        launchApp()
        openSettings()
        let toggle = element("settings.about.automaticAppUpdateChecksToggle")
        toggle.click()
        assertToggle(toggle, expected: false)
        closeSettings()

        app.terminate()
        app.launchArguments = app.launchArguments.filter {
            $0 != "-resetSettings" && $0 != "-resetAppUpdateSettings"
        }
        launchApp()
        openSettings()
        assertToggle(element("settings.about.automaticAppUpdateChecksToggle"), expected: false)
        element("settings.about.automaticAppUpdateChecksToggle").click()
        assertToggle(element("settings.about.automaticAppUpdateChecksToggle"), expected: true)
    }

    func testWaitingUpdateContinuesToDeferredReadyAndLater() {
        launchApp(additionalArguments: ["-appUpdateDemo", "waiting"])
        let waiting = element("app.update.waiting")
        XCTAssertTrue(waiting.waitForExistence(timeout: 12))
        XCTAssertTrue(app.state == .runningForeground || app.state == .runningBackground)

        element("app.update.continueButton").click()
        let ready = element("app.update.deferredReady")
        XCTAssertTrue(ready.waitForExistence(timeout: 10))
        XCTAssertTrue(element("app.update.installAndRelaunchButton").exists)

        element("app.update.laterButton").click()
        XCTAssertTrue(ready.waitForNonExistence(timeout: 5))
        XCTAssertTrue(app.state == .runningForeground || app.state == .runningBackground)
    }

    func testWaitingUpdateCanBeCancelled() {
        launchApp(additionalArguments: ["-appUpdateDemo", "waiting"])
        let waiting = element("app.update.waiting")
        XCTAssertTrue(waiting.waitForExistence(timeout: 12))
        element("app.update.cancelButton").click()
        XCTAssertTrue(waiting.waitForNonExistence(timeout: 5))
        XCTAssertFalse(element("app.update.deferredReady").exists)
        XCTAssertTrue(app.state == .runningForeground || app.state == .runningBackground)
    }
}
