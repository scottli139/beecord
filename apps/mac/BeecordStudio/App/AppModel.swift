import Foundation

/// Studio 应用模型：侧栏当前页 + Toast 状态。
@MainActor
@Observable
final class AppModel {

    /// 侧栏页面（设备 / 录音库 / 用药提醒 / 控制台[开发者模式门控]）。
    enum Page: String, CaseIterable, Identifiable {
        case device
        case library
        case medication
        case console

        var id: String { rawValue }
    }

    /// 当前选中页。
    private(set) var selectedPage: Page = .device
    /// 主导航是否为 72pt 图标栏；仅影响布局，不影响页面与业务状态。
    var isSidebarCollapsed = false
    /// 当前 Toast；nil = 不展示。
    private(set) var toast: ToastMessage?
    /// 同步完成代数（LibraryView 据此刷新 catalog；0 = 从未同步）
    private(set) var syncGeneration = 0
    /// 同步完成广播（LibraryViewModel 订阅；视图不在层级时也能收到，手动下载同样派发转码）
    private(set) var syncCompletedStream: AsyncStream<Void>
    private let syncCompletedContinuation: AsyncStream<Void>.Continuation

    private var toastTask: Task<Void, Never>?

    init() {
        let stream = AsyncStream<Void>.makeStream()
        self.syncCompletedStream = stream.stream
        self.syncCompletedContinuation = stream.continuation
    }

    // MARK: - 意图方法

    func selectPage(_ page: Page) {
        selectedPage = page
    }

    func toggleSidebar() {
        isSidebarCollapsed.toggle()
    }

    /// 展示 Toast，按类型自动消失（信息 2s，错误 3s）。
    func showToast(_ message: ToastMessage) {
        toast = message
        toastTask?.cancel()
        let duration = message.kind == .error ? 3.0 : 2.0
        toastTask = Task { [weak self] in
            try? await Task.sleep(for: .seconds(duration))
            guard let self, !Task.isCancelled else { return }
            self.toast = nil
        }
    }

    /// 标记一轮同步完成（设备页 VM 在 syncCompleted 事件时调用）。
    /// bump 代数（视图 onChange 用）+ 广播（VM 订阅用，库页不在层级时手动下载也触发对账/补转）。
    func markSyncCompleted() {
        syncGeneration &+= 1
        syncCompletedContinuation.yield()
    }

    func dismissToast() {
        toastTask?.cancel()
        toast = nil
    }
}
