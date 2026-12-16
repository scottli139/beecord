import SwiftUI

/// 侧栏：品牌头 + 导航（设备/录音库/控制台[开发者模式门控]）+ 底部脚标行（连接状态 + 设置齿轮）。
/// 设置为应用级入口（脚标行齿轮，与 ⌘, 同开 Window(id: "settings")），不占导航项、无 active 态（原型 v0.3）。
/// AX：`sidebar.brand` / `sidebar.navItem.{devices,library,console}` / `sidebar.deviceStatus` / `sidebar.settingsButton`。
struct SidebarView: View {
    @Bindable var appModel: AppModel
    let settingsModel: SettingsModel
    let deviceViewModel: DeviceViewModel

    @Environment(\.openWindow) private var openWindow

    var body: some View {
        ZStack {
            Color.clear
                .frame(maxWidth: .infinity, maxHeight: .infinity)
                .accessibilityElement()
                .accessibilityLabel("导航栏")
                .accessibilityIdentifier("sidebar")
            VStack(spacing: DesignTokens.Space.s2) {
                brandHeader
                SidebarItem(
                    icon: .device,
                    title: "设备",
                    page: .device,
                    accessibilityID: "sidebar.navItem.devices",
                    appModel: appModel
                )
                SidebarItem(
                    icon: .library,
                    title: "录音库",
                    page: .library,
                    accessibilityID: "sidebar.navItem.library",
                    appModel: appModel
                )
                SidebarItem(
                    icon: .medication,
                    title: "用药提醒",
                    page: .medication,
                    accessibilityID: "sidebar.navItem.medication",
                    appModel: appModel
                )
                if settingsModel.developerMode {
                    SidebarItem(
                        icon: .console,
                        title: "控制台",
                        page: .console,
                        accessibilityID: "sidebar.navItem.console",
                        appModel: appModel
                    )
                }
                Spacer()
                footerRow
            }
            .padding(.horizontal, DesignTokens.Space.s2)
            .padding(.bottom, DesignTokens.Space.s2)
        }
        .clipped()
        .accessibilityElement(children: .contain)
    }

    private var brandHeader: some View {
        ZStack {
            Color.clear
                .frame(maxWidth: .infinity)
                .frame(height: DesignTokens.Layout.libraryTitleBarHeight)
                .accessibilityElement()
                .accessibilityLabel("品牌与导航栏控制")
                .accessibilityIdentifier("sidebar.brand")
            HStack(spacing: DesignTokens.Space.s2) {
                Image("BrandMark")
                    .resizable()
                    .frame(width: DesignTokens.Metrics.iconLarge, height: DesignTokens.Metrics.iconLarge)
                    .accessibilityHidden(true)
                if !appModel.isSidebarCollapsed {
                    Text("Beecord Studio")
                        .font(DesignTokens.FontToken.groupTitle)
                        .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                        .lineLimit(1)
                    Spacer(minLength: DesignTokens.Space.s2)
                }
                DSSidebarToggleButton(appModel: appModel)
            }
            .frame(maxWidth: .infinity)
            .frame(height: DesignTokens.Metrics.buttonHeight)
            .padding(.top, DesignTokens.Layout.sidebarBrandTopInset)
            .padding(.bottom, DesignTokens.Layout.sidebarBrandBottomInset)
            .padding(.horizontal, appModel.isSidebarCollapsed ? 0 : DesignTokens.Space.s2)
        }
        .frame(height: DesignTokens.Layout.libraryTitleBarHeight)
        .accessibilityElement(children: .contain)
    }

    /// 底部脚标行：连接状态（灰=未连接 / 绿=已连接 / 黄=蓝牙不可用）+ 右侧设置齿轮。
    /// 齿轮与菜单、⌘, 共用显式 Window(id: "settings")；设置是应用级操作，不占导航项。
    private var footerRow: some View {
        HStack(spacing: DesignTokens.Space.s2) {
            if !appModel.isSidebarCollapsed {
                Circle()
                    .fill(statusDotColor)
                    .frame(width: DesignTokens.Metrics.statusDotSize, height: DesignTokens.Metrics.statusDotSize)
                Text(statusText)
                    .font(DesignTokens.FontToken.callout)
                    .lineLimit(1)
                    .truncationMode(.tail)
                    .accessibilityIdentifier("sidebar.deviceStatus")
                Spacer()
            }
            SettingsGearButton { openWindow(id: "settings") }
        }
        .frame(maxWidth: .infinity)
        .padding(.horizontal, appModel.isSidebarCollapsed ? 0 : DesignTokens.Space.s2)
        .padding(.vertical, DesignTokens.Space.s3)
        .overlay(alignment: .top) { Divider() }
    }

    private var statusText: String {
        if deviceViewModel.permissionOverlay != nil {
            return "蓝牙不可用"
        }
        if deviceViewModel.isConnected {
            let name = deviceViewModel.snapshot.deviceInfo?.deviceName
            return name.map { "\($0) 已连接" } ?? "已连接"
        }
        return "未连接"
    }

    private var statusDotColor: Color {
        if deviceViewModel.permissionOverlay != nil {
            return DesignTokens.ColorToken.stateWarning
        }
        if deviceViewModel.isConnected {
            return DesignTokens.ColorToken.stateSuccess
        }
        return DesignTokens.ColorToken.textSecondary
    }
}

/// 单个侧栏导航项。自绘控件（.plain），hover 态按 DESIGN_SYSTEM §2.2 自补 fill.hover 底。
private struct SidebarItem: View {
    let icon: DSSidebarIcon
    let title: String
    let page: AppModel.Page
    let accessibilityID: String
    @Bindable var appModel: AppModel

    private var isActive: Bool { appModel.selectedPage == page }

    var body: some View {
        DSNavigationRow(title: title, icon: icon, isActive: isActive, isCollapsed: appModel.isSidebarCollapsed) {
            appModel.selectPage(page)
        }
        .accessibilityIdentifier(accessibilityID)
    }
}

private struct SettingsGearButton: View {
    let action: () -> Void

    var body: some View {
        DSSidebarIconButton(icon: .settings, accessibilityLabel: "设置",
                            accessibilityID: "sidebar.settingsButton", action: action)
    }
}

#Preview("默认") {
    let appModel = AppModel()
    let settingsModel = SettingsModel()
    let deviceViewModel = DeviceViewModel(appModel: appModel, settings: settingsModel)
    return NavigationSplitView {
        SidebarView(
            appModel: appModel,
            settingsModel: settingsModel,
            deviceViewModel: deviceViewModel
        )
    } detail: {
        DeviceView(viewModel: deviceViewModel, appModel: appModel)
    }
}

#Preview("开发者模式 · 深色") {
    let appModel = AppModel()
    let settingsModel = previewSettings(developerMode: true)
    let deviceViewModel = DeviceViewModel(appModel: appModel, settings: settingsModel)
    return NavigationSplitView {
        SidebarView(
            appModel: appModel,
            settingsModel: settingsModel,
            deviceViewModel: deviceViewModel
        )
    } detail: {
        DeviceView(viewModel: deviceViewModel, appModel: appModel)
    }
    .preferredColorScheme(.dark)
}

/// 预览用模型（开发者模式按参数预设）。
@MainActor
private func previewSettings(developerMode: Bool) -> SettingsModel {
    let model = SettingsModel()
    model.setDeveloperMode(developerMode)
    return model
}
