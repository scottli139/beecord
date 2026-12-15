import AppKit
import Combine
import Foundation
import os
import Sparkle

@MainActor
enum AppUpdatePresentationStage {
    case idle
    case checking
    case downloading
    case extracting
    case ready
    case installing
}

@MainActor
final class ActivityAwareUserDriver: SPUStandardUserDriver {
    private let activityCoordinator: AppActivityCoordinator
    private let onWaiting: ([AppActivityCoordinator.Activity], @escaping () -> Void, @escaping () -> Void) -> Void
    private let onError: (Error, AppUpdatePresentationStage) -> Void
    private let onDismiss: (() -> Void)?
    private var stage: AppUpdatePresentationStage = .idle
    private var cancelPendingInstall: (() -> Void)?
    private var readyToInstallReply: ((SPUUserUpdateChoice) -> Void)?

    init(
        hostBundle: Bundle,
        delegate: (any SPUStandardUserDriverDelegate)?,
        activityCoordinator: AppActivityCoordinator,
        onWaiting: @escaping ([AppActivityCoordinator.Activity], @escaping () -> Void, @escaping () -> Void) -> Void,
        onError: @escaping (Error, AppUpdatePresentationStage) -> Void,
        onDismiss: (() -> Void)? = nil
    ) {
        self.activityCoordinator = activityCoordinator
        self.onWaiting = onWaiting
        self.onError = onError
        self.onDismiss = onDismiss
        super.init(hostBundle: hostBundle, delegate: delegate)
    }

    override func showUserInitiatedUpdateCheck(cancellation: @escaping () -> Void) {
        stage = .checking
        super.showUserInitiatedUpdateCheck(cancellation: cancellation)
    }

    override func showDownloadInitiated(cancellation: @escaping () -> Void) {
        stage = .downloading
        super.showDownloadInitiated(cancellation: cancellation)
    }

    override func showDownloadDidStartExtractingUpdate() {
        stage = .extracting
        super.showDownloadDidStartExtractingUpdate()
    }

    override func showUpdateFound(
        with appcastItem: SUAppcastItem,
        state: SPUUserUpdateState,
        reply: @escaping (SPUUserUpdateChoice) -> Void
    ) {
        stage = state.stage == .installing ? .installing : .ready
        if state.stage == .installing, activityCoordinator.isBusy {
            deferInstall(reply)
            return
        }
        super.showUpdateFound(with: appcastItem, state: state) { [weak self] choice in
            guard let self else { return }
            switch choice {
            case .install where state.stage == .installing:
                self.install(reply)
            case .dismiss where state.stage == .installing:
                self.cancelInstallation(reply)
            default:
                reply(choice)
            }
        }
    }

    @objc(showReadyToInstallAndRelaunch:)
    func showReadyToInstallAndRelaunch(_ reply: @escaping (SPUUserUpdateChoice) -> Void) {
        stage = .ready
        readyToInstallReply = reply
        guard !activityCoordinator.isBusy else {
            deferInstall(reply)
            return
        }
        Task { @MainActor [weak self] in
            guard let self else { return }
            let choice = await self.standardReadyChoice()
            guard self.readyToInstallReply != nil else { return }
            self.readyToInstallReply = nil
            switch choice {
            case .install:
                self.install(reply)
            case .dismiss:
                self.cancelInstallation(reply)
            default:
                reply(choice)
            }
        }
    }

    private func standardReadyChoice() async -> SPUUserUpdateChoice {
        await super.showReadyToInstallAndRelaunch()
    }

    override func showInstallingUpdate(
        withApplicationTerminated applicationTerminated: Bool,
        retryTerminatingApplication: @escaping () -> Void
    ) {
        stage = .installing
        if !applicationTerminated, activityCoordinator.isBusy {
            onWaiting(activityCoordinator.activeActivities, {
                guard self.activityCoordinator.requestUpdateTermination() else { return }
                retryTerminatingApplication()
            }, {
                self.cancelPendingInstall?()
                self.cancelPendingInstall = nil
            })
            return
        }
        super.showInstallingUpdate(
            withApplicationTerminated: applicationTerminated,
            retryTerminatingApplication: retryTerminatingApplication
        )
    }

