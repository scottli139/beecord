import BuzzLinkSync
import SwiftUI

/// 设备文件表（ux §3.2：勾选 / 文件名 / 时长 / 大小 / 状态徽标；失败行内【重试】）。
/// 行高 28；行锚点用稳定业务 id（R2：`device.fileTable.row.{fileID}`）。
struct FileTableView: View {
    let rows: [DeviceFileRow]
    let selectedIDs: Set<String>
    var selectionEnabled: Bool = true
    let onToggle: (String) -> Void
    let onRetry: (String) -> Void

    var body: some View {
        ScrollView {
            LazyVStack(spacing: 0) {
                ForEach(rows) { row in
                    FileRowView(
                        row: row,
                        isSelected: selectedIDs.contains(row.id),
                        selectionEnabled: selectionEnabled,
                        onToggle: { onToggle(row.id) },
                        onRetry: { onRetry(row.id) }
                    )
                    Divider()
                }
            }
        }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("device.fileTable")
    }

    static func durationText(_ ms: UInt32) -> String {
        let totalSeconds = Int(ms) / 1_000
        return String(format: "%d:%02d", totalSeconds / 60, totalSeconds % 60)
    }

    static func sizeText(_ bytes: Int) -> String {
        ByteCountFormatter.string(fromByteCount: Int64(bytes), countStyle: .binary)
    }

    /// 复选框 AX label：显式设备时间优先，旧文件名解析仅作兜底。
    static func selectionLabel(_ fileID: String) -> String {
        selectionLabel(fileID, date: RecordingMeta.parseRecordedAt(fromFileID: fileID), utcOffsetMin: nil)
    }

    static func selectionLabel(_ row: DeviceFileRow) -> String {
        selectionLabel(
            row.id,
            date: row.startedAt ?? RecordingMeta.parseRecordedAt(fromFileID: row.id),
            utcOffsetMin: row.startedAt != nil ? row.startedAtUtcOffsetMin : nil
        )
    }

    private static func selectionLabel(_ fileID: String, date: Date?, utcOffsetMin: Int?) -> String {
        guard let date else { return "选择 \(fileID)" }
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        if let utcOffsetMin, let zone = TimeZone(secondsFromGMT: utcOffsetMin * 60) {
            formatter.timeZone = zone
        }
        formatter.dateFormat = "yyyy-MM-dd HH:mm"
        return "选择录音 \(formatter.string(from: date))"
    }
}

/// 单行：原生 checkbox（R6 真控件）+ 文件名 + 时长 + 大小 + 状态徽标（R4 可读文本）。
private struct FileRowView: View {
    let row: DeviceFileRow
    let isSelected: Bool
    let selectionEnabled: Bool
    let onToggle: () -> Void
    let onRetry: () -> Void

    var body: some View {
        HStack(spacing: DesignTokens.Space.s2) {
            Toggle(isOn: Binding(
                get: { isSelected },
                set: { _ in onToggle() }
            )) {
                EmptyView()
            }
            .labelsHidden()
            .toggleStyle(.checkbox)
            .frame(height: DesignTokens.Metrics.buttonHeight)
            .accessibilityLabel(FileTableView.selectionLabel(row))
            .accessibilityIdentifier("device.fileTable.row.\(row.id).checkbox")
            .disabled(!selectionEnabled)
            Text(row.id)
                .font(DesignTokens.FontToken.body)
                .lineLimit(1)
                .truncationMode(.middle)
                .frame(maxWidth: .infinity, alignment: .leading)
            Text(FileTableView.durationText(row.durationMs))
                .font(DesignTokens.FontToken.digit)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .frame(width: DesignTokens.Metrics.durationColumnWidth, alignment: .trailing)
            Text(FileTableView.sizeText(row.size))
                .font(DesignTokens.FontToken.digit)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .frame(width: DesignTokens.Metrics.sizeColumnWidth, alignment: .trailing)
            statusBadge
                .frame(width: DesignTokens.Metrics.statusColumnWidth, alignment: .trailing)
        }
        .frame(height: DesignTokens.Metrics.buttonHeight)
        .padding(.horizontal, DesignTokens.Space.s2)
        .background(isSelected ? DesignTokens.ColorToken.accentSoft : Color.clear)
        .contentShape(Rectangle())
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("device.fileTable.row.\(row.id)")
    }

    @ViewBuilder
    private var statusBadge: some View {
        switch row.status {
        case .notDownloaded:
            DSBadge(text: "未下载", kind: .neutral,
                    accessibilityID: "device.fileTable.row.\(row.id).status")
        case .downloading(let fraction):
            DSBadge(text: "下载中 \(Int((fraction * 100).rounded()))%", kind: .accent,
                    accessibilityID: "device.fileTable.row.\(row.id).status")
        case .verified:
            DSBadge(text: "✓ 已校验", kind: .success,
                    accessibilityID: "device.fileTable.row.\(row.id).status")
        case .failed:
            HStack(spacing: DesignTokens.Space.s2) {
                DSBadge(text: "失败", kind: .danger,
                        accessibilityID: "device.fileTable.row.\(row.id).status")
                DSButton(title: "重试", style: .ghost, isEnabled: selectionEnabled,
                         accessibilityID: "device.fileTable.row.\(row.id).retryButton") {
                    onRetry()
                }
                .fixedSize()
            }
        case .incomplete:
            DSBadge(text: "未完成", kind: .warning,
                    accessibilityID: "device.fileTable.row.\(row.id).status")
        }
    }
}

#Preview("浅色") {
    FileTableView(
        rows: [
            DeviceFileRow(id: "REC_20260103_074500", durationMs: 120_006, size: 660_000, status: .notDownloaded),
            DeviceFileRow(id: "REC_20260102_093000", durationMs: 30_006, size: 165_000, status: .downloading(fraction: 0.42)),
            DeviceFileRow(id: "REC_20260101_120000", durationMs: 5_006, size: 28_000, status: .verified),
            DeviceFileRow(id: "REC_20251231_235900", durationMs: 8_000, size: 44_000, status: .failed("CRC 校验失败")),
            DeviceFileRow(id: "REC_20251230_080000", durationMs: 60_000, size: 330_000, status: .incomplete)
        ],
        selectedIDs: ["REC_20260103_074500"],
        onToggle: { _ in },
        onRetry: { _ in }
    )
    .frame(height: 220)
    .padding()
}

#Preview("深色") {
    FileTableView(
        rows: [
            DeviceFileRow(id: "REC_20260101_120000", durationMs: 5_006, size: 28_000, status: .verified)
        ],
        selectedIDs: [],
        onToggle: { _ in },
        onRetry: { _ in }
    )
    .frame(height: 60)
    .padding()
    .preferredColorScheme(.dark)
}
