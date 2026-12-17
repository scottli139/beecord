import BuzzLinkCore
import SwiftUI

// MARK: - 版本对账卡（计划冲突）

/// 计划版本冲突（原型 `conflict` 场景）：展示本机与设备计划摘要，两个显式动作
/// 「采用设备计划」/「以本机计划覆盖设备」，均先经确认弹窗，不自动覆盖。
struct MedicationConflictCard: View {
    @Bindable var viewModel: MedicationViewModel

    var body: some View {
        let conflict = viewModel.activeConflict
        let localPlan = conflict?.localPlan
        let deviceSlots = conflict?.devicePlan?.slots ?? []
        let localVersion = localPlan?.planVersion ?? 0
        let deviceVersion = conflict?.deviceVersion ?? 0
        let overwriteVersion = max(localVersion, deviceVersion) + 1
        let localDigest: String = {
            if let localPlan, let digest = MedicationPlanDigest.planDigestHex(of: localPlan) { return digest }
            return viewModel.targetDeviceState?.planDigest ?? "—"
        }()
        let lastEdited: String = {
            guard let entry = viewModel.targetDeviceState?.planHistory.last else { return "未记录" }
            return MedicationDateMath.monthDayTime(epochMs: entry.savedAtEpochMs, offsetMin: entry.savedUtcOffsetMin)
        }()
        let localBullets = [
            "\(localPlan?.slots.count ?? 0) 个时段",
            "最后编辑 \(lastEdited)",
            "摘要 \(localDigest)"
        ]
        let deviceBullets: [String] = {
            var bullets: [String] = []
            if deviceSlots.isEmpty {
                bullets.append("设备当前没有计划")
            } else {
                let list = deviceSlots.map { "\($0.localTime) \($0.label)" }.joined(separator: " / ")
                bullets.append("\(deviceSlots.count) 个时段：\(list)")
            }
            bullets.append("可能由另一台 Studio 或恢复快照写入")
            bullets.append("摘要 \(conflict?.deviceDigest ?? "—")")
            return bullets
        }()

        DSPanel {
            return VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                    Text("选择处理方式")
                        .font(DesignTokens.FontToken.groupTitle)
                        .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                    Text("仅在你确认后才会改动计划；不影响已有打卡记录。")
                        .font(DesignTokens.FontToken.caption)
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                }
                HStack(alignment: .top, spacing: DesignTokens.Space.s3) {
                    conflictColumn(
                        title: "本机计划",
                        versionText: "v\(localVersion)",
                        bullets: localBullets,
                        accessibilityID: "medication.conflict.localSummary"
                    )
                    conflictColumn(
                        title: "设备计划",
                        versionText: "v\(deviceVersion)",
                        bullets: deviceBullets,
                        accessibilityID: "medication.conflict.deviceSummary"
                    )
                }
                .padding(.top, DesignTokens.Space.s4)
                Divider()
                    .padding(.top, DesignTokens.Space.s4)
                HStack(spacing: DesignTokens.Space.s3) {
                    DSButton(
                        title: "稍后处理",
                        style: .secondary,
                        size: .regular,
                        accessibilityID: "medication.conflict.later"
                    ) {
                        viewModel.dismissConflict()
                    }
                    .fixedSize()
                    Spacer(minLength: 8)
                    DSButton(
                        title: "采用设备计划（v\(deviceVersion)）",
                        style: .secondary,
                        size: .regular,
                        isEnabled: !viewModel.isBusy,
                        accessibilityID: "medication.conflict.adopt"
                    ) {
                        viewModel.requestConflictAction(.adopt)
                    }
                    .fixedSize()
                    DSButton(
                        title: "以本机计划覆盖设备（v\(overwriteVersion)）",
                        style: .dangerSecondary,
                        size: .regular,
                        isEnabled: !viewModel.isBusy,
                        accessibilityID: "medication.conflict.overwrite"
                    ) {
                        viewModel.requestConflictAction(.overwrite)
                    }
                    .fixedSize()
                }
                .padding(.top, DesignTokens.Space.s4)
                Text("采用设备计划：用设备上的计划替换本机计划；以本机覆盖：用本机计划替换设备计划。两者都会先请你确认，且不影响已有打卡记录。")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .fixedSize(horizontal: false, vertical: true)
                    .padding(.top, DesignTokens.Space.s3)
            }
        }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("medication.conflict.card")
    }

    private func conflictColumn(
        title: String,
        versionText: String,
        bullets: [String],
        accessibilityID: String
    ) -> some View {
        VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
            Text(title)
                .font(DesignTokens.FontToken.control)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
            Text(versionText)
                .font(DesignTokens.FontToken.detailTitle)
                .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                .padding(.top, DesignTokens.Space.s1)
                .accessibilityIdentifier("\(accessibilityID).version")
            ForEach(bullets, id: \.self) { bullet in
                Text("• \(bullet)")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .fixedSize(horizontal: false, vertical: true)
                    .padding(.top, DesignTokens.Space.s1)
            }
        }
        .padding(DesignTokens.Space.s3)
        .frame(maxWidth: .infinity, alignment: .topLeading)
        .background(DesignTokens.ColorToken.surfaceCard2, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.md))
        .overlay(
            RoundedRectangle(cornerRadius: DesignTokens.Radius.md)
                .strokeBorder(DesignTokens.ColorToken.separator, lineWidth: 1)
        )
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier(accessibilityID)
    }
}

