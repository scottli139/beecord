import AppKit
import SwiftUI

enum DSButtonStyle {
    case primary
    case secondary
    case ghost
    case destructive
    /// 品牌琥珀填充（仅品牌点，文字用墨黑）。
    case amber
    /// 危险填充（仅确认弹窗内的破坏性确认）。
    case dangerFill
    /// 红字次按钮（页面级危险动作）。
    case dangerSecondary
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
    var help: String? = nil
    var showsFocusRing: Bool = false
    let action: () -> Void

    var body: some View {
        let button = Button(action: action) {
            Text(title)
                .font(DesignTokens.FontToken.control)
                .foregroundStyle(foreground)
                .padding(.horizontal, DesignTokens.Space.s3)
                .frame(maxWidth: .infinity)
                .frame(height: size.height)
        }
        .buttonStyle(buttonStyle)
        .disabled(!isEnabled)
        .overlay {
            if showsFocusRing {
                RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
                    .strokeBorder(DesignTokens.ColorToken.focusRing, lineWidth: DesignTokens.Metrics.focusRingWidth)
                    .allowsHitTesting(false)
            }
        }
        .accessibilityIdentifier(accessibilityID ?? "")
        if let help {
            button.help(help)
        } else {
            button
        }
    }

    private var foreground: Color {
        switch style {
        case .primary, .dangerFill: DesignTokens.ColorToken.onAccent
        case .secondary: DesignTokens.ColorToken.textPrimary
        case .ghost: DesignTokens.ColorToken.accentText
        case .destructive, .dangerSecondary: DesignTokens.ColorToken.stateDanger
        case .amber: DesignTokens.ColorToken.brandInk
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
                    .strokeBorder(border, lineWidth: DesignTokens.Metrics.borderWidth)
            }
            .contentShape(Rectangle())
            .onHover { isHovered = $0 }
            .opacity(isEnabled ? 1 : DesignTokens.Metrics.disabledAlpha)
    }

    private func background(isPressed: Bool) -> Color {
        switch style {
        case .primary:
            return DesignTokens.ColorToken.accent.opacity(isPressed ? DesignTokens.Opacity.accentPressed : (isHovered ? DesignTokens.Opacity.accentHover : 1))
        case .amber:
            return DesignTokens.ColorToken.brandPrimary.opacity(isPressed ? DesignTokens.Opacity.accentPressed : (isHovered ? DesignTokens.Opacity.accentHover : 1))
        case .dangerFill:
            return DesignTokens.ColorToken.stateDanger.opacity(isPressed ? DesignTokens.Opacity.accentPressed : (isHovered ? DesignTokens.Opacity.accentHover : 1))
        case .secondary:
            return isHovered ? DesignTokens.ColorToken.fillHover : DesignTokens.ColorToken.controlBackground
        case .dangerSecondary:
            return isHovered ? DesignTokens.ColorToken.stateDanger.opacity(DesignTokens.Opacity.dangerHoverTint) : DesignTokens.ColorToken.controlBackground
        case .ghost:
            return isHovered ? DesignTokens.ColorToken.fillHover : .clear
        case .destructive:
            return isHovered ? DesignTokens.ColorToken.stateDanger.opacity(DesignTokens.Opacity.dangerHoverTint) : .clear
        }
    }

    private var border: Color {
        switch style {
        case .primary, .ghost, .destructive, .amber, .dangerFill: .clear
        case .secondary, .dangerSecondary: DesignTokens.ColorToken.controlBorder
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
                    .font(DesignTokens.FontToken.chevron)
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
        case .primary, .dangerFill: DesignTokens.ColorToken.onAccent
        case .secondary: DesignTokens.ColorToken.textPrimary
        case .ghost: DesignTokens.ColorToken.accentText
        case .destructive, .dangerSecondary: DesignTokens.ColorToken.stateDanger
        case .amber: DesignTokens.ColorToken.brandInk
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
            .font(DesignTokens.FontToken.badge)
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
                    .strokeBorder(DesignTokens.ColorToken.separator, lineWidth: DesignTokens.Metrics.borderWidth)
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
                .padding(.vertical, DesignTokens.Metrics.rowVerticalPadding)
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
                        .frame(width: DesignTokens.Metrics.tabItemWidth, height: DesignTokens.Metrics.tabsHeight - 4)
                        .background(
                            selection == item.id ? DesignTokens.ColorToken.controlBackground : .clear,
                            in: RoundedRectangle(cornerRadius: DesignTokens.Radius.xs)
                        )
                        .shadow(color: selection == item.id ? DesignTokens.ColorToken.controlShadow : .clear, radius: DesignTokens.Metrics.tabShadowRadius, y: DesignTokens.Metrics.tabShadowOffsetY)
                        .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityIdentifier("\(accessibilityPrefix).\(item.id)")
                .accessibilityAddTraits(selection == item.id ? [.isSelected] : [])
            }
        }
        .padding(DesignTokens.Space.s0_5)
        .background(DesignTokens.ColorToken.surfaceCard2, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.sm))
    }
}

