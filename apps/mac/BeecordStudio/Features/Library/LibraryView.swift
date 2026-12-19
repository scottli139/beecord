import AppKit
import BuzzLinkSync
import SwiftUI

private enum BatchDeleteRequest: Equatable {
    case selected
    case retryFailed
}

/// 录音库：Source List / 录音列表 / 详情三栏，标题与分隔线使用共享几何。
struct LibraryView: View {
    @Bindable var viewModel: LibraryViewModel
    let appModel: AppModel

    @State private var deleteTarget: LibraryViewModel.Item?
    @State private var batchDeleteRequest: BatchDeleteRequest?
    @State private var editingRecordedAtID: String?
    @State private var recordedAtDraft = Date()

    var body: some View {
        Group {
            if viewModel.isEmpty && !viewModel.isScanning {
                emptyLibraryContent
            } else {
                libraryContent
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        .background(DesignTokens.ColorToken.surfaceWindow)
        .onAppear { viewModel.refresh() }
        .onChange(of: appModel.syncGeneration) { viewModel.refresh() }
        .onChange(of: viewModel.selectedID) { editingRecordedAtID = nil }
        .onDisappear { viewModel.leaveLibraryPage() }
        .overlay {
            if let target = deleteTarget {
                deleteDialog(target)
            } else if let request = batchDeleteRequest {
                batchDeleteDialog(request)
            }
        }
    }

    private var pageHeader: some View {
        Text("录音库")
            .accessibilityIdentifier("library.pageTitle")
            .font(DesignTokens.FontToken.detailTitle)
            .foregroundStyle(DesignTokens.ColorToken.textPrimary)
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(.leading, DesignTokens.Space.s5)
            .padding(.trailing, DesignTokens.Space.s5)
            .frame(height: DesignTokens.Layout.libraryTitleBarHeight)
            .background(DesignTokens.ColorToken.surfaceWindow)
            .accessibilityElement(children: .contain)
            .accessibilityIdentifier("library.pageHeader")
    }

    private var listSubheader: some View {
        HStack(spacing: DesignTokens.Space.s2) {
            Text("\(viewModel.sortedItems.count) 条录音")
                .font(DesignTokens.FontToken.caption)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .accessibilityIdentifier("library.recordingCount")
            Spacer(minLength: 0)
            Text("按录制时间 新→旧")
                .font(DesignTokens.FontToken.caption)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .lineLimit(1)
                .accessibilityIdentifier("library.sortHint")
            DSButton(title: "选择", style: .secondary, size: .small,
                     isEnabled: !viewModel.isDeleting,
                     accessibilityID: "library.selectModeButton") {
                viewModel.enterSelectionMode()
            }
            .fixedSize()
        }
        .padding(.horizontal, DesignTokens.Space.s4)
        .frame(height: DesignTokens.Layout.librarySubheaderHeight)
        .overlay(alignment: .bottom) { Divider() }
    }

    private var selectionToolbar: some View {
        VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
            HStack(spacing: DesignTokens.Space.s2) {
                Text("已选 \(viewModel.checkedCount) 条")
                    .font(DesignTokens.FontToken.toolRowStrong)
                    .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                    .accessibilityIdentifier("library.selectionSummary")
                Spacer(minLength: 0)
                DSButton(
                    title: viewModel.isAllSelected ? "取消全选" : "全选",
                    style: .secondary,
                    size: .small,
                    isEnabled: !viewModel.isDeleting && !viewModel.isEmpty,
                    accessibilityID: "library.selectAllButton"
                ) {
                    viewModel.toggleSelectAll()
                }
                .fixedSize()
                DSButton(
                    title: "清除",
                    style: .secondary,
                    size: .small,
                    isEnabled: !viewModel.isDeleting && viewModel.checkedCount > 0,
                    accessibilityID: "library.clearSelectionButton"
                ) {
                    viewModel.clearSelection()
                }
                .fixedSize()
                DSButton(
                    title: "完成",
                    style: .ghost,
                    size: .small,
                    isEnabled: !viewModel.isDeleting,
                    accessibilityID: "library.selectDoneButton"
                ) {
                    viewModel.exitSelectionMode()
                }
                .fixedSize()
            }
            HStack(spacing: DesignTokens.Space.s2) {
                Text(viewModel.isDeleting ? "删除进行中…" : "删除后无法恢复")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .lineLimit(1)
                    .accessibilityIdentifier("library.selectionHint")
                Spacer(minLength: 0)
                DSButton(
                    title: "删除（\(viewModel.checkedCount)）",
                    style: .dangerSecondary,
                    size: .small,
                    isEnabled: viewModel.canDeleteSelected,
                    accessibilityID: "library.deleteSelectedButton"
                ) {
                    batchDeleteRequest = .selected
                }
                .fixedSize()
            }
            if let progress = viewModel.deleteProgress {
                DSInlineProgress(
                    text: "正在删除 \(progress.index)/\(progress.total) · \(progress.title)",
                    value: progress.fraction,
                    accessibilityID: "library.deleteProgress",
                    textAccessibilityID: "library.deleteProgressText",
                    accessibilityLabel: "删除进度"
                )
                .padding(.top, DesignTokens.Space.s1)
            }
        }
        .padding(.horizontal, DesignTokens.Space.s3)
        .padding(.vertical, DesignTokens.Space.s2)
        .background(DesignTokens.ColorToken.surfaceWindow)
        .overlay(alignment: .bottom) { Divider() }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("library.selectionToolbar")
    }

    @ViewBuilder
    private var batchDeleteResultBanner: some View {
        if let title = viewModel.deleteResultTitle,
           let detail = viewModel.deleteResultDetail {
            DSResultBanner(
                kind: .warning,
                style: .compact,
                title: title,
                detail: detail,
                accessibilityID: "library.deleteResult",
                titleAccessibilityID: "library.deleteResult.title",
                detailAccessibilityID: "library.deleteResult.copy",
                actionTitle: viewModel.failedDeleteIDs.isEmpty ? nil : "重试失败项",
                actionAccessibilityID: "library.deleteRetryButton",
                isActionEnabled: !viewModel.isDeleting,
                onAction: viewModel.failedDeleteIDs.isEmpty ? nil : { batchDeleteRequest = .retryFailed }
            )
            .padding(.horizontal, DesignTokens.Space.s2)
            .padding(.top, DesignTokens.Space.s1)
        }
    }

    private var emptyLibraryContent: some View {
        VStack(spacing: 0) {
            HStack(spacing: 0) {
                pageHeader
                    .frame(width: DesignTokens.Layout.listWidth)
                Divider()
                Color.clear
                    .frame(maxWidth: .infinity)
            }
            .frame(height: DesignTokens.Layout.libraryTitleBarHeight)
            libraryEmptyState
        }
    }

    private var libraryEmptyState: some View {
        VStack(spacing: DesignTokens.Space.s3) {
            EmptyStateView(
                systemImage: "waveform",
                title: "录音库还是空的",
                message: "连接 Beecord 设备并同步录音后，可在这里播放、转写和生成 AI 纪要。录音按录制时间新→旧排列。",
                accessibilityID: "library.emptyState",
                contentPadding: 0
            )
            DSButton(title: "前往设备同步", style: .primary, accessibilityID: "library.goToDeviceButton") {
                appModel.selectPage(.device)
            }
            .fixedSize()
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }

    private var libraryContent: some View {
        HStack(alignment: .top, spacing: 0) {
            recordingList
            Divider()
            detailArea
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
    }

    private var recordingList: some View {
        VStack(alignment: .leading, spacing: 0) {
            pageHeader
            if viewModel.isSelectionMode {
                selectionToolbar
            } else {
                listSubheader
            }
            batchDeleteResultBanner
            ScrollView {
                LazyVStack(spacing: 0) {
                    ForEach(viewModel.sortedItems) { item in
                        LibraryRowView(
                            item: item,
                            isActive: viewModel.selectedID == item.id,
                            isChecked: viewModel.checkedIDs.contains(item.id),
                            isSelectionMode: viewModel.isSelectionMode,
                            isEnabled: !viewModel.isDeleting,
                            transcriptionState: viewModel.selectedID == item.id ? viewModel.transcriptionState : nil,
                            onTap: { viewModel.handleRowTap(item.id) }
                        )
                    }
                }
                .padding(.horizontal, DesignTokens.Space.s2)
                .padding(.vertical, DesignTokens.Space.s1)
            }
            .accessibilityElement(children: .contain)
            .accessibilityIdentifier("library.recordingTable")
        }
        .frame(width: DesignTokens.Layout.listWidth)
        .frame(maxHeight: .infinity, alignment: .topLeading)
        .background(DesignTokens.ColorToken.surfaceWindow)
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("library.recordingList")
    }

    @ViewBuilder
    private var detailArea: some View {
        if viewModel.selectedID == nil {
            VStack(spacing: DesignTokens.Space.s3) {
                EmptyStateView(
                    systemImage: "list.bullet",
                    title: "未选择录音",
                    message: "从左侧选择一条录音，查看播放器、转写和 AI 纪要。",
                    accessibilityID: "library.noSelection",
                    contentPadding: 0
                )
                DSButton(title: "选择最近录音", style: .primary, accessibilityID: "library.selectRecentButton") {
                    viewModel.selectRecent()
                }
                .fixedSize()
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity)
        } else if let item = viewModel.selectedItem {
            RecordingDetailView(
                item: item,
                viewModel: viewModel,
                appModel: appModel,
                deleteTarget: $deleteTarget,
                editingRecordedAtID: $editingRecordedAtID,
                recordedAtDraft: $recordedAtDraft
            )
        }
    }

    private func deleteDialog(_ item: LibraryViewModel.Item) -> some View {
        DSConfirmDialog(
            title: "删除该录音？",
            message: "「\(item.meta.title)」将从录音库移除，未导出的原件将无法恢复。",
            confirmTitle: "删除",
            confirmAccessibilityID: "library.deleteConfirmButton",
            cancelAccessibilityID: "library.deleteCancelButton",
            accessibilityID: "common.confirmDialog",
            onConfirm: {
                deleteTarget = nil
                viewModel.deleteRecording(id: item.id)
            },
            onCancel: { deleteTarget = nil }
        )
    }

    private func batchDeleteCount(_ request: BatchDeleteRequest) -> Int {
        switch request {
        case .selected: viewModel.checkedCount
        case .retryFailed: viewModel.failedDeleteIDs.count
        }
    }

    @ViewBuilder
    private func batchDeleteDialog(_ request: BatchDeleteRequest) -> some View {
        let count = batchDeleteCount(request)
        if count > 0 {
            DSConfirmDialog(
                title: "从录音库删除 \(count) 条录音？",
                message: "选中的 \(count) 条录音将从本机录音库移除，未导出的原件将无法恢复。仅影响本机录音库，不会删除设备上的文件。",
                confirmTitle: "删除",
                confirmAccessibilityID: "library.batchDeleteConfirmButton",
                cancelAccessibilityID: "library.batchDeleteCancelButton",
                accessibilityID: "library.batchDeleteDialog",
                onConfirm: {
                    batchDeleteRequest = nil
                    switch request {
                    case .selected: viewModel.deleteSelectedRecordings()
                    case .retryFailed: viewModel.deleteFailedRecordings()
                    }
                },
                onCancel: { batchDeleteRequest = nil }
            )
        }
    }
}

private struct LibraryRowView: View {
    let item: LibraryViewModel.Item
    let isActive: Bool
    let isChecked: Bool
    let isSelectionMode: Bool
    let isEnabled: Bool
    let transcriptionState: LibraryViewModel.TranscriptionState?
    let onTap: () -> Void

    var body: some View {
        let rowID = "library.recordingTable.row.\(item.id)"
        DSSelectableRow(
            isActive: isActive,
            isChecked: isChecked,
            showsCheckbox: isSelectionMode,
            isEnabled: isEnabled,
            accessibilityID: rowID,
            rowAccessibilityLabel: accessibilitySummary,
            checkboxAccessibilityID: "\(rowID).checkbox",
            checkboxAccessibilityLabel: "选择 \(item.meta.title)",
            action: onTap
        ) {
            HStack(alignment: .center, spacing: DesignTokens.Space.s2) {
                VStack(alignment: .leading, spacing: DesignTokens.Space.s0_5) {
                    Text(item.meta.title)
                        .font(DesignTokens.FontToken.groupTitle)
                        .foregroundStyle(isActive ? DesignTokens.ColorToken.onAccent : DesignTokens.ColorToken.textPrimary)
                        .lineLimit(1)
                        .truncationMode(.tail)
                        .accessibilityIdentifier("\(rowID).title")
                    Text(metaLine)
                        .font(DesignTokens.FontToken.caption)
                        .foregroundStyle(isActive ? DesignTokens.ColorToken.onAccent.opacity(0.82) : DesignTokens.ColorToken.textSecondary)
                        .accessibilityIdentifier("\(rowID).meta")
                }
                Spacer(minLength: 0)
                VStack(alignment: .trailing, spacing: DesignTokens.Space.s0_5) {
                    if item.transcode != .ready {
                        Text(transcodeBadgeText)
                            .accessibilityIdentifier("\(rowID).transcodeBadge")
                    }
                    HStack(spacing: DesignTokens.Space.s1) {
                        if showsTranscribedCheck {
                            Image(systemName: "checkmark.circle")
                                .foregroundStyle(isActive ? DesignTokens.ColorToken.onAccent : DesignTokens.ColorToken.stateSuccess)
                                .accessibilityHidden(true)
                        }
                        Text(transcribeBadgeText)
                    }
                    .accessibilityElement(children: .combine)
                    .accessibilityIdentifier("\(rowID).transcribeBadge")
                }
                .font(DesignTokens.FontToken.caption)
                .foregroundStyle(statusColor)
            }
            .frame(minHeight: DesignTokens.Metrics.rowHeight - 20)
        }
        .overlay(alignment: .bottom) {
            if !isActive {
                Divider()
                    .padding(.horizontal, DesignTokens.Space.s3)
            }
        }
        .help(item.meta.title)
    }

    private var statusColor: Color {
        if isActive { return DesignTokens.ColorToken.onAccent }
        if isTranscodeFailure || transcribeBadgeText == "转写失败" {
            return DesignTokens.ColorToken.stateDanger
        }
        return DesignTokens.ColorToken.textSecondary
    }

    private var showsTranscribedCheck: Bool {
        transcribeBadgeText == "已转写" || transcribeBadgeText == "已纪要"
    }

    private var isTranscodeFailure: Bool {
        if case .failed = item.transcode { return true }
        return false
    }

    private var accessibilitySummary: String {
        let status = item.transcode == .ready ? transcribeBadgeText : transcodeBadgeText
        return "\(item.meta.title)，\(metaLine)，\(status)"
    }

    private var metaLine: String {
        let date = item.meta.recordedAt.map { d -> String in
            let f = DateFormatter()
            f.locale = Locale(identifier: "en_US_POSIX")
            if let offset = item.meta.recordedAtUtcOffsetMin,
               let zone = TimeZone(secondsFromGMT: offset * 60) {
                f.timeZone = zone
            }
            f.dateFormat = "MM-dd HH:mm"
            return f.string(from: d)
        } ?? "未知时间"
        return "\(date) · \(FileTableView.durationText(item.meta.durationMs))"
    }

    private var transcodeBadgeText: String {
        switch item.transcode {
        case .ready: "已就绪"
        case .running: "转码中"
        case .pending: "待转码"
        case .failed: "转码失败"
        }
    }

    private var transcribeBadgeText: String {
        if let transcriptionState {
            switch transcriptionState {
            case .preparing: return "准备中"
            case .running: return "转写中"
            case .completed: return "已转写"
            case .failed: return "转写失败"
            case .idle, .cancelled: break
            }
        }
        switch item.meta.transcribe.status {
        case "done": return "已转写"
        case "running": return "转写中"
        case "failed": return "转写失败"
        default: return "未转写"
        }
    }
}

#Preview("空态") {
    LibraryView(
        viewModel: LibraryViewModel(appModel: AppModel(), settings: SettingsModel()),
        appModel: AppModel()
    )
}

#Preview("列表 · 深色") {
    let appModel = AppModel()
    let vm = LibraryViewModel(appModel: appModel, settings: SettingsModel())
    return LibraryView(viewModel: vm, appModel: appModel)
        .preferredColorScheme(.dark)
}
