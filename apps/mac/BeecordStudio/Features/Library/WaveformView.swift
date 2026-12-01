import AppKit
import BuzzLinkAudio
import SwiftUI

struct WaveformView: View {
    let duration: TimeInterval
    let columns: [WaveformExtractor.Column]
    let overviewColumns: [WaveformExtractor.Column]
    let span: Double
    let position: TimeInterval
    let progress: Double
    let isPlaying: Bool
    let rate: Double
    let durationText: String
    let onSeekTime: (TimeInterval) -> Void
    let onZoom: (Double) -> Void
    let onReset: () -> Void

    @State private var dragOrigin: DragOrigin?
    @State private var scrubPosition: TimeInterval?
    @State private var anchoredPosition: TimeInterval = 0
    @State private var anchorDate = Date()

    private struct DragOrigin {
        let x: CGFloat
        let position: TimeInterval
        var moved = false
    }

    var body: some View {
        VStack(spacing: DesignTokens.Space.s1) {
            TimelineView(.animation(minimumInterval: 1.0 / 60.0)) { timeline in
                let displayPosition = interpolatedPosition(at: timeline.date)
                let displayStart = displayStart(for: displayPosition)
                VStack(spacing: DesignTokens.Space.s2) {
                    GeometryReader { geometry in
                        Canvas { context, size in
                            drawMain(
                                context: context,
                                size: size,
                                displayStart: displayStart,
                                displayPosition: displayPosition
                            )
                        }
                        .background(
                            RoundedRectangle(cornerRadius: DesignTokens.Radius.sm)
                                .fill(DesignTokens.ColorToken.accent.opacity(0.035))
                        )
                        .overlay(
                            RoundedRectangle(cornerRadius: DesignTokens.Radius.sm)
                                .strokeBorder(DesignTokens.ColorToken.separator.opacity(0.4))
                        )
                        .clipShape(RoundedRectangle(cornerRadius: DesignTokens.Radius.sm))
                        .contentShape(Rectangle())
                        .gesture(mainDrag(width: geometry.size.width, displayPosition: displayPosition, displayStart: displayStart))
                        .background {
                            WaveformWheelMonitor { onZoom($0) }
                        }
                    }
                    .frame(height: DesignTokens.Layout.waveformHeight)

                    overview(displayPosition)
                }
            }
            controls
        }
        .onAppear { resetInterpolationAnchor() }
        .onChange(of: position) { _, _ in resetInterpolationAnchor() }
        .onChange(of: isPlaying) { _, _ in resetInterpolationAnchor() }
        .onChange(of: rate) { _, _ in resetInterpolationAnchor() }
        .onChange(of: duration) { _, _ in resetInterpolationAnchor() }
        .accessibilityElement(children: .contain)
        .accessibilityAddTraits(.isImage)
        .accessibilityLabel("波形，总时长 \(durationText)")
        .accessibilityValue(String(format: "%.3f", progress))
        .accessibilityIdentifier("library.waveform")
        .accessibilityAction(named: Text("放大")) { onZoom(0.75) }
        .accessibilityAction(named: Text("缩小")) { onZoom(1.25) }
        .accessibilityAction(named: Text("复位六秒视口")) { onReset() }
    }

    private var resolvedSpan: Double {
        min(max(span, 0), max(duration, 0))
    }

    private var controls: some View {
        HStack(spacing: DesignTokens.Space.s1) {
            DSButton(title: "−", style: .secondary, isEnabled: !columns.isEmpty,
                     accessibilityID: "library.waveform.zoomOut") { onZoom(1.25) }
            DSButton(title: "+", style: .secondary, isEnabled: !columns.isEmpty,
                     accessibilityID: "library.waveform.zoomIn") { onZoom(0.75) }
            DSButton(title: "复位 6 秒", style: .secondary, isEnabled: !columns.isEmpty,
                     accessibilityID: "library.waveform.reset") { onReset() }
            Spacer(minLength: 0)
            Text("\(resolvedSpan, specifier: "%.1f") 秒视口 · 20 ms/柱")
                .font(DesignTokens.FontToken.caption.monospacedDigit())
                .foregroundStyle(DesignTokens.ColorToken.textTertiary)
                .accessibilityIdentifier("library.waveform.rangeText")
        }
    }

