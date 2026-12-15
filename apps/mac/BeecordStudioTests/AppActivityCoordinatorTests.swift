import Sparkle
import XCTest
@testable import BeecordStudio

@MainActor
final class AppActivityCoordinatorTests: XCTestCase {
    func testCombinedActivitiesReleaseAndTerminationRecovery() {
        let coordinator = AppActivityCoordinator()
        let sync = coordinator.begin(.deviceSync)
        let transcription = coordinator.begin(.transcription, detail: "会议")
        XCTAssertEqual(coordinator.activeActivities.count, 2)
        XCTAssertFalse(coordinator.requestUpdateTermination())

        coordinator.end(sync)
        XCTAssertEqual(coordinator.activeActivities.map(\.kind), [.transcription])
        coordinator.end(transcription)
        XCTAssertTrue(coordinator.requestUpdateTermination())
        XCTAssertNil(coordinator.begin(.audioExport))

        coordinator.cancelUpdateTermination()
        let export = coordinator.begin(.audioExport)
        XCTAssertNotNil(export)
        coordinator.end(export)
        XCTAssertFalse(coordinator.isBusy)
    }

    func testReconcileChangesKindAndClearsToken() {
        let coordinator = AppActivityCoordinator()
        var token: UUID?
        coordinator.reconcile(&token, active: true, kind: .deviceSync)
        XCTAssertEqual(coordinator.activeActivities.map(\.kind), [.deviceSync])

        coordinator.reconcile(&token, active: true, kind: .deviceDelete)
        XCTAssertEqual(coordinator.activeActivities.map(\.kind), [.deviceDelete])
        XCTAssertEqual(coordinator.activeActivities.count, 1)

        coordinator.reconcile(&token, active: false, kind: .deviceDelete)
        XCTAssertNil(token)
        XCTAssertFalse(coordinator.isBusy)
    }

    func testWithActivityReleasesOnSuccessAndFailure() async {
        let coordinator = AppActivityCoordinator()
        let value = try? await coordinator.withActivity(.audioExport) {
            42
        }
        XCTAssertEqual(value, 42)
        XCTAssertFalse(coordinator.isBusy)

        struct ExpectedError: Error {}
        do {
            try await coordinator.withActivity(.transcriptExport) {
                throw ExpectedError()
            }
            XCTFail("应抛出测试错误")
        } catch {
            XCTAssertTrue(error is ExpectedError)
        }
        XCTAssertFalse(coordinator.isBusy)
    }

    func testWithActivityRejectsNewWorkAfterTerminationCommit() async {
        let coordinator = AppActivityCoordinator()
        XCTAssertTrue(coordinator.requestUpdateTermination())
        do {
            try await coordinator.withActivity(.audioExport) {}
            XCTFail("终止提交后不应创建新活动")
        } catch {
            XCTAssertTrue(error is AppActivityCoordinator.ActivityError)
        }
    }

    func testReadyInstallWaitsAndRequiresInstallChoice() {
        let coordinator = AppActivityCoordinator()
        let activity = coordinator.begin(.transcription)
        var export: UUID?
        var selected: SPUUserUpdateChoice?
        var installUpdate: (() -> Void)?
        var waitingCount = 0
        let driver = ActivityAwareUserDriver(
            hostBundle: .main,
            delegate: nil,
            activityCoordinator: coordinator,
            onWaiting: { activities, install, _ in
                waitingCount += 1
                if waitingCount == 1 {
                    XCTAssertEqual(activities.map(\.kind), [.transcription])
                    coordinator.end(activity)
                    export = coordinator.begin(.audioExport)
                } else {
                    XCTAssertEqual(activities.map(\.kind), [.audioExport])
                }
                installUpdate = install
            },
            onError: { _, _ in XCTFail("不应进入错误提示") }
        )

        driver.showReadyToInstallAndRelaunch { selected = $0 }
        XCTAssertEqual(waitingCount, 1)
        XCTAssertNil(selected)

        installUpdate?()
        XCTAssertEqual(waitingCount, 2)
        XCTAssertNil(selected)
        coordinator.end(export)

        installUpdate?()
        XCTAssertEqual(selected, .install)
        XCTAssertTrue(coordinator.isUpdateTerminationRequested)
        XCTAssertFalse(coordinator.isBusy)
    }

