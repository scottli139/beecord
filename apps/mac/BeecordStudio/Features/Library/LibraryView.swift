import AppKit
import BuzzLinkSync
import SwiftUI

/// 录音库：Source List / 录音列表 / 详情三栏，标题与分隔线使用共享几何。
struct LibraryView: View {
    @Bindable var viewModel: LibraryViewModel
    let appModel: AppModel

    @State private var deleteTarget: LibraryViewModel.Item?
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
        .overlay {
            if let target = deleteTarget {
                deleteDialog(target)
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
                .accessibilityIdentifier("library.recordingCount")
            Spacer(minLength: 0)
            Text("按录制时间 新→旧")
                .accessibilityIdentifier("library.sortHint")
        }
        .font(DesignTokens.FontToken.caption)
        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
        .padding(.horizontal, DesignTokens.Space.s4)
        .frame(height: DesignTokens.Layout.librarySubheaderHeight)
        .overlay(alignment: .bottom) { Divider() }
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
            listSubheader
            ScrollView {
                LazyVStack(spacing: 0) {
                    ForEach(viewModel.sortedItems) { item in
                        LibraryRowView(
                            item: item,
                            isSelected: viewModel.selectedID == item.id,
                            transcriptionState: viewModel.selectedID == item.id ? viewModel.transcriptionState : nil,
                            onSelect: { viewModel.select(item.id) }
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
        ZStack {
            DesignTokens.ColorToken.scrim
                .ignoresSafeArea()
                .onTapGesture { deleteTarget = nil }
            DSPanel(padding: DesignTokens.Space.s5) {
                VStack(alignment: .leading, spacing: DesignTokens.Space.s3) {
                    Text("删除该录音？")
                        .font(DesignTokens.FontToken.sectionTitle)
                    Text("「\(item.meta.title)」将从录音库移除，未导出的原件将无法恢复。")
                        .font(DesignTokens.FontToken.control)
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    HStack(spacing: DesignTokens.Space.s2) {
                        Spacer()
                        DSButton(title: "删除", style: .destructive, accessibilityID: "library.deleteConfirmButton") {
                            deleteTarget = nil
                            viewModel.deleteRecording(id: item.id)
                        }
                        .fixedSize()
                        DSButton(title: "取消", style: .primary, accessibilityID: "library.deleteCancelButton") {
                            deleteTarget = nil
                        }
                        .fixedSize()
                    }
                }
                .accessibilityElement(children: .contain)
                .accessibilityIdentifier("common.confirmDialog")
            }
            .frame(width: 380)
        }
    }
}

private struct LibraryRowView: View {
    let item: LibraryViewModel.Item
    let isSelected: Bool
    let transcriptionState: LibraryViewModel.TranscriptionState?
    let onSelect: () -> Void

    var body: some View {
        DSHoverRow(isSelected: isSelected, accessibilityID: "library.recordingTable.row.\(item.id)", action: onSelect) {
            HStack(alignment: .center, spacing: DesignTokens.Space.s2) {
                VStack(alignment: .leading, spacing: 2) {
                    Text(item.meta.title)
                        .font(DesignTokens.FontToken.groupTitle)
                        .foregroundStyle(isSelected ? .white : DesignTokens.ColorToken.textPrimary)
                        .lineLimit(1)
                        .truncationMode(.tail)
                        .accessibilityIdentifier("library.recordingTable.row.\(item.id).title")
                    Text(metaLine)
                        .font(DesignTokens.FontToken.caption)
                        .foregroundStyle(isSelected ? .white.opacity(0.82) : DesignTokens.ColorToken.textSecondary)
                        .accessibilityIdentifier("library.recordingTable.row.\(item.id).meta")
                }
                Spacer(minLength: 0)
                VStack(alignment: .trailing, spacing: 2) {
                    if item.transcode != .ready {
                        Text(transcodeBadgeText)
                            .accessibilityIdentifier("library.recordingTable.row.\(item.id).transcodeBadge")
                    }
                    HStack(spacing: DesignTokens.Space.s1) {
                        if showsTranscribedCheck {
                            Image(systemName: "checkmark.circle")
                                .foregroundStyle(isSelected ? .white : DesignTokens.ColorToken.stateSuccess)
                                .accessibilityHidden(true)
                        }
                        Text(transcribeBadgeText)
                    }
                    .accessibilityElement(children: .combine)
                    .accessibilityIdentifier("library.recordingTable.row.\(item.id).transcribeBadge")
                }
                .font(DesignTokens.FontToken.caption)
                .foregroundStyle(statusColor)
            }
            .frame(minHeight: DesignTokens.Metrics.rowHeight - 20)
        }
        .accessibilityLabel(accessibilitySummary)
        .overlay(alignment: .bottom) {
            if !isSelected {
                Divider()
                    .padding(.horizontal, DesignTokens.Space.s3)
            }
        }
        .help(item.meta.title)
    }

    private var statusColor: Color {
        if isSelected { return .white }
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
