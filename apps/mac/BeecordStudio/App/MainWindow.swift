import SwiftUI

/// 主窗口：原生材质 Source List（216／72 图标栏）+ 详情路由 + Toast 覆盖层。
struct MainWindow: View {
    @Bindable var appModel: AppModel
    let settingsModel: SettingsModel
    let deviceViewModel: DeviceViewModel
    let libraryViewModel: LibraryViewModel
    let medicationViewModel: MedicationViewModel
    let consoleViewModel: ConsoleViewModel

    var body: some View {
        HStack(spacing: 0) {
            SidebarView(appModel: appModel, settingsModel: settingsModel, deviceViewModel: deviceViewModel)
                .frame(width: appModel.isSidebarCollapsed ? DesignTokens.Layout.sidebarCollapsed : DesignTokens.Layout.sidebarIdeal)
                .frame(maxHeight: .infinity)
                .background(.regularMaterial)
            Divider()
            Group {
                switch appModel.selectedPage {
                case .device:
                    DeviceView(viewModel: deviceViewModel, appModel: appModel)
                case .library:
                    LibraryView(viewModel: libraryViewModel, appModel: appModel)
                case .medication:
                    MedicationView(viewModel: medicationViewModel, appModel: appModel)
                case .console:
                    ConsoleView(viewModel: consoleViewModel, appModel: appModel)
                }
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .background(DesignTokens.ColorToken.surfaceWindow)
        }
        .background(DesignTokens.ColorToken.surfaceWindow)
        .navigationTitle("Beecord Studio")
        .frame(
            minWidth: Self.windowFit.minWidth,
            idealWidth: Self.windowFit.idealWidth,
            minHeight: Self.windowFit.minHeight,
            idealHeight: Self.windowFit.idealHeight
        )
        .overlay(alignment: .top) {
            Rectangle()
                .fill(DesignTokens.ColorToken.separator)
                .frame(height: DesignTokens.Metrics.hairlineWidth)
                .padding(.top, DesignTokens.Layout.libraryTitleBarHeight)
        }
        .overlay(alignment: .bottom) {
            if let toast = appModel.toast {
                ToastView(message: toast)
                    .padding(.bottom, DesignTokens.Space.s6)
                    .transition(.move(edge: .bottom).combined(with: .opacity))
            }
        }
        .animation(.easeOut(duration: DesignTokens.Motion.fast), value: appModel.toast)
        .ignoresSafeArea(.container, edges: .top)
    }
}

extension MainWindow {
    struct WindowFit: Sendable {
        let minWidth: CGFloat
        let idealWidth: CGFloat
        let minHeight: CGFloat
        let idealHeight: CGFloat
    }

    /// 窗口档位：UITest（-uiTestWindow）用 CI 档——min 宽与产品最小宽对齐（1024，
    /// 恰等于 CI runner 可视宽，见 TESTING.md §4"CI 环境三条认知"）。库页三栏与详情操作
    /// 仍需为该宽度保留完整可交互区域；窄于 1024 的屏幕库页不支持。
    fileprivate static var windowFit: WindowFit {
        if LaunchOptions.uiTestWindow {
            return WindowFit(minWidth: 1024, idealWidth: 1140, minHeight: 560, idealHeight: 680)
        }
        return WindowFit(
            minWidth: DesignTokens.Layout.windowMinWidth,
            idealWidth: fittedIdealWidth,
            minHeight: DesignTokens.Layout.windowMinHeight,
            idealHeight: fittedIdealHeight
        )
    }

    /// 场景级默认窗口尺寸（AppDelegate 补窗时一次性应用；含屏幕收缩——
    /// 等价原 fittedIdeal 逻辑：ideal 超出可视区时退回 min 与可视区减边距的较大者）。
    /// macOS 26 的 Window 场景忽略 .defaultSize 与内容 frame 的 ideal，须显式设置。
    static var windowFitDefaultSize: CGSize {
        let fit = windowFit
        let screen = NSScreen.main?.visibleFrame
        let maxWidth = max(fit.minWidth, (screen?.width ?? .greatestFiniteMagnitude) - 10)
        let maxHeight = max(fit.minHeight, (screen?.height ?? .greatestFiniteMagnitude) - 10)
        return CGSize(
            width: min(fit.idealWidth, maxWidth),
            height: min(fit.idealHeight, maxHeight)
        )
    }

    /// 理想窗口尺寸按主屏可视区收缩（CI runner 早期小屏下防窗口超高裁底部控件；
    /// 产品最小/理想值不变，正常屏（≥1290×810）无效果）。
    fileprivate static var fittedIdealWidth: CGFloat {
        let screen = NSScreen.main?.visibleFrame.width ?? .greatestFiniteMagnitude
        return min(DesignTokens.Layout.windowIdealWidth, max(DesignTokens.Layout.windowMinWidth, screen - 10))
    }

    fileprivate static var fittedIdealHeight: CGFloat {
        let screen = NSScreen.main?.visibleFrame.height ?? .greatestFiniteMagnitude
        return min(DesignTokens.Layout.windowIdealHeight, max(DesignTokens.Layout.windowMinHeight, screen - 10))
    }
}

#Preview("浅色") {
    previewMainWindow()
}

#Preview("深色") {
    previewMainWindow()
        .preferredColorScheme(.dark)
}

/// 预览用主窗口（新建真实 VM，idle 态无害）。
@MainActor
private func previewMainWindow() -> some View {
    let appModel = AppModel()
    let settingsModel = SettingsModel()
    let transcriptionController = TranscriptionController(settings: settingsModel)
    let deviceViewModel = DeviceViewModel(appModel: appModel, settings: settingsModel)
    return MainWindow(
        appModel: appModel,
        settingsModel: settingsModel,
        deviceViewModel: deviceViewModel,
        libraryViewModel: LibraryViewModel(
            appModel: appModel,
            settings: settingsModel,
            transcriptionController: transcriptionController
        ),
        medicationViewModel: MedicationViewModel(appModel: appModel, deviceViewModel: deviceViewModel),
        consoleViewModel: ConsoleViewModel(appModel: appModel, deviceViewModel: deviceViewModel)
    )
}
