import BuzzLink
import BuzzLinkCore
import BuzzLinkSync
import Foundation
import os

@MainActor
@Observable
final class FirmwareUpdateController {
    enum State: Equatable {
        case idle
        case checking
        case available
        case downloading
        case transferring(Double)
        case verifying
        case ready
        case applying
        case pendingVerify
        case succeeded
        case failed(String)
        case rolledBack
    }

    private(set) var state: State = .idle {
        didSet {
            if oldValue.isActive != state.isActive {
                onActiveChange?(state.isActive)
            }
        }
    }
    var onActiveChange: ((Bool) -> Void)?
    var onBegin: (() async -> Void)?
    var onReconnect: (() async -> Void)?
    private(set) var candidate: FirmwareImageManifest?
    private(set) var package: FirmwarePackage?
    private(set) var statusText = "检查设备固件更新"

    let isConfigured: Bool
    private let client: BuzzLinkClient
    private let logger = Logger(subsystem: "com.beeuc.beecord.studio", category: "firmware")
    private let engineFactory: (() -> FirmwareUpdateEngine?)?
    private var engine: FirmwareUpdateEngine?
    private var operation: Task<Void, Never>?
    private var lastProgress = 0.0

    var isActive: Bool { state.isActive }

    init(client: BuzzLinkClient, engineFactory: (() -> FirmwareUpdateEngine?)? = nil) {
        self.client = client
        if let engineFactory {
            self.engineFactory = engineFactory
            self.isConfigured = true
        } else {
            self.engineFactory = { FirmwareUpdateConfiguration.engine(client: client) }
            self.isConfigured = FirmwareUpdateConfiguration.isConfigured
        }
    }

    func check() {
        guard isConfigured, !isActive else { return }
        operation?.cancel()
        state = .checking
        statusText = "正在检查最新固件…"
        logger.info("用户开始检查固件更新")
        operation = Task { await runCheck() }
    }

    func begin() {
        guard candidate != nil, !isActive else { return }
        operation?.cancel()
        state = .downloading
        statusText = package == nil ? "正在下载并校验固件包…" : "正在经 BLE 写入非活动槽…"
        lastProgress = 0
        operation = Task {
            await onBegin?()
            await runTransfer()
        }
    }

    func apply() {
        guard state == .ready else { return }
        operation?.cancel()
        state = .applying
        statusText = "设备正在重启并进行首启健康检查…"
        operation = Task { await runApply() }
    }

    func cancel() {
        operation?.cancel()
        operation = Task { [engine] in
            await engine?.cancel()
            await MainActor.run {
                self.state = .idle
                self.statusText = "已取消，当前运行固件未改变"
            }
        }
    }

    func waitForIdle() async {
        await operation?.value
    }

    func confirmIfNeeded() {
        guard state == .pendingVerify, operation == nil else { return }
        operation = Task { await runConfirm() }
    }

    private func makeEngine() throws -> FirmwareUpdateEngine {
        if let engine { return engine }
        guard let created = engineFactory?() else {
            throw FirmwareUpdateError.missingPublicKey
        }
        engine = created
        return created
    }

    private func runCheck() async {
        do {
            let selected = try await makeEngine().check()
            if candidate != selected {
                package = nil
            }
            candidate = selected
            if let selected {
                state = .available
                statusText = "发现新版本 \(selected.version) · build \(selected.build)"
                logger.info("固件检查完成：发现 build \(selected.build)")
            } else {
                state = .idle
                statusText = "当前已是最新固件"
                logger.info("固件检查完成：当前已是最新")
            }
        } catch {
            setError(error)
        }
    }

    private func runTransfer() async {
        do {
            if package == nil {
                package = try await makeEngine().prepare()
            }
            state = .transferring(0)
            try await makeEngine().transfer(progress: { [weak self] fraction in
                Task { @MainActor [weak self] in
                    guard let self, fraction - self.lastProgress >= 0.005 || fraction >= 1 else { return }
                    self.lastProgress = fraction
                    self.state = .transferring(fraction)
                }
            }, verifying: { [weak self] in
                Task { @MainActor [weak self] in
                    self?.state = .verifying
                }
            })
            state = .ready
            statusText = "固件已验证，可以重启"
        } catch {
            setError(error)
        }
    }

    private func runApply() async {
        do {
            _ = try await makeEngine().apply()
            state = .pendingVerify
            await runConfirm()
        } catch {
            setError(error)
        }
    }

    private func runConfirm() async {
        defer {
            if state == .pendingVerify {
                operation = nil
            }
        }
        for _ in 0..<30 {
            do {
                if try await makeEngine().confirm() {
                    state = .succeeded
                    statusText = "固件更新完成，录音与设置已保留"
                    return
                }
                state = .pendingVerify
                statusText = "等待设备完成首启健康检查…"
            } catch let error as BuzzLinkError where error == .disconnected || error == .notConnected {
                state = .pendingVerify
                statusText = "等待设备重新连接…"
                if let onReconnect {
                    await onReconnect()
                    continue
                }
                return
            } catch {
                setError(error)
                return
            }
            do {
                try await Task.sleep(for: .seconds(1))
            } catch {
                setError(error)
                return
            }
        }
        setError(FirmwareUpdateError.invalidState("首启确认超时，请检查设备状态和诊断信息"))
    }

    private func setError(_ error: any Error) {
        if error is CancellationError {
            state = .idle
            statusText = "已取消，当前运行固件未改变"
            return
        }
        if let updateError = error as? FirmwareUpdateError, updateError == .rolledBack {
            state = .rolledBack
            statusText = "新固件未通过健康检查，已恢复旧版本"
        } else {
            state = .failed(error.localizedDescription)
            statusText = error.localizedDescription
            logger.error("固件操作失败：\(error.localizedDescription, privacy: .public)")
        }
    }
}

extension FirmwareUpdateController.State {
    var isActive: Bool {
        switch self {
        case .idle, .available, .succeeded, .failed, .rolledBack:
            return false
        case .checking, .downloading, .transferring, .verifying, .ready, .applying, .pendingVerify:
            return true
        }
    }
}
