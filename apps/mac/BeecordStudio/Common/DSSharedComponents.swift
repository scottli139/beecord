import SwiftUI

// MARK: - 可勾选行（录音库多选）

/// 可勾选列表行：常态仍为普通可点行；多选模式在最左侧提供原生 checkbox，
/// 行点击与复选框共用动作；已勾选使用浅 accent 底，当前详情保持 accent 实底。
/// 不把 checkbox 嵌套在 Button 内，避免命中区与无障碍角色冲突。
struct DSSelectableRow<Content: View>: View {
    let isActive: Bool
    var isChecked: Bool = false
    var showsCheckbox: Bool = false
    var isEnabled: Bool = true
    var accessibilityID: String? = nil
    var rowAccessibilityLabel: String? = nil
    var checkboxAccessibilityID: String? = nil
    var checkboxAccessibilityLabel: String? = nil
    var onToggleSelection: (() -> Void)? = nil
    let action: () -> Void
    @ViewBuilder let content: Content

    @State private var isHovered = false

    init(
        isActive: Bool,
        isChecked: Bool = false,
        showsCheckbox: Bool = false,
        isEnabled: Bool = true,
        accessibilityID: String? = nil,
        rowAccessibilityLabel: String? = nil,
        checkboxAccessibilityID: String? = nil,
        checkboxAccessibilityLabel: String? = nil,
        onToggleSelection: (() -> Void)? = nil,
        action: @escaping () -> Void,
        @ViewBuilder content: () -> Content
    ) {
        self.isActive = isActive
        self.isChecked = isChecked
        self.showsCheckbox = showsCheckbox
        self.isEnabled = isEnabled
        self.accessibilityID = accessibilityID
        self.rowAccessibilityLabel = rowAccessibilityLabel
        self.checkboxAccessibilityID = checkboxAccessibilityID
        self.checkboxAccessibilityLabel = checkboxAccessibilityLabel
        self.onToggleSelection = onToggleSelection
        self.action = action
        self.content = content()
    }

    var body: some View {
        ZStack(alignment: .topLeading) {
            labeledRowButton
                .padding(.leading, showsCheckbox ? checkboxSlotWidth : 0)
            if showsCheckbox {
                checkbox
                    .padding(.top, DesignTokens.Space.s0_5)
            }
        }
        .padding(.horizontal, DesignTokens.Space.s3)
        .padding(.vertical, DesignTokens.Metrics.rowVerticalPadding)
        .background(background, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.sm))
        .opacity(isEnabled ? 1 : DesignTokens.Metrics.disabledAlpha)
        .onHover { isHovered = $0 && isEnabled }
    }

    private var checkboxSlotWidth: CGFloat {
        DesignTokens.Metrics.iconSize + DesignTokens.Space.s2
    }

    @ViewBuilder
    private var labeledRowButton: some View {
        if let rowAccessibilityLabel {
            rowButton.accessibilityLabel(rowAccessibilityLabel)
        } else {
            rowButton
        }
    }

    private var rowButton: some View {
        Button(action: action) {
            content
                .frame(maxWidth: .infinity, alignment: .leading)
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .disabled(!isEnabled)
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier(accessibilityID ?? "")
    }

    private var checkbox: some View {
        Toggle(
            isOn: Binding(
                get: { isChecked },
                set: { _ in (onToggleSelection ?? action)() }
            )
        ) {
            EmptyView()
        }
        .labelsHidden()
        .toggleStyle(.checkbox)
        .disabled(!isEnabled)
        .frame(height: DesignTokens.Metrics.checkboxSize)
        .padding(DesignTokens.Metrics.borderWidth)
        .background(
            isActive && isChecked ? DesignTokens.ColorToken.onAccent : Color.clear,
            in: RoundedRectangle(cornerRadius: DesignTokens.Radius.xs)
        )
        .accessibilityLabel(checkboxAccessibilityLabel ?? "选择")
        .accessibilityIdentifier(checkboxAccessibilityID ?? "")
    }

    private var background: Color {
        if isActive { return DesignTokens.ColorToken.accent }
        if isChecked {
            return isHovered ? DesignTokens.ColorToken.accentSoft : DesignTokens.ColorToken.selectionSoft
        }
        if isHovered { return DesignTokens.ColorToken.fillHover }
        return .clear
    }
}

// MARK: - 紧凑内联进度

