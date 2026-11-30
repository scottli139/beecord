import BuzzLinkTranscription
import SwiftUI

/// 详情内 Tab（prototype v0.3 / P0-5 定稿）：原型为**下划线页签**（accent 2px 下划线 +
/// active 加重），非胶囊分段；自绘控件按 §2.2 补 hover（fill.hover）。
struct DetailTabsView: View {
    private enum Tab: String, CaseIterable, Identifiable {
        case transcript = "转写"
        case summary = "AI 纪要"
        var id: String { rawValue }
    }

    @State private var selection: Tab = .transcript
    @State private var hovered: Tab?
    @State private var showingCloudConsent = false
    @State private var useCloudAfterConsent = false

    var viewModel: LibraryViewModel

    var body: some View {
        VStack(spacing: DesignTokens.Space.s3) {
            HStack(spacing: DesignTokens.Space.s1) {
                ForEach(Tab.allCases) { tab in
                    tabButton(tab)
                }
                Spacer()
            }
            .overlay(alignment: .bottom) {
                Divider()  // 页签底线（原型 .tabs border-bottom）
            }

            switch selection {
            case .transcript:
                transcriptionContent
            case .summary:
                // P0-5 终稿：纪要为 P1（T10），占位引导
                placeholder(
                    message: "生成会议纪要需要已配置的 AI 端点与完成转写",
                    buttonTitle: "生成纪要",
                    tooltip: "P1 可用（T10 AI 纪要）"
                )
            }
        }
        .animation(.easeOut(duration: DesignTokens.Motion.micro), value: selection)
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("library.detailTabs")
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

    private func tabButton(_ tab: Tab) -> some View {
        let isActive = selection == tab
        return Button {
            selection = tab
        } label: {
            Text(tab.rawValue)
                .font(DesignTokens.FontToken.body)
                .fontWeight(isActive ? .semibold : .regular)
                .foregroundStyle(isActive ? Color.accentColor : DesignTokens.ColorToken.textSecondary)
                .padding(.horizontal, DesignTokens.Space.s3)   // 原型 padding 6×14 → 就近刻度 8×12
                .padding(.vertical, DesignTokens.Space.s2)
                .frame(maxWidth: .infinity, alignment: .leading)
                .contentShape(Rectangle())
                .overlay(alignment: .bottom) {
                    if isActive {
                        Color.accentColor.frame(height: 2)  // 原型 border-bottom 2px accent
                    }
                }
        }
        .buttonStyle(.plain)
        .background {
            if hovered == tab {
                Color(.labelColor).opacity(0.05)  // §2.2 fill.hover（深浅自适应）
            }
        }
        .onHover { hovering in
            hovered = hovering ? tab : nil
        }
        .accessibilityAddTraits(isActive ? [.isSelected] : [])
    }

    private var transcriptionContent: some View {
        Group {
            switch viewModel.transcriptionState {
            case .idle:
                idleContent
            case .preparing:
                VStack(spacing: DesignTokens.Space.s3) {
                    ProgressView("正在准备转写…")
                        .accessibilityIdentifier("library.transcript.preparing")
                }
                .frame(maxWidth: .infinity)
                .padding(.vertical, DesignTokens.Space.s6)
            case .running(let progress, let segments):
                VStack(alignment: .leading, spacing: DesignTokens.Space.s3) {
                    ProgressView(value: progress.fraction) {
                        Text("正在转写… 已处理 \(formatTimestamp(progress.processedDurationMs)) / \(formatTimestamp(progress.totalDurationMs))")
                    }
                    .accessibilityIdentifier("library.transcript.progress")
                    if !segments.isEmpty {
                        segmentList(segments)
                    }
                    Button("取消转写") {
                        Task { await viewModel.cancelTranscription() }
                    }
                    .accessibilityIdentifier("library.transcript.cancelButton")
                }
            case .completed(let document):
                VStack(alignment: .leading, spacing: DesignTokens.Space.s3) {
                    Text("\(document.provenance.modelID) · \(document.provenance.modelRevision ?? "")")
                        .font(DesignTokens.FontToken.caption)
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    if document.segments.isEmpty {
                        Text("没有识别到语音内容")
                            .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    } else {
                        segmentList(document.segments)
                    }
                    Button("重新转写") {
                        startTranscription()
                    }
                    .accessibilityIdentifier("library.transcript.restartButton")
                }
            case .failed(let message):
                VStack(spacing: DesignTokens.Space.s3) {
                    Text(message)
                        .foregroundStyle(DesignTokens.ColorToken.stateDanger)
                    Button("重试") {
                        viewModel.retryTranscription(id: viewModel.selectedItem?.id ?? "")
                    }
                    .accessibilityIdentifier("library.transcript.retryButton")
                }
                .frame(maxWidth: .infinity)
                .padding(.vertical, DesignTokens.Space.s6)
            case .cancelled:
                VStack(spacing: DesignTokens.Space.s3) {
                    Text("已取消，已完成的分段已保留")
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    Button("继续转写") {
                        startTranscription()
                    }
                    .accessibilityIdentifier("library.transcript.resumeButton")
                }
                .frame(maxWidth: .infinity)
                .padding(.vertical, DesignTokens.Space.s6)
            }
        }
    }

    private var idleContent: some View {
        Group {
            if viewModel.transcriptionController.settings.transcriptionProvider == .local,
               case .downloading(let progress) = viewModel.transcriptionController.modelState {
                VStack(spacing: DesignTokens.Space.s3) {
                    Text("正在下载 FireRedASR2-AED…")
                    ProgressView(value: progress)
                        .accessibilityIdentifier("library.transcript.downloadProgress")
                    Text("已下载 \(Int(progress * 100))% · 可暂停后继续")
                        .font(DesignTokens.FontToken.caption)
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    Button("暂停下载") {
                        viewModel.transcriptionController.pauseDownload()
                    }
                    .accessibilityIdentifier("library.transcript.pauseDownloadButton")
                }
            } else if viewModel.transcriptionController.settings.transcriptionProvider == .local,
                      viewModel.transcriptionController.modelState != .ready {
                VStack(spacing: DesignTokens.Space.s3) {
                    Text("尚未安装本地转写模型")
                    Text("FireRedASR2-AED INT8 + 标点恢复 · 约 1.31GB · 下载后内容不出本机")
                        .font(DesignTokens.FontToken.caption)
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    HStack(spacing: DesignTokens.Space.s2) {
                        Button("下载模型") {
                            Task { await viewModel.transcriptionController.downloadModels() }
                        }
                        .disabled(viewModel.transcriptionController.isBusy)
                        .accessibilityIdentifier("library.transcript.downloadButton")
                        Button("使用云端…") {
                            useCloudAfterConsent = true
                            showingCloudConsent = true
                        }
                        .accessibilityIdentifier("library.transcript.useCloudButton")
                    }
                }
            } else if viewModel.transcriptionController.settings.transcriptionProvider == .local {
                VStack(spacing: DesignTokens.Space.s3) {
                    Text("FireRedASR2-AED 已就绪")
                    Text("本地处理 · 内容不出本机")
                        .font(DesignTokens.FontToken.caption)
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    HStack(spacing: DesignTokens.Space.s2) {
                        Button("开始转写") {
                            startTranscription()
                        }
                        .accessibilityIdentifier("library.transcript.startButton")
                        Button("使用云端…") {
                            useCloudAfterConsent = true
                            showingCloudConsent = true
                        }
                        .accessibilityIdentifier("library.transcript.useCloudButton")
                    }
                }
            } else {
                VStack(spacing: DesignTokens.Space.s3) {
                    Text("转写内容只保存在此 Mac")
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    Button("开始转写") {
                        showingCloudConsent = true
                    }
                    .accessibilityIdentifier("library.transcript.startButton")
                }
            }
        }
        .frame(maxWidth: .infinity)
        .padding(.vertical, DesignTokens.Space.s6)
    }

    private func segmentList(_ segments: [TranscriptSegment]) -> some View {
        ScrollView {
            LazyVStack(alignment: .leading, spacing: DesignTokens.Space.s2) {
                ForEach(segments, id: \.id) { segment in
                    HStack(alignment: .top, spacing: DesignTokens.Space.s2) {
                        Text(formatTimestamp(segment.startMs))
                            .font(DesignTokens.FontToken.caption)
                            .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                            .frame(width: 42, alignment: .leading)
                        Text(segment.text)
                            .font(DesignTokens.FontToken.body)
                    }
                    .accessibilityIdentifier("library.transcript.segment.\(segment.id)")
                }
            }
        }
        .frame(maxHeight: 260)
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
        VStack(spacing: DesignTokens.Space.s3) {
            Text(message)
                .font(DesignTokens.FontToken.body)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
            Button(buttonTitle) {}
                .buttonStyle(.borderedProminent)
                .disabled(true)
                .help(tooltip)
        }
        .frame(maxWidth: .infinity)
        .padding(.vertical, DesignTokens.Space.s6)
    }
}
