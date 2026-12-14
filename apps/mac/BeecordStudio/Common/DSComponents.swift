import AppKit
import SwiftUI

enum DSButtonStyle {
    case primary
    case secondary
    case ghost
    case destructive
}

struct DSButton: View {
    enum Size {
        case small
        case regular
        case form

        var height: CGFloat {
            switch self {
            case .small: DesignTokens.Metrics.smallButtonHeight
            case .regular: DesignTokens.Metrics.buttonHeight
            case .form: DesignTokens.Metrics.formHeight
            }
        }
    }

    let title: String
    let style: DSButtonStyle
    var size: Size = .regular
    var isEnabled: Bool = true
    var accessibilityID: String? = nil
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            Text(title)
                .font(DesignTokens.FontToken.control)
                .foregroundStyle(foreground)
                .padding(.horizontal, DesignTokens.Space.s3)
                .frame(maxWidth: .infinity)
                .frame(height: size.height)
        }
        .buttonStyle(buttonStyle)
        .disabled(!isEnabled)
        .accessibilityIdentifier(accessibilityID ?? "")
    }

    private var foreground: Color {
        switch style {
        case .primary: .white
        case .secondary: DesignTokens.ColorToken.textPrimary
        case .ghost: DesignTokens.ColorToken.accentText
        case .destructive: DesignTokens.ColorToken.stateDanger
        }
    }

    private var buttonStyle: some ButtonStyle {
        DSVisualButtonStyle(style: style)
    }
}

private struct DSVisualButtonStyle: ButtonStyle {
    let style: DSButtonStyle
    @State private var isHovered = false
    @Environment(\.isEnabled) private var isEnabled

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .background(background(isPressed: configuration.isPressed))
            .clipShape(RoundedRectangle(cornerRadius: DesignTokens.Radius.control))
            .overlay {
                RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
                    .strokeBorder(border, lineWidth: 1)
            }
            .contentShape(Rectangle())
            .onHover { isHovered = $0 }
            .opacity(isEnabled ? 1 : DesignTokens.Metrics.disabledAlpha)
    }

    private func background(isPressed: Bool) -> Color {
        switch style {
        case .primary:
            return DesignTokens.ColorToken.accent.opacity(isPressed ? 0.82 : (isHovered ? 0.92 : 1))
        case .secondary:
            return isHovered ? DesignTokens.ColorToken.fillHover : DesignTokens.ColorToken.controlBackground
        case .ghost:
            return isHovered ? DesignTokens.ColorToken.fillHover : .clear
        case .destructive:
            return isHovered ? DesignTokens.ColorToken.stateDanger.opacity(0.06) : .clear
        }
    }

    private var border: Color {
        switch style {
        case .primary, .ghost: .clear
        case .secondary: DesignTokens.ColorToken.controlBorder
        case .destructive: .clear
        }
    }
}

struct DSMenuItem {
    let title: String
    let accessibilityID: String
    var isEnabled: Bool = true
    var help: String? = nil
    var showsSeparatorBefore: Bool = false
    let action: () -> Void
}

struct DSMenuButton: View {
    let title: String
    let items: [DSMenuItem]
    var systemImage: String? = nil
    var style: DSButtonStyle = .secondary
    var isEnabled: Bool = true
    var accessibilityID: String

    @State private var anchorView: NSView?

    var body: some View {
        Button(action: presentMenu) {
            HStack(spacing: DesignTokens.Space.s2) {
                if let systemImage {
                    DSIcon(systemName: systemImage, size: DesignTokens.Metrics.iconSmall, color: foreground)
                }
                Text(title)
                Image(systemName: "chevron.down")
                    .font(.system(size: 8, weight: .semibold))
            }
            .font(DesignTokens.FontToken.control)
            .foregroundStyle(foreground)
            .padding(.horizontal, DesignTokens.Space.s3)
            .frame(height: DesignTokens.Metrics.buttonHeight)
            .contentShape(Rectangle())
        }
        .buttonStyle(DSVisualButtonStyle(style: style))
        .disabled(!isEnabled)
        .fixedSize()
        .background(DSMenuAnchor { anchorView = $0 })
        .accessibilityIdentifier(accessibilityID)
    }

    private var foreground: Color {
        switch style {
        case .primary: .white
        case .secondary: DesignTokens.ColorToken.textPrimary
        case .ghost: DesignTokens.ColorToken.accentText
        case .destructive: DesignTokens.ColorToken.stateDanger
        }
    }

