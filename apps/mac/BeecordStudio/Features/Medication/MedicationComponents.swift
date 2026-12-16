import SwiftUI

// MARK: - 用药页通用控件（基于 DesignTokens 的 Studio 视觉）

enum MedicationButtonKind {
    case primary
    case secondary
    case amber
    case dangerFill
    case dangerText
    case ghost
}

struct MedicationButton: View {
    enum Size {
        case small
        case regular
        case tall

        var height: CGFloat {
            switch self {
            case .small: DesignTokens.Metrics.smallButtonHeight
            case .regular: DesignTokens.Metrics.buttonHeight
            case .tall: DesignTokens.Metrics.formHeight
            }
        }

        var fontSize: CGFloat {
            switch self {
            case .small: 12
            case .regular: 13
            case .tall: 12
            }
        }

        var horizontalPadding: CGFloat {
            switch self {
            case .small: 9
            case .regular: 11
            case .tall: 10
            }
        }
    }

    let title: String
    var kind: MedicationButtonKind = .secondary
    var size: Size = .regular
    var isEnabled: Bool = true
    var accessibilityID: String? = nil
    var help: String? = nil
    var showsFocusRing: Bool = false
    let action: () -> Void

    @State private var isHovered = false
    @Environment(\.isEnabled) private var envEnabled

    var body: some View {
        Button(action: action) {
            Text(title)
                .font(.system(size: size.fontSize, weight: fontWeight))
                .foregroundStyle(foreground)
                .padding(.horizontal, size.horizontalPadding)
                .frame(height: size.height)
                .background(background, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.control))
                .overlay(
                    RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
                        .strokeBorder(border, lineWidth: 1)
                )
                .overlay(
                    RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
                        .strokeBorder(
                            showsFocusRing ? DesignTokens.ColorToken.focusRing : .clear,
                            lineWidth: showsFocusRing ? 3 : 0
                        )
                )
                .contentShape(Rectangle())
                .opacity((isEnabled && envEnabled) ? 1 : DesignTokens.Metrics.disabledAlpha)
        }
        .buttonStyle(.plain)
        .disabled(!isEnabled)
        .onHover { isHovered = $0 }
        .help(help ?? "")
        .accessibilityIdentifier(accessibilityID ?? "")
    }

    private var fontWeight: Font.Weight {
        switch kind {
        case .primary, .amber, .dangerFill, .dangerText: .semibold
        case .secondary, .ghost: .medium
        }
    }

    private var foreground: Color {
        switch kind {
        case .primary, .dangerFill: .white
        case .secondary: DesignTokens.ColorToken.textPrimary
        case .amber: DesignTokens.ColorToken.brandInk
        case .dangerText: DesignTokens.ColorToken.stateDanger
        case .ghost: DesignTokens.ColorToken.accentText
        }
    }

    private var background: Color {
        switch kind {
        case .primary:
            return DesignTokens.ColorToken.accent.opacity(isHovered ? 0.92 : 1)
        case .secondary:
            return isHovered ? DesignTokens.ColorToken.fillHover : DesignTokens.ColorToken.controlBackground
        case .amber:
            return DesignTokens.ColorToken.brandPrimary.opacity(isHovered ? 0.92 : 1)
        case .dangerFill:
            return DesignTokens.ColorToken.stateDanger.opacity(isHovered ? 0.92 : 1)
        case .dangerText:
            return isHovered ? DesignTokens.ColorToken.stateDanger.opacity(0.06) : DesignTokens.ColorToken.controlBackground
        case .ghost:
            return isHovered ? DesignTokens.ColorToken.fillHover : .clear
        }
    }

    private var border: Color {
        switch kind {
        case .secondary, .dangerText: DesignTokens.ColorToken.controlBorder
        case .primary, .amber, .dangerFill, .ghost: .clear
        }
    }
}

struct MedicationBadge: View {
    let text: String
    var kind: MedicationBadgeKind = .neutral
    var accessibilityID: String? = nil

