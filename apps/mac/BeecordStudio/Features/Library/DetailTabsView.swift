import BuzzLinkTranscription
import SwiftUI

struct DetailTabsView: View {
    @Binding var selection: String

    private let items = [
        DSTabItem(id: "transcript", title: "转写"),
        DSTabItem(id: "summary", title: "AI 纪要")
    ]

    var body: some View {
        DSTabs(items: items, selection: $selection, accessibilityPrefix: "library.detailTabs")
            .accessibilityElement(children: .contain)
            .accessibilityIdentifier("library.detailTabs")
    }
}

struct DetailTabContent: View {
    let selection: String
    let viewModel: LibraryViewModel

    @State private var showingCloudConsent = false
    @State private var useCloudAfterConsent = false

    var body: some View {
        VStack(alignment: .leading, spacing: DesignTokens.Space.s3) {
            switch selection {
            case "transcript":
                transcriptionContent
            default:
                placeholder(
                    message: "生成会议纪要需要已配置的 AI 端点与完成转写",
                    buttonTitle: "生成纪要",
                    tooltip: "P1 可用（T10 AI 纪要）"
                )
            }
        }
        .frame(maxWidth: DesignTokens.Layout.transcriptMaxWidth, alignment: .leading)
        .frame(maxWidth: .infinity, alignment: .center)
        .padding(DesignTokens.Space.s4)
        .animation(.easeOut(duration: DesignTokens.Motion.micro), value: selection)
        .alert("允许将录音上传到云端转写？", isPresented: $showingCloudConsent) {
            Button("允许上传", role: .destructive) {
                if useCloudAfterConsent {
                    viewModel.transcriptionController.settings.setTranscriptionProvider(.cloud)
                    useCloudAfterConsent = false
                }
                startTranscription()
            }
            .accessibilityIdentifier("library.transcript.cloudConsent.allow")
            Button("取消", role: .cancel) {
                useCloudAfterConsent = false
            }
            .accessibilityIdentifier("library.transcript.cloudConsent.cancel")
        } message: {
            Text("完整音频将发送到你配置的 OpenAI 兼容端点。云端 Provider 可能保留数据；本地模型不会自动作为回退。")
        }
    }

    private var transcriptionContent: some View {
        Group {
            switch viewModel.transcriptionState {
            case .idle:
                idleContent
            case .preparing:
                DetailStateContainer {
                    HStack(spacing: DesignTokens.Space.s2) {
                        ProgressView().controlSize(.small)
                        Text("正在准备转写…")
                            .font(DesignTokens.FontToken.body)
                            .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    }
                    .frame(maxWidth: .infinity, minHeight: DesignTokens.Layout.detailStateMinHeight)
                    .accessibilityIdentifier("library.transcript.preparing")
                }
            case .running(let progress, let segments):
                DetailStateContainer {
                    VStack(alignment: .leading, spacing: DesignTokens.Space.s3) {
                        ProgressView(value: progress.fraction) {
                            Text("正在转写… 已处理 \(formatTimestamp(progress.processedDurationMs)) / \(formatTimestamp(progress.totalDurationMs))")
                                .font(DesignTokens.FontToken.control)
                        }
                        .accessibilityIdentifier("library.transcript.progress")
                        if !segments.isEmpty {
                            DSTranscriptList(segments: segments, formatTimestamp: formatTimestamp)
                        }
                        DSButton(title: "取消转写", style: .secondary, accessibilityID: "library.transcript.cancelButton") {
                            Task { await viewModel.cancelTranscription() }
                        }
                        .fixedSize()
                    }
                }
            case .completed(let document):
                DetailStateContainer {
                    VStack(alignment: .leading, spacing: DesignTokens.Space.s3) {
                        Text("\(document.provenance.modelID) · \(document.provenance.modelRevision ?? "")")
                            .font(DesignTokens.FontToken.caption)
                            .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                        if document.segments.isEmpty {
                            Text("没有识别到语音内容")
                                .font(DesignTokens.FontToken.body)
                                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                        } else {
                            DSTranscriptList(segments: document.segments, formatTimestamp: formatTimestamp)
                        }
                        DSButton(title: "重新转写", style: .secondary, accessibilityID: "library.transcript.restartButton") {
                            startTranscription()
                        }
                        .fixedSize()
                    }
                }
            case .failed(let message):
                DetailStateContainer {
                    VStack(spacing: DesignTokens.Space.s3) {
                        Text(message)
                            .font(DesignTokens.FontToken.body)
                            .foregroundStyle(DesignTokens.ColorToken.stateDanger)
                        DSButton(title: "重试", style: .primary, accessibilityID: "library.transcript.retryButton") {
                            viewModel.retryTranscription(id: viewModel.selectedItem?.id ?? "")
                        }
                        .fixedSize()
                    }
                    .frame(maxWidth: .infinity, minHeight: DesignTokens.Layout.detailStateMinHeight)
                }
            case .cancelled:
                DetailStateContainer {
                    VStack(spacing: DesignTokens.Space.s3) {
                        Text("已取消，已完成的分段已保留")
                            .font(DesignTokens.FontToken.body)
                            .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                        DSButton(title: "继续转写", style: .primary, accessibilityID: "library.transcript.resumeButton") {
                            startTranscription()
                        }
                        .fixedSize()
                    }
                    .frame(maxWidth: .infinity, minHeight: DesignTokens.Layout.detailStateMinHeight)
                }
            }
        }
    }

