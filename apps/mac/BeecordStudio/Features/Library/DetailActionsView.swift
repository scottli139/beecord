import AppKit
import BuzzLinkAudio
import SwiftUI

/// 详情操作：导出／Finder／删除统一控件几何与描边，删除以红色图标表达危险性。
struct DetailActionsView: View {
    let itemID: String
    let directoryURL: URL
    let onDelete: () -> Void
    let onReveal: () -> Void
    let onExported: (Result<Void, Error>) -> Void

    var body: some View {
        HStack(spacing: DesignTokens.Space.s2) {
            DSMenuButton(
                title: "导出",
                items: [
                    .init(title: "导出 m4a", accessibilityID: "library.exportMenuItem.m4a") { runExport(format: "m4a") },
                    .init(title: "导出 wav", accessibilityID: "library.exportMenuItem.wav") { runExport(format: "wav") },
                    .init(title: "导出 ogg（原始）", accessibilityID: "library.exportMenuItem.ogg") { runExport(format: "ogg") }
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
        panel.nameFieldStringValue = "\(itemID).\(format)"
        guard panel.runModal() == .OK, let destination = panel.url else { return }
        Task {
            let result: Result<Void, Error> = await {
                do {
                    try await AudioExporter.export(sourceDirectory: directoryURL, format: format, destination: destination)
                    return .success(())
                } catch {
                    return .failure(error)
                }
            }()
            onExported(result)
        }
    }
}
