import AppKit
import BuzzLinkAudio
import SwiftUI

struct WaveformView: View {
    let pyramid: WaveformPyramid?
    let viewport: WaveformViewport
    let position: TimeInterval
    let progress: Double
    let isPlaying: Bool
    let rate: Double
    let durationText: String
    let onSeekTime: (TimeInterval) -> Void
    let onZoom: (Double, Double) -> Void
    let onSetRange: (Double, Double) -> Void
    let onOverviewCenter: (Double) -> Void
    let onReset: () -> Void
    let onFollowToggle: (Bool) -> Void

    @State private var dragOrigin: DragOrigin?
    @State private var canvasWidth: CGFloat = 0
    @State private var stripBars: [WaveformExtractor.Column] = []
    @State private var stripStart: Double = 0
    @State private var stripEnd: Double = 0
    @State private var stripSpec: WaveformBinner.BarSpec?
    @State private var anchoredPosition: TimeInterval = 0
    @State private var anchorDate = Date()

    private struct DragOrigin {
        let x: CGFloat
        let start: Double
        let end: Double
        var moved = false
    }

    var body: some View {
        VStack(spacing: DesignTokens.Space.s1) {
            rangeLabels
            GeometryReader { geometry in
                TimelineView(.animation(minimumInterval: 1.0 / 60.0)) { timeline in
                    let displayPosition = interpolatedPosition(at: timeline.date)
                    let displayStart = displayStart(for: displayPosition)
                    Canvas { context, size in
                        drawMain(
                            context: context,
                            size: size,
                            displayStart: displayStart,
                            displayPosition: displayPosition
                        )
                    }
                    .contentShape(Rectangle())
                    .gesture(
                        DragGesture(minimumDistance: 0)
                            .onChanged { value in
                                guard geometry.size.width > 0 else { return }
                                if dragOrigin == nil {
                                    dragOrigin = DragOrigin(x: value.location.x, start: viewport.start, end: viewport.end)
                                }
                                guard var origin = dragOrigin else { return }
                                let dx = value.location.x - origin.x
                                if abs(dx) > 3 {
                                    origin.moved = true
                                    dragOrigin = origin
                                    let delta = -Double(dx / geometry.size.width) * viewport.span
                                    onSetRange(origin.start + delta, origin.end + delta)
                                }
                            }
                            .onEnded { value in
                                guard let origin = dragOrigin else { return }
                                if !origin.moved {
                                    onSeekTime(viewport.normalizedTime(for: value.location.x / geometry.size.width))
                                }
                                dragOrigin = nil
                            }
                    )
                    .background {
                        WaveformWheelMonitor { factor, fraction in
                            onZoom(factor, fraction)
                        }
                    }
                    .onAppear {
                        canvasWidth = geometry.size.width
                        updateStrip()
                    }
                    .onChange(of: geometry.size.width) { _, width in
                        canvasWidth = width
                        updateStrip()
                    }
                }
            }
            .frame(height: DesignTokens.Layout.waveformHeight)

            overview
            controls
        }
        .onAppear {
            anchoredPosition = position
            anchorDate = Date()
            updateStrip()
        }
        .onChange(of: position) { _, newPosition in
            anchoredPosition = newPosition
            anchorDate = Date()
        }
        .onChange(of: isPlaying) { _, playing in
            if playing {
                anchoredPosition = position
                anchorDate = Date()
            }
        }
        .onChange(of: rate) { _, _ in
            anchoredPosition = position
            anchorDate = Date()
        }
        .onChange(of: viewport.timeRange) { _, _ in updateStrip() }
        .onChange(of: pyramid?.cacheKey) { _, _ in updateStrip() }
        .accessibilityElement(children: .contain)
        .accessibilityLabel("波形，总时长 \(durationText)，可视范围 \(Self.timeText(viewport.start)) 至 \(Self.timeText(viewport.end))")
        .accessibilityValue(String(format: "%.3f", progress))
        .accessibilityIdentifier("library.waveform")
        .accessibilityAction(named: Text("放大")) { onZoom(0.5, 0.5) }
        .accessibilityAction(named: Text("缩小")) { onZoom(2, 0.5) }
        .accessibilityAction(named: Text("显示总览")) { onReset() }
    }

