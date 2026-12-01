import Foundation

public struct WaveformViewport: Sendable, Equatable {
    public let duration: Double
    public let minimumSpan: Double
    public private(set) var start: Double
    public private(set) var end: Double
    public private(set) var followsPlayhead: Bool

    public init(duration: Double, minimumSpan: Double = 5, followsPlayhead: Bool = true) {
        let safeDuration = duration.isFinite && duration > 0 ? duration : 0
        let safeMinimum = minimumSpan.isFinite && minimumSpan > 0 ? minimumSpan : 5
        self.duration = safeDuration
        self.minimumSpan = min(safeMinimum, safeDuration)
        self.start = 0
        self.end = safeDuration
        self.followsPlayhead = followsPlayhead
    }

    public var span: Double {
        end - start
    }

    public var timeRange: ClosedRange<Double> {
        start...end
    }

    public mutating func setRange(_ lower: Double, _ upper: Double) {
        guard duration > 0, lower.isFinite, upper.isFinite else { return }
        let requestedStart = min(max(min(lower, upper), 0), duration)
        let requestedEnd = min(max(max(lower, upper), 0), duration)
        let resolvedSpan = min(max(requestedEnd - requestedStart, minimumSpan), duration)
        let resolvedStart = min(requestedStart, duration - resolvedSpan)
        start = resolvedStart
        end = resolvedStart + resolvedSpan
    }

    public mutating func reset() {
        start = 0
        end = duration
    }

    public mutating func setSpan(_ requestedSpan: Double, centeredAt time: Double) {
        guard duration > 0, requestedSpan.isFinite, requestedSpan > 0, time.isFinite else { return }
        let nextSpan = min(max(requestedSpan, minimumSpan), duration)
        let center = min(max(time, 0), duration)
        let nextStart = min(max(center - nextSpan / 2, 0), duration - nextSpan)
        setRange(nextStart, nextStart + nextSpan)
    }

    public mutating func setFollowsPlayhead(_ enabled: Bool) {
        followsPlayhead = enabled
    }

    public mutating func zoom(by factor: Double, anchor: Double) {
        guard duration > 0, span > 0, factor.isFinite, factor > 0, anchor.isFinite else { return }
        let nextSpan = min(max(span * factor, minimumSpan), duration)
        let ratio = min(max((anchor - start) / span, 0), 1)
        setRange(anchor - nextSpan * ratio, anchor - nextSpan * ratio + nextSpan)
    }

    public mutating func pan(by delta: Double) {
        guard duration > 0, span > 0, delta.isFinite else { return }
        moveStart(start + delta)
    }

    public mutating func centerOverview(at fraction: Double) {
        guard duration > 0, span > 0, fraction.isFinite else { return }
        let center = min(max(fraction, 0), 1) * duration
        moveStart(center - span / 2)
    }

    public mutating func updatePlayhead(_ time: Double, marginFraction: Double = 0.1) -> Bool {
        guard duration > 0, followsPlayhead, span < duration, time.isFinite, marginFraction.isFinite else { return false }
        let margin = min(max(marginFraction, 0), 0.5)
        let nextStart: Double
        if time < start {
            nextStart = time - span * margin
        } else if time > end {
            nextStart = time - span * (1 - margin)
        } else {
            return false
        }
        let previous = start
        moveStart(nextStart)
        return abs(start - previous) > 0.000_001
    }

    public mutating func centerPlayhead(_ time: Double, anchorFraction: Double = 0.4) -> Bool {
        guard duration > 0, followsPlayhead, span > 0, span < duration,
              time.isFinite, anchorFraction.isFinite else { return false }
        let anchor = min(max(anchorFraction, 0), 1)
        let previous = start
        moveStart(time - span * anchor)
        return abs(start - previous) > 0.000_001
    }

    private mutating func moveStart(_ proposedStart: Double) {
        let currentSpan = span
        let nextStart = min(max(proposedStart, 0), duration - currentSpan)
        start = nextStart
        end = nextStart + currentSpan
    }

    public func normalizedTime(for fraction: Double) -> Double {
        guard duration > 0, fraction.isFinite else { return start }
        return start + min(max(fraction, 0), 1) * span
    }

    public func fraction(for time: Double) -> Double? {
        guard span > 0, time.isFinite, time >= start, time <= end else { return nil }
        return (time - start) / span
    }
}