    override func showUpdaterError(_ error: Error, acknowledgement: @escaping () -> Void) {
        onError(error, stage)
        acknowledgement()
    }

    override func dismissUpdateInstallation() {
        stage = .idle
        cancelPendingInstall = nil
        readyToInstallReply = nil
        super.dismissUpdateInstallation()
        onDismiss?()
    }

    func cancelPendingReadyForTermination() -> Bool {
        guard let readyToInstallReply else { return false }
        cancelInstallation(readyToInstallReply)
        return true
    }

    private func install(_ reply: @escaping (SPUUserUpdateChoice) -> Void) {
        readyToInstallReply = nil
        guard activityCoordinator.requestUpdateTermination() else {
            deferInstall(reply)
            return
        }
        cancelPendingInstall = { self.cancelInstallation(reply) }
        reply(.install)
    }

    private func deferInstall(_ reply: @escaping (SPUUserUpdateChoice) -> Void) {
        onWaiting(activityCoordinator.activeActivities, { [weak self] in
            self?.install(reply)
        }, {
            self.cancelInstallation(reply)
        })
    }

    private func cancelInstallation(_ reply: @escaping (SPUUserUpdateChoice) -> Void) {
        readyToInstallReply = nil
        let defaults = UserDefaults.standard
        let keys = ["SUSkippedVersion", "SUSkippedMajorVersion", "SUSkippedMajorSubreleaseVersion"]
        let previousSkippedVersions = keys.map { defaults.object(forKey: $0) as? String }
        reply(.skip)
        // Sparkle 2.11.0 的 UI 驱动在安装阶段也持久化跳过记录；恢复快照以符合 ready 接口不跳过版本的契约。
        DispatchQueue.main.async {
            for (key, version) in zip(keys, previousSkippedVersions) {
                if let version {
                    defaults.set(version, forKey: key)
                } else {
                    defaults.removeObject(forKey: key)
                }
            }
        }
    }
}

@MainActor
final class AppUpdateController: NSObject, ObservableObject {
    @Published private(set) var canCheckForUpdates = true
    @Published private(set) var lastUpdateCheckDate: Date?
    @Published private var automaticChecksPreference = true

    let activityCoordinator: AppActivityCoordinator
    private let logger = Logger(subsystem: "com.beeuc.beecord.studio", category: "app-update")
    private var cancellables: Set<AnyCancellable> = []
    private var updater: SPUUpdater?
    private var userDriver: ActivityAwareUserDriver!
    private var started = false
    private var deferredInstall: (install: () -> Void, cancel: () -> Void)?
    private var demoActivityToken: UUID?
    private var ordinaryTerminationPending = false
    private let terminationResponse: (Bool) -> Void

    var automaticallyChecksForUpdates: Bool {
        get { automaticChecksPreference }
        set {
            automaticChecksPreference = newValue
            updater?.automaticallyChecksForUpdates = newValue
            #if DEBUG
            if LaunchOptions.isRunningTests {
                UserDefaults.standard.set(newValue, forKey: LaunchOptions.testAutomaticAppUpdateChecksKey)
            }
            #endif
        }
    }

    override init() {
        fatalError("Use init(activityCoordinator:)")
    }

