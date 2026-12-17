import SwiftUI

// MARK: - 用药页专用控件（度量与 Common/DSComponents.swift 对齐）

extension DSBadgeKind {
    /// 用药视图模型的徽标语义映射到 DS 徽标。
    init(_ kind: MedicationBadgeKind) {
        switch kind {
        case .neutral: self = .neutral
        case .accent: self = .accent
        case .success: self = .success
        case .warning: self = .warning
        case .danger: self = .danger
        }
    }
}

struct MedicationBannerView: View {
    let banner: MedicationBanner
    var onAction: ((MedicationBanner.Action) -> Void)? = nil

    var body: some View {
        HStack(alignment: .center, spacing: DesignTokens.Space.s3) {
            VStack(alignment: .leading, spacing: DesignTokens.Space.s2) {
                Text(banner.text)
                    .font(DesignTokens.FontToken.control)
                    .foregroundStyle(foreground)
                    .lineSpacing(DesignTokens.Space.s1)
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
                Spacer(minLength: DesignTokens.Space.s2)
                DSButton(
                    title: action == .syncNow ? "立即同步" : "处理冲突",
                    style: .secondary,
                    size: .small,
                    accessibilityID: action == .syncNow ? "medication.syncNow" : "medication.conflict.reopen"
                ) {
                    onAction(action)
                }
                .fixedSize()
            }
        }
        .padding(.horizontal, DesignTokens.Space.s3)
        .padding(.vertical, DesignTokens.Space.s2)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(background, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.md))
        .overlay(
            RoundedRectangle(cornerRadius: DesignTokens.Radius.md)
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
        foreground.opacity(DesignTokens.Opacity.borderMuted)
    }
}

struct MedicationSectionLabel: View {
    let text: String

    var body: some View {
        Text(text)
            .font(DesignTokens.FontToken.sectionTitle)
            .foregroundStyle(DesignTokens.ColorToken.textPrimary)
            .padding(.top, DesignTokens.Space.s4)
            .padding(.bottom, DesignTokens.Space.s2)
            .frame(maxWidth: .infinity, alignment: .leading)
    }
}

/// 确认弹窗容器：令牌遮罩 + 420 宽 DSPanel（与设备页弹窗一致，不叠加阴影）。
struct MedicationModalScrim<Content: View>: View {
    @ViewBuilder let content: Content

    var body: some View {
        ZStack {
            DesignTokens.ColorToken.scrim
                .ignoresSafeArea()
            DSPanel(padding: DesignTokens.Space.s5) {
                content
            }
            .frame(width: 420)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .accessibilityElement(children: .contain)
    }
}