/// 窄列内联进度（列表或工具行）：单行标题 + 细进度条。
/// 进度条 AXValue 使用 0–1 字符串（与播放进度、设备删除进度一致）。
struct DSInlineProgress: View {
    let text: String
    let value: Double
    var accessibilityID: String? = nil
    var textAccessibilityID: String? = nil
    var accessibilityLabel: String = "进度"

    var body: some View {
        let fraction = Self.clampedFraction(value)
        VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
            Text(text)
                .font(DesignTokens.FontToken.caption.monospacedDigit())
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .lineLimit(1)
                .truncationMode(.tail)
                .accessibilityIdentifier(textAccessibilityID ?? "")
            GeometryReader { geometry in
                ZStack(alignment: .leading) {
                    Capsule()
                        .fill(DesignTokens.ColorToken.surfaceCard2)
                    Capsule()
                        .fill(DesignTokens.ColorToken.accent)
                        .frame(width: geometry.size.width * fraction)
                }
            }
            .frame(height: DesignTokens.Metrics.inlineProgressHeight)
            .accessibilityRepresentation {
                ProgressView(value: fraction)
                    .accessibilityLabel(accessibilityLabel)
                    .accessibilityIdentifier(accessibilityID ?? "")
            }
        }
    }

    static func clampedFraction(_ value: Double) -> Double {
        guard !value.isNaN else { return 0 }
        return min(max(value, 0), 1)
    }
}

// MARK: - 结果条

enum DSResultBannerKind {
    case success
    case warning
}

enum DSResultBannerStyle {
    /// 标准横向布局：13/600 标题 + 12 说明 + 右侧 small 操作。
    case regular
    /// 窄列纵向布局：12/600 标题 + 11 说明 + 下方右对齐 small 操作。
    case compact
}

/// 批量操作结果条：成功／警告浅底、标题 + 说明 + 可选 small 操作按钮。
struct DSResultBanner: View {
    let kind: DSResultBannerKind
    var style: DSResultBannerStyle = .regular
    let title: String
    let detail: String
    var accessibilityID: String? = nil
    var titleAccessibilityID: String? = nil
    var detailAccessibilityID: String? = nil
    var actionTitle: String? = nil
    var actionAccessibilityID: String? = nil
    var isActionEnabled: Bool = true
    var onAction: (() -> Void)? = nil

    var body: some View {
        content
            .padding(.horizontal, DesignTokens.Space.s3)
            .padding(.vertical, style == .compact ? DesignTokens.Space.s2 : DesignTokens.Space.s3)
            .background(background, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.sm))
            .accessibilityElement(children: .contain)
            .accessibilityIdentifier(accessibilityID ?? "")
    }

    @ViewBuilder
    private var content: some View {
        switch style {
        case .regular:
            HStack(alignment: .center, spacing: DesignTokens.Space.s3) {
                textStack(
                    titleFont: DesignTokens.FontToken.body.weight(.semibold),
                    detailFont: DesignTokens.FontToken.control
                )
                actionButton
            }
        case .compact:
            VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                textStack(
                    titleFont: DesignTokens.FontToken.toolRowStrong,
                    detailFont: DesignTokens.FontToken.caption
                )
                if actionTitle != nil, onAction != nil {
                    HStack(spacing: 0) {
                        Spacer(minLength: 0)
                        actionButton
                    }
                }
            }
        }
    }

    private func textStack(titleFont: Font, detailFont: Font) -> some View {
        VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
            Text(title)
                .font(titleFont)
                .accessibilityIdentifier(titleAccessibilityID ?? "")
            Text(detail)
                .font(detailFont)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .fixedSize(horizontal: false, vertical: true)
                .accessibilityIdentifier(detailAccessibilityID ?? "")
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }

    @ViewBuilder
    private var actionButton: some View {
        if let actionTitle, let onAction {
            DSButton(
                title: actionTitle,
                style: .secondary,
                size: .small,
                isEnabled: isActionEnabled,
                accessibilityID: actionAccessibilityID,
                action: onAction
            )
            .fixedSize()
        }
    }

    private var background: Color {
        switch kind {
        case .success: DesignTokens.ColorToken.successSoft
        case .warning: DesignTokens.ColorToken.warningSoft
        }
    }
}

// MARK: - 确认对话框