    private func overview(_ displayPosition: TimeInterval) -> some View {
        VStack(spacing: DesignTokens.Space.s1) {
            GeometryReader { geometry in
                Canvas { context, size in
                    drawOverview(context: context, size: size)
                }
                .background(
                    RoundedRectangle(cornerRadius: DesignTokens.Radius.xs)
                        .fill(DesignTokens.ColorToken.accent.opacity(0.05))
                )
                .clipShape(RoundedRectangle(cornerRadius: DesignTokens.Radius.xs))
                .contentShape(Rectangle())
                .gesture(overviewDrag(width: geometry.size.width))
                .overlay(alignment: .leading) {
                    if duration > 0 {
                        let x = CGFloat(min(max(displayPosition / duration, 0), 1)) * geometry.size.width
                        RoundedRectangle(cornerRadius: 2)
                            .fill(DesignTokens.ColorToken.accent)
                            .frame(width: 3, height: DesignTokens.Layout.waveformOverviewHeight + 8)
                            .offset(x: min(max(x - 1, 0), max(geometry.size.width - 3, 0)))
                    }
                }
            }
            .frame(height: DesignTokens.Layout.waveformOverviewHeight)

            HStack {
                Text("00:00")
                Spacer()
                Text(durationText)
            }
            .font(DesignTokens.FontToken.caption.monospacedDigit())
            .foregroundStyle(DesignTokens.ColorToken.textTertiary)
        }
        .accessibilityElement(children: .ignore)
        .accessibilityAddTraits(.isImage)
        .accessibilityLabel("波形总览")
        .accessibilityValue(String(format: "%.3f", duration > 0 ? displayPosition / duration : 0))
        .accessibilityIdentifier("library.waveform.overview")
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

    private func displayStart(for displayPosition: TimeInterval) -> Double {
        guard duration > 0, resolvedSpan > 0 else { return 0 }
        let desired = displayPosition - resolvedSpan * 0.5
        return min(max(desired, 0), duration - resolvedSpan)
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

    private func mainDrag(width: CGFloat, displayPosition: TimeInterval, displayStart: Double) -> some Gesture {
        DragGesture(minimumDistance: 0)
            .onChanged { value in
                guard width > 0, resolvedSpan > 0 else { return }
                if dragOrigin == nil {
                    dragOrigin = DragOrigin(x: value.location.x, position: displayPosition)
                }
                guard var origin = dragOrigin else { return }
                let dx = value.location.x - origin.x
                if abs(dx) > 2 {
                    origin.moved = true
                    dragOrigin = origin
                }
                guard origin.moved else { return }
                updateScrubPosition(origin.position - Double(dx / width) * resolvedSpan)
            }
            .onEnded { value in
                guard let origin = dragOrigin, width > 0 else { return }
                let next = origin.moved
                    ? (scrubPosition ?? origin.position)
                    : displayStart + Double(min(max(value.location.x / width, 0), 1)) * resolvedSpan
                finishScrub(next)
            }
    }

    private func overviewDrag(width: CGFloat) -> some Gesture {
        DragGesture(minimumDistance: 0)
            .onChanged { value in
                guard width > 0, duration > 0 else { return }
                updateScrubPosition(Double(min(max(value.location.x / width, 0), 1)) * duration)
            }
            .onEnded { value in
                guard width > 0, duration > 0 else { return }
                finishScrub(Double(min(max(value.location.x / width, 0), 1)) * duration)
            }
    }

    private func drawMain(
        context: GraphicsContext,
        size: CGSize,
        displayStart: Double,
        displayPosition: TimeInterval
    ) {
        guard !columns.isEmpty, duration > 0, resolvedSpan > 0 else { return }
        let step = WaveformPyramid.detailColumnDuration
        let pointsPerSecond = size.width / resolvedSpan
        let midY = (size.height - 28) / 2
        let end = min(displayStart + resolvedSpan, duration)
        let first = max(0, Int(floor(displayStart / step)) - 1)
        let last = min(columns.count - 1, Int(ceil(end / step)) + 1)
        let barWidth = max(0.5, pointsPerSecond * CGFloat(step) * 0.3)

        context.fill(
            Path(CGRect(x: 0, y: midY, width: size.width, height: 0.5)),
            with: .color(DesignTokens.ColorToken.separator.opacity(0.5))
        )
        if first <= last {
            for index in first...last {
                let time = Double(index) * step
                let x = CGFloat(time - displayStart) * pointsPerSecond
                let column = columns[index]
                let up = CGFloat(WaveformBinner.normalizedHeight(for: max(0, column.max))) * midY * 0.58
                let down = CGFloat(WaveformBinner.normalizedHeight(for: abs(min(0, column.min)))) * midY * 0.58
                let color = time + step / 2 <= displayPosition
                    ? DesignTokens.ColorToken.accent
                    : DesignTokens.ColorToken.accent.opacity(0.35)
                context.fill(
                    Path(CGRect(x: x, y: midY - up, width: barWidth, height: max(0.6, up + down))),
                    with: .color(color)
                )
            }
        }
        drawRuler(context: context, size: size, displayStart: displayStart, end: end, pointsPerSecond: pointsPerSecond)
        drawPlayhead(context: context, size: size, displayStart: displayStart, displayPosition: displayPosition)
    }

    private func drawRuler(
        context: GraphicsContext,
        size: CGSize,
        displayStart: Double,
        end: Double,
        pointsPerSecond: Double
    ) {
        let tickStep = 0.2
        let firstTick = Int(floor(displayStart / tickStep))
        let lastTick = Int(ceil(end / tickStep))
        for tickIndex in firstTick...lastTick {
            let time = Double(tickIndex) * tickStep
            let x = CGFloat(time - displayStart) * pointsPerSecond
            guard x >= 0, x <= size.width else { continue }
            let major = tickIndex % 5 == 0
            context.fill(
                Path(CGRect(x: x, y: size.height - 28, width: major ? 1 : 0.6, height: major ? 7 : 4)),
                with: .color(DesignTokens.ColorToken.separator.opacity(major ? 0.8 : 0.5))
            )
            if major {
                let anchor: UnitPoint = x < 24 ? .leading : (x > size.width - 24 ? .trailing : .center)
                context.draw(
                    Text(Self.rulerTimeText(time))
                        .font(DesignTokens.FontToken.caption.monospacedDigit())
                        .foregroundColor(DesignTokens.ColorToken.textTertiary),
                    at: CGPoint(x: x, y: size.height - 8),
                    anchor: anchor
                )
            }
        }
    }

    private func drawPlayhead(
        context: GraphicsContext,
        size: CGSize,
        displayStart: Double,
        displayPosition: TimeInterval
    ) {
        let fraction = (displayPosition - displayStart) / resolvedSpan
        let x = CGFloat(min(max(fraction, 0), 1)) * size.width
        var line = Path()
        line.move(to: CGPoint(x: x, y: 3.5))
        line.addLine(to: CGPoint(x: x, y: size.height - 3.5))
        context.stroke(line, with: .color(DesignTokens.ColorToken.accent), lineWidth: 2)
        for y in [3.5, size.height - 3.5] {
            context.fill(
                Path(ellipseIn: CGRect(x: x - 3.5, y: y - 3.5, width: 7, height: 7)),
                with: .color(DesignTokens.ColorToken.accent)
            )
        }
    }

    private func drawOverview(context: GraphicsContext, size: CGSize) {
        guard !overviewColumns.isEmpty else { return }
        let step = size.width / CGFloat(overviewColumns.count)
        let barWidth = max(0.6, step * 0.62)
        let midY = size.height / 2
        for (index, column) in overviewColumns.enumerated() {
            let up = CGFloat(WaveformBinner.normalizedHeight(for: max(0, column.max))) * midY * 0.55
            let down = CGFloat(WaveformBinner.normalizedHeight(for: abs(min(0, column.min)))) * midY * 0.55
            context.fill(
                Path(CGRect(x: CGFloat(index) * step, y: midY - up, width: barWidth, height: max(0.6, up + down))),
                with: .color(DesignTokens.ColorToken.accent.opacity(0.35))
            )
        }
    }

    private static func rulerTimeText(_ seconds: TimeInterval) -> String {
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