struct DSSegmentItem: Identifiable {
    let id: String
    let title: String
}

/// 工具行分段控件（h24 外框，选项 h20 + 2px 内边距）；原生 segmented 无法拉伸到令牌高度。
struct DSSegmentedControl: View {
    let items: [DSSegmentItem]
    let selection: String
    var height: CGFloat = DesignTokens.Metrics.smallButtonHeight
    var equalWidth: Bool = false
    var accessibilityPrefix: String? = nil
    let onSelect: (String) -> Void

    var body: some View {
        HStack(spacing: 0) {
            ForEach(items) { item in
                Button {
                    onSelect(item.id)
                } label: {
                    Text(item.title)
                        .font(DesignTokens.FontToken.toolRow)
                        .fontWeight(selection == item.id ? .medium : .regular)
                        .foregroundStyle(selection == item.id ? DesignTokens.ColorToken.textPrimary : DesignTokens.ColorToken.textSecondary)
                        .padding(.horizontal, DesignTokens.Space.s2)
                        .frame(maxWidth: equalWidth ? .infinity : nil)
                        .frame(height: height - 4)
                        .background(
                            selection == item.id ? DesignTokens.ColorToken.controlBackground : .clear,
                            in: RoundedRectangle(cornerRadius: DesignTokens.Radius.xs)
                        )
                        .shadow(color: selection == item.id ? DesignTokens.ColorToken.controlShadow : .clear, radius: DesignTokens.Metrics.tabShadowRadius, y: DesignTokens.Metrics.tabShadowOffsetY)
                        .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityIdentifier(accessibilityPrefix.map { "\($0).\(item.id)" } ?? "")
                .accessibilityAddTraits(selection == item.id ? [.isSelected] : [])
            }
        }
        .padding(DesignTokens.Space.s0_5)
        .background(DesignTokens.ColorToken.surfaceCard2, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.sm))
        .frame(height: height)
    }
}

/// 工具行输入框（h24，12px 字，custom 边框避免原生 small 输入框 21–22px 高度不齐）。
struct DSToolTextField: View {
    let placeholder: String
    @Binding var text: String
    var monospaced: Bool = false
    var accessibilityLabel: String? = nil
    var accessibilityID: String? = nil
    var onSubmit: (() -> Void)? = nil

    @FocusState private var isFocused: Bool

    var body: some View {
        TextField(placeholder, text: $text)
            .textFieldStyle(.plain)
            .font(monospaced ? DesignTokens.FontToken.toolRowMono : DesignTokens.FontToken.toolRow)
            .foregroundStyle(DesignTokens.ColorToken.textPrimary)
            .padding(.horizontal, DesignTokens.Space.s2)
            .frame(height: DesignTokens.Metrics.smallButtonHeight)
            .background(
                DesignTokens.ColorToken.controlBackground,
                in: RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
            )
            .overlay(
                RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
                    .strokeBorder(
                        isFocused ? DesignTokens.ColorToken.focusRing : DesignTokens.ColorToken.controlBorder,
                        lineWidth: isFocused ? DesignTokens.Metrics.focusedBorderWidth : DesignTokens.Metrics.borderWidth
                    )
            )
            .focused($isFocused)
            .onSubmit { onSubmit?() }
            .accessibilityLabel(accessibilityLabel ?? placeholder)
            .accessibilityIdentifier(accessibilityID ?? "")
    }
}

/// 表单输入框（h32，12px 字；错误态红框；与 DSButton form 高度一致）。
struct DSFormTextField: View {
    let placeholder: String
    @Binding var text: String
    var hasError: Bool = false
    var accessibilityLabel: String? = nil
    var accessibilityID: String? = nil

    @FocusState private var isFocused: Bool

    var body: some View {
        TextField(placeholder, text: $text)
            .textFieldStyle(.plain)
            .font(DesignTokens.FontToken.control)
            .foregroundStyle(DesignTokens.ColorToken.textPrimary)
            .padding(.horizontal, DesignTokens.Space.s2)
            .frame(height: DesignTokens.Metrics.formHeight)
            .background(
                DesignTokens.ColorToken.controlBackground,
                in: RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
            )
            .overlay(
                RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
                    .strokeBorder(borderColor, lineWidth: isFocused ? DesignTokens.Metrics.focusedBorderWidth : DesignTokens.Metrics.borderWidth)
            )
            .focused($isFocused)
            .accessibilityLabel(accessibilityLabel ?? placeholder)
            .accessibilityIdentifier(accessibilityID ?? "")
    }

