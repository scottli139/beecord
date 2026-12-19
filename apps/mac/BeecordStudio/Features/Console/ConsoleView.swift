import BuzzLinkCore
import SwiftUI

/// 协议控制台（T7 Phase B；视觉唯一依据 prototype v0.5 控制台场景）：
/// 工具行（4 预置 + 导出）→ 过滤行（方向/type 多选/文本/清除）→ 发送行
/// （hex 输入 + 发送；未连接/同步或删除中禁用）→ 帧日志（Menlo 深色卡；
/// →/← 方向色；行点击展开完整 hex dump；DL_CHUNK ≥4 聚合折叠；自定义 hex 响应 3s 高亮）。
/// AX id 全量见 T7 计划 §7（data-ax 注释与实现逐一对齐）。
struct ConsoleView: View {
    @Bindable var viewModel: ConsoleViewModel
    let appModel: AppModel

    @State private var hexInput = ""
    @State private var hexError: String?
    @State private var hoveredRowID: Int?
    @State private var typePanelShown = false

    var body: some View {
        VStack(spacing: 0) {
            pageHeader
            ScrollView {
                VStack(alignment: .leading, spacing: DesignTokens.Space.s3) {
                    toolbarRow
                    filterRow
                    if typePanelShown {
                        typePanelInline
                    }
                    sendArea
                    logCard
                }
                .padding(.horizontal, DesignTokens.Space.s5)
                .padding(.vertical, DesignTokens.Space.s4)
            }
        }
    }

    // MARK: - 页头

    private var pageHeader: some View {
        VStack(spacing: 0) {
            HStack(spacing: DesignTokens.Space.s3) {
                Text("协议控制台")
                    .font(DesignTokens.FontToken.detailTitle)
                Spacer()
            }
            .padding(.horizontal, DesignTokens.Space.s5)
            .frame(height: DesignTokens.Layout.libraryTitleBarHeight)
            Text("开发者模式 · BuzzLink 帧日志与原始命令（可导出为固件测试向量）")
                .font(DesignTokens.FontToken.control)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .frame(maxWidth: .infinity, alignment: .leading)
                .padding(.horizontal, DesignTokens.Space.s5)
                .padding(.vertical, DesignTokens.Space.s3)
        }
    }

    // MARK: - 工具行（4 预置 + Spacer + 导出）

    private var toolbarRow: some View {
        HStack(spacing: DesignTokens.Space.s2) {
            ForEach(ConsoleViewModel.Preset.allCases, id: \.rawValue) { preset in
                DSButton(title: preset.title, style: .secondary, size: .small, isEnabled: viewModel.sendGate == nil,
                         accessibilityID: "console.presetButton.\(preset.rawValue)") {
                    viewModel.send(preset)
                }
                .fixedSize()
            }
            Spacer()
            Toggle("显示用药帧原文", isOn: Binding(
                get: { viewModel.showMedicationPayload },
                set: { viewModel.setShowMedicationPayload($0) }
            ))
            .toggleStyle(.checkbox)
            .controlSize(.small)
            .frame(height: DesignTokens.Metrics.smallButtonHeight)
            .font(DesignTokens.FontToken.caption)
            .accessibilityIdentifier("console.showMedicationPayload")
            .help("仅在内存中显示 MED_* 帧原文；导出文件默认排除用药帧")
            DSButton(title: "导出向量", style: .secondary, size: .small, accessibilityID: "console.exportButton") {
                viewModel.export()
            }
            .fixedSize()
        }
    }

    // MARK: - 过滤行（方向单选 + type 多选 + 文本 + 清除）

