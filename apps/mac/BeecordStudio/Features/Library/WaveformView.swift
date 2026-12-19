import AppKit
import BuzzLinkAudio
import SwiftUI

struct WaveformView: View {
    let viewport: WaveformViewport
    let columns: [WaveformExtractor.Column]
    let position: TimeInterval
    let progress: Double
    let isPlaying: Bool
    let rate: Double
    let onSeekTime: (TimeInterval) -> Void
    let onZoom: (Double) -> Void
    let onReset: () -> Void

    @State private var dragOrigin: DragOrigin?
    @State private var scrubPosition: TimeInterval?
    @State private var anchoredPosition: TimeInterval = 0
    @State private var anchorDate = Date()

    private struct DragOrigin {
        let fraction: Double
        let viewport: WaveformViewport
        var moved = false
    }

    private var duration: TimeInterval {
        viewport.duration
    }

    var body: some View {
        TimelineView(.animation(minimumInterval: 1.0 / 60.0)) { timeline in
            let displayPosition = interpolatedPosition(at: timeline.date)
            let visibleViewport = displayViewport(for: displayPosition)
            GeometryReader { geometry in
                Canvas { context, size in
                    drawMain(
                        context: context,
                        size: size,
                        viewport: visibleViewport,
                        displayPosition: displayPosition
                    )
                }
                .contentShape(Rectangle())
                .gesture(mainDrag(width: geometry.size.width, displayPosition: displayPosition, viewport: visibleViewport))
                .background {
                    WaveformWheelMonitor { onZoom($0) }
                        .allowsHitTesting(false)
                }
                .overlay(alignment: .topTrailing) {
                    if duration > 0 {
                        Text("\(Self.rulerTimeText(visibleViewport.start))–\(Self.rulerTimeText(visibleViewport.end)) / \(Self.rulerTimeText(duration))")
                            .font(DesignTokens.FontToken.caption.monospacedDigit())
                            .foregroundStyle(DesignTokens.ColorToken.textTertiary)
                            .padding(.horizontal, DesignTokens.Space.s1)
                            .background(DesignTokens.ColorToken.surfaceWindow)
                            .accessibilityIdentifier("library.waveform.rangeText")
                            .allowsHitTesting(false)
                    }
                }
            }
        }
        .frame(height: DesignTokens.Layout.waveformHeight)
        .onAppear { resetInterpolationAnchor() }
        .onChange(of: position) { _, _ in resetInterpolationAnchor() }
        .onChange(of: isPlaying) { _, _ in resetInterpolationAnchor() }
        .onChange(of: rate) { _, _ in resetInterpolationAnchor() }
        .onChange(of: duration) { _, _ in resetInterpolationAnchor() }
        .accessibilityElement(children: .contain)
        .accessibilityAddTraits(.isImage)
        .accessibilityLabel("波形，总时长 \(Self.rulerTimeText(duration))")
        .accessibilityValue(String(format: "%.3f", progress))
        .accessibilityIdentifier("library.waveform")
        .accessibilityAction(named: Text("放大")) { onZoom(0.75) }
        .accessibilityAction(named: Text("缩小")) { onZoom(1.25) }
        .accessibilityAction(named: Text("复位六秒视口")) { onReset() }
    }

    private func resetInterpolationAnchor() {
        anchoredPosition = position
        anchorDate = Date()
    }

    private func interpolatedPosition(at date: Date) -> TimeInterval {
        if let scrubPosition { return scrubPosition }
        guard isPlaying, rate > 0 else { return anchoredPosition }
        let elapsed = max(0, date.timeIntervalSince(anchorDate))
        return min(anchoredPosition + elapsed * rate, duration)
    }

    private func displayViewport(for displayPosition: TimeInterval) -> WaveformViewport {
        var visible = viewport
        _ = visible.centerPlayhead(displayPosition, anchorFraction: 0.5)
        return visible
    }

    private func updateScrubPosition(_ proposed: TimeInterval) {
        let next = min(max(proposed, 0), duration)
        scrubPosition = next
        anchoredPosition = next
        anchorDate = Date()
    }

    private func finishScrub(_ proposed: TimeInterval) {
        let next = min(max(proposed, 0), duration)
        anchoredPosition = next
        anchorDate = Date()
        scrubPosition = nil
        dragOrigin = nil
        onSeekTime(next)
    }

    private func mainDrag(width: CGFloat, displayPosition: TimeInterval, viewport: WaveformViewport) -> some Gesture {
        DragGesture(minimumDistance: 0)
            .onChanged { value in
                guard width > 0, viewport.span > 0 else { return }
                if dragOrigin == nil {
                    dragOrigin = DragOrigin(
                        fraction: viewport.fraction(for: displayPosition) ?? 0.5,
                        viewport: viewport
                    )
                }
                guard var origin = dragOrigin else { return }
                let dx = value.location.x - value.startLocation.x
                if abs(dx) > DesignTokens.Waveform.dragThreshold {
                    origin.moved = true
                    dragOrigin = origin
                }
                guard origin.moved else { return }
                updateScrubPosition(origin.viewport.normalizedTime(for: origin.fraction - Double(dx / width)))
            }
            .onEnded { value in
                guard let origin = dragOrigin, width > 0 else { return }
                let next = origin.moved
                    ? (scrubPosition ?? origin.viewport.normalizedTime(for: origin.fraction))
                    : viewport.normalizedTime(for: Double(value.location.x / width))
                finishScrub(next)
            }
    }

