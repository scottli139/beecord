import AppKit
import BuzzLinkSync
import SwiftUI

/// 录音库（T6 Phase B）：左列表 + 右详情占位（播放器/波形/Tab 为 Phase C，接入点见详情区注释）。
/// 视觉依据 prototype v0.6；组件规格 DESIGN_SYSTEM §2（库列表行/确认对话框行）。
struct LibraryView: View {
    @Bindable var viewModel: LibraryViewModel
    let appModel: AppModel

    /// 删除确认目标（自绘 NSAlert 语义对话框；AX `common.confirmDialog`）
    @State private var deleteTarget: LibraryViewModel.Item?
    @State private var editingRecordedAtID: String?
    @State private var recordedAtDraft = Date()

    var body: some View {
        VStack(spacing: 0) {
            pageHeader
            Group {
                if viewModel.isEmpty && !viewModel.isScanning {
                    libraryEmptyState
                } else {
                    libraryContent
                }
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        }
        .onAppear { viewModel.refresh() }
        .onChange(of: appModel.syncGeneration) { viewModel.refresh() }
        .onChange(of: viewModel.selectedID) { editingRecordedAtID = nil }
        .overlay {
            if let target = deleteTarget {
                deleteDialog(target)
            }
        }
    }

    // MARK: - 页头（§2.1 骨架：标题 + 副标题，左对齐）

    private var pageHeader: some View {
        VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
            Text("录音库")
                .font(DesignTokens.FontToken.pageTitle)
            Text("已同步录音的播放、转写与 AI 纪要（全部本地保存）")
                .font(DesignTokens.FontToken.control)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(.horizontal, DesignTokens.Space.s5)
        .padding(.vertical, DesignTokens.Space.s4)
        .accessibilityIdentifier("library.pageHeader")
    }

    // MARK: - 空态（原型 library-empty：卡片 + 聚簇 +【前往设备同步】）

    private var libraryEmptyState: some View {
        DSPanel {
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
            .frame(maxWidth: .infinity, minHeight: DesignTokens.Layout.emptyCardMinHeight)
        }
        .padding(.horizontal, DesignTokens.Space.s5)
    }

    // MARK: - 两栏内容

    private var libraryContent: some View {
        HStack(alignment: .top, spacing: DesignTokens.Space.s4) {
            recordingList
            Divider()
            Group {
                if viewModel.selectedID == nil {
                    ScrollView {
                        detailArea
                            .frame(maxWidth: .infinity, alignment: .topLeading)
                            .padding(DesignTokens.Space.s4)
                    }
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                } else {
                    detailArea
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                }
            }
        }
        .padding(.horizontal, DesignTokens.Space.s5)
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
    }

    /// 左栏：排序标注 + 列表（列宽 280，规格见 DESIGN_SYSTEM §2 库列表行）
    private var recordingList: some View {
        VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
            HStack {
                Text("录音 \(viewModel.sortedItems.count) 条")
                    .accessibilityIdentifier("library.recordingCount")
                Spacer()
                Text("按录制时间 新→旧")
                    .accessibilityIdentifier("library.sortHint")
            }
            .font(DesignTokens.FontToken.control)
            .foregroundStyle(DesignTokens.ColorToken.textSecondary)
            .padding(.horizontal, DesignTokens.Space.s2)

            ScrollView {
                LazyVStack(spacing: DesignTokens.Space.s2) {
                    ForEach(viewModel.sortedItems) { item in
                        LibraryRowView(
                            item: item,
                            isSelected: viewModel.selectedID == item.id,
                            transcriptionState: viewModel.selectedID == item.id ? viewModel.transcriptionState : nil,
                            onSelect: { viewModel.select(item.id) }
                        )
                    }
                }
            }
            .accessibilityElement(children: .contain)
            .accessibilityIdentifier("library.recordingTable")
        }
        .frame(width: DesignTokens.Layout.listWidth)
        .frame(maxHeight: .infinity, alignment: .topLeading)
    }

    /// 右栏：未选择态 / 详情占位
    @ViewBuilder
    private var detailArea: some View {
        if viewModel.selectedID == nil {
            DSPanel {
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
                .frame(maxWidth: .infinity, minHeight: DesignTokens.Layout.emptyCardMinHeight)
            }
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

    // MARK: - 删除确认（自绘 NSAlert 语义：取消默认聚焦）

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

/// 列表行（DESIGN_SYSTEM §2 库列表行；自绘 hover 态按 §2.2）。
private struct LibraryRowView: View {
    let item: LibraryViewModel.Item
    let isSelected: Bool
    let transcriptionState: LibraryViewModel.TranscriptionState?
    let onSelect: () -> Void

    @State private var isHovered = false

    var body: some View {
        Button(action: onSelect) {
            HStack(alignment: .center, spacing: DesignTokens.Space.s2) {
                VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                    Text(item.meta.title)
                        .font(DesignTokens.FontToken.groupTitle)
                        .foregroundStyle(DesignTokens.ColorToken.textPrimary)
                        .lineLimit(1)
                        .truncationMode(.tail)
                        .accessibilityIdentifier("library.recordingTable.row.\(item.id).title")
                    Text(metaLine)
                        .font(DesignTokens.FontToken.caption)
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                        .accessibilityIdentifier("library.recordingTable.row.\(item.id).meta")
                }
                Spacer(minLength: 0)
                VStack(alignment: .trailing, spacing: DesignTokens.Space.s1) {
                    DSBadge(text: transcodeBadgeText, kind: transcodeBadgeKind,
                            accessibilityID: "library.recordingTable.row.\(item.id).transcodeBadge")
                    DSBadge(text: transcribeBadgeText, kind: transcribeBadgeKind,
                            accessibilityID: "library.recordingTable.row.\(item.id).transcribeBadge")
                }
            }
            .padding(.horizontal, DesignTokens.Space.s3)
            .padding(.vertical, DesignTokens.Space.s3 - 2)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .background(
            isSelected ? DesignTokens.ColorToken.accentSoft : (isHovered ? DesignTokens.ColorToken.fillHover : DesignTokens.ColorToken.surfaceCard),
            in: RoundedRectangle(cornerRadius: 8)
        )
        .overlay(
            RoundedRectangle(cornerRadius: 8)
                .strokeBorder(
                    isSelected ? DesignTokens.ColorToken.accent : (isHovered ? DesignTokens.ColorToken.accent.opacity(DesignTokens.Opacity.borderMuted) : DesignTokens.ColorToken.separator.opacity(0.6)),
                    lineWidth: 1
                )
        )
        .shadow(color: isSelected ? DesignTokens.ColorToken.accent.opacity(0.3) : .clear, radius: 1)
        .onHover { isHovered = $0 }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("library.recordingTable.row.\(item.id)")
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

    private var transcodeBadgeKind: DSBadgeKind {
        switch item.transcode {
        case .ready: .success
        case .running: .accent
        case .pending: .neutral
        case .failed: .danger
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

    private var transcribeBadgeKind: DSBadgeKind {
        if let transcriptionState {
            switch transcriptionState {
            case .preparing, .running: return .accent
            case .completed: return .success
            case .failed: return .danger
            case .idle, .cancelled: break
            }
        }
        switch item.meta.transcribe.status {
        case "done": return .success
        case "running": return .accent
        case "failed": return .danger
        default: return .neutral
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