    private var idleContent: some View {
        Group {
            if viewModel.transcriptionController.settings.transcriptionProvider == .local,
               case .downloading(let progress) = viewModel.transcriptionController.modelState {
                DetailStateContainer {
                    VStack(spacing: DesignTokens.Space.s3) {
                        Text("正在下载本地转写模型…")
                            .font(DesignTokens.FontToken.body)
                        ProgressView(value: progress)
                            .accessibilityIdentifier("library.transcript.downloadProgress")
                        Text("已下载 \(Int(progress * 100))% · 可暂停后继续")
                            .font(DesignTokens.FontToken.caption)
                            .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                        DSButton(title: "暂停下载", style: .secondary, accessibilityID: "library.transcript.pauseDownloadButton") {
                            viewModel.transcriptionController.pauseDownload()
                        }
                        .fixedSize()
                    }
                    .frame(maxWidth: .infinity, minHeight: DesignTokens.Layout.detailStateMinHeight)
                }
            } else if viewModel.transcriptionController.settings.transcriptionProvider == .local,
                      viewModel.transcriptionController.modelState != .ready {
                DetailStateContainer {
                    VStack(spacing: DesignTokens.Space.s3) {
                        Text("尚未安装本地转写模型")
                            .font(DesignTokens.FontToken.body)
                        Text("FireRedASR2-AED + 标点恢复 · 约 1.31GB · 下载后内容不出本机")
                            .font(DesignTokens.FontToken.caption)
                            .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                        HStack(spacing: DesignTokens.Space.s2) {
                            DSButton(title: "下载模型", style: .primary, isEnabled: !viewModel.transcriptionController.isBusy,
                                     accessibilityID: "library.transcript.downloadButton") {
                                Task { await viewModel.transcriptionController.downloadModels() }
                            }
                            .fixedSize()
                            DSButton(title: "使用云端…", style: .secondary, accessibilityID: "library.transcript.useCloudButton") {
                                useCloudAfterConsent = true
                                showingCloudConsent = true
                            }
                            .fixedSize()
                        }
                    }
                    .frame(maxWidth: .infinity, minHeight: DesignTokens.Layout.detailStateMinHeight)
                }
            } else if viewModel.transcriptionController.settings.transcriptionProvider == .local {
                DetailStateContainer {
                    VStack(spacing: DesignTokens.Space.s3) {
                        DSIcon(systemName: "waveform", size: DesignTokens.Metrics.emptyIcon,
                               color: DesignTokens.ColorToken.textTertiary)
                        Text("FireRedASR2-AED 已就绪")
                            .font(DesignTokens.FontToken.emptyStateTitle)
                        Text("本地处理 · 自动标点 · 内容不出本机")
                            .font(DesignTokens.FontToken.caption)
                            .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                        HStack(spacing: DesignTokens.Space.s2) {
                            DSButton(title: "开始转写", style: .primary, accessibilityID: "library.transcript.startButton") {
                                startTranscription()
                            }
                            .fixedSize()
                            DSButton(title: "使用云端…", style: .secondary, accessibilityID: "library.transcript.useCloudButton") {
                                useCloudAfterConsent = true
                                showingCloudConsent = true
                            }
                            .fixedSize()
                        }
                    }
                    .frame(maxWidth: .infinity, minHeight: DesignTokens.Layout.detailStateMinHeight)
                }
            } else {
                DetailStateContainer {
                    VStack(spacing: DesignTokens.Space.s3) {
                        Text("转写内容只保存在此 Mac")
                            .font(DesignTokens.FontToken.body)
                            .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                        DSButton(title: "开始转写", style: .primary, accessibilityID: "library.transcript.startButton") {
                            showingCloudConsent = true
                        }
                        .fixedSize()
                    }
                    .frame(maxWidth: .infinity, minHeight: DesignTokens.Layout.detailStateMinHeight)
                }
            }
        }
    }

    private func startTranscription() {
        guard let id = viewModel.selectedItem?.id else { return }
        viewModel.startTranscription(id: id)
    }

    private func formatTimestamp(_ milliseconds: UInt32) -> String {
        let seconds = Int(milliseconds / 1_000)
        return String(format: "%02d:%02d", seconds / 60, seconds % 60)
    }

    private func placeholder(message: String, buttonTitle: String, tooltip: String) -> some View {
        DetailStateContainer {
            VStack(spacing: DesignTokens.Space.s3) {
                Text(message)
                    .font(DesignTokens.FontToken.body)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                DSButton(title: buttonTitle, style: .primary, isEnabled: false) {}
                    .fixedSize()
                    .help(tooltip)
            }
            .frame(maxWidth: .infinity, minHeight: DesignTokens.Layout.detailStateMinHeight)
        }
    }
}

private struct DetailStateContainer<Content: View>: View {
    @ViewBuilder let content: Content

    var body: some View {
        content
            .frame(maxWidth: .infinity, alignment: .center)
    }
}

struct DSTranscriptList: View {
    let segments: [TranscriptSegment]
    let formatTimestamp: (UInt32) -> String

    var body: some View {
        LazyVStack(alignment: .leading, spacing: DesignTokens.Space.s2) {
            ForEach(segments, id: \.id) { segment in
                HStack(alignment: .firstTextBaseline, spacing: DesignTokens.Space.s3) {
                    Text(formatTimestamp(segment.startMs))
                        .font(DesignTokens.FontToken.caption.monospacedDigit())
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                        .frame(width: DesignTokens.Layout.transcriptTimeWidth, alignment: .leading)
                    Text(segment.text)
                        .font(DesignTokens.FontToken.body)
                        .textSelection(.enabled)
                        .fixedSize(horizontal: false, vertical: true)
                }
                .accessibilityIdentifier("library.transcript.segment.\(segment.id)")
            }
        }
    }
}
