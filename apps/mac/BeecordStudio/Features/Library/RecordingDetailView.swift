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

    var body: some View {
        VStack(spacing: 0) {
            header
            if item.transcode == .ready {
                playerPanel
            } else {
                playerPlaceholder
                    .padding(.horizontal, DesignTokens.Space.s4)
                    .padding(.vertical, DesignTokens.Space.s2)
            }
            DetailTabsView(selection: $selectedTab)
                .padding(.vertical, DesignTokens.Space.s2)
            ScrollView {
                VStack(spacing: DesignTokens.Space.s3) {
                    DetailTabContent(selection: selectedTab, viewModel: viewModel)
                    metadataDisclosure
                }
                .padding(.horizontal, DesignTokens.Space.s4)
                .padding(.bottom, DesignTokens.Space.s4)
            }
            .accessibilityIdentifier("library.detailScrollView")
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        .background(DesignTokens.ColorToken.surfaceCard2)
        .onAppear { showsMetadata = expandsMetadataByDefault }
        .onChange(of: item.id) { _, _ in showsMetadata = expandsMetadataByDefault }
    }

    private var header: some View {
        HStack(alignment: .top, spacing: DesignTokens.Space.s3) {
            VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                RenameField(
                    initial: item.meta.title,
                    onCommit: { viewModel.rename(id: item.id, title: $0) },
                    onCancel: {}
                )
                .id(item.id)
                .accessibilityIdentifier("library.renameField")
                Text(headerMeta)
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .lineLimit(1)
            }
            Spacer(minLength: 0)
            DetailActionsView(
                itemID: item.id,
                directoryURL: viewModel.libraryRoot
                    .appendingPathComponent("Library")
                    .appendingPathComponent(item.id, isDirectory: true),
                onDelete: { deleteTarget = item },
                onReveal: { viewModel.revealInFinder(id: item.id) },
                onExported: { result in
                    switch result {
                    case .success:
                        appModel.showToast(ToastMessage(kind: .info, text: "已导出"))
                    case .failure(let error):
                        appModel.showToast(ToastMessage(kind: .error, text: "导出失败：\(error.localizedDescription)"))
                    }
                }
            )
            .frame(width: 244)
        }
        .padding(.horizontal, DesignTokens.Space.s5)
        .padding(.vertical, DesignTokens.Space.s3)
        .background(DesignTokens.ColorToken.surfaceCard)
    }

    private var playerPanel: some View {
        DSPanel {
            VStack(spacing: DesignTokens.Space.s2) {
                WaveformView(
                    pyramid: viewModel.waveformPyramid,
                    viewport: viewModel.waveformViewport,
                    position: viewModel.playerProgress.position,
                    progress: viewModel.playerProgress.fraction,
                    isPlaying: viewModel.playerProgress.isPlaying,
                    rate: Double(viewModel.playerRate),
                    durationText: FileTableView.durationText(item.meta.durationMs),
                    onSeekTime: { time in Task { await viewModel.seek(to: time) } },
                    onZoom: { factor, fraction in
                        viewModel.zoomWaveform(by: factor, anchorFraction: fraction)
                    },
                    onSetRange: { start, end in
                        viewModel.setWaveformRange(start, end)
                    },
                    onOverviewCenter: { viewModel.centerWaveformOverview(at: $0) },
                    onReset: { viewModel.resetWaveformViewport() },
                    onFollowToggle: { viewModel.setWaveformFollowsPlayhead($0) }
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
        }
        .padding(.horizontal, DesignTokens.Space.s4)
        .padding(.vertical, DesignTokens.Space.s2)
    }

    private var playerPlaceholder: some View {
        DSPanel {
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
                    DSButton(title: "重试", style: .secondary, accessibilityID: "library.retryTranscodeButton") {
                        viewModel.retryTranscode(id: item.id)
                    }
                    .fixedSize()
                }
            }
            .frame(maxWidth: .infinity, minHeight: 56)
        }
    }

    private var metadataDisclosure: some View {
        DisclosureGroup(isExpanded: $showsMetadata) {
            VStack(alignment: .leading, spacing: DesignTokens.Space.s3) {
                DSMetadataList(items: [
                    .init(title: "来源", value: item.meta.source.deviceName.isEmpty ? "—" : item.meta.source.deviceName),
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
            .padding(.top, DesignTokens.Space.s2)
        } label: {
            HStack {
                Text("录音信息与时间")
                    .font(DesignTokens.FontToken.control)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                Spacer()
            }
        }
        .font(DesignTokens.FontToken.control)
        .accessibilityIdentifier("library.metadataDisclosure")
        .padding(DesignTokens.Space.s3)
        .background(DesignTokens.ColorToken.surfaceCard, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.panel))
        .overlay(
            RoundedRectangle(cornerRadius: DesignTokens.Radius.panel)
                .strokeBorder(DesignTokens.ColorToken.separator, lineWidth: 1)
        )
    }

    private var expandsMetadataByDefault: Bool {
        item.meta.recordedAt == nil || item.meta.recordedAtSource == .manual
    }

    private var headerMeta: String {
        let recorded = item.meta.recordedAt.map { Self.dateText($0, utcOffsetMin: item.meta.recordedAtUtcOffsetMin) } ?? "录制时间未知"
        return "\(recorded) · \(FileTableView.durationText(item.meta.durationMs)) · \(item.meta.source.deviceName)"
    }

    private static func timeText(_ seconds: TimeInterval) -> String {
        let total = max(0, Int(seconds.rounded()))
        return String(format: "%d:%02d", total / 60, total % 60)
    }

    private static func dateText(_ date: Date, utcOffsetMin: Int? = nil) -> String {
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        if let utcOffsetMin, let zone = TimeZone(secondsFromGMT: utcOffsetMin * 60) {
            formatter.timeZone = zone
        }
        formatter.dateFormat = "yyyy-MM-dd HH:mm"
        return formatter.string(from: date)
    }
}