    func testLaterAtReadyCancelsCurrentInstallationWithoutSkipping() async {
        let defaults = UserDefaults.standard
        let keys = ["SUSkippedVersion", "SUSkippedMajorVersion", "SUSkippedMajorSubreleaseVersion"]
        let previous = keys.map { defaults.object(forKey: $0) as? String }
        defer {
            for (key, value) in zip(keys, previous) {
                if let value {
                    defaults.set(value, forKey: key)
                } else {
                    defaults.removeObject(forKey: key)
                }
            }
        }
        for (key, value) in zip(keys, ["10", "1.0", "1.1"]) {
            defaults.set(value, forKey: key)
        }
        let coordinator = AppActivityCoordinator()
        let activity = coordinator.begin(.audioExport)
        defer { coordinator.end(activity) }
        var selected: SPUUserUpdateChoice?
        let restored = expectation(description: "恢复之前的跳过记录")
        let driver = ActivityAwareUserDriver(
            hostBundle: .main,
            delegate: nil,
            activityCoordinator: coordinator,
            onWaiting: { _, _, cancel in cancel() },
            onError: { _, _ in XCTFail("不应进入错误提示") }
        )

        driver.showReadyToInstallAndRelaunch { choice in
            selected = choice
            defaults.set("999", forKey: keys[0])
        }
        XCTAssertEqual(selected, .skip)
        XCTAssertFalse(coordinator.isUpdateTerminationRequested)
        DispatchQueue.main.async {
            XCTAssertEqual(keys.map { defaults.string(forKey: $0) }, ["10", "1.0", "1.1"])
            restored.fulfill()
        }
        await fulfillment(of: [restored], timeout: 1)
    }

    func testLaterAtReadyDoesNotLeaveNewSkippedVersion() async {
        let defaults = UserDefaults.standard
        let keys = ["SUSkippedVersion", "SUSkippedMajorVersion", "SUSkippedMajorSubreleaseVersion"]
        let previous = keys.map { defaults.object(forKey: $0) as? String }
        defer {
            for (key, value) in zip(keys, previous) {
                if let value {
                    defaults.set(value, forKey: key)
                } else {
                    defaults.removeObject(forKey: key)
                }
            }
        }
        keys.forEach { defaults.removeObject(forKey: $0) }
        let coordinator = AppActivityCoordinator()
        let activity = coordinator.begin(.transcriptExport)
        defer { coordinator.end(activity) }
        let restored = expectation(description: "不留下新的跳过记录")
        let driver = ActivityAwareUserDriver(
            hostBundle: .main,
            delegate: nil,
            activityCoordinator: coordinator,
            onWaiting: { _, _, cancel in cancel() },
            onError: { _, _ in XCTFail("不应进入错误提示") }
        )

        driver.showReadyToInstallAndRelaunch { _ in
            defaults.set("999", forKey: keys[0])
        }
        DispatchQueue.main.async {
            XCTAssertEqual(keys.map { defaults.string(forKey: $0) }, [nil, nil, nil])
            restored.fulfill()
        }
        await fulfillment(of: [restored], timeout: 1)
    }

    func testOrdinaryTerminationCancelsReadyBeforeExit() async {
        let coordinator = AppActivityCoordinator()
        let activity = coordinator.begin(.transcription)
        defer { coordinator.end(activity) }
        var controller: AppUpdateController?
        var selected: SPUUserUpdateChoice?
        let terminationReply = expectation(description: "取消安装后允许退出")
        let driver = ActivityAwareUserDriver(
            hostBundle: .main,
            delegate: nil,
            activityCoordinator: coordinator,
            onWaiting: { _, _, _ in },
            onError: { _, _ in XCTFail("不应进入错误提示") },
            onDismiss: { controller?.updateSessionDidDismiss() }
        )
        controller = AppUpdateController(
            activityCoordinator: coordinator,
            userDriver: driver,
            terminationResponse: { shouldTerminate in
                XCTAssertTrue(shouldTerminate)
                terminationReply.fulfill()
            }
        )

        driver.showReadyToInstallAndRelaunch { selected = $0 }
        XCTAssertNil(selected)
        XCTAssertEqual(controller?.applicationShouldTerminate(), .terminateLater)
        XCTAssertEqual(selected, .skip)
        XCTAssertFalse(coordinator.isUpdateTerminationRequested)

        driver.dismissUpdateInstallation()
        await fulfillment(of: [terminationReply], timeout: 1)
        XCTAssertEqual(controller?.applicationShouldTerminate(), .terminateNow)
    }

    func testAllCriticalActivitiesBlockReadyInstallation() {
        for kind in AppActivityCoordinator.Kind.allCases {
            let coordinator = AppActivityCoordinator()
            let activity = coordinator.begin(kind)
            var selected: SPUUserUpdateChoice?
            let driver = ActivityAwareUserDriver(
                hostBundle: .main,
                delegate: nil,
                activityCoordinator: coordinator,
                onWaiting: { activities, _, cancel in
                    XCTAssertEqual(activities.map(\.kind), [kind])
                    cancel()
                },
                onError: { _, _ in XCTFail("不应进入错误提示") }
            )

            driver.showReadyToInstallAndRelaunch { selected = $0 }
            XCTAssertEqual(selected, .skip, kind.rawValue)
            XCTAssertFalse(coordinator.requestUpdateTermination(), kind.rawValue)
            coordinator.end(activity)
        }
    }
}
