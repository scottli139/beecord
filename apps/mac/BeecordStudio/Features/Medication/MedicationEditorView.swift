import BuzzLinkCore
import SwiftUI

/// 计划编辑器（原型 `edit` / `validation` 场景）：时段调序、时段名/时间/星期/启停、
/// 药品条目增删改、实时 UTF-8 字节计数与整份计划长度校验（≤ 3600）。
struct MedicationEditorView: View {
    @Bindable var viewModel: MedicationViewModel

    private static let dayLetters = ["一", "二", "三", "四", "五", "六", "日"]

    var body: some View {
        Group {
            if let slot = viewModel.editorSlot, let editor = viewModel.editor {
                editorCard(slot: slot, editor: editor, errors: viewModel.editorErrors)
            }
        }
    }

    // MARK: - 卡片

    private func editorCard(
        slot: EditableMedicationSlot,
        editor: MedicationEditorSession,
        errors: MedicationEditorErrors
    ) -> some View {
        DSPanel {
            VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                header(slot: slot, isNew: editor.isNew)
                slotOrderSection(editor: editor)
                    .padding(.top, DesignTokens.Space.s4)
                formRow(slot: slot, errors: errors)
                    .padding(.top, DesignTokens.Space.s4)
                itemSection(slot: slot, errors: errors)
                    .padding(.top, DesignTokens.Space.s4)
                actionRow()
                    .padding(.top, DesignTokens.Space.s1)
                noteRow(errors: errors)
                    .padding(.top, DesignTokens.Space.s3)
                Divider()
                    .padding(.top, DesignTokens.Space.s4)
                formActions(isNew: editor.isNew)
                    .padding(.top, DesignTokens.Space.s4)
            }
        }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("medication.editor.card")
    }

    private func header(slot: EditableMedicationSlot, isNew: Bool) -> some View {
        let trimmed = slot.label.trimmingCharacters(in: CharacterSet(charactersIn: " \t\r\n"))
        let subtitle = (isNew || trimmed.isEmpty)
            ? "正在编辑新时段。保存后才会同步到设备。"
            : "正在编辑“\(slot.label)”。保存后才会同步到设备。"
        return HStack(alignment: .top, spacing: DesignTokens.Space.s4) {
            VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                Text(isNew ? "新增时段" : "编辑时段")
                    .font(DesignTokens.FontToken.groupTitle)
                    .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                Text(subtitle)
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .accessibilityIdentifier("medication.editor.subtitle")
            }
            Spacer(minLength: DesignTokens.Space.s2)
            DSBadge(
                text: viewModel.editorVersionPreview,
                kind: DSBadgeKind(.neutral),
                accessibilityID: "medication.editor.version"
            )
            .fixedSize()
        }
    }

    // MARK: - 时段顺序

    private func slotOrderSection(editor: MedicationEditorSession) -> some View {
        VStack(alignment: .leading, spacing: DesignTokens.Space.s2) {
            HStack {
                Text("时段顺序（显示顺序 = 提醒顺序）")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                Spacer()
                Text("\(editor.slots.count)/6")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .accessibilityIdentifier("medication.editor.slotCount")
            }
            VStack(spacing: DesignTokens.Space.s2) {
                ForEach(Array(editor.slots.enumerated()), id: \.element.slotId) { index, item in
                    slotOrderRow(index: index, item: item, total: editor.slots.count, isEditing: item.slotId == editor.editingSlotID)
                }
            }
        }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("medication.editor.slotOrder")
    }

    private func slotOrderRow(index: Int, item: EditableMedicationSlot, total: Int, isEditing: Bool) -> some View {
        let displayLabel = item.label.isEmpty ? "新时段" : item.label
        return HStack(spacing: DesignTokens.Space.s3) {
            Text(item.localTime)
                .font(DesignTokens.FontToken.control.weight(.semibold))
                .monospacedDigit()
                .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                .frame(width: DesignTokens.Layout.transcriptTimeWidth, alignment: .leading)
            Text(displayLabel)
                .font(DesignTokens.FontToken.control.weight(isEditing ? .semibold : .medium))
                .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                .lineLimit(1)
            Spacer(minLength: DesignTokens.Space.s2)
            DSButton(
                title: "↑",
                style: .secondary,
                size: .small,
                isEnabled: index > 0,
                accessibilityID: "medication.editor.moveUp.\(item.slotId)",
                help: "上移\(displayLabel)"
            ) {
                viewModel.moveEditorSlot(id: item.slotId, direction: -1)
            }
            .fixedSize()
            DSButton(
                title: "↓",
                style: .secondary,
                size: .small,
                isEnabled: index < total - 1,
                accessibilityID: "medication.editor.moveDown.\(item.slotId)",
                help: "下移\(displayLabel)"
            ) {
                viewModel.moveEditorSlot(id: item.slotId, direction: 1)
            }
            .fixedSize()
        }
        .padding(.horizontal, DesignTokens.Space.s3)
        .padding(.vertical, DesignTokens.Space.s2)
        .background(DesignTokens.ColorToken.surfaceCard2, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.md))
        .overlay(
            RoundedRectangle(cornerRadius: DesignTokens.Radius.md)
                .strokeBorder(isEditing ? DesignTokens.ColorToken.accent.opacity(DesignTokens.Opacity.borderMuted) : DesignTokens.ColorToken.separator, lineWidth: DesignTokens.Metrics.borderWidth)
        )
    }

    // MARK: - 时段名称 / 时间 / 星期

    private func formRow(slot: EditableMedicationSlot, errors: MedicationEditorErrors) -> some View {
        HStack(alignment: .top, spacing: DesignTokens.Space.s3) {
            VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                Text("时段名称")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                DSFormTextField(
                    placeholder: "例如：早餐后",
                    text: labelBinding,
                    hasError: errors.labelError != nil,
                    accessibilityLabel: "时段名称",
                    accessibilityID: "medication.editor.slotLabel"
                )
                HStack(spacing: DesignTokens.Space.s2) {
                    Text("\(MedicationViewModel.utf8ByteCount(slot.label)) / 24")
                        .font(DesignTokens.FontToken.caption)
                        .foregroundStyle(errors.labelError != nil ? DesignTokens.ColorToken.stateDanger : DesignTokens.ColorToken.textSecondary)
                        .accessibilityIdentifier("medication.editor.slotLabelCount")
                    if let error = errors.labelError {
                        Text(error)
                            .font(DesignTokens.FontToken.caption)
                            .foregroundStyle(DesignTokens.ColorToken.stateDanger)
                            .accessibilityIdentifier("medication.editor.error.slotLabel")
                    }
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)

            VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                Text("提醒时间")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                DSDateField(
                    date: timeBinding,
                    components: .hourAndMinute,
                    accessibilityLabel: "提醒时间",
                    accessibilityID: "medication.editor.slotTime"
                )
                Text("到点提醒的时间（24 小时制）")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
            }
            .frame(width: DesignTokens.Layout.medicationTimeFieldWidth, alignment: .leading)

            VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                Text("重复")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                HStack(spacing: DesignTokens.Space.s1) {
                    ForEach(0..<7, id: \.self) { bit in
                        dayPill(bit: bit, slot: slot)
                    }
                }
                Text(errors.daysError ?? "至少选择一天")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(errors.daysError != nil ? DesignTokens.ColorToken.stateDanger : DesignTokens.ColorToken.textSecondary)
                    .accessibilityIdentifier("medication.editor.error.days")
            }
            .frame(width: DesignTokens.Layout.medicationDaysFieldWidth, alignment: .leading)
        }
    }

    private func dayPill(bit: Int, slot: EditableMedicationSlot) -> some View {
        let on = (slot.daysMask & (1 << bit)) != 0
        let letter = Self.dayLetters[bit]
        return Button {
            viewModel.toggleEditorDay(bit: bit)
        } label: {
            Text(letter)
                .font(DesignTokens.FontToken.caption.weight(on ? .semibold : .regular))
                .foregroundStyle(on ? DesignTokens.ColorToken.stateWarning : DesignTokens.ColorToken.textSecondary)
                .frame(width: DesignTokens.Metrics.fieldHeight, height: DesignTokens.Metrics.fieldHeight)
                .background(
                    on ? DesignTokens.ColorToken.warningSoft : DesignTokens.ColorToken.controlBackground,
                    in: RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
                )
                .overlay(
                    RoundedRectangle(cornerRadius: DesignTokens.Radius.control)
                        .strokeBorder(on ? DesignTokens.ColorToken.stateWarning : DesignTokens.ColorToken.controlBorder, lineWidth: DesignTokens.Metrics.borderWidth)
                )
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel("周\(letter)")
        .accessibilityAddTraits(on ? [.isSelected] : [])
        .accessibilityIdentifier("medication.editor.day.\(letter)")
    }

    // MARK: - 药品条目

    private func itemSection(slot: EditableMedicationSlot, errors: MedicationEditorErrors) -> some View {
        VStack(alignment: .leading, spacing: DesignTokens.Space.s2) {
            HStack {
                Text("药品条目 · \(slot.items.count)/4")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                Spacer()
                Text("名称与剂量请尽量简短")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
            }
            if slot.items.isEmpty {
                Text(errors.itemsError ?? "至少添加 1 种药")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.stateDanger)
                    .accessibilityIdentifier("medication.editor.error.items")
            }
            VStack(spacing: DesignTokens.Space.s2) {
                ForEach(Array(slot.items.enumerated()), id: \.element.itemId) { index, item in
                    itemRow(index: index, item: item, errors: errors)
                }
            }
        }
    }

    private func itemRow(index: Int, item: EditableMedicationItem, errors: MedicationEditorErrors) -> some View {
        let nameError = errors.itemNameErrors.indices.contains(index) ? errors.itemNameErrors[index] : nil
        let doseError = errors.itemDoseErrors.indices.contains(index) ? errors.itemDoseErrors[index] : nil
        return HStack(alignment: .top, spacing: DesignTokens.Space.s2) {
            VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                DSFormTextField(
                    placeholder: "药品名称",
                    text: itemNameBinding(index),
                    hasError: nameError != nil,
                    accessibilityLabel: "药品名称",
                    accessibilityID: "medication.editor.itemName.\(index)"
                )
                HStack(spacing: DesignTokens.Space.s2) {
                    Text("\(MedicationViewModel.utf8ByteCount(item.name)) / 32")
                        .font(DesignTokens.FontToken.caption)
                        .foregroundStyle(nameError != nil ? DesignTokens.ColorToken.stateDanger : DesignTokens.ColorToken.textSecondary)
                        .accessibilityIdentifier("medication.editor.itemNameCount.\(index)")
                    if let nameError {
                        Text(nameError)
                            .font(DesignTokens.FontToken.caption)
                            .foregroundStyle(DesignTokens.ColorToken.stateDanger)
                            .accessibilityIdentifier("medication.editor.error.itemName.\(index)")
                    }
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)

            VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                DSFormTextField(
                    placeholder: "剂量，可空",
                    text: itemDoseBinding(index),
                    hasError: doseError != nil,
                    accessibilityLabel: "剂量",
                    accessibilityID: "medication.editor.itemDose.\(index)"
                )
                HStack(spacing: DesignTokens.Space.s2) {
                    Text("\(MedicationViewModel.utf8ByteCount(item.dose)) / 16")
                        .font(DesignTokens.FontToken.caption)
                        .foregroundStyle(doseError != nil ? DesignTokens.ColorToken.stateDanger : DesignTokens.ColorToken.textSecondary)
                        .accessibilityIdentifier("medication.editor.itemDoseCount.\(index)")
                    if let doseError {
                        Text(doseError)
                            .font(DesignTokens.FontToken.caption)
                            .foregroundStyle(DesignTokens.ColorToken.stateDanger)
                            .accessibilityIdentifier("medication.editor.error.itemDose.\(index)")
                    }
                }
            }
            .frame(width: DesignTokens.Layout.medicationDoseFieldWidth, alignment: .leading)

            DSButton(
                title: "删除",
                style: .secondary,
                size: .form,
                accessibilityID: "medication.editor.deleteItem.\(index)"
            ) {
                viewModel.deleteEditorItem(at: index)
            }
            .fixedSize()
        }
    }

    private func actionRow() -> some View {
        HStack(spacing: DesignTokens.Space.s3) {
            DSButton(
                title: "＋ 添加药品",
                style: .secondary,
                size: .small,
                isEnabled: viewModel.canAddEditorItem,
                accessibilityID: "medication.editor.addItem",
                help: viewModel.canAddEditorItem ? "添加药品" : "最多 4 种药"
            ) {
                viewModel.addEditorItem()
            }
            .fixedSize()
            Toggle("启用该时段", isOn: enabledBinding)
                .toggleStyle(.checkbox)
                .controlSize(.small)
                .frame(height: DesignTokens.Metrics.smallButtonHeight)
                .font(DesignTokens.FontToken.control)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .accessibilityIdentifier("medication.editor.enabled")
            Spacer()
        }
    }

    private func noteRow(errors: MedicationEditorErrors) -> some View {
        HStack(alignment: .top, spacing: DesignTokens.Space.s3) {
            if errors.sizeError != nil || errors.slotCountError != nil {
                Text("计划内容过长，无法保存到设备。请减少时段或药品数量，或缩短名称。")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.stateDanger)
                    .fixedSize(horizontal: false, vertical: true)
                    .accessibilityIdentifier("medication.editor.error.size")
            } else {
                Text("最多 6 个时段、每时段 4 种药；同一时段多种药可一键全部记录，也可在设备上逐种处理。")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
            Spacer(minLength: DesignTokens.Space.s2)
            Text("计划内容 \(errors.totalBytes) / 3600")
                .font(DesignTokens.FontToken.caption)
                .monospacedDigit()
                .foregroundStyle(errors.sizeError != nil ? DesignTokens.ColorToken.stateDanger : DesignTokens.ColorToken.textSecondary)
                .fixedSize()
                .accessibilityIdentifier("medication.editor.sizeCount")
        }
    }

    private func formActions(isNew: Bool) -> some View {
        HStack(spacing: DesignTokens.Space.s2) {
            Spacer()
            DSButton(
                title: "取消",
                style: .secondary,
                size: .regular,
                accessibilityID: "medication.editor.cancel"
            ) {
                viewModel.cancelEditing()
            }
            .fixedSize()
            DSButton(
                title: "删除时段",
                style: .secondary,
                size: .regular,
                isEnabled: viewModel.canDeleteEditorSlot && !viewModel.isBusy,
                accessibilityID: "medication.editor.deleteSlot",
                help: viewModel.canDeleteEditorSlot ? "删除当前时段" : (isNew ? "新增时段尚未保存" : "至少保留 1 个时段")
            ) {
                Task { await viewModel.deleteEditingSlot() }
            }
            .fixedSize()
            DSButton(
                title: "保存并同步",
                style: .amber,
                size: .regular,
                isEnabled: !viewModel.isBusy,
                accessibilityID: "medication.editor.save"
            ) {
                Task { await viewModel.saveEditor() }
            }
            .fixedSize()
        }
    }

    // MARK: - 绑定

    private var labelBinding: Binding<String> {
        Binding(
            get: { viewModel.editorSlot?.label ?? "" },
            set: { viewModel.updateEditorLabel($0) }
        )
    }

    private var timeBinding: Binding<Date> {
        Binding(
            get: {
                let minutes = viewModel.editorSlot?.minutes ?? 8 * 60
                var calendar = Calendar(identifier: .gregorian)
                calendar.timeZone = .current
                return calendar.date(from: DateComponents(
                    year: 2001, month: 1, day: 1, hour: minutes / 60, minute: minutes % 60
                )) ?? Date()
            },
            set: { newValue in
                var calendar = Calendar(identifier: .gregorian)
                calendar.timeZone = .current
                let c = calendar.dateComponents([.hour, .minute], from: newValue)
                viewModel.updateEditorTime(minutes: (c.hour ?? 0) * 60 + (c.minute ?? 0))
            }
        )
    }

    private var enabledBinding: Binding<Bool> {
        Binding(
            get: { viewModel.editorSlot?.enabled ?? true },
            set: { viewModel.setEditorEnabled($0) }
        )
    }

    private func itemNameBinding(_ index: Int) -> Binding<String> {
        Binding(
            get: {
                guard let items = viewModel.editorSlot?.items, items.indices.contains(index) else { return "" }
                return items[index].name
            },
            set: { viewModel.updateEditorItemName(at: index, $0) }
        )
    }

    private func itemDoseBinding(_ index: Int) -> Binding<String> {
        Binding(
            get: {
                guard let items = viewModel.editorSlot?.items, items.indices.contains(index) else { return "" }
                return items[index].dose
            },
            set: { viewModel.updateEditorItemDose(at: index, $0) }
        )
    }
}
