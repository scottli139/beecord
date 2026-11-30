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
            return isHovered ? DesignTokens.ColorToken.fillHover : DesignTokens.ColorToken.surfaceCard
        case .ghost:
            return isHovered ? DesignTokens.ColorToken.fillHover : .clear
        case .destructive:
            return isHovered ? DesignTokens.ColorToken.stateDanger.opacity(0.06) : DesignTokens.ColorToken.surfaceCard
        }
    }

    private var border: Color {
        switch style {
        case .primary, .ghost: .clear
        case .secondary: DesignTokens.ColorToken.separator
        case .destructive: DesignTokens.ColorToken.stateDanger.opacity(0.4)
        }
    }
}

struct DSMenuItem {
    let title: String
    let accessibilityID: String
    let action: () -> Void
}

struct DSMenuButton: View {
    let title: String
    let items: [DSMenuItem]
    var style: DSButtonStyle = .secondary
    var accessibilityID: String

    var body: some View {
        Menu {
            ForEach(items.indices, id: \.self) { index in
                Button(items[index].title) {
                    items[index].action()
                }
                .accessibilityIdentifier(items[index].accessibilityID)
            }
        } label: {
            Text(title)
                .font(DesignTokens.FontToken.control)
                .foregroundStyle(style == .primary ? .white : DesignTokens.ColorToken.textPrimary)
                .padding(.horizontal, DesignTokens.Space.s3)
                .frame(height: DesignTokens.Metrics.buttonHeight)
                .background(
                    style == .primary
                        ? DesignTokens.ColorToken.accent
                        : DesignTokens.ColorToken.surfaceCard,
                    in: RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
                )
                .overlay {
                    RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
                        .strokeBorder(style == .secondary || style == .destructive ? DesignTokens.ColorToken.separator : .clear, lineWidth: 1)
                }
                .contentShape(Rectangle())
        }
        .menuStyle(.borderlessButton)
        .fixedSize()
        .accessibilityIdentifier(accessibilityID)
        .accessibilityAddTraits(.isButton)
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
        .background(background, in: RoundedRectangle(cornerRadius: 8))
        .overlay(
            RoundedRectangle(cornerRadius: 8)
                .strokeBorder(border, lineWidth: 1)
        )
        .shadow(
            color: isSelected ? DesignTokens.ColorToken.accent.opacity(0.3) : .clear,
            radius: 1
        )
        .onHover { isHovered = $0 }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier(accessibilityID ?? "")
    }

    private var background: Color {
        if isSelected { return DesignTokens.ColorToken.accentSoft }
        if isHovered { return DesignTokens.ColorToken.fillHover }
        return DesignTokens.ColorToken.surfaceCard
    }

    private var border: Color {
        if isSelected { return DesignTokens.ColorToken.accent }
        if isHovered { return DesignTokens.ColorToken.accent.opacity(DesignTokens.Opacity.borderMuted) }
        return DesignTokens.ColorToken.separator.opacity(0.6)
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

    var body: some View {
        VStack(spacing: 0) {
            HStack(spacing: DesignTokens.Space.s1) {
                ForEach(items) { item in
                    Button {
                        selection = item.id
                    } label: {
                        Text(item.title)
                            .font(DesignTokens.FontToken.body)
                            .fontWeight(selection == item.id ? .semibold : .regular)
                            .foregroundStyle(selection == item.id ? DesignTokens.ColorToken.accentText : DesignTokens.ColorToken.textSecondary)
                            .frame(maxWidth: .infinity, alignment: .leading)
                            .padding(.horizontal, DesignTokens.Space.s3)
                            .frame(height: DesignTokens.Metrics.tabsHeight)
                            .overlay(alignment: .bottom) {
                                if selection == item.id {
                                    DesignTokens.ColorToken.accent.frame(height: 2)
                                }
                            }
                            .contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .accessibilityAddTraits(selection == item.id ? [.isSelected] : [])
                }
            }
            Divider()
        }
    }
}

struct DSNavigationRow: View {
    let title: String
    let systemImage: String
    let isActive: Bool
    let action: () -> Void

    @State private var isHovered = false

    var body: some View {
        Button(action: action) {
            HStack(spacing: DesignTokens.Space.s2) {
                DSIcon(systemName: systemImage, size: DesignTokens.Metrics.iconButton,
                       color: isActive ? DesignTokens.ColorToken.accentText : DesignTokens.ColorToken.textSecondary)
                Text(title)
                    .font(DesignTokens.FontToken.body)
                    .foregroundStyle(isActive ? DesignTokens.ColorToken.accentText : DesignTokens.ColorToken.textPrimary)
                Spacer()
            }
            .frame(height: DesignTokens.Metrics.navigationHeight)
            .padding(.horizontal, DesignTokens.Space.s2)
            .background(
                isActive ? DesignTokens.ColorToken.accent.opacity(DesignTokens.Opacity.navigationSelected) : (isHovered ? DesignTokens.ColorToken.fillHover : .clear),
                in: RoundedRectangle(cornerRadius: DesignTokens.Radius.sm)
            )
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { isHovered = $0 }
    }
}

struct DSIconButton: View {
    let systemImage: String
    let accessibilityLabel: String
    var style: DSButtonStyle = .secondary
    var accessibilityID: String? = nil
    let action: () -> Void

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
        .accessibilityLabel(accessibilityLabel)
        .accessibilityIdentifier(accessibilityID ?? "")
    }

    private var background: Color {
        style == .ghost ? .clear : DesignTokens.ColorToken.surfaceCard
    }

    private var border: Color {
        style == .ghost ? .clear : DesignTokens.ColorToken.separator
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