    private func presentMenu() {
        guard let anchorView, anchorView.window != nil else { return }
        let menu = NSMenu()
        menu.autoenablesItems = false
        for item in items {
            if item.showsSeparatorBefore { menu.addItem(.separator()) }
            let action = DSMenuAction(action: item.action)
            let entry = NSMenuItem(
                title: item.title,
                action: #selector(DSMenuAction.invoke(_:)),
                keyEquivalent: ""
            )
            entry.target = action
            entry.representedObject = action
            entry.isEnabled = item.isEnabled
            entry.toolTip = item.help
            entry.setAccessibilityIdentifier(item.accessibilityID)
            menu.addItem(entry)
        }
        menu.popUp(positioning: nil, at: NSPoint(x: 0, y: anchorView.bounds.height), in: anchorView)
    }
}

private final class DSMenuAction: NSObject {
    let action: () -> Void

    init(action: @escaping () -> Void) {
        self.action = action
    }

    @objc func invoke(_ sender: NSMenuItem) {
        action()
    }
}

private struct DSMenuAnchor: NSViewRepresentable {
    let onResolve: (NSView) -> Void

    func makeNSView(context: Context) -> DSMenuAnchorView {
        let view = DSMenuAnchorView()
        view.onResolve = onResolve
        return view
    }

    func updateNSView(_ view: DSMenuAnchorView, context: Context) {
        view.onResolve = onResolve
    }
}

private final class DSMenuAnchorView: NSView {
    var onResolve: ((NSView) -> Void)?

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        onResolve?(self)
    }
}

enum DSBadgeKind {
    case neutral
    case accent
    case success
    case warning
    case danger
}

struct DSBadge: View {
    let text: String
    var kind: DSBadgeKind = .neutral
    var accessibilityID: String? = nil

    var body: some View {
        Text(text)
            .font(.system(size: 10, weight: .medium))
            .foregroundStyle(foreground)
            .padding(.horizontal, DesignTokens.Metrics.badgePaddingHorizontal)
            .padding(.vertical, DesignTokens.Metrics.badgePaddingVertical)
            .background(background, in: RoundedRectangle(cornerRadius: DesignTokens.Metrics.badgeRadius))
            .accessibilityIdentifier(accessibilityID ?? "")
    }

    private var foreground: Color {
        switch kind {
        case .neutral: DesignTokens.ColorToken.textSecondary
        case .accent: DesignTokens.ColorToken.accentText
        case .success: DesignTokens.ColorToken.stateSuccess
        case .warning: DesignTokens.ColorToken.stateWarning
        case .danger: DesignTokens.ColorToken.stateDanger
        }
    }

    private var background: Color {
        switch kind {
        case .neutral: DesignTokens.ColorToken.neutralSoft
        case .accent: DesignTokens.ColorToken.accentSoft
        case .success: DesignTokens.ColorToken.successSoft
        case .warning: DesignTokens.ColorToken.warningSoft
        case .danger: DesignTokens.ColorToken.dangerSoft
        }
    }
}

struct DSPanel<Content: View>: View {
    var padding: CGFloat = DesignTokens.Space.s4
    @ViewBuilder let content: Content

    var body: some View {
        content
            .padding(padding)
            .frame(maxWidth: .infinity, alignment: .topLeading)
            .background(DesignTokens.ColorToken.surfaceCard, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.panel))
            .overlay(
                RoundedRectangle(cornerRadius: DesignTokens.Radius.panel)
                    .strokeBorder(DesignTokens.ColorToken.separator, lineWidth: 1)
            )
    }
}

struct DSHoverRow<Content: View>: View {
    let isSelected: Bool
    var accessibilityID: String? = nil
    let action: () -> Void
    @ViewBuilder let content: Content

    @State private var isHovered = false

    var body: some View {
        Button(action: action) {
            content
                .padding(.horizontal, DesignTokens.Space.s3)
                .padding(.vertical, DesignTokens.Space.s3 - 2)
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .background(background, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.sm))
        .onHover { isHovered = $0 }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier(accessibilityID ?? "")
    }

    private var background: Color {
        if isSelected { return DesignTokens.ColorToken.accent }
        if isHovered { return DesignTokens.ColorToken.fillHover }
        return .clear
    }
}

struct DSFieldRow<Content: View>: View {
    let title: String
    var help: String? = nil
    @ViewBuilder let content: Content

    var body: some View {
        VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
            HStack(alignment: .firstTextBaseline, spacing: DesignTokens.Space.s3) {
                Text(title)
                    .font(DesignTokens.FontToken.control)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .frame(width: DesignTokens.Metrics.fieldLabelWidth, alignment: .leading)
                Spacer(minLength: DesignTokens.Space.s3)
                content
                    .frame(maxWidth: DesignTokens.Metrics.fieldControlWidth, alignment: .trailing)
                    .accessibilityLabel(title)
            }
            if let help {
                Text(help)
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .padding(.leading, DesignTokens.Metrics.fieldLabelWidth + DesignTokens.Space.s3)
            }
        }
    }
}