    private var borderColor: Color {
        if hasError { return DesignTokens.ColorToken.stateDanger }
        if isFocused { return DesignTokens.ColorToken.focusRing }
        return DesignTokens.ColorToken.controlBorder
    }
}

enum DSDateFieldComponents {
    case date
    case hourAndMinute
}

/// 表单日期/时间字段（h32，与 DSButton form／输入框一致；原生 DatePicker 字段实际只画 24px）。
struct DSDateField: View {
    @Binding var date: Date
    var components: DSDateFieldComponents = .date
    var minDate: Date? = nil
    var maxDate: Date? = nil
    var accessibilityLabel: String = ""
    var accessibilityID: String? = nil

    @Environment(\.isEnabled) private var isEnabled

    var body: some View {
        DSDatePickerRepresentable(
            date: $date,
            components: components,
            minDate: minDate,
            maxDate: maxDate,
            enabled: isEnabled,
            a11yLabel: accessibilityLabel,
            a11yID: accessibilityID
        )
        .padding(.horizontal, DesignTokens.Space.s2)
        .frame(height: DesignTokens.Metrics.formHeight)
        .background(
            DesignTokens.ColorToken.controlBackground,
            in: RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
        )
        .overlay(
            RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
                .strokeBorder(DesignTokens.ColorToken.controlBorder, lineWidth: DesignTokens.Metrics.borderWidth)
        )
        .opacity(isEnabled ? 1 : DesignTokens.Metrics.disabledAlpha)
    }
}

private struct DSDatePickerRepresentable: NSViewRepresentable {
    @Binding var date: Date
    let components: DSDateFieldComponents
    let minDate: Date?
    let maxDate: Date?
    let enabled: Bool
    let a11yLabel: String
    let a11yID: String?

    func makeCoordinator() -> Coordinator { Coordinator(self) }

    final class Coordinator: NSObject {
        var parent: DSDatePickerRepresentable

        init(_ parent: DSDatePickerRepresentable) {
            self.parent = parent
        }

        @objc func dateChanged(_ sender: NSDatePicker) {
            if abs(sender.dateValue.timeIntervalSince(parent.date)) > 0.5 {
                parent.date = sender.dateValue
            }
        }
    }

    func makeNSView(context: Context) -> NSDatePicker {
        let picker = NSDatePicker()
        picker.datePickerStyle = .textField
        picker.isBordered = false
        picker.drawsBackground = false
        picker.font = NSFont.systemFont(ofSize: DesignTokens.Metrics.controlFontSize)
        picker.target = context.coordinator
        picker.action = #selector(Coordinator.dateChanged(_:))
        picker.setContentHuggingPriority(.defaultLow, for: .horizontal)
        picker.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        return picker
    }

    func updateNSView(_ picker: NSDatePicker, context: Context) {
        context.coordinator.parent = self
        picker.datePickerElements = components == .date ? .yearMonthDay : .hourMinute
        picker.minDate = minDate
        picker.maxDate = maxDate
        if abs(picker.dateValue.timeIntervalSince(date)) > 0.5 {
            picker.dateValue = date
        }
        picker.isEnabled = enabled
        picker.setAccessibilityLabel(a11yLabel)
        if let a11yID {
            picker.setAccessibilityElement(true)
            picker.setAccessibilityIdentifier(a11yID)
        }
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
                DSSidebarIconView(icon: icon, color: isActive ? DesignTokens.ColorToken.onAccent : DesignTokens.ColorToken.textSecondary)
                if !isCollapsed {
                    Text(title)
                        .font(DesignTokens.FontToken.body)
                        .fontWeight(isActive ? .semibold : .regular)
                        .foregroundStyle(isActive ? DesignTokens.ColorToken.onAccent : DesignTokens.ColorToken.textPrimary)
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
    enum Size {
        case regular
        case small

        var height: CGFloat {
            switch self {
            case .regular: DesignTokens.Metrics.buttonHeight
            case .small: DesignTokens.Metrics.smallButtonHeight
            }
        }

        var iconSize: CGFloat {
            switch self {
            case .regular: DesignTokens.Metrics.iconButton
            case .small: DesignTokens.Metrics.iconSmall
            }
        }
    }

    let systemImage: String
    let accessibilityLabel: String
    var style: DSButtonStyle = .secondary
    var size: Size = .regular
    var accessibilityID: String? = nil
    let action: () -> Void

    @State private var isHovered = false

    var body: some View {
        Button(action: action) {
            DSIcon(systemName: systemImage, size: size.iconSize,
                   color: style == .destructive ? DesignTokens.ColorToken.stateDanger : DesignTokens.ColorToken.textPrimary)
                .frame(width: size.height, height: size.height)
                .background(background, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.control))
                .overlay(
                    RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
                        .strokeBorder(border, lineWidth: DesignTokens.Metrics.borderWidth)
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
    case medication = "PhosphorPill"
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