    private var filterRow: some View {
        HStack(spacing: DesignTokens.Space.s2) {
            DSSegmentedControl(
                items: [
                    DSSegmentItem(id: "all", title: "全部"),
                    DSSegmentItem(id: "tx", title: "→ 上行"),
                    DSSegmentItem(id: "rx", title: "← 下行"),
                ],
                selection: directionKey,
                equalWidth: true,
                accessibilityPrefix: "console.directionFilter"
            ) { key in
                setDirectionFilter(key)
            }
            .frame(width: DesignTokens.Layout.consoleDirectionControlWidth)
            .accessibilityElement(children: .contain)
            .accessibilityIdentifier("console.directionFilter")

            // type 多选：内联展开面板——菜单弹层的 Toggle AX id 不透传（本机实测）、
            // popover 内容对 AX 遍历不可见（本机实测仅 1 窗口），内联内容在窗口
            // 主视图树 id 稳定可达（同 segmented 项方案；CI run 39098188609 label 查询教训）。
            DSButton(title: viewModel.hasTypeFilter ? "类型（\(viewModel.typeFilter.count)）▾" : "类型 ▾",
                     style: .secondary, size: .small, accessibilityID: "console.typeFilter") {
                typePanelShown.toggle()
            }
            .fixedSize()
            if typePanelShown {
                // 完成钮放过滤行（触发钮旁）：面板标题行右端按钮在 1024 测试窗下
                // AX 缺席（CI run 39102093567 实录），同排内联后稳定可达。
                DSButton(title: "完成", style: .secondary, size: .small, accessibilityID: "console.typeFilter.done") {
                    typePanelShown = false
                }
                .fixedSize()
            }

            DSToolTextField(
                placeholder: "文本过滤（payload/注释）",
                text: textBinding,
                accessibilityLabel: "过滤",
                accessibilityID: "console.filterField"
            )
            .frame(maxWidth: DesignTokens.Layout.consoleTypeFilterMaxWidth)

            DSButton(title: "清除", style: .secondary, size: .small, accessibilityID: "console.clearButton") {
                viewModel.clear()
            }
            .fixedSize()
            Spacer()
        }
    }

    private var directionKey: String {
        switch viewModel.directionFilter {
        case .none: return "all"
        case .some(.tx): return "tx"
        case .some(.rx): return "rx"
        }
    }

    private func setDirectionFilter(_ key: String) {
        let value: FrameLogBuffer.Direction?
        switch key {
        case "tx": value = .tx
        case "rx": value = .rx
        default: value = nil
        }
        viewModel.setDirectionFilter(value)
    }