    private var rangeLabels: some View {
        HStack {
            Text(Self.timeText(viewport.start))
            Spacer()
            Text(Self.timeText(viewport.end))
        }
        .font(DesignTokens.FontToken.caption.monospacedDigit())
        .foregroundStyle(DesignTokens.ColorToken.textTertiary)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("可视范围 \(Self.timeText(viewport.start)) 至 \(Self.timeText(viewport.end))")
        .accessibilityIdentifier("library.waveform.range")
    }

    private var overview: some View {
        GeometryReader { geometry in
            Canvas { context, size in
                guard let pyramid, pyramid.duration > 0 else { return }
                let spec = WaveformBinner.barSpec(width: size.width)
                let bars = pyramid.columns(timeRange: 0...pyramid.duration, targetCount: spec.count)
                let midY = size.height / 2
                for (index, column) in bars.enumerated() {
                    let up = CGFloat(WaveformBinner.normalizedHeight(for: max(0, column.max))) * midY
                    let down = CGFloat(WaveformBinner.normalizedHeight(for: abs(min(0, column.min)))) * midY
                    let x = CGFloat(index) * (spec.barWidth + spec.gap)
                    context.fill(
                        Path(CGRect(x: x, y: midY - up, width: spec.barWidth, height: max(1, up + down))),
                        with: .color(Color.accentColor.opacity(0.35))
                    )
                }
            }
            .contentShape(Rectangle())
            .gesture(
                DragGesture(minimumDistance: 0)
                    .onChanged { value in
                        guard geometry.size.width > 0 else { return }
                        onOverviewCenter(value.location.x / geometry.size.width)
                    }
            )
            .overlay {
                let duration = max(pyramid?.duration ?? viewport.duration, 0.000_001)
                let width = max(1, geometry.size.width * viewport.span / duration)
                let x = geometry.size.width * viewport.start / duration
                RoundedRectangle(cornerRadius: 4)
                    .fill(Color.accentColor.opacity(0.12))
                    .overlay(RoundedRectangle(cornerRadius: 4).strokeBorder(Color.accentColor, lineWidth: 1))
                    .frame(width: width)
                    .offset(x: x)
            }
        }
        .frame(height: 28)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("波形总览")
        .accessibilityValue("\(Int((viewport.start / max(pyramid?.duration ?? viewport.duration, 1)) * 100))% 至 \(Int((viewport.end / max(pyramid?.duration ?? viewport.duration, 1)) * 100))%")
    }

    private var controls: some View {
        HStack(spacing: DesignTokens.Space.s1) {
            DSButton(title: "−", style: .secondary, isEnabled: pyramid != nil,
                     accessibilityID: "library.waveform.zoomOut") { onZoom(2, 0.5) }
            DSButton(title: "+", style: .secondary, isEnabled: pyramid != nil,
                     accessibilityID: "library.waveform.zoomIn") { onZoom(0.5, 0.5) }
            DSButton(title: "总览", style: .secondary, isEnabled: pyramid != nil,
                     accessibilityID: "library.waveform.reset") { onReset() }
            DSButton(title: viewport.followsPlayhead ? "跟随播放" : "已暂停跟随", style: .secondary,
                     accessibilityID: "library.waveform.follow") { onFollowToggle(!viewport.followsPlayhead) }
            Spacer(minLength: 0)
            Text("\(Int(viewport.span)) 秒视口")
                .font(DesignTokens.FontToken.caption)
                .foregroundStyle(DesignTokens.ColorToken.textTertiary)
                .accessibilityIdentifier("library.waveform.rangeText")
        }
    }

    private func updateStrip() {
        guard let pyramid, canvasWidth > 0, viewport.span > 0 else {
            stripBars = []
            stripSpec = nil
            return
        }
        let overscan = viewport.span * 0.25
        let start = max(0, viewport.start - overscan)
        let end = min(pyramid.duration, viewport.end + overscan)
        guard end > start else { return }
        let stripSpan = end - start
        let stripWidth = canvasWidth * stripSpan / viewport.span
        let spec = WaveformBinner.barSpec(width: stripWidth)
        stripBars = pyramid.columns(timeRange: start...end, targetCount: spec.count)
        stripStart = start
        stripEnd = end
        stripSpec = spec
    }