    init(
        activityCoordinator: AppActivityCoordinator,
        userDriver injectedUserDriver: ActivityAwareUserDriver? = nil,
        terminationResponse: ((Bool) -> Void)? = nil
    ) {
        self.activityCoordinator = activityCoordinator
        self.terminationResponse = terminationResponse ?? { NSApp.reply(toApplicationShouldTerminate: $0) }
        super.init()
        userDriver = injectedUserDriver ?? ActivityAwareUserDriver(
            hostBundle: .main,
            delegate: nil,
            activityCoordinator: activityCoordinator,
            onWaiting: { [weak self] activities, install, cancel in
                self?.showWaiting(activities: activities, install: install, cancel: cancel)
            },
            onError: { [weak self] error, stage in
                self?.showError(error, stage: stage)
            },
            onDismiss: { [weak self] in
                self?.updateSessionDidDismiss()
            }
        )
        #if DEBUG
        if !LaunchOptions.isRunningTests {
            updater = SPUUpdater(
                hostBundle: .main,
                applicationBundle: .main,
                userDriver: userDriver,
                delegate: nil
            )
        }
        if LaunchOptions.isRunningTests {
            if LaunchOptions.resetAppUpdateSettings {
                automaticChecksPreference = true
            } else if let saved = UserDefaults.standard.object(forKey: LaunchOptions.testAutomaticAppUpdateChecksKey) as? Bool {
                automaticChecksPreference = saved
            }
        }
        #else
        updater = SPUUpdater(
            hostBundle: .main,
            applicationBundle: .main,
            userDriver: userDriver,
            delegate: nil
        )
        #endif
    }

    func start() {
        guard !started else { return }
        started = true
        if let updater {
            automaticChecksPreference = updater.automaticallyChecksForUpdates
            lastUpdateCheckDate = updater.lastUpdateCheckDate
            canCheckForUpdates = updater.canCheckForUpdates
            updater.publisher(for: \.canCheckForUpdates).sink { [weak self] value in
                Task { @MainActor [weak self] in
                    self?.canCheckForUpdates = value
                }
            }.store(in: &cancellables)
            updater.publisher(for: \.lastUpdateCheckDate).sink { [weak self] value in
                Task { @MainActor [weak self] in
                    self?.lastUpdateCheckDate = value
                }
            }.store(in: &cancellables)
            do {
                try updater.start()
            } catch {
                showError(error, stage: .checking)
            }
        }
        #if DEBUG
        startDemoIfNeeded()
        #endif
    }

    func checkForUpdates() {
        if let updater {
            updater.checkForUpdates()
        } else {
            presentLatest()
        }
    }

    func applicationShouldTerminate() -> NSApplication.TerminateReply {
        guard activityCoordinator.isUpdateTerminationRequested else {
            if ordinaryTerminationPending { return .terminateLater }
            ordinaryTerminationPending = true
            if userDriver.cancelPendingReadyForTermination() {
                return .terminateLater
            }
            ordinaryTerminationPending = false
            return .terminateNow
        }
        guard !activityCoordinator.isBusy else {
            activityCoordinator.cancelUpdateTermination()
            return .terminateCancel
        }
        return .terminateNow
    }

    func updateSessionDidDismiss() {
        deferredInstall = nil
        guard ordinaryTerminationPending else { return }
        ordinaryTerminationPending = false
        terminationResponse(true)
    }

    private func showWaiting(
        activities: [AppActivityCoordinator.Activity],
        install: @escaping () -> Void,
        cancel: @escaping () -> Void
    ) {
        deferredInstall = (install, cancel)
        let alert = NSAlert()
        alert.messageText = "更新已就绪，等待当前任务完成"
        let reasons = activities.map(\.displayText).joined(separator: "\n")
        alert.informativeText = "\(reasons)\n\nStudio 不会退出。任务结束后会提示你可安装，仍需你再次确认。"
        alert.addButton(withTitle: "继续当前任务")
        alert.addButton(withTitle: "取消本次更新")
        alert.window.setAccessibilityIdentifier("app.update.waiting")
        alert.buttons[0].setAccessibilityIdentifier("app.update.continueButton")
        alert.buttons[1].setAccessibilityIdentifier("app.update.cancelButton")
        let response = alert.runModal()
        if response == .alertFirstButtonReturn {
            waitForActivitiesToClear()
        } else {
            finishDeferredInstall(install: false)
        }
    }

