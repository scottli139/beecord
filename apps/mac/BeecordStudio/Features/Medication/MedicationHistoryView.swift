import BuzzLinkCore
import SwiftUI

/// 记录与历史卡（§5.4）：三层结构 日期 → 时段组（聚合徽标）→ 药品行；
/// 视图分段（单日/近 7 天/近 30 天 h32 原生分段）+ 日期导航（前一天/日期选择/后一天/今天，h32）。
struct MedicationHistoryView: View {
    @Bindable var viewModel: MedicationViewModel

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            header
            toolbar
            VStack(alignment: .leading, spacing: 14) {
                ForEach(viewModel.historyDays()) { day in
                    MedicationHistoryDayView(viewModel: viewModel, day: day)
                }
            }
            if let truncation = viewModel.historyTruncationNote {
                Text(truncation)
                    .font(.system(size: 11))
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .accessibilityIdentifier("medication.history.truncationNote")
            }
            Text(viewModel.historyFooterNote)
                .font(.system(size: 11))
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .fixedSize(horizontal: false, vertical: true)
                .accessibilityIdentifier("medication.history.note")
        }
        .cardStyle()
        .frame(maxWidth: .infinity, alignment: .topLeading)
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("medication.history.card")
    }

    private var header: some View {
        HStack(alignment: .top, spacing: 14) {
            VStack(alignment: .leading, spacing: 4) {
                Text("记录与历史")
                    .font(.system(size: 13, weight: .semibold))
                    .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                Text("按天查看每种药的记录；可补登或修改过去的记录")
                    .font(.system(size: 11))
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
            }
            Spacer(minLength: 8)
            MedicationBadge(
                text: viewModel.historyBadgeText,
                kind: .neutral,
                accessibilityID: "medication.history.badge"
            )
        }
    }

    private var toolbar: some View {
        let isRange = viewModel.historyMode != .day
        return HStack(spacing: 10) {
            DSTabs(
                items: [
                    DSTabItem(id: MedicationHistoryMode.day.rawValue, title: "单日"),
                    DSTabItem(id: MedicationHistoryMode.range7.rawValue, title: "近 7 天"),
                    DSTabItem(id: MedicationHistoryMode.range30.rawValue, title: "近 30 天"),
                ],
                selection: Binding(
                    get: { viewModel.historyMode.rawValue },
                    set: { raw in
                        if let mode = MedicationHistoryMode(rawValue: raw) {
                            viewModel.setHistoryMode(mode)
                        }
                    }
                ),
                accessibilityPrefix: "medication.history.mode"
            )
            .accessibilityLabel("历史视图")
            Spacer(minLength: 8)
            HStack(spacing: 6) {
                MedicationButton(
                    title: "‹ 前一天",
                    kind: .secondary,
                    size: .tall,
                    isEnabled: viewModel.canGoPrevDay,
                    accessibilityID: "medication.history.prev"
                ) {
                    viewModel.goPrevDay()
                }
                DSDateField(
                    date: dateBinding,
                    components: .date,
                    maxDate: maxDateValue,
                    accessibilityLabel: "选择日期",
                    accessibilityID: "medication.history.datePicker"
                )
                .frame(width: 122)
                .disabled(isRange)
                MedicationButton(
                    title: "后一天 ›",
                    kind: .secondary,
                    size: .tall,
                    isEnabled: viewModel.canGoNextDay,
                    accessibilityID: "medication.history.next"
                ) {
                    viewModel.goNextDay()
                }
                MedicationButton(
                    title: "今天",
                    kind: .secondary,
                    size: .tall,
                    isEnabled: viewModel.canTapToday,
                    accessibilityID: "medication.history.today"
                ) {
                    viewModel.goToday()
                }
            }
        }
    }

    private var dateBinding: Binding<Date> {
        Binding(
            get: { MedicationDateMath.parseDate(viewModel.selectedDate) ?? Date() },
            set: { viewModel.setHistoryDateFromPicker(MedicationDateMath.string(from: $0)) }
        )
    }

    private var maxDateValue: Date {
        MedicationDateMath.parseDate(viewModel.maxDate) ?? Date()
    }
}

/// 单个日期块：日期头 +（可选）计划修改提示 + 时段组 / 空态。
struct MedicationHistoryDayView: View {
    @Bindable var viewModel: MedicationViewModel
    let day: HistoryDayModel

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            dayHeader
            if let planNote = day.planNote {
                Text(planNote)
                    .font(.system(size: 11))
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .fixedSize(horizontal: false, vertical: true)
                    .accessibilityIdentifier("medication.history.planNote")
            }
            if day.isEmpty {
                emptyBlock
            } else {
                ForEach(day.slotGroups) { group in
                    slotGroup(group)
                }
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("medication.history.dayBlock.\(day.date)")
    }