/// 自绘 NSAlert 语义确认框：遮罩点击取消、取消按钮默认聚焦（Return 触发取消），
/// 支持在说明与按钮间插入页面自定义的汇总内容。
struct DSConfirmDialog<ExtraContent: View>: View {
    let title: String
    let message: String?
    let width: CGFloat
    let confirmTitle: String
    let confirmStyle: DSButtonStyle
    let confirmAccessibilityID: String
    let cancelTitle: String
    let cancelAccessibilityID: String
    let accessibilityID: String
    let titleAccessibilityID: String?
    let messageAccessibilityID: String?
    let isConfirmEnabled: Bool
    let onConfirm: () -> Void
    let onCancel: () -> Void
    let extraContent: ExtraContent

    init(
        title: String,
        message: String? = nil,
        width: CGFloat = DesignTokens.Layout.confirmDialogWidth,
        confirmTitle: String,
        confirmStyle: DSButtonStyle = .destructive,
        confirmAccessibilityID: String,
        cancelTitle: String = "取消",
        cancelAccessibilityID: String,
        accessibilityID: String,
        titleAccessibilityID: String? = nil,
        messageAccessibilityID: String? = nil,
        isConfirmEnabled: Bool = true,
        onConfirm: @escaping () -> Void,
        onCancel: @escaping () -> Void,
        @ViewBuilder extraContent: () -> ExtraContent
    ) {
        self.title = title
        self.message = message
        self.width = width
        self.confirmTitle = confirmTitle
        self.confirmStyle = confirmStyle
        self.confirmAccessibilityID = confirmAccessibilityID
        self.cancelTitle = cancelTitle
        self.cancelAccessibilityID = cancelAccessibilityID
        self.accessibilityID = accessibilityID
        self.titleAccessibilityID = titleAccessibilityID
        self.messageAccessibilityID = messageAccessibilityID
        self.isConfirmEnabled = isConfirmEnabled
        self.onConfirm = onConfirm
        self.onCancel = onCancel
        self.extraContent = extraContent()
    }

    var body: some View {
        ZStack {
            DesignTokens.ColorToken.scrim
                .ignoresSafeArea()
                .onTapGesture(perform: onCancel)
            DSPanel(padding: DesignTokens.Space.s5) {
                VStack(alignment: .leading, spacing: DesignTokens.Space.s3) {
                    Text(title)
                        .font(DesignTokens.FontToken.sectionTitle)
                        .accessibilityIdentifier(titleAccessibilityID ?? "")
                    if let message, !message.isEmpty {
                        Text(message)
                            .font(DesignTokens.FontToken.control)
                            .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                            .fixedSize(horizontal: false, vertical: true)
                            .accessibilityIdentifier(messageAccessibilityID ?? "")
                    }
                    extraContent
                    HStack(spacing: DesignTokens.Space.s2) {
                        Spacer()
                        DSButton(
                            title: confirmTitle,
                            style: confirmStyle,
                            isEnabled: isConfirmEnabled,
                            accessibilityID: confirmAccessibilityID,
                            action: onConfirm
                        )
                        .fixedSize()
                        DSButton(
                            title: cancelTitle,
                            style: .secondary,
                            accessibilityID: cancelAccessibilityID,
                            showsFocusRing: true,
                            action: onCancel
                        )
                        .fixedSize()
                        .keyboardShortcut(.defaultAction)
                    }
                }
                .accessibilityElement(children: .contain)
                .accessibilityIdentifier(accessibilityID)
            }
            .frame(width: width)
        }
    }
}

extension DSConfirmDialog where ExtraContent == EmptyView {
    init(
        title: String,
        message: String? = nil,
        width: CGFloat = DesignTokens.Layout.confirmDialogWidth,
        confirmTitle: String,
        confirmStyle: DSButtonStyle = .destructive,
        confirmAccessibilityID: String,
        cancelTitle: String = "取消",
        cancelAccessibilityID: String,
        accessibilityID: String,
        titleAccessibilityID: String? = nil,
        messageAccessibilityID: String? = nil,
        isConfirmEnabled: Bool = true,
        onConfirm: @escaping () -> Void,
        onCancel: @escaping () -> Void
    ) {
        self.init(
            title: title,
            message: message,
            width: width,
            confirmTitle: confirmTitle,
            confirmStyle: confirmStyle,
            confirmAccessibilityID: confirmAccessibilityID,
            cancelTitle: cancelTitle,
            cancelAccessibilityID: cancelAccessibilityID,
            accessibilityID: accessibilityID,
            titleAccessibilityID: titleAccessibilityID,
            messageAccessibilityID: messageAccessibilityID,
            isConfirmEnabled: isConfirmEnabled,
            onConfirm: onConfirm,
            onCancel: onCancel
        ) {
            EmptyView()
        }
    }
}

