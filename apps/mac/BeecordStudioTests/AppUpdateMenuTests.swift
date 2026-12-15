import AppKit
import XCTest

@MainActor
final class AppUpdateMenuTests: XCTestCase {
    func testCheckForUpdatesMenuItemInvokesAction() throws {
        let menu = try XCTUnwrap(NSApp.mainMenu)
        let item = try XCTUnwrap(menu.items.compactMap {
            $0.submenu?.item(withTitle: "检查更新…")
        }.first)
        XCTAssertTrue(item.isEnabled)
        let action = try XCTUnwrap(item.action)

        var sawLatest = false
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.5) {
            if let window = NSApp.modalWindow {
                sawLatest = window.accessibilityIdentifier() == "app.update.latest"
                if sawLatest {
                    NSApp.stopModal()
                }
            }
        }
        XCTAssertTrue(NSApp.sendAction(action, to: item.target, from: item))
        XCTAssertTrue(sawLatest, "菜单 action 应打开已是最新窗口")
    }
}
