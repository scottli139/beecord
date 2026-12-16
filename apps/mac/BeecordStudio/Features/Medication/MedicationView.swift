import BuzzLink
import BuzzLinkCore
import SwiftUI

/// Studio 用药提醒页（W1 T4.3；原型 `docs/prototype/medication.html`）：
/// 页头与连接/同步状态 → 状态横幅 → 计划管理卡（或编辑卡 / 版本对账卡）→ 记录与历史 → 隐私与医疗声明。
/// 所有状态共用同一布局；AX 标识使用 `medication.*`。
struct MedicationView: View {
    @Bindable var viewModel: MedicationViewModel
    let appModel: AppModel

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 0) {
                pageHeader
                bannersSection
                if let binding = viewModel.bindingInfoWithSecondHint,
                   viewModel.editor == nil, !viewModel.showsConflictView {
                    Text(binding)
                        .font(.system(size: 11))
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                        .padding(.top, 10)
                        .accessibilityIdentifier("medication.binding.info")
                }
                content
                footer
            }
            .padding(.horizontal, DesignTokens.Layout.mainPaddingHorizontal)
            .padding(.vertical, DesignTokens.Layout.mainPaddingVertical)
            .frame(maxWidth: .infinity, alignment: .topLeading)
            .accessibilityElement(children: .contain)
            .accessibilityIdentifier("medication.page")
        }
        .background(DesignTokens.ColorToken.surfaceWindow)
        .overlay {
            dialogs
        }
        .onAppear {
            viewModel.onAppear()
        }
        .onChange(of: viewModel.deviceViewModel.snapshot) { _, _ in
            viewModel.deviceSnapshotDidChange()
        }
    }

    // MARK: - 页头

    private var pageHeader: some View {
        HStack(alignment: .top, spacing: 16) {
            VStack(alignment: .leading, spacing: 4) {
                Text("用药提醒")
                    .font(.system(size: 22, weight: .bold))
                    .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                    .accessibilityIdentifier("medication.pageTitle")
                Text(viewModel.pageSubtitle)
                    .font(.system(size: 13))
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .accessibilityIdentifier("medication.pageSubtitle")
            }
            Spacer(minLength: 8)
            HStack(spacing: 7) {
                Circle()
                    .fill(connectionDotColor)
                    .frame(width: 8, height: 8)
                Text(viewModel.deviceStatusText)
                    .font(.system(size: 11))
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .lineLimit(1)
                    .accessibilityIdentifier("medication.connectionStatus")
            }
            .padding(.top, 4)
        }
    }

    private var connectionDotColor: Color {
        switch viewModel.deviceStatusKind {
        case .success: DesignTokens.ColorToken.stateSuccess
        case .warning: DesignTokens.ColorToken.stateWarning
        case .danger: DesignTokens.ColorToken.stateDanger
        case .accent: DesignTokens.ColorToken.stateSync
        case .neutral: DesignTokens.ColorToken.textSecondary
        }
    }

    // MARK: - 横幅

    @ViewBuilder
    private var bannersSection: some View {
        let banners = viewModel.banners
        if !banners.isEmpty || viewModel.editorValidationBanner != nil {
            VStack(alignment: .leading, spacing: 8) {
                ForEach(banners) { banner in
                    MedicationBannerView(banner: banner) { action in
                        handleBannerAction(action)
                    }
                }
                if let validation = viewModel.editorValidationBanner {
                    MedicationBannerView(banner: MedicationBanner(
                        id: "validation", kind: .danger, text: validation
                    ))
                }
            }
            .padding(.top, 14)
        }
    }

    private func handleBannerAction(_ action: MedicationBanner.Action) {
        switch action {
        case .syncNow:
            viewModel.syncNow()
        case .reopenConflict:
            viewModel.reopenConflict()
        }
    }

    // MARK: - 主体

    @ViewBuilder
    private var content: some View {
        if viewModel.showsConflictView {
            MedicationSectionLabel(text: "版本对账")
            MedicationConflictCard(viewModel: viewModel)
        } else if viewModel.editor != nil {
            MedicationSectionLabel(text: "计划 / 编辑时段")
            MedicationEditorView(viewModel: viewModel)
        } else {
            MedicationSectionLabel(text: "用药计划")
            planCard
            if viewModel.historyCardVisible {
                MedicationSectionLabel(text: "记录")
                MedicationHistoryView(viewModel: viewModel)
            }
        }
    }

    private var planCard: some View {
        let status = viewModel.planStatusDisplay
        let slots = viewModel.currentPlan?.slots ?? []
        return VStack(alignment: .leading, spacing: 0) {
            HStack(alignment: .top, spacing: 14) {
                VStack(alignment: .leading, spacing: 4) {
                    HStack(spacing: 6) {
                        Text("用药计划")
                            .font(.system(size: 13, weight: .semibold))
                            .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                        MedicationBadge(
                            text: status.badgeText,
                            kind: status.badgeKind,
                            accessibilityID: "medication.plan.versionBadge"
                        )
                    }
                    Text(status.subtitle)
                        .font(.system(size: 11))
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                        .accessibilityIdentifier("medication.plan.subtitle")
                }
                Spacer(minLength: 8)
                MedicationButton(
                    title: "＋ 新增时段",
                    kind: .secondary,
                    size: .small,
                    isEnabled: !viewModel.editorSlotLimitReached,
                    accessibilityID: "medication.plan.addSlot",
                    help: viewModel.editorSlotLimitReached ? "最多 6 个时段" : "新增一个提醒时段"
                ) {
                    viewModel.startAddingSlot()
                }
            }
            if slots.isEmpty {
                emptyPlanView
            } else {
                VStack(spacing: 0) {
                    ForEach(Array(slots.enumerated()), id: \.element.slotId) { index, slot in
                        slotRow(index: index, slot: slot, isLast: index == slots.count - 1)
                    }
                }
                .padding(.top, 4)
            }
        }
        .cardStyle()
        .frame(maxWidth: .infinity, alignment: .topLeading)
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("medication.plan.card")
    }

    private func slotRow(index: Int, slot: BuzzLinkMedicationSlot, isLast: Bool) -> some View {
        let metaParts: [String] = {
            var parts = [MedicationDateMath.daysText(slot.daysMask)]
            let names = slot.items.map(\.name).joined(separator: "、")
            if !names.isEmpty { parts.append(names) }
            if !slot.enabled { parts.append("已停用") }
            return parts
        }()
        return HStack(alignment: .center, spacing: 14) {
            Text(slot.localTime)
                .font(.system(size: 13, weight: .semibold))
                .monospacedDigit()
                .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                .frame(width: 48, alignment: .leading)
            VStack(alignment: .leading, spacing: 3) {
                Text(slot.label)
                    .font(.system(size: 13, weight: .medium))
                    .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                Text(metaParts.joined(separator: " · "))
                    .font(.system(size: 11))
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .lineLimit(1)
            }
            Spacer(minLength: 8)
            MedicationBadge(
                text: slot.enabled ? "已启用" : "已停用",
                kind: slot.enabled ? .success : .neutral
            )
            MedicationButton(
                title: "编辑",
                kind: .secondary,
                size: .small,
                accessibilityID: "medication.plan.editSlot"
            ) {
                viewModel.startEditingSlot(at: index)
            }
        }
        .padding(.vertical, 11)
        .overlay(alignment: .bottom) {
            if !isLast {
                Divider()
            }
        }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("medication.plan.slotRow.\(slot.slotId)")
    }

    private var emptyPlanView: some View {
        VStack(spacing: 0) {
            ZStack {
                RoundedRectangle(cornerRadius: 12)
                    .strokeBorder(DesignTokens.ColorToken.controlBorder, lineWidth: 1)
                    .frame(width: 40, height: 40)
                Text("＋")
                    .font(.system(size: 19))
                    .foregroundStyle(DesignTokens.ColorToken.stateWarning)
            }
            .padding(.bottom, 12)
            Text("还没有用药计划")
                .font(DesignTokens.FontToken.emptyStateTitle)
                .foregroundStyle(DesignTokens.ColorToken.textPrimary)
            Text("创建时段与药品清单后，2.16 会按时亮屏提醒。最多 6 个时段，每个时段最多 4 种药。")
                .font(.system(size: 13))
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .multilineTextAlignment(.center)
                .lineSpacing(3)
                .frame(maxWidth: 380)
                .padding(.top, 8)
            MedicationButton(
                title: "新建用药计划",
                kind: .primary,
                size: .regular,
                accessibilityID: "medication.plan.newPlan"
            ) {
                viewModel.startAddingSlot()
            }
            .padding(.top, 14)
        }
        .frame(maxWidth: .infinity, minHeight: 240)
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("medication.plan.emptyState")
    }

    // MARK: - 底部：清除入口 + 隐私与医疗声明

    private var footer: some View {
        VStack(alignment: .leading, spacing: 10) {
            Divider()
                .padding(.top, 16)
            MedicationButton(
                title: "清除本机用药数据…",
                kind: .dangerText,
                size: .small,
                isEnabled: viewModel.hasAnyDeviceData || viewModel.currentPlan != nil,
                accessibilityID: "medication.clear.open"
            ) {
                viewModel.openClearDialog()
            }
            Text("仅用于记录与提醒，不替代医嘱或专业医疗判断 · 计划与打卡记录仅保存在本机和设备，不进入云端转写或 AI 纪要。")
                .font(.system(size: 11))
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .lineSpacing(3)
                .fixedSize(horizontal: false, vertical: true)
                .accessibilityIdentifier("medication.footer.medical")
            Text("不调用任何网络服务传输用药数据；开发者模式协议控制台中的用药帧默认脱敏，导出时自动排除。")
                .font(.system(size: 11))
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .lineSpacing(3)
                .fixedSize(horizontal: false, vertical: true)
                .accessibilityIdentifier("medication.footer.privacy")
        }
        .padding(.top, 14)
        .frame(maxWidth: .infinity, alignment: .leading)
    }

    // MARK: - 弹窗

    @ViewBuilder
    private var dialogs: some View {
        if let action = viewModel.pendingAction {
            MedicationActionDialog(viewModel: viewModel, action: action)
        }
        if let prompt = viewModel.conflictPrompt {
            MedicationConflictDialog(viewModel: viewModel, action: prompt)
        }
        if viewModel.clearDialogVisible {
            MedicationClearDialog(viewModel: viewModel)
        }
    }
}

#Preview("用药提醒") {
    MedicationView(
        viewModel: MedicationViewModel(appModel: AppModel(), deviceViewModel: DeviceViewModel(appModel: AppModel(), settings: SettingsModel())),
        appModel: AppModel()
    )
    .frame(width: 900, height: 720)
}