// MARK: - 补登／回改确认弹窗

struct MedicationActionDialog: View {
    @Bindable var viewModel: MedicationViewModel
    let action: MedicationActionRequest

    private enum FocusTarget: Hashable {
        case cancel
        case confirm
    }

    @FocusState private var focus: FocusTarget?

    var body: some View {
        MedicationModalScrim {
            VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                Text(action.isBackfill ? "补登打卡记录？" : "回改打卡记录？")
                    .font(DesignTokens.FontToken.sectionTitle)
                    .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                    .accessibilityIdentifier("medication.confirm.title")
                Text(subtitle)
                    .font(DesignTokens.FontToken.control)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .fixedSize(horizontal: false, vertical: true)
                    .padding(.top, DesignTokens.Space.s3)
                    .accessibilityIdentifier("medication.confirm.subtitle")
                diffBox
                    .padding(.top, DesignTokens.Space.s3)
                HStack(spacing: DesignTokens.Space.s2) {
                    targetButton(.taken, title: "已服用", accessibilityID: "medication.confirm.target.taken")
                    targetButton(.skipped, title: "已跳过", accessibilityID: "medication.confirm.target.skipped")
                }
                .padding(.top, DesignTokens.Space.s3)
                Text(bodyCopy)
                    .font(DesignTokens.FontToken.control)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .lineSpacing(DesignTokens.Space.s1)
                    .fixedSize(horizontal: false, vertical: true)
                    .padding(.top, DesignTokens.Space.s3)
                    .accessibilityIdentifier("medication.confirm.copy")
                HStack(spacing: DesignTokens.Space.s3) {
                    Spacer()
                    DSButton(
                        title: "取消",
                        style: .secondary,
                        size: .regular,
                        accessibilityID: "medication.confirm.cancel",
                        showsFocusRing: focus == .cancel
                    ) {
                        viewModel.cancelAction()
                    }
                    .fixedSize()
                    .focused($focus, equals: .cancel)
                    DSButton(
                        title: action.isBackfill ? "确认补登" : "确认修改",
                        style: action.isBackfill ? .amber : .primary,
                        size: .regular,
                        isEnabled: !viewModel.isBusy,
                        accessibilityID: "medication.confirm.confirm"
                    ) {
                        Task { await viewModel.confirmAction() }
                    }
                    .fixedSize()
                    .focused($focus, equals: .confirm)
                }
                .padding(.top, DesignTokens.Space.s4)
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .onAppear {
                focus = .cancel
            }
            .accessibilityElement(children: .contain)
            .accessibilityIdentifier("medication.confirm.dialog")
        }
    }

    private var subtitle: String {
        let shortDate = String(action.date.dropFirst(5))
        var parts = ["\(shortDate) \(action.slotTime) \(action.slotLabel)".trimmingCharacters(in: .whitespaces), action.itemName]
        if !action.itemDose.isEmpty { parts.append(action.itemDose) }
        return parts.joined(separator: " · ")
    }