    /// type 多选内联面板（17 项 Toggle 两列网格，勾选状态即 AX value）
    private var typePanelInline: some View {
        VStack(alignment: .leading, spacing: DesignTokens.Space.s2) {
            Text("类型过滤")
                .font(DesignTokens.FontToken.caption)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
            LazyVGrid(columns: Array(repeating: GridItem(.fixed(DesignTokens.Layout.consoleTypeGridColumnWidth)), count: 3), alignment: .leading, spacing: DesignTokens.Space.s0_5) {
                ForEach(ConsoleViewModel.allTypes, id: \.self) { type in
                    Toggle(ConsoleViewModel.typeName(type), isOn: typePanelBinding(type))
                        .toggleStyle(.checkbox)
                        .controlSize(.small)
                        .frame(height: DesignTokens.Metrics.smallButtonHeight)
                        .accessibilityIdentifier("console.typeFilter.item.\(ConsoleViewModel.typeName(type))")
                }
            }
        }
        .padding(DesignTokens.Space.s3)
        .background(DesignTokens.ColorToken.surfaceCard, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.panel))
        .overlay(
            RoundedRectangle(cornerRadius: DesignTokens.Radius.panel)
                .strokeBorder(DesignTokens.ColorToken.separator, lineWidth: DesignTokens.Metrics.borderWidth)
        )
        .accessibilityIdentifier("console.typeFilter.panel")
    }

    private func typePanelBinding(_ type: UInt8) -> Binding<Bool> {
        Binding(
            get: { viewModel.typeFilter.contains(type) },
            set: { _ in viewModel.toggleTypeFilter(type) }
        )
    }

    private var textBinding: Binding<String> {
        Binding(
            get: { viewModel.textFilter },
            set: { viewModel.setTextFilter($0) }
        )
    }

    // MARK: - 发送行（门控提示 + hex 输入 + 发送）

    private var sendArea: some View {
        VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
            if let gate = viewModel.sendGate {
                Text(gate == .syncing
                     ? "设备正在同步或删除，完成后可发送（设备页操作结束后自动恢复）"
                     : "连接设备后可发送命令（设备页连接 Beecord Watch）")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.stateWarning)
                    .accessibilityIdentifier("console.sendGateTip")
            }
            if let hexError {
                Text(hexError)
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.stateDanger)
            }
            HStack(spacing: DesignTokens.Space.s2) {
                DSToolTextField(
                    placeholder: "自定义 hex 整帧，如：beec 01 10 21 00 00 0001 0002 0000 c8f2",
                    text: $hexInput,
                    monospaced: true,
                    accessibilityLabel: "自定义命令",
                    accessibilityID: "console.hexField",
                    onSubmit: sendHex
                )
                .disabled(viewModel.sendGate != nil)
                DSButton(title: "发送", style: .primary, size: .small,
                         isEnabled: viewModel.sendGate == nil && !hexInput.trimmingCharacters(in: .whitespaces).isEmpty,
                         accessibilityID: "console.sendButton") {
                    sendHex()
                }
                .fixedSize()
            }
        }
    }

    private func sendHex() {
        let result = viewModel.sendCustomHex(hexInput)
        hexError = result
        if result == nil {
            hexInput = ""
        }
    }

    // MARK: - 帧日志（深色卡）

    private var logCard: some View {
        Group {
            if viewModel.isLogEmpty {
                VStack(spacing: DesignTokens.Space.s3) {
                    Spacer().frame(height: DesignTokens.Space.s6)
                    Text("暂无帧记录")
                        .font(DesignTokens.FontToken.groupTitle)
                    Text("连接设备后发送预置命令或自定义 hex。")
                        .font(DesignTokens.FontToken.callout)
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    Spacer().frame(height: DesignTokens.Space.s6)
                }
                .frame(maxWidth: .infinity)
                .accessibilityIdentifier("console.emptyState")
            } else {
                logList
            }
        }
        .background(DesignTokens.ColorToken.consoleBackground, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.md))
        .overlay(
            RoundedRectangle(cornerRadius: DesignTokens.Radius.md)
                .strokeBorder(DesignTokens.ColorToken.surfaceCard2, lineWidth: DesignTokens.Metrics.borderWidth)
        )
        // 注意：logTable 的 id 挂在 else 分支（logList）上而非本 Group——
        // Group 级 id 会把整组合成单个 AX 元素吞掉子 id（空态时 console.emptyState
        // 不可达，CI run 39096993559 实录）。
    }

    private var logList: some View {
        ScrollViewReader { proxy in
            ScrollView {
                LazyVStack(alignment: .leading, spacing: 0) {
                    ForEach(viewModel.displayRows) { row in
                        switch row.kind {
                        case .frame(let entry):
                            frameRow(entry)
                        case .aggregate(let firstRowID, let count, let seqRange):
                            aggregateRow(firstRowID: firstRowID, count: count, seqRange: seqRange)
                        }
                    }
                }
                .padding(DesignTokens.Space.s2)
            }
            .frame(minHeight: DesignTokens.Layout.consoleLogMinHeight, idealHeight: DesignTokens.Layout.consoleLogIdealHeight)
            .accessibilityIdentifier("console.logTable")
            .onChange(of: viewModel.buffer.count) { _, _ in
                // 新帧滚动到底（P0 简化：总是滚；用户回看历史被打断留 P1 精细化）
                if let lastID = viewModel.displayRows.last?.id {
                    proxy.scrollTo(lastID, anchor: .bottom)
                }
            }
        }
    }

    private func frameRow(_ entry: FrameLogBuffer.Entry) -> some View {
        VStack(alignment: .leading, spacing: 0) {
            Button {
                viewModel.toggleExpanded(entry.rowID)
            } label: {
                HStack(spacing: DesignTokens.Space.s2) {
                    Text(String(format: "%08.3f", entry.ts / 1000))
                        .foregroundStyle(DesignTokens.ColorToken.consoleTextMuted)
                    Text(entry.direction == .tx ? "→" : "←")
                        .foregroundStyle(entry.direction == .tx
                                         ? DesignTokens.ColorToken.stateSync
                                         : DesignTokens.ColorToken.stateSuccess)
                        .frame(width: DesignTokens.Layout.consoleDirectionColumnWidth)
                    Text(ConsoleViewModel.typeName(entry.frame.type))
                        .foregroundStyle(DesignTokens.ColorToken.consoleTextType)
                    + Text(" 0x" + String(entry.frame.type, radix: 16, uppercase: true))
                        .foregroundStyle(DesignTokens.ColorToken.consoleTextMuted)
                    Text(viewModel.payloadSummary(for: entry))
                        .foregroundStyle(DesignTokens.ColorToken.consoleTextPrimary)
                        .lineLimit(1)
                        .truncationMode(.tail)
                    if let comment = entry.comment {
                        Text("# " + comment)
                            .foregroundStyle(DesignTokens.ColorToken.consoleTextMuted)
                            .italic()
                            .lineLimit(1)
                    }
                    Spacer(minLength: 0)
                }
                .font(DesignTokens.FontToken.toolRowMono)
                .padding(.vertical, DesignTokens.Space.s0_5)
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .background(hoveredRowID == entry.rowID
                        ? DesignTokens.ColorToken.consoleHover
                        : (viewModel.highlightedRowID == entry.rowID
                           ? DesignTokens.ColorToken.stateSync.opacity(DesignTokens.Opacity.consoleHighlight)
                           : Color.clear))
            .onHover { hovering in
                hoveredRowID = hovering ? entry.rowID : (hoveredRowID == entry.rowID ? nil : hoveredRowID)
            }
            .accessibilityIdentifier("console.logTable.row.\(entry.rowID)")

            if viewModel.expandedIDs.contains(entry.rowID) {
                Text(viewModel.hexDump(for: entry))
                    .font(DesignTokens.FontToken.monoDense)
                    .foregroundStyle(DesignTokens.ColorToken.consoleTextPrimary)
                    .padding(DesignTokens.Space.s2)
                    .background(DesignTokens.ColorToken.consoleHexBackground, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.sm))
                    .padding(.leading, DesignTokens.Space.s5)
                    .padding(.bottom, DesignTokens.Space.s1)
                    .accessibilityIdentifier("console.logTable.row.\(entry.rowID).hex")
            }
        }
    }

    private func aggregateRow(firstRowID: Int, count: Int, seqRange: String) -> some View {
        VStack(alignment: .leading, spacing: 0) {
            Button {
                viewModel.toggleExpanded(-(firstRowID + 1))   // 聚合展开键：负数编码
            } label: {
                HStack(spacing: DesignTokens.Space.s2) {
                    Text(String(format: "%08.3f", 0))
                        .foregroundStyle(DesignTokens.ColorToken.consoleTextMuted)
                    Text("←")
                        .foregroundStyle(DesignTokens.ColorToken.stateSuccess)
                        .frame(width: DesignTokens.Layout.consoleDirectionColumnWidth)
                    Text("DL_CHUNK ×\(count)（已折叠，点击看明细）")
                        .foregroundStyle(DesignTokens.ColorToken.consoleTextType)
                    Text(seqRange)
                        .foregroundStyle(DesignTokens.ColorToken.consoleTextPrimary)
                    Spacer(minLength: 0)
                }
                .font(DesignTokens.FontToken.toolRowMono)
                .padding(.vertical, DesignTokens.Space.s0_5)
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .accessibilityIdentifier("console.logTable.agg.\(firstRowID)")

            if viewModel.expandedIDs.contains(-(firstRowID + 1)) {
                // 聚合明细：复用过滤前的缓冲段（按首行 ID 定位展示）
                aggregateDetail(firstRowID: firstRowID)
            }
        }
    }

    /// 聚合展开明细：从缓冲按首行 ID 取**连续 CHUNK 段**（rowID 连续且同向）渲染；
    /// 防御性上限 200 行——防 12k 块一次性渲染（P1 可做分页/虚拟化）。
    private func aggregateDetail(firstRowID: Int) -> some View {
        let entries = viewModel.buffer.entries
        var segment: [FrameLogBuffer.Entry] = []
        if let start = entries.firstIndex(where: { $0.rowID == firstRowID }) {
            var previousRowID = firstRowID - 1
            for entry in entries[start...] {
                guard entry.frame.type == BuzzLinkFrameType.dlChunk.rawValue,
                      entry.direction == .rx,
                      entry.rowID == previousRowID + 1 else { break }
                segment.append(entry)
                previousRowID = entry.rowID
            }
        }
        return VStack(alignment: .leading, spacing: 0) {
            ForEach(Array(segment.prefix(200)), id: \.rowID) { entry in
                frameRow(entry)
            }
            if segment.count > 200 {
                Text("… 共 \(segment.count) 块，仅渲染前 200 块明细")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .padding(.vertical, DesignTokens.Space.s0_5)
            }
        }
        .padding(.leading, DesignTokens.Space.s5)
    }



}

#Preview("控制台") {
    ConsoleView(
        viewModel: ConsoleViewModel(appModel: AppModel(), deviceViewModel: previewDeviceVM()),
        appModel: AppModel()
    )
}

@MainActor
private func previewDeviceVM() -> DeviceViewModel {
    DeviceViewModel(appModel: AppModel(), settings: SettingsModel())
}
