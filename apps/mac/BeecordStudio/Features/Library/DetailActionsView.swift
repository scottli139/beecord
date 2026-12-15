import AppKit
import BuzzLinkSync
import BuzzLinkTranscription
import SwiftUI
import UniformTypeIdentifiers

/// 详情操作：导出／Finder／删除统一控件几何与描边，删除以红色图标表达危险性。
struct DetailActionsView: View {
    let meta: RecordingMeta
    let canExportTranscript: Bool
    let onDelete: () -> Void
    let onReveal: () -> Void
    let onExportAudio: (String, URL) -> Void
    let onExportTranscript: (URL) -> Void

    var body: some View {
        HStack(spacing: DesignTokens.Space.s2) {
            DSMenuButton(
                title: "导出",
                items: [
                    .init(title: "导出 m4a", accessibilityID: "library.exportMenuItem.m4a") { runExport(format: "m4a") },
                    .init(title: "导出 wav", accessibilityID: "library.exportMenuItem.wav") { runExport(format: "wav") },
                    .init(title: "导出 ogg（原始）", accessibilityID: "library.exportMenuItem.ogg") { runExport(format: "ogg") },
                    .init(
                        title: "导出转写 Markdown",
                        accessibilityID: "library.exportMenuItem.transcriptMarkdown",
                        isEnabled: canExportTranscript,
                        help: canExportTranscript ? "导出 UTF-8 Markdown 文件" : "完成转写后可导出",
                        showsSeparatorBefore: true
                    ) { runTranscriptExport() }
                ],
                systemImage: "square.and.arrow.up",
                accessibilityID: "library.exportButton"
            )
            .accessibilityIdentifier("library.exportButton")
            .accessibilityAddTraits(.isButton)
            DSButton(title: "显示于 Finder", style: .secondary, accessibilityID: "library.revealInFinderButton", action: onReveal)
                .fixedSize()
            DSIconButton(systemImage: "trash", accessibilityLabel: "删除", style: .destructive,
                         accessibilityID: "library.deleteButton", action: onDelete)
                .help("删除")
        }
    }

    private func runExport(format: String) {
        let panel = NSSavePanel()
        panel.nameFieldStringValue = "\(meta.id).\(format)"
        guard panel.runModal() == .OK, let destination = panel.url else { return }
        onExportAudio(format, destination)
    }

    private func runTranscriptExport() {
        let destination: URL
        if let injected = LaunchOptions.transcriptExportPath {
            destination = URL(fileURLWithPath: injected)
        } else {
            let panel = NSSavePanel()
            panel.nameFieldStringValue = TranscriptMarkdownExporter.preferredFileName(
                title: meta.title,
                recordingID: meta.id
            )
            if let markdown = UTType("net.daringfireball.markdown") {
                panel.allowedContentTypes = [markdown]
                panel.allowsOtherFileTypes = false
            }
            guard panel.runModal() == .OK, let url = panel.url else { return }
            destination = url
        }
        onExportTranscript(destination)
    }
}
