import SwiftUI

/// 轻量走带：SF Symbols ±15s、圆形播放钮、倍速、2pt 全程进度与等宽时间。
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

    @State private var isPlayHovered = false

    var body: some View {
        VStack(spacing: 0) {
            ZStack {
                HStack(spacing: DesignTokens.Space.s4) {
                    DSIconButton(systemImage: "gobackward.15", accessibilityLabel: "后退 15 秒", style: .ghost,
                                 accessibilityID: "library.player.back15Button", action: onSkipBack)
                        .help("后退 15 秒")
                    Button(action: onTogglePlay) {
                        Image(systemName: isPlaying ? "pause.fill" : "play.fill")
                            .font(DesignTokens.FontToken.playButtonIcon)
                            .foregroundStyle(DesignTokens.ColorToken.onAccent)
                            .frame(width: DesignTokens.Metrics.playButton, height: DesignTokens.Metrics.playButton)
                            .background(
                                DesignTokens.ColorToken.accent.opacity(isPlayHovered ? DesignTokens.Opacity.accentHover : 1),
                                in: Circle()
                            )
                            .contentShape(Circle())
                    }
                    .buttonStyle(.plain)
                    .onHover { isPlayHovered = $0 }
                    .accessibilityLabel(isPlaying ? "暂停" : "播放")
                    .accessibilityIdentifier("library.player.playButton")
                    .help(isPlaying ? "暂停" : "播放")
                    DSIconButton(systemImage: "goforward.15", accessibilityLabel: "前进 15 秒", style: .ghost,
                                 accessibilityID: "library.player.fwd15Button", action: onSkipForward)
                        .help("前进 15 秒")
                    DSButton(title: String(format: "%.1f×", rate), style: .secondary,
                             accessibilityID: "library.player.speedButton", action: onCycleRate)
                        .fixedSize()
                        .help("播放速度")
                }
                .frame(maxWidth: .infinity)
                HStack {
                    Spacer()
                    Text("\(positionText) / \(durationText)")
                        .font(DesignTokens.FontToken.caption.monospacedDigit())
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                        .fixedSize()
                        .accessibilityIdentifier("library.player.timeLabel")
                }
            }
            .frame(height: DesignTokens.Metrics.transportHeight)
            DSProgressSlider(value: fraction, accessibilityID: "library.player.progressSlider", onSeek: onSeek)
        }
    }
}
