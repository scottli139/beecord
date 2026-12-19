import BuzzLinkCore
import SwiftUI

/// 记录与历史卡（§5.4）：三层结构 日期 → 时段组（聚合徽标）→ 药品行；
/// 视图分段（单日/近 7 天/近 30 天 h32 原生分段）+ 日期导航（前一天/日期选择/后一天/今天，h32）。
struct MedicationHistoryView: View {
    @Bindable var viewModel: MedicationViewModel

    var body: some View {
        DSPanel {
            VStack(alignment: .leading, spacing: DesignTokens.Space.s3) {
                header
                toolbar
                VStack(alignment: .leading, spacing: DesignTokens.Space.s4) {
                    ForEach(viewModel.historyDays()) { day in
                        MedicationHistoryDayView(viewModel: viewModel, day: day)
                    }
                }
                if let truncation = viewModel.historyTruncationNote {
                    Text(truncation)
                        .font(DesignTokens.FontToken.caption)
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                        .accessibilityIdentifier("medication.history.truncationNote")
                }
                Text(viewModel.historyFooterNote)
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .fixedSize(horizontal: false, vertical: true)
                    .accessibilityIdentifier("medication.history.note")
            }
        }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("medication.history.card")
    }

    private var header: some View {
        HStack(alignment: .top, spacing: DesignTokens.Space.s4) {
            VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                Text("记录与历史")
                    .font(DesignTokens.FontToken.groupTitle)
                    .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                Text("按天查看每种药的记录；可补登或修改过去的记录")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
            }
            Spacer(minLength: DesignTokens.Space.s2)
            DSBadge(
                text: viewModel.historyBadgeText,
                kind: DSBadgeKind(.neutral),
                accessibilityID: "medication.history.badge"
            )
            .fixedSize()
        }
    }

    private var toolbar: some View {
        let isRange = viewModel.historyMode != .day
        return HStack(spacing: DesignTokens.Space.s3) {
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
            Spacer(minLength: DesignTokens.Space.s2)
            HStack(spacing: DesignTokens.Space.s2) {
                DSButton(
                    title: "‹ 前一天",
                    style: .secondary,
                    size: .form,
                    isEnabled: viewModel.canGoPrevDay,
                    accessibilityID: "medication.history.prev"
                ) {
                    viewModel.goPrevDay()
                }
                .fixedSize()
                DSDateField(
                    date: dateBinding,
                    components: .date,
                    maxDate: maxDateValue,
                    accessibilityLabel: "选择日期",
                    accessibilityID: "medication.history.datePicker"
                )
                .frame(width: DesignTokens.Layout.medicationHistoryDateWidth)
                .disabled(isRange)
                DSButton(
                    title: "后一天 ›",
                    style: .secondary,
                    size: .form,
                    isEnabled: viewModel.canGoNextDay,
                    accessibilityID: "medication.history.next"
                ) {
                    viewModel.goNextDay()
                }
                .fixedSize()
                DSButton(
                    title: "今天",
                    style: .secondary,
                    size: .form,
                    isEnabled: viewModel.canTapToday,
                    accessibilityID: "medication.history.today"
                ) {
                    viewModel.goToday()
                }
                .fixedSize()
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
        VStack(alignment: .leading, spacing: DesignTokens.Space.s3) {
            dayHeader
            if let planNote = day.planNote {
                Text(planNote)
                    .font(DesignTokens.FontToken.caption)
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
        HStack(spacing: DesignTokens.Space.s2) {
            Text(day.title)
                .font(DesignTokens.FontToken.control.weight(.semibold))
                .foregroundStyle(DesignTokens.ColorToken.textPrimary)
            Spacer(minLength: DesignTokens.Space.s2)
            Text(day.summaryText)
                .font(DesignTokens.FontToken.caption)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
        }
        .padding(.horizontal, DesignTokens.Space.s2)
        .padding(.vertical, DesignTokens.Space.s2)
        .background(DesignTokens.ColorToken.surfaceCard2, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.control))
        .contentShape(Rectangle())
    }

    private var emptyBlock: some View {
        VStack(spacing: DesignTokens.Space.s1) {
            Text(day.emptyTitle)
                .font(DesignTokens.FontToken.emptyStateTitle)
                .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                .accessibilityIdentifier("medication.history.emptyTitle")
            Text(day.emptyMessage)
                .font(DesignTokens.FontToken.body)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .multilineTextAlignment(.center)
                .lineSpacing(DesignTokens.Space.s1)
                .fixedSize(horizontal: false, vertical: true)
        }
        .frame(maxWidth: .infinity, minHeight: DesignTokens.Layout.medicationHistoryEmptyMinHeight)
        .padding(.horizontal, DesignTokens.Space.s3)
        .accessibilityElement(children: .contain)
    }

    private func slotGroup(_ group: HistorySlotGroup) -> some View {
        VStack(spacing: DesignTokens.Space.s1) {
            HStack(spacing: DesignTokens.Space.s3) {
                Text(group.time)
                    .font(DesignTokens.FontToken.control.weight(.semibold))
                    .monospacedDigit()
                    .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                Text(group.label)
                    .font(DesignTokens.FontToken.control)
                    .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                    .lineLimit(1)
                if let note = group.note {
                    Text(note)
                        .font(DesignTokens.FontToken.caption)
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                        .lineLimit(1)
                }
                Spacer(minLength: DesignTokens.Space.s2)
                Text("\(group.items.count) 项")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                DSBadge(
                    text: group.aggregateText,
                    kind: DSBadgeKind(group.aggregateKind),
                    accessibilityID: "medication.history.aggregate.\(group.slotId)"
                )
                .fixedSize()
            }
            .padding(.horizontal, DesignTokens.Space.s3)
            .padding(.vertical, DesignTokens.Space.s2)
            .background(DesignTokens.ColorToken.surfaceCard2)

            ForEach(Array(group.items.enumerated()), id: \.element.id) { index, row in
                itemRow(row, group: group, isFirst: index == 0)
            }
        }
        .background(DesignTokens.ColorToken.surfaceCard)
        .clipShape(RoundedRectangle(cornerRadius: DesignTokens.Radius.md))
        .overlay(
            RoundedRectangle(cornerRadius: DesignTokens.Radius.md)
                .strokeBorder(DesignTokens.ColorToken.separator, lineWidth: DesignTokens.Metrics.borderWidth)
        )
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("medication.history.slotGroup.\(day.date).\(group.slotId)")
    }

    private func itemRow(_ row: HistoryItemRow, group: HistorySlotGroup, isFirst: Bool) -> some View {
        HStack(spacing: DesignTokens.Space.s3) {
            VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                Text(row.dose.isEmpty ? row.name : "\(row.name) · \(row.dose)")
                    .font(DesignTokens.FontToken.control.weight(.medium))
                    .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                Text(row.metaText)
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
            Spacer(minLength: DesignTokens.Space.s2)
            DSBadge(
                text: row.statusText,
                kind: DSBadgeKind(row.badgeKind),
                accessibilityID: "medication.history.status.\(row.itemId)"
            )
            .fixedSize()
            if let title = row.actionTitle {
                DSButton(
                    title: title,
                    style: .secondary,
                    size: .small,
                    isEnabled: row.actionEnabled && day.date <= viewModel.maxDate,
                    accessibilityID: "medication.history.itemAction"
                ) {
                    viewModel.openAction(date: day.date, group: group, row: row)
                }
                .fixedSize()
            } else {
                DSButton(
                    title: day.date > viewModel.maxDate ? "不可补登" : "未到时",
                    style: .secondary,
                    size: .small,
                    isEnabled: false,
                    accessibilityID: "medication.history.itemActionDisabled"
                ) {}
                .fixedSize()
            }
        }
        .padding(.horizontal, DesignTokens.Space.s3)
        .padding(.vertical, DesignTokens.Space.s2)
        .overlay(alignment: .top) {
            if !isFirst {
                Divider()
            }
        }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("medication.history.itemRow.\(day.date).\(row.itemId)")
    }
}
