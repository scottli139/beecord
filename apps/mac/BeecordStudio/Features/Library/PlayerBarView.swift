import SwiftUI

/// 播放走带（prototype v0.3）：±15s / 播放暂停 / 倍速循环 / 进度 / 时间（等宽数字）。
/// 全控件 `.fixedSize()` 防截断（评审修复：窄详情区下被压成 "-1…"/"0:03…"）。
struct PlayerBarView: View {
    let isPlaying: Bool
    let fraction: Double
    let positionText: String
    let durationText: String
    let rate: Float
    let onTogglePlay: () -> Void
    let onSkipBack: () -> Void
    let onSkipForward: () -> Void
    let onCycleRate: () -> Void
    let onSeek: (Double) -> Void

    var body: some View {
        HStack(spacing: DesignTokens.Space.s2) {
            DSButton(title: "−15s", style: .secondary, accessibilityID: "library.player.back15Button", action: onSkipBack)
                .fixedSize()
            DSButton(title: isPlaying ? "暂停" : "播放", style: .primary, accessibilityID: "library.player.playButton", action: onTogglePlay)
                .frame(width: 64)
            DSButton(title: "+15s", style: .secondary, accessibilityID: "library.player.fwd15Button", action: onSkipForward)
                .fixedSize()
            DSButton(title: String(format: "%.1f×", rate), style: .secondary, accessibilityID: "library.player.speedButton", action: onCycleRate)
                .fixedSize()
            Slider(
                value: Binding(
                    get: { fraction },
                    set: { onSeek($0) }
                ),
                in: 0...1
            )
            .frame(minWidth: 80)
            .frame(height: DesignTokens.Metrics.transportHeight)
            .accessibilityIdentifier("library.player.progressSlider")
            Text("\(positionText) / \(durationText)")
                .font(DesignTokens.FontToken.digit)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .fixedSize()
                .accessibilityIdentifier("library.player.timeLabel")
        }
    }
}