#Preview("DSSelectableRow") {
    VStack(spacing: 0) {
        DSSelectableRow(isActive: true, accessibilityID: "preview.row.active", action: {}) {
            VStack(alignment: .leading, spacing: 2) {
                Text("2026-12-01 18:30 录音").font(DesignTokens.FontToken.groupTitle).foregroundStyle(DesignTokens.ColorToken.onAccent)
                Text("12-01 18:30 · 0:46").font(DesignTokens.FontToken.caption).foregroundStyle(DesignTokens.ColorToken.onAccent.opacity(0.82))
            }
            .frame(minHeight: DesignTokens.Metrics.rowHeight - 20)
        }
        DSSelectableRow(
            isActive: false,
            isChecked: true,
            showsCheckbox: true,
            accessibilityID: "preview.row.checked",
            checkboxAccessibilityID: "preview.row.checked.checkbox",
            checkboxAccessibilityLabel: "选择 2026-12-01 17:24 录音",
            action: {}
        ) {
            VStack(alignment: .leading, spacing: 2) {
                Text("2026-12-01 17:24 录音").font(DesignTokens.FontToken.groupTitle)
                Text("12-01 17:24 · 0:02").font(DesignTokens.FontToken.caption).foregroundStyle(DesignTokens.ColorToken.textSecondary)
            }
            .frame(minHeight: DesignTokens.Metrics.rowHeight - 20)
        }
        DSSelectableRow(isActive: false, showsCheckbox: true, accessibilityID: "preview.row.idle", action: {}) {
            Text("2026-11-25 21:29 录音")
        }
        DSSelectableRow(isActive: true, isChecked: true, showsCheckbox: true, isEnabled: false, accessibilityID: "preview.row.disabled", action: {}) {
            Text("2026-11-25 20:03 录音").foregroundStyle(DesignTokens.ColorToken.onAccent)
        }
    }
    .frame(width: DesignTokens.Layout.listWidth)
    .padding()
}

#Preview("DSInlineProgress") {
    VStack(spacing: DesignTokens.Space.s4) {
        DSInlineProgress(
            text: "正在删除 2/2 · 2026-11-25 20:03 录音",
            value: 0.5,
            accessibilityID: "preview.progress",
            textAccessibilityID: "preview.progress.text",
            accessibilityLabel: "删除进度"
        )
        DSInlineProgress(text: "正在删除 1/3 · 2026-12-01 17:24 录音", value: 0.15)
    }
    .frame(width: DesignTokens.Layout.listWidth)
    .padding()
}

#Preview("DSResultBanner") {
    VStack(spacing: DesignTokens.Space.s4) {
        DSResultBanner(
            kind: .warning,
            title: "已删除 1 条，1 条未删除",
            detail: "未删除：2026-11-25 20:03 录音。文件仍保留在录音库，可重试。",
            accessibilityID: "preview.result.regular",
            actionTitle: "选择剩余文件",
            actionAccessibilityID: "preview.result.regular.action",
            onAction: {}
        )
        DSResultBanner(
            kind: .warning,
            style: .compact,
            title: "已删除 1 条，1 条未删除",
            detail: "未删除：2026-11-25 20:03 录音。文件仍保留在录音库，可重试。",
            accessibilityID: "preview.result.compact",
            actionTitle: "重试失败项",
            actionAccessibilityID: "preview.result.compact.action",
            onAction: {}
        )
        .frame(width: DesignTokens.Layout.listWidth)
        DSResultBanner(
            kind: .success,
            title: "已删除 2 条录音",
            detail: "已从本机录音库移除。"
        )
    }
    .padding()
}

#Preview("DSConfirmDialog") {
    ZStack {
        Color.black.opacity(0.05)
        DSConfirmDialog(
            title: "从录音库删除 2 条录音？",
            message: "选中的 2 条录音将从本机录音库移除，未导出的原件将无法恢复。仅影响本机录音库，不会删除设备上的文件。",
            confirmTitle: "删除",
            confirmAccessibilityID: "preview.confirm.delete",
            cancelAccessibilityID: "preview.confirm.cancel",
            accessibilityID: "preview.confirm.dialog",
            onConfirm: {},
            onCancel: {}
        )
    }
    .frame(width: 760, height: 420)
}