struct DSTabItem: Identifiable {
    let id: String
    let title: String
}

struct DSTabs: View {
    let items: [DSTabItem]
    @Binding var selection: String
    var accessibilityPrefix: String = "tabs"

    var body: some View {
        HStack(spacing: 0) {
            ForEach(items) { item in
                Button {
                    selection = item.id
                } label: {
                    Text(item.title)
                        .font(DesignTokens.FontToken.control)
                        .fontWeight(selection == item.id ? .medium : .regular)
                        .foregroundStyle(selection == item.id ? DesignTokens.ColorToken.textPrimary : DesignTokens.ColorToken.textSecondary)
                        .frame(width: 104, height: DesignTokens.Metrics.tabsHeight - 4)
                        .background(
                            selection == item.id ? DesignTokens.ColorToken.controlBackground : .clear,
                            in: RoundedRectangle(cornerRadius: DesignTokens.Radius.xs)
                        )
                        .shadow(color: selection == item.id ? .black.opacity(0.1) : .clear, radius: 1, y: 0.5)
                        .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityIdentifier("\(accessibilityPrefix).\(item.id)")
                .accessibilityAddTraits(selection == item.id ? [.isSelected] : [])
            }
        }
        .padding(2)
        .background(DesignTokens.ColorToken.surfaceCard2, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.sm))
    }
}

struct DSNavigationRow: View {
    let title: String
    let icon: DSSidebarIcon
    let isActive: Bool
    var isCollapsed: Bool = false
    let action: () -> Void

    @State private var isHovered = false

    var body: some View {
        Button(action: action) {
            HStack(spacing: DesignTokens.Space.s2) {
                DSSidebarIconView(icon: icon, color: isActive ? .white : DesignTokens.ColorToken.textSecondary)
                if !isCollapsed {
                    Text(title)
                        .font(DesignTokens.FontToken.body)
                        .fontWeight(isActive ? .semibold : .regular)
                        .foregroundStyle(isActive ? .white : DesignTokens.ColorToken.textPrimary)
                    Spacer()
                }
            }
            .frame(maxWidth: .infinity)
            .frame(height: DesignTokens.Metrics.navigationHeight)
            .padding(.horizontal, isCollapsed ? 0 : DesignTokens.Space.s2)
            .background(
                isActive ? DesignTokens.ColorToken.accent : (isHovered ? DesignTokens.ColorToken.fillHover : .clear),
                in: RoundedRectangle(cornerRadius: DesignTokens.Radius.sm)
            )
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { isHovered = $0 }
        .help(title)
    }
}

struct DSIconButton: View {
    let systemImage: String
    let accessibilityLabel: String
    var style: DSButtonStyle = .secondary
    var accessibilityID: String? = nil
    let action: () -> Void

    @State private var isHovered = false

    var body: some View {
        Button(action: action) {
            DSIcon(systemName: systemImage, size: DesignTokens.Metrics.iconButton,
                   color: style == .destructive ? DesignTokens.ColorToken.stateDanger : DesignTokens.ColorToken.textPrimary)
                .frame(width: DesignTokens.Metrics.buttonHeight, height: DesignTokens.Metrics.buttonHeight)
                .background(background, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.control))
                .overlay(
                    RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
                        .strokeBorder(border, lineWidth: 1)
                )
        }
        .buttonStyle(.plain)
        .onHover { isHovered = $0 }
        .accessibilityLabel(accessibilityLabel)
        .accessibilityIdentifier(accessibilityID ?? "")
    }

    private var background: Color {
        if isHovered { return DesignTokens.ColorToken.fillHover }
        return style == .ghost ? .clear : DesignTokens.ColorToken.controlBackground
    }

    private var border: Color {
        style == .ghost ? .clear : DesignTokens.ColorToken.controlBorder
    }
}

enum DSSidebarIcon: String {
    case toggle = "PhosphorSidebarSimple"
    case device = "PhosphorWatch"
    case library = "PhosphorWaveform"
    case console = "PhosphorTerminal"
    case settings = "PhosphorGearSix"
}

struct DSSidebarIconView: View {
    let icon: DSSidebarIcon
    var color: Color = DesignTokens.ColorToken.textSecondary

