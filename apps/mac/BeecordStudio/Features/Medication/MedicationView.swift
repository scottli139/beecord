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
        VStack(spacing: DesignTokens.Space.s1) {
            pageHeader
            ScrollView {
                VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                    bannersSection
                    if let binding = viewModel.bindingInfoWithSecondHint,
                       viewModel.editor == nil, !viewModel.showsConflictView {
                        Text(binding)
                            .font(DesignTokens.FontToken.caption)
                            .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                            .padding(.top, DesignTokens.Space.s3)
                            .accessibilityIdentifier("medication.binding.info")
                    }
                    content
                    footer
                }
                .padding(.horizontal, DesignTokens.Space.s5)
                .padding(.vertical, DesignTokens.Space.s4)
                .frame(maxWidth: .infinity, alignment: .topLeading)
                .accessibilityElement(children: .contain)
                .accessibilityIdentifier("medication.page")
            }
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

    // MARK: - 页头（h52 标题栏 + 52pt 贯通横线下方的副标题块；固定在滚动区之外）

    private var pageHeader: some View {
        VStack(spacing: DesignTokens.Space.s1) {
            HStack(spacing: DesignTokens.Space.s3) {
                Text("用药提醒")
                    .font(DesignTokens.FontToken.detailTitle)
                    .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                    .accessibilityIdentifier("medication.pageTitle")
                Spacer()
                HStack(spacing: DesignTokens.Space.s2) {
                    Circle()
                        .fill(connectionDotColor)
                        .frame(width: DesignTokens.Metrics.statusDotSize, height: DesignTokens.Metrics.statusDotSize)
                    Text(viewModel.deviceStatusText)
                        .font(DesignTokens.FontToken.caption)
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                        .lineLimit(1)
                        .accessibilityIdentifier("medication.connectionStatus")
                }
            }
            .padding(.horizontal, DesignTokens.Space.s5)
            .frame(height: DesignTokens.Layout.libraryTitleBarHeight)
            Text(viewModel.pageSubtitle)
                .font(DesignTokens.FontToken.control)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .frame(maxWidth: .infinity, alignment: .leading)
                .padding(.horizontal, DesignTokens.Space.s5)
                .padding(.vertical, DesignTokens.Space.s3)
                .accessibilityIdentifier("medication.pageSubtitle")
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
            VStack(alignment: .leading, spacing: DesignTokens.Space.s2) {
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
            .padding(.top, DesignTokens.Space.s4)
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
        return DSPanel {
            VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                HStack(alignment: .top, spacing: DesignTokens.Space.s4) {
                    VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                        HStack(spacing: DesignTokens.Space.s2) {
                            Text("用药计划")
                                .font(DesignTokens.FontToken.sectionTitle)
                                .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                            DSBadge(
                                text: status.badgeText,
                                kind: DSBadgeKind(status.badgeKind),
                                accessibilityID: "medication.plan.versionBadge"
                            )
                            .fixedSize()
                        }
                        Text(status.subtitle)
                            .font(DesignTokens.FontToken.caption)
                            .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                            .accessibilityIdentifier("medication.plan.subtitle")
                    }
                    Spacer(minLength: DesignTokens.Space.s2)
                    DSButton(
                        title: "＋ 新增时段",
                        style: .secondary,
                        size: .small,
                        isEnabled: !viewModel.editorSlotLimitReached,
                        accessibilityID: "medication.plan.addSlot",
                        help: viewModel.editorSlotLimitReached ? "最多 6 个时段" : "新增一个提醒时段"
                    ) {
                        viewModel.startAddingSlot()
                    }
                    .fixedSize()
                }
                if slots.isEmpty {
                    emptyPlanView
                } else {
                    VStack(spacing: DesignTokens.Space.s1) {
                        ForEach(Array(slots.enumerated()), id: \.element.slotId) { index, slot in
                            slotRow(index: index, slot: slot, isLast: index == slots.count - 1)
                        }
                    }
                    .padding(.top, DesignTokens.Space.s1)
                }
            }
        }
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
        return HStack(alignment: .center, spacing: DesignTokens.Space.s4) {
            Text(slot.localTime)
                .font(DesignTokens.FontToken.groupTitle)
                .monospacedDigit()
                .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                .frame(width: DesignTokens.Layout.transcriptTimeWidth, alignment: .leading)
            VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                Text(slot.label)
                    .font(DesignTokens.FontToken.body)
                    .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                Text(metaParts.joined(separator: " · "))
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .lineLimit(1)
            }
            Spacer(minLength: DesignTokens.Space.s2)
            DSBadge(
                text: slot.enabled ? "已启用" : "已停用",
                kind: DSBadgeKind(slot.enabled ? .success : .neutral)
            )
            .fixedSize()
            DSButton(
                title: "编辑",
                style: .secondary,
                size: .small,
                accessibilityID: "medication.plan.editSlot"
            ) {
                viewModel.startEditingSlot(at: index)
            }
            .fixedSize()
        }
        .padding(.vertical, DesignTokens.Space.s3)
        .overlay(alignment: .bottom) {
            if !isLast {
                Divider()
            }
        }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("medication.plan.slotRow.\(slot.slotId)")
    }

    private var emptyPlanView: some View {
        VStack(spacing: DesignTokens.Space.s3) {
            EmptyStateView(
                systemImage: "pills",
                title: "还没有用药计划",
                message: "创建时段与药品清单后，2.16 会按时亮屏提醒。最多 6 个时段，每个时段最多 4 种药。",
                accessibilityID: "medication.plan.emptyState",
                contentPadding: 0
            )
            DSButton(
                title: "新建用药计划",
                style: .primary,
                size: .regular,
                accessibilityID: "medication.plan.newPlan"
            ) {
                viewModel.startAddingSlot()
            }
            .fixedSize()
        }
        .frame(maxWidth: .infinity, minHeight: DesignTokens.Layout.emptyCardMinHeight)
    }

    // MARK: - 底部：清除入口 + 隐私与医疗声明

    private var footer: some View {
        VStack(alignment: .leading, spacing: DesignTokens.Space.s3) {
            Divider()
                .padding(.top, DesignTokens.Space.s4)
            DSButton(
                title: "清除本机用药数据…",
                style: .dangerSecondary,
                size: .small,
                isEnabled: viewModel.hasAnyDeviceData || viewModel.currentPlan != nil,
                accessibilityID: "medication.clear.open"
            ) {
                viewModel.openClearDialog()
            }
            .fixedSize()
            Text("仅用于记录与提醒，不替代医嘱或专业医疗判断 · 计划与打卡记录仅保存在本机和设备，不进入云端转写或 AI 纪要。")
                .font(DesignTokens.FontToken.caption)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .lineSpacing(DesignTokens.Space.s1)
                .fixedSize(horizontal: false, vertical: true)
                .accessibilityIdentifier("medication.footer.medical")
            Text("不调用任何网络服务传输用药数据；开发者模式协议控制台中的用药帧默认脱敏，导出时自动排除。")
                .font(DesignTokens.FontToken.caption)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .lineSpacing(DesignTokens.Space.s1)
                .fixedSize(horizontal: false, vertical: true)
                .accessibilityIdentifier("medication.footer.privacy")
        }
        .padding(.top, DesignTokens.Space.s4)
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
