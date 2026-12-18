import BuzzLinkSync
import SwiftUI

struct RecordingDetailView: View {
    let item: LibraryViewModel.Item
    let viewModel: LibraryViewModel
    let appModel: AppModel
    @Binding var deleteTarget: LibraryViewModel.Item?
    @Binding var editingRecordedAtID: String?
    @Binding var recordedAtDraft: Date

    @State private var selectedTab = "transcript"
    @State private var showsMetadata = false

    private var recordingDirectoryURL: URL {
        viewModel.libraryRoot
            .appendingPathComponent("Library")
            .appendingPathComponent(item.id, isDirectory: true)
    }

    private func exportResult(_ result: Result<Void, Error>) {
        switch result {
        case .success:
            appModel.showToast(ToastMessage(kind: .info, text: "已导出"))
        case .failure(let error):
            appModel.showToast(ToastMessage(kind: .error, text: "导出失败：\(error.localizedDescription)"))
        }
    }

    var body: some View {
        VStack(spacing: 0) {
            header
            metadataSummary
            if item.transcode == .ready {
                playerPanel
            } else {
                playerPlaceholder
            }
            DetailTabsView(selection: $selectedTab)
                .padding(.top, DesignTokens.Space.s3)
                .padding(.leading, DesignTokens.Space.s5)
                .frame(maxWidth: .infinity, alignment: .leading)
            GeometryReader { geometry in
                ScrollView {
                    VStack(spacing: 0) {
                        DetailTabContent(selection: selectedTab, viewModel: viewModel)
                            .padding(.top, DesignTokens.Space.s2)
                        Spacer(minLength: DesignTokens.Space.s4)
                        metadataDisclosure
                    }
                    .frame(minHeight: geometry.size.height)
                }
                .accessibilityIdentifier("library.detailScrollView")
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        .background(DesignTokens.ColorToken.surfaceWindow)
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("library.detail")
        .onAppear { showsMetadata = expandsMetadataByDefault }
        .onChange(of: item.id) { _, _ in showsMetadata = expandsMetadataByDefault }
    }

    private var header: some View {
        ZStack {
            Color.clear
                .frame(maxWidth: .infinity)
                .frame(height: DesignTokens.Layout.libraryTitleBarHeight)
                .accessibilityElement()
                .accessibilityAddTraits(.isHeader)
                .accessibilityLabel("录音详情顶栏")
                .accessibilityIdentifier("library.detailHeader")
            HStack(spacing: DesignTokens.Space.s3) {
                RenameField(
                    initial: item.meta.title,
                    onCommit: { viewModel.rename(id: item.id, title: $0) },
                    onCancel: {}
                )
                .id(item.id)
                .accessibilityIdentifier("library.renameField")
                .lineLimit(1)
                .layoutPriority(1)
                Spacer(minLength: DesignTokens.Space.s2)
                DetailActionsView(
                    meta: item.meta,
                    canExportTranscript: viewModel.canExportTranscript(for: item.id),
                    onDelete: { if !viewModel.isDeleting { deleteTarget = item } },
                    onReveal: { viewModel.revealInFinder(id: item.id) },
                    onExportAudio: { format, destination in
                        viewModel.exportAudio(
                            meta: item.meta,
                            directoryURL: recordingDirectoryURL,
                            format: format,
                            destination: destination,
                            onExported: exportResult
                        )
                    },
                    onExportTranscript: { destination in
                        viewModel.exportTranscript(
                            meta: item.meta,
                            directoryURL: recordingDirectoryURL,
                            destination: destination,
                            onExported: exportResult
                        )
                    }
                )
                .fixedSize()
            }
            .padding(.horizontal, DesignTokens.Space.s5)
        }
        .frame(height: DesignTokens.Layout.libraryTitleBarHeight)
        .accessibilityElement(children: .contain)
    }

    private var metadataSummary: some View {
        Text("\(recordedAtSummary) · \(FileTableView.durationText(item.meta.durationMs)) · \(sourceSummary)")
            .font(DesignTokens.FontToken.control)
            .foregroundStyle(DesignTokens.ColorToken.textSecondary)
            .lineLimit(1)
            .truncationMode(.tail)
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(.horizontal, DesignTokens.Space.s5)
            .padding(.top, DesignTokens.Space.s4)
            .padding(.bottom, DesignTokens.Space.s3)
            .accessibilityIdentifier("library.detailMetadataSummary")
    }

    private var playerPanel: some View {
        VStack(spacing: DesignTokens.Space.s1) {
            WaveformView(
                viewport: viewModel.waveformViewport,
                columns: viewModel.waveformColumns,
                position: viewModel.playerProgress.position,
                progress: viewModel.playerProgress.fraction,
                isPlaying: viewModel.playerProgress.isPlaying,
                rate: Double(viewModel.playerRate),
                onSeekTime: { time in Task { await viewModel.seek(to: time) } },
                onZoom: { factor in viewModel.zoomWaveform(by: factor) },
                onReset: { viewModel.resetWaveformViewport() }
            )
            PlayerBarView(
                isPlaying: viewModel.playerProgress.isPlaying,
                fraction: viewModel.playerProgress.fraction,
                positionText: Self.timeText(viewModel.playerProgress.position),
                durationText: Self.timeText(viewModel.playerProgress.duration),
                rate: viewModel.playerRate,
                onTogglePlay: { Task { await viewModel.togglePlay() } },
                onSkipBack: { Task { await viewModel.skip(by: -15) } },
                onSkipForward: { Task { await viewModel.skip(by: 15) } },
                onCycleRate: { Task { await viewModel.cycleRate() } },
                onSeek: { fraction in
                    Task { await viewModel.seek(fraction: fraction) }
                }
            )
        }
        .padding(.horizontal, DesignTokens.Space.s5)
        .padding(.bottom, DesignTokens.Space.s1)
    }

    private var playerPlaceholder: some View {
        HStack(spacing: DesignTokens.Space.s2) {
            switch item.transcode {
            case .ready:
                EmptyView()
            case .running, .pending:
                ProgressView().controlSize(.small)
                Text(item.transcode == .running ? "转码中，稍后即可播放…" : "排队等待转码…")
                    .font(DesignTokens.FontToken.control)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
            case .failed(let message):
                DSIcon(systemName: "exclamationmark.circle.fill", color: DesignTokens.ColorToken.stateDanger)
                Text("转码失败：\(message)")
                    .font(DesignTokens.FontToken.control)
                    .foregroundStyle(DesignTokens.ColorToken.stateDanger)
                    .lineLimit(2)
                DSButton(title: "重试", style: .secondary, accessibilityID: "library.retryTranscodeButton") {
                    viewModel.retryTranscode(id: item.id)
                }
                .fixedSize()
            }
        }
        .frame(maxWidth: .infinity, minHeight: DesignTokens.Layout.waveformHeight)
        .padding(.horizontal, DesignTokens.Space.s5)
        .overlay(alignment: .bottom) {
            Divider().padding(.horizontal, DesignTokens.Space.s5)
        }
    }

    private var metadataDisclosure: some View {
        DisclosureGroup(isExpanded: $showsMetadata) {
            VStack(alignment: .leading, spacing: DesignTokens.Space.s3) {
                DSMetadataList(items: [
                    .init(title: "来源", value: sourceSummary),
                    .init(title: "时长", value: FileTableView.durationText(item.meta.durationMs)),
                    .init(title: "大小", value: ByteCountFormatter.string(fromByteCount: Int64(item.meta.sizeBytes), countStyle: .binary)),
                    .init(title: "格式", value: "\(item.meta.format) · \(item.meta.sampleRate / 1000) kHz")
                ])
                Divider()
                RecordingTimeCard(
                    meta: item.meta,
                    isEditing: editingRecordedAtID == item.id,
                    draft: $recordedAtDraft,
                    onEdit: {
                        recordedAtDraft = item.meta.recordedAt ?? Date()
                        editingRecordedAtID = item.id
                    },
                    onSave: {
                        viewModel.updateRecordedAt(id: item.id, date: recordedAtDraft)
                        editingRecordedAtID = nil
                    },
                    onCancel: { editingRecordedAtID = nil }
                )
            }
            .padding(.top, DesignTokens.Space.s3)
        } label: {
            HStack {
                Text("录音信息与时间")
                    .font(DesignTokens.FontToken.control)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                Spacer()
            }
            .accessibilityIdentifier("library.metadataDisclosure")
        }
        .font(DesignTokens.FontToken.control)
        .padding(.horizontal, DesignTokens.Space.s5)
        .padding(.vertical, DesignTokens.Space.s3)
        .overlay(alignment: .top) {
            Divider().padding(.horizontal, DesignTokens.Space.s5)
        }
    }

    private var recordedAtSummary: String {
        guard let date = item.meta.recordedAt else { return "录制时间未知" }
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "zh_CN")
        if let offset = item.meta.recordedAtUtcOffsetMin,
           let zone = TimeZone(secondsFromGMT: offset * 60) {
            formatter.timeZone = zone
        }
        formatter.dateFormat = "yyyy年M月d日 HH:mm"
        return formatter.string(from: date)
    }

    private var sourceSummary: String {
        item.meta.source.deviceName.isEmpty ? "本机录制" : item.meta.source.deviceName
    }

    private var expandsMetadataByDefault: Bool {
        item.meta.recordedAt == nil || item.meta.recordedAtSource == .manual
    }

    private static func timeText(_ seconds: TimeInterval) -> String {
        let total = max(0, Int(seconds.rounded()))
        return String(format: "%d:%02d", total / 60, total % 60)
    }
}