    private func interpolatedPosition(at date: Date) -> TimeInterval {
        guard isPlaying, rate > 0 else { return position }
        let elapsed = max(0, date.timeIntervalSince(anchorDate))
        return min(position + elapsed * rate, viewport.duration)
    }

    private func displayStart(for displayPosition: TimeInterval) -> Double {
        guard isPlaying, viewport.followsPlayhead, viewport.span > 0, viewport.span < viewport.duration else {
            return viewport.start
        }
        let desired = displayPosition - viewport.span * 0.4
        return min(max(desired, 0), viewport.duration - viewport.span)
    }

    private func drawMain(
        context: GraphicsContext,
        size: CGSize,
        displayStart: Double,
        displayPosition: TimeInterval
    ) {
        guard let spec = stripSpec, !stripBars.isEmpty, viewport.span > 0 else { return }
        let stripSpan = stripEnd - stripStart
        guard stripSpan > 0 else { return }
        let stripWidth = size.width * stripSpan / viewport.span
        let offset = (displayStart - stripStart) / stripSpan * stripWidth
        let midY = size.height / 2
        for (index, column) in stripBars.enumerated() {
            let time = stripStart + stripSpan * Double(index + 1) / Double(stripBars.count)
            let color: Color = time <= displayPosition ? Color.accentColor : Color.accentColor.opacity(0.35)
            let up = CGFloat(WaveformBinner.normalizedHeight(for: max(0, column.max))) * midY
            let down = CGFloat(WaveformBinner.normalizedHeight(for: abs(min(0, column.min)))) * midY
            let x = CGFloat(index) * (spec.barWidth + spec.gap) - offset
            guard x + spec.barWidth >= 0, x <= size.width else { continue }
            context.fill(
                Path(CGRect(x: x, y: midY - up, width: spec.barWidth, height: max(1, up + down))),
                with: .color(color)
            )
        }
        let playheadFraction = (displayPosition - displayStart) / viewport.span
        let x = min(max(playheadFraction, 0), 1) * size.width
        context.stroke(
            Path(CGRect(x: x, y: 0, width: 1, height: size.height)),
            with: .color(Color.accentColor),
            lineWidth: 1
        )
    }

    private static func timeText(_ seconds: TimeInterval) -> String {
        let total = max(0, Int(seconds.rounded()))
        let hours = total / 3_600
        let minutes = (total % 3_600) / 60
        let secs = total % 60
        if hours > 0 {
            return String(format: "%d:%02d:%02d", hours, minutes, secs)
        }
        return String(format: "%02d:%02d", minutes, secs)
    }
}

private struct WaveformWheelMonitor: NSViewRepresentable {
    let onZoom: (Double, Double) -> Void

    func makeCoordinator() -> Coordinator {
        Coordinator()
    }

    func makeNSView(context: Context) -> NSView {
        let view = NSView(frame: .zero)
        let coordinator = context.coordinator
        coordinator.onZoom = onZoom
        coordinator.monitor = NSEvent.addLocalMonitorForEvents(matching: .scrollWheel) { [weak view, weak coordinator] event in
            guard let view, let coordinator, let window = view.window, event.window == window else { return event }
            let point = view.convert(event.locationInWindow, from: nil)
            guard view.bounds.contains(point), view.bounds.width > 0 else { return event }
            coordinator.onZoom?(event.deltaY > 0 ? 1.25 : 0.8, point.x / view.bounds.width)
            return nil
        }
        return view
    }

    func updateNSView(_ nsView: NSView, context: Context) {
        context.coordinator.onZoom = onZoom
    }

    static func dismantleNSView(_ nsView: NSView, coordinator: Coordinator) {
        if let monitor = coordinator.monitor {
            NSEvent.removeMonitor(monitor)
            coordinator.monitor = nil
        }
    }

    final class Coordinator {
        var monitor: Any?
        var onZoom: ((Double, Double) -> Void)?
    }
}