    private var diffBox: some View {
        HStack(spacing: DesignTokens.Space.s3) {
            DSBadge(
                text: action.originalText,
                kind: DSBadgeKind(originalKind),
                accessibilityID: "medication.confirm.original"
            )
            .fixedSize()
            Text("→")
                .font(DesignTokens.FontToken.control)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
            DSBadge(
                text: viewModel.actionTarget == .taken ? "已服用" : "已跳过",
                kind: DSBadgeKind(viewModel.actionTarget == .taken ? .success : .neutral),
                accessibilityID: "medication.confirm.targetDisplay"
            )
            .fixedSize()
        }
        .padding(.horizontal, DesignTokens.Space.s3)
        .padding(.vertical, DesignTokens.Space.s3)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(DesignTokens.ColorToken.surfaceCard2, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.md))
        .overlay(
            RoundedRectangle(cornerRadius: DesignTokens.Radius.md)
                .strokeBorder(DesignTokens.ColorToken.separator, lineWidth: 1)
        )
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("medication.confirm.diff")
    }

    private var originalKind: MedicationBadgeKind {
        switch action.originalStatus {
        case .taken: return .success
        case .missed: return .danger
        default: return .neutral
        }
    }

    private var bodyCopy: String {
        let base = action.isBackfill
            ? "补登会把该次用药记录为所选状态，并保留本次修改时间。只影响这一项，不覆盖同组其他项。"
            : "修改会覆盖原状态，并保留本次修改时间。只影响这一项，不覆盖同组其他项。"
        let isPast = action.date < viewModel.maxDate
        let tail = isPast
            ? "仅更新本机历史，不下发设备。"
            : "将覆盖设备与 Studio 中该条记录；连接设备后会自动同步，未连接时先保存在本机。"
        return base + tail
    }

    private func targetButton(_ status: BuzzLinkMedStatus, title: String, accessibilityID: String) -> some View {
        let active = viewModel.actionTarget == status
        return Button {
            viewModel.setActionTarget(status)
        } label: {
            Text(title)
                .font(DesignTokens.FontToken.control.weight(active ? .semibold : .medium))
                .foregroundStyle(active ? DesignTokens.ColorToken.accentText : DesignTokens.ColorToken.textPrimary)
                .padding(.horizontal, DesignTokens.Space.s3)
                .frame(height: DesignTokens.Metrics.buttonHeight)
                .background(
                    active ? DesignTokens.ColorToken.accentSoft : DesignTokens.ColorToken.controlBackground,
                    in: RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
                )
                .overlay(
                    RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
                        .strokeBorder(
                            active ? DesignTokens.ColorToken.accent : DesignTokens.ColorToken.controlBorder,
                            lineWidth: 1
                        )
                )
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier(accessibilityID)
        .accessibilityAddTraits(active ? [.isSelected] : [])
    }
}

// MARK: - 冲突动作确认弹窗

struct MedicationConflictDialog: View {
    @Bindable var viewModel: MedicationViewModel
    let action: MedicationConflictAction

    private enum FocusTarget: Hashable {
        case cancel
        case confirm
    }

    @FocusState private var focus: FocusTarget?