    var body: some View {
        Text(text)
            .font(.system(size: 12, weight: .medium))
            .foregroundStyle(foreground)
            .padding(.horizontal, 7)
            .padding(.vertical, 2)
            .background(background, in: RoundedRectangle(cornerRadius: DesignTokens.Metrics.badgeRadius))
            .fixedSize()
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

struct MedicationBannerView: View {
    let banner: MedicationBanner
    var onAction: ((MedicationBanner.Action) -> Void)? = nil

    var body: some View {
        HStack(alignment: .center, spacing: 10) {
            VStack(alignment: .leading, spacing: 6) {
                Text(banner.text)
                    .font(.system(size: 12))
                    .foregroundStyle(foreground)
                    .lineSpacing(3)
                    .fixedSize(horizontal: false, vertical: true)
                    .accessibilityIdentifier("medication.banner.\(banner.id)")
                if banner.id == "syncing" {
                    ProgressView()
                        .progressViewStyle(.linear)
                        .tint(DesignTokens.ColorToken.accent)
                        .frame(height: 6)
                }
            }
            if let action = banner.action, let onAction {
                Spacer(minLength: 8)
                MedicationButton(
                    title: action == .syncNow ? "立即同步" : "处理冲突",
                    kind: .secondary,
                    size: .small,
                    accessibilityID: action == .syncNow ? "medication.syncNow" : "medication.conflict.reopen"
                ) {
                    onAction(action)
                }
            }
        }
        .padding(.horizontal, 12)
        .padding(.vertical, 10)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(background, in: RoundedRectangle(cornerRadius: 9))
        .overlay(
            RoundedRectangle(cornerRadius: 9)
                .strokeBorder(borderColor, lineWidth: 1)
        )
    }

    private var foreground: Color {
        switch banner.kind {
        case .info: DesignTokens.ColorToken.stateSync
        case .warning: DesignTokens.ColorToken.stateWarning
        case .danger: DesignTokens.ColorToken.stateDanger
        case .success: DesignTokens.ColorToken.stateSuccess
        }
    }

    private var background: Color {
        switch banner.kind {
        case .info: DesignTokens.ColorToken.accentSoft
        case .warning: DesignTokens.ColorToken.warningSoft
        case .danger: DesignTokens.ColorToken.dangerSoft
        case .success: DesignTokens.ColorToken.successSoft
        }
    }

    private var borderColor: Color {
        foreground.opacity(0.35)
    }
}

struct MedicationTextField: View {
    let placeholder: String
    @Binding var text: String
    var hasError: Bool = false
    var accessibilityID: String? = nil
    var accessibilityLabel: String? = nil

    @FocusState private var isFocused: Bool

    var body: some View {
        TextField(placeholder, text: $text)
            .textFieldStyle(.plain)
            .font(.system(size: 12))
            .foregroundStyle(DesignTokens.ColorToken.textPrimary)
            .padding(.horizontal, 9)
            .frame(height: DesignTokens.Metrics.formHeight)
            .background(
                DesignTokens.ColorToken.controlBackground,
                in: RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
            )
            .overlay(
                RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
                    .strokeBorder(borderColor, lineWidth: isFocused ? 2 : 1)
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

struct MedicationSectionLabel: View {
    let text: String

    var body: some View {
        Text(text)
            .font(.system(size: 13, weight: .semibold))
            .foregroundStyle(DesignTokens.ColorToken.textSecondary)
            .padding(.top, 16)
            .padding(.bottom, 8)
            .frame(maxWidth: .infinity, alignment: .leading)
    }
}

/// 确认弹窗容器：遮罩（浅色 .16 / 深色 .45）+ 420 宽卡片。
struct MedicationModalScrim<Content: View>: View {
    @Environment(\.colorScheme) private var colorScheme
    @ViewBuilder let content: Content

    var body: some View {
        ZStack {
            Color.black
                .opacity(colorScheme == .dark ? 0.45 : 0.16)
                .ignoresSafeArea()
            content
                .frame(width: 420)
                .padding(22)
                .background(
                    DesignTokens.ColorToken.surfaceCard,
                    in: RoundedRectangle(cornerRadius: 13)
                )
                .overlay(
                    RoundedRectangle(cornerRadius: 13)
                        .strokeBorder(DesignTokens.ColorToken.separator, lineWidth: 1)
                )
                .shadow(color: .black.opacity(colorScheme == .dark ? 0.45 : 0.18), radius: 30, y: 12)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .accessibilityElement(children: .contain)
    }
}