    var body: some View {
        Image(icon.rawValue)
            .renderingMode(.template)
            .resizable()
            .aspectRatio(contentMode: .fit)
            .foregroundStyle(color)
            .frame(
                width: icon == .toggle ? DesignTokens.Metrics.iconSidebarToggle : DesignTokens.Metrics.iconSidebar,
                height: icon == .toggle ? DesignTokens.Metrics.iconSidebarToggle : DesignTokens.Metrics.iconSidebar
            )
            .accessibilityHidden(true)
    }
}

struct DSSidebarIconButton: View {
    let icon: DSSidebarIcon
    let accessibilityLabel: String
    let accessibilityID: String
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            DSSidebarIconView(icon: icon)
                .frame(width: DesignTokens.Metrics.buttonHeight, height: DesignTokens.Metrics.buttonHeight)
                .contentShape(Rectangle())
        }
        .buttonStyle(DSVisualButtonStyle(style: .ghost))
        .accessibilityLabel(accessibilityLabel)
        .accessibilityIdentifier(accessibilityID)
        .help(accessibilityLabel)
    }
}

struct DSSidebarToggleButton: View {
    let appModel: AppModel

    var body: some View {
        let label = appModel.isSidebarCollapsed ? "展开导航栏" : "折叠导航栏"
        DSSidebarIconButton(icon: .toggle, accessibilityLabel: label,
                            accessibilityID: "sidebar.toggleButton") {
            appModel.toggleSidebar()
        }
        .accessibilityValue(appModel.isSidebarCollapsed ? "已收起" : "已展开")
    }
}

struct DSProgressSlider: View {
    let value: Double
    let accessibilityID: String
    let onSeek: (Double) -> Void

    private var progress: Double { min(max(value, 0), 1) }

    @ViewBuilder
    private var nativeSlider: some View {
        let binding = Binding(get: { progress }, set: { value in
            Task { @MainActor in onSeek(value) }
        })
        if #available(macOS 26.0, *) {
            Slider(value: binding, in: 0...1)
                .sliderThumbVisibility(.hidden)
        } else {
            Slider(value: binding, in: 0...1)
        }
    }

    var body: some View {
        nativeSlider
            .labelsHidden()
            .controlSize(.mini)
            .tint(DesignTokens.ColorToken.accent)
            .frame(height: DesignTokens.Space.s3)
            .accessibilityLabel("播放进度")
            .accessibilityValue(String(format: "%.3f", progress))
            .accessibilityIdentifier(accessibilityID)
            .accessibilityAdjustableAction { direction in
                switch direction {
                case .increment: onSeek(min(progress + 0.02, 1))
                case .decrement: onSeek(max(progress - 0.02, 0))
                @unknown default: break
                }
            }
    }
}

struct DSMetadataItem {
    let title: String
    let value: String
}

struct DSMetadataList: View {
    let items: [DSMetadataItem]

    var body: some View {
        Grid(alignment: .leading, horizontalSpacing: DesignTokens.Space.s4, verticalSpacing: DesignTokens.Space.s2) {
            ForEach(Array(items.enumerated()), id: \.offset) { _, item in
                GridRow {
                    Text(item.title)
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    Text(item.value)
                        .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                        .textSelection(.enabled)
                }
            }
        }
        .font(DesignTokens.FontToken.control)
    }
}

struct DSIcon: View {
    let systemName: String
    var size: CGFloat = DesignTokens.Metrics.iconSize
    var color: Color = DesignTokens.ColorToken.textSecondary

    var body: some View {
        Image(systemName: systemName)
            .font(.system(size: size, weight: .regular))
            .foregroundStyle(color)
            .frame(width: size, height: size)
    }
}

#Preview("DS Components") {
    VStack(alignment: .leading, spacing: DesignTokens.Space.s4) {
        HStack {
            DSButton(title: "主要操作", style: .primary) {}
            DSButton(title: "次要操作", style: .secondary) {}
            DSButton(title: "文字操作", style: .ghost) {}
            DSButton(title: "删除", style: .destructive) {}
        }
        HStack {
            DSBadge(text: "未转写")
            DSBadge(text: "转写中", kind: .accent)
            DSBadge(text: "已转写", kind: .success)
            DSBadge(text: "失败", kind: .danger)
        }
        DSPanel {
            DSFieldRow(title: "Base URL", help: "仅支持 HTTPS Endpoint") {
                TextField("https://", text: .constant(""))
                    .textFieldStyle(.roundedBorder)
            }
        }
        DSHoverRow(isSelected: true, action: {}) {
            Text("录音列表行")
        }
    }
    .padding(DesignTokens.Space.s6)
    .frame(width: 760)
}