    private func drawMain(
        context: GraphicsContext,
        size: CGSize,
        viewport: WaveformViewport,
        displayPosition: TimeInterval
    ) {
        guard !columns.isEmpty, viewport.span > 0 else { return }
        let step = WaveformPyramid.detailColumnDuration
        let midY = (size.height - DesignTokens.Waveform.rulerHeight) / 2
        let first = max(0, Int(floor(viewport.start / step)) - 1)
        let last = min(columns.count - 1, Int(ceil(viewport.end / step)) + 1)
        let barWidth = max(0.5, size.width / CGFloat(viewport.span) * CGFloat(step) * DesignTokens.Waveform.barWidthRatio)

        if first <= last {
            for index in first...last {
                let time = Double(index) * step
                guard let fraction = viewport.fraction(for: time) else { continue }
                let x = CGFloat(fraction) * size.width
                let column = columns[index]
                let up = CGFloat(WaveformBinner.normalizedHeight(for: max(0, column.max))) * midY * DesignTokens.Waveform.amplitudeRatio
                let down = CGFloat(WaveformBinner.normalizedHeight(for: abs(min(0, column.min)))) * midY * DesignTokens.Waveform.amplitudeRatio
                let color = time + step / 2 <= displayPosition
                    ? DesignTokens.ColorToken.accent
                    : DesignTokens.ColorToken.accent.opacity(DesignTokens.Waveform.unplayedOpacity)
                context.fill(
                    Path(CGRect(x: x, y: midY - up, width: barWidth, height: max(DesignTokens.Waveform.minBarHeight, up + down))),
                    with: .color(color)
                )
            }
        }
        drawRuler(context: context, size: size, viewport: viewport)
        drawPlayhead(context: context, size: size, viewport: viewport, displayPosition: displayPosition)
    }

    private func drawRuler(
        context: GraphicsContext,
        size: CGSize,
        viewport: WaveformViewport
    ) {
        let ruler = viewport.ruler(width: size.width)
        for time in ruler.times {
            guard let fraction = viewport.fraction(for: time) else { continue }
            let x = CGFloat(fraction) * size.width
            let margin = DesignTokens.Waveform.labelAnchorMargin
            let anchor: UnitPoint = x < margin ? .leading : (x > size.width - margin ? .trailing : .center)
            context.draw(
                Text(Self.rulerTimeText(time, tickStep: ruler.step))
                    .font(DesignTokens.FontToken.caption.monospacedDigit())
                    .foregroundColor(DesignTokens.ColorToken.textTertiary),
                at: CGPoint(x: x, y: size.height - DesignTokens.Waveform.labelBottomOffset),
                anchor: anchor
            )
        }
    }

    private func drawPlayhead(
        context: GraphicsContext,
        size: CGSize,
        viewport: WaveformViewport,
        displayPosition: TimeInterval
    ) {
        guard let fraction = viewport.fraction(for: displayPosition) else { return }
        let x = CGFloat(fraction) * size.width
        var line = Path()
        line.move(to: CGPoint(x: x, y: DesignTokens.Waveform.playheadInset))
        line.addLine(to: CGPoint(x: x, y: size.height - DesignTokens.Waveform.playheadInset))
        context.stroke(line, with: .color(DesignTokens.ColorToken.accent), lineWidth: DesignTokens.Metrics.borderWidth)
    }

    private static func rulerTimeText(_ seconds: TimeInterval, tickStep: Double? = nil) -> String {
        if let tickStep, tickStep > 0, tickStep < 1 {
            let scale = tickStep < 0.1 ? 100 : 10
            let decimals = scale == 100 ? 2 : 1
            let totalUnits = max(0, Int((seconds * Double(scale)).rounded()))
            let total = totalUnits / scale
            let fraction = totalUnits % scale
            let hours = total / 3_600
            let minutes = (total % 3_600) / 60
            let secs = total % 60
            if hours > 0 {
                return String(format: "%d:%02d:%02d.%0*d", hours, minutes, secs, decimals, fraction)
            }
            return String(format: "%d:%02d.%0*d", minutes, secs, decimals, fraction)
        }
        let total = max(0, Int(seconds.rounded()))
        let hours = total / 3_600
        let minutes = (total % 3_600) / 60
        let secs = total % 60
        if hours > 0 {
            return String(format: "%d:%02d:%02d", hours, minutes, secs)
        }
        return String(format: "%d:%02d", minutes, secs)
    }
}

private struct WaveformWheelMonitor: NSViewRepresentable {
    let onZoom: (Double) -> Void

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
            guard view.bounds.contains(point), event.deltaY != 0 else { return event }
            coordinator.onZoom?(event.deltaY > 0 ? 1.25 : 0.75)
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
        var onZoom: ((Double) -> Void)?
    }
}