    var body: some View {
        let conflict = viewModel.activeConflict
        let adopt = action == .adopt
        let deviceVersion = conflict?.deviceVersion ?? 0
        let localVersion = conflict?.localPlan?.planVersion ?? 0
        let overwriteVersion = max(localVersion, deviceVersion) + 1
        let deviceSlots = conflict?.devicePlan?.slots ?? []
        let title = adopt ? "采用设备计划 v\(deviceVersion)？" : "以本机计划覆盖设备？"
        let bodyText: String = {
            if adopt {
                return "将把设备上的 v\(deviceVersion) 计划写入本机并替换本机 v\(localVersion)；本机原计划会记入计划版本历史，历史日期的解释不变。"
            }
            let slotDesc: String
            if deviceSlots.isEmpty {
                slotDesc = "设备上的 v\(deviceVersion) 计划"
            } else {
                let list = deviceSlots.map { "\($0.localTime) \($0.label)" }.joined(separator: "、")
                slotDesc = "设备上的 v\(deviceVersion) 计划（含 \(list)）"
            }
            return "将以 v\(overwriteVersion) 重新下发本机计划，\(slotDesc)将被丢弃，且无法再从设备恢复。"
        }()

        return MedicationModalScrim {
            VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                Text(title)
                    .font(DesignTokens.FontToken.sectionTitle)
                    .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                    .accessibilityIdentifier("medication.conflict.dialogTitle")
                Text(bodyText)
                    .font(DesignTokens.FontToken.control)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .lineSpacing(DesignTokens.Space.s1)
                    .fixedSize(horizontal: false, vertical: true)
                    .padding(.top, DesignTokens.Space.s3)
                    .accessibilityIdentifier("medication.conflict.dialogCopy")
                VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                    Text("• 两种动作都不影响已有打卡历史")
                    Text("• 未确认前不会发送任何计划写命令")
                }
                .font(DesignTokens.FontToken.caption)
                .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                .padding(DesignTokens.Space.s3)
                .frame(maxWidth: .infinity, alignment: .leading)
                .background(DesignTokens.ColorToken.surfaceCard2, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.md))
                .padding(.top, DesignTokens.Space.s3)
                HStack(spacing: DesignTokens.Space.s3) {
                    Spacer()
                    DSButton(
                        title: "取消",
                        style: .secondary,
                        size: .regular,
                        accessibilityID: "medication.conflict.cancel",
                        showsFocusRing: focus == .cancel
                    ) {
                        viewModel.cancelConflictAction()
                    }
                    .fixedSize()
                    .focused($focus, equals: .cancel)
                    DSButton(
                        title: adopt ? "确认采用" : "确认覆盖",
                        style: adopt ? .primary : .dangerFill,
                        size: .regular,
                        isEnabled: !viewModel.isBusy,
                        accessibilityID: "medication.conflict.confirm"
                    ) {
                        Task { await viewModel.confirmConflictAction() }
                    }
                    .fixedSize()
                    .focused($focus, equals: .confirm)
                }
                .padding(.top, DesignTokens.Space.s4)
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .onAppear {
                focus = .cancel
            }
            .accessibilityElement(children: .contain)
            .accessibilityIdentifier("medication.conflict.dialog")
        }
    }
}

// MARK: - 清除本机用药数据确认弹窗

struct MedicationClearDialog: View {
    @Bindable var viewModel: MedicationViewModel

    private enum FocusTarget: Hashable {
        case cancel
        case clearAll
        case clearOne
    }

    @FocusState private var focus: FocusTarget?

    var body: some View {
        let model = viewModel.clearDialogModel
        MedicationModalScrim {
            VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                Text(model.title)
                    .font(DesignTokens.FontToken.sectionTitle)
                    .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                    .accessibilityIdentifier("medication.clear.dialogTitle")
                Text(model.message)
                    .font(DesignTokens.FontToken.control)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .lineSpacing(DesignTokens.Space.s1)
                    .fixedSize(horizontal: false, vertical: true)
                    .padding(.top, DesignTokens.Space.s3)
                VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                    ForEach(model.bullets, id: \.self) { bullet in
                        Text("• \(bullet)")
                            .font(DesignTokens.FontToken.caption)
                            .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                            .fixedSize(horizontal: false, vertical: true)
                    }
                }
                .padding(DesignTokens.Space.s3)
                .frame(maxWidth: .infinity, alignment: .leading)
                .background(DesignTokens.ColorToken.surfaceCard2, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.md))
                .padding(.top, DesignTokens.Space.s3)
                HStack(spacing: DesignTokens.Space.s3) {
                    Spacer()
                    DSButton(
                        title: "取消",
                        style: .secondary,
                        size: .regular,
                        accessibilityID: "medication.clear.cancel",
                        showsFocusRing: focus == .cancel
                    ) {
                        viewModel.cancelClearDialog()
                    }
                    .fixedSize()
                    .focused($focus, equals: .cancel)
                    DSButton(
                        title: "清除全部设备数据",
                        style: .secondary,
                        size: .regular,
                        isEnabled: model.canClearAll && !viewModel.isBusy,
                        accessibilityID: "medication.clear.clearAll"
                    ) {
                        Task { await viewModel.confirmClear(allDevices: true) }
                    }
                    .fixedSize()
                    .focused($focus, equals: .clearAll)
                    DSButton(
                        title: model.clearOneTitle,
                        style: .dangerFill,
                        size: .regular,
                        isEnabled: model.canClearOne && !viewModel.isBusy,
                        accessibilityID: "medication.clear.clearOne"
                    ) {
                        Task { await viewModel.confirmClear(allDevices: false) }
                    }
                    .fixedSize()
                    .focused($focus, equals: .clearOne)
                }
                .padding(.top, DesignTokens.Space.s4)
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .onAppear {
                focus = .cancel
            }
            .accessibilityElement(children: .contain)
            .accessibilityIdentifier("medication.clear.dialog")
        }
    }
}