    @ViewBuilder
    private var dayHeader: some View {
        if viewModel.historyMode != .day {
            Button {
                viewModel.selectDayFromHeader(day.date)
            } label: {
                dayHeaderContent
            }
            .buttonStyle(.plain)
            .accessibilityLabel("\(day.title)，\(day.summaryText)")
            .accessibilityIdentifier("medication.history.dayHeader.\(day.date)")
        } else {
            dayHeaderContent
                .accessibilityElement(children: .combine)
                .accessibilityIdentifier("medication.history.dayHeader")
        }
    }

    private var dayHeaderContent: some View {
        HStack(spacing: 8) {
            Text(day.title)
                .font(.system(size: 12, weight: .semibold))
                .foregroundStyle(DesignTokens.ColorToken.textPrimary)
            Spacer(minLength: 8)
            Text(day.summaryText)
                .font(.system(size: 10))
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
        }
        .padding(.horizontal, 8)
        .padding(.vertical, 6)
        .background(DesignTokens.ColorToken.surfaceCard2, in: RoundedRectangle(cornerRadius: 7))
        .contentShape(Rectangle())
    }

    private var emptyBlock: some View {
        VStack(spacing: 4) {
            Text(day.emptyTitle)
                .font(.system(size: 13, weight: .semibold))
                .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                .accessibilityIdentifier("medication.history.emptyTitle")
            Text(day.emptyMessage)
                .font(.system(size: 12))
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .multilineTextAlignment(.center)
                .lineSpacing(3)
                .fixedSize(horizontal: false, vertical: true)
        }
        .frame(maxWidth: .infinity, minHeight: 120)
        .padding(.horizontal, 12)
        .accessibilityElement(children: .contain)
    }

    private func slotGroup(_ group: HistorySlotGroup) -> some View {
        VStack(spacing: 0) {
            HStack(spacing: 10) {
                Text(group.time)
                    .font(.system(size: 12, weight: .semibold))
                    .monospacedDigit()
                    .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                Text(group.label)
                    .font(.system(size: 12))
                    .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                    .lineLimit(1)
                if let note = group.note {
                    Text(note)
                        .font(.system(size: 10))
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                        .lineLimit(1)
                }
                Spacer(minLength: 8)
                Text("\(group.items.count) 项")
                    .font(.system(size: 10))
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                MedicationBadge(
                    text: group.aggregateText,
                    kind: group.aggregateKind,
                    accessibilityID: "medication.history.aggregate.\(group.slotId)"
                )
            }
            .padding(.horizontal, 12)
            .padding(.vertical, 8)
            .background(DesignTokens.ColorToken.surfaceCard2)

            ForEach(Array(group.items.enumerated()), id: \.element.id) { index, row in
                itemRow(row, group: group, isFirst: index == 0)
            }
        }
        .background(DesignTokens.ColorToken.surfaceCard)
        .clipShape(RoundedRectangle(cornerRadius: 9))
        .overlay(
            RoundedRectangle(cornerRadius: 9)
                .strokeBorder(DesignTokens.ColorToken.separator, lineWidth: 1)
        )
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("medication.history.slotGroup.\(day.date).\(group.slotId)")
    }

    private func itemRow(_ row: HistoryItemRow, group: HistorySlotGroup, isFirst: Bool) -> some View {
        HStack(spacing: 12) {
            VStack(alignment: .leading, spacing: 3) {
                Text(row.dose.isEmpty ? row.name : "\(row.name) · \(row.dose)")
                    .font(.system(size: 12, weight: .medium))
                    .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                Text(row.metaText)
                    .font(.system(size: 10))
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
            Spacer(minLength: 8)
            MedicationBadge(
                text: row.statusText,
                kind: row.badgeKind,
                accessibilityID: "medication.history.status.\(row.itemId)"
            )
            if let title = row.actionTitle {
                MedicationButton(
                    title: title,
                    kind: .secondary,
                    size: .small,
                    isEnabled: row.actionEnabled && day.date <= viewModel.maxDate,
                    accessibilityID: "medication.history.itemAction"
                ) {
                    viewModel.openAction(date: day.date, group: group, row: row)
                }
            } else {
                MedicationButton(
                    title: day.date > viewModel.maxDate ? "不可补登" : "未到时",
                    kind: .secondary,
                    size: .small,
                    isEnabled: false,
                    accessibilityID: "medication.history.itemActionDisabled"
                ) {}
            }
        }
        .padding(.horizontal, 12)
        .padding(.vertical, 9)
        .overlay(alignment: .top) {
            if !isFirst {
                Divider()
            }
        }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("medication.history.itemRow.\(day.date).\(row.itemId)")
    }
}