    private func waitForActivitiesToClear() {
        guard deferredInstall != nil else { return }
        #if DEBUG
        finishDemoActivity()
        #endif
        guard activityCoordinator.isBusy else {
            presentDeferredReady()
            return
        }
        withObservationTracking {
            _ = activityCoordinator.isBusy
        } onChange: {
            Task { @MainActor [weak self] in
                self?.waitForActivitiesToClear()
            }
        }
    }

    private func presentDeferredReady() {
        guard deferredInstall != nil else { return }
        #if DEBUG
        finishDemoActivity()
        #endif
        let alert = NSAlert()
        alert.messageText = "当前任务已完成，可以安装"
        alert.informativeText = "更新已下载并通过验证。录音库、设置和下载目录将在升级后保留。"
        alert.addButton(withTitle: "安装并重启")
        alert.addButton(withTitle: "稍后提醒")
        alert.window.setAccessibilityIdentifier("app.update.deferredReady")
        alert.buttons[0].setAccessibilityIdentifier("app.update.installAndRelaunchButton")
        alert.buttons[1].setAccessibilityIdentifier("app.update.laterButton")
        let response = alert.runModal()
        finishDeferredInstall(install: response == .alertFirstButtonReturn)
    }

    private func finishDeferredInstall(install: Bool) {
        guard let deferred = deferredInstall else { return }
        deferredInstall = nil
        #if DEBUG
        finishDemoActivity()
        #endif
        if install {
            deferred.install()
        } else {
            deferred.cancel()
        }
    }

    private func showError(_ error: Error, stage: AppUpdatePresentationStage) {
        logger.error("App 更新失败（\(String(describing: stage), privacy: .public)）：\(error.localizedDescription, privacy: .public)")
        let alert = NSAlert()
        switch stage {
        case .checking, .idle:
            alert.messageText = "无法检查更新"
            alert.informativeText = "暂时无法获取可靠的版本信息，请稍后重试。当前版本仍可正常使用。"
        case .downloading, .extracting:
            alert.messageText = "无法下载或验证更新"
            alert.informativeText = "下载中断、文件损坏或更新包未通过安全校验。当前版本没有被替换。"
        case .ready, .installing:
            alert.messageText = "更新安装失败"
            alert.informativeText = "无法替换当前应用，当前版本仍可继续启动。"
        }
        alert.informativeText += "\n\n你可以重试，或前往 GitHub 下载正式版本并手动安装。"
        alert.addButton(withTitle: "重试")
        alert.addButton(withTitle: "从 GitHub 下载")
        alert.addButton(withTitle: "取消")
        alert.window.setAccessibilityIdentifier("app.update.error")
        alert.buttons[0].setAccessibilityIdentifier("app.update.retryButton")
        alert.buttons[1].setAccessibilityIdentifier("app.update.manualDownloadButton")
        let response = alert.runModal()
        if response == .alertFirstButtonReturn {
            checkForUpdates()
        } else if response == .alertSecondButtonReturn {
            NSWorkspace.shared.open(URL(string: "https://github.com/scottli139/beecord/releases")!)
        }
    }

    private func presentLatest() {
        let alert = NSAlert()
        alert.messageText = "已是最新版本"
        alert.informativeText = "Beecord Studio \(Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "")"
        alert.addButton(withTitle: "好")
        alert.window.setAccessibilityIdentifier("app.update.latest")
        alert.runModal()
    }

    #if DEBUG
    private func startDemoIfNeeded() {
        guard LaunchOptions.appUpdateDemo == "waiting" else { return }
        demoActivityToken = activityCoordinator.begin(.transcription, detail: "产品评审录音")
        Task { @MainActor [weak self] in
            try? await Task.sleep(for: .milliseconds(600))
            self?.userDriver.showReadyToInstallAndRelaunch { _ in }
        }
    }

    private func finishDemoActivity() {
        activityCoordinator.end(demoActivityToken)
        demoActivityToken = nil
    }
    #endif
}
