import BuzzLinkAudio
import XCTest

final class WaveformViewportTests: XCTestCase {
    func testInitialRangeAndReset() {
        var viewport = WaveformViewport(duration: 7_200)
        XCTAssertEqual(viewport.start, 0)
        XCTAssertEqual(viewport.end, 7_200)
        viewport.setRange(1_980, 2_070)
        viewport.reset()
        XCTAssertEqual(viewport.start, 0)
        XCTAssertEqual(viewport.end, 7_200)
    }

    func testSetSpanKeepsFullSpanAtBoundaries() {
        var viewport = WaveformViewport(duration: 28, minimumSpan: 3)
        viewport.setSpan(6, centeredAt: 0)
        XCTAssertEqual(viewport.timeRange, 0...6)

        viewport.setSpan(6, centeredAt: 14)
        XCTAssertEqual(viewport.timeRange, 11...17)

        viewport.setSpan(6, centeredAt: 28)
        XCTAssertEqual(viewport.timeRange, 22...28)
    }

    func testZoomPreservesAnchorFraction() {
        var viewport = WaveformViewport(duration: 7_200)
        viewport.setRange(1_980, 2_070)
        viewport.zoom(by: 0.5, anchor: 2_030)

        XCTAssertEqual(viewport.start, 2_005, accuracy: 0.000_001)
        XCTAssertEqual(viewport.end, 2_050, accuracy: 0.000_001)
        XCTAssertEqual(viewport.fraction(for: 2_030) ?? -1, 5.0 / 9.0, accuracy: 0.000_001)
    }

    func testPanAndOverviewClampToDuration() {
        var viewport = WaveformViewport(duration: 7_200)
        viewport.setRange(0, 90)
        viewport.pan(by: -100)
        XCTAssertEqual(viewport.start, 0)
        XCTAssertEqual(viewport.end, 90)

        viewport.pan(by: 7_200)
        XCTAssertEqual(viewport.start, 7_110)
        XCTAssertEqual(viewport.end, 7_200)

        viewport.setRange(1_980, 2_070)
        viewport.centerOverview(at: 0.5)
        XCTAssertEqual(viewport.start, 3_555)
        XCTAssertEqual(viewport.end, 3_645)
    }

    func testPlayheadFollowKeepsSpanAndMargin() {
        var viewport = WaveformViewport(duration: 7_200)
        viewport.setRange(1_980, 2_070)

        XCTAssertTrue(viewport.updatePlayhead(2_071))
        XCTAssertEqual(viewport.start, 1_990)
        XCTAssertEqual(viewport.end, 2_080)
        XCTAssertEqual(viewport.fraction(for: 2_071) ?? -1, 0.9, accuracy: 0.000_001)

        XCTAssertTrue(viewport.updatePlayhead(1_979))
        XCTAssertEqual(viewport.start, 1_970)
        XCTAssertEqual(viewport.end, 2_060)
        XCTAssertEqual(viewport.fraction(for: 1_979) ?? -1, 0.1, accuracy: 0.000_001)
    }

    func testCenterPlayheadKeepsAnchorAndClamps() {
        var viewport = WaveformViewport(duration: 7_200)
        viewport.setRange(1_000, 1_090)
        XCTAssertTrue(viewport.centerPlayhead(1_030, anchorFraction: 0.4))
        XCTAssertEqual(viewport.start, 994)
        XCTAssertEqual(viewport.end, 1_084)
        XCTAssertEqual(viewport.fraction(for: 1_030) ?? -1, 0.4, accuracy: 0.000_001)

        _ = viewport.centerPlayhead(0, anchorFraction: 0.4)
        XCTAssertEqual(viewport.start, 0)
        _ = viewport.centerPlayhead(7_200, anchorFraction: 0.4)
        XCTAssertEqual(viewport.start, 7_110)
        XCTAssertEqual(viewport.end, 7_200)
    }

    func testFollowCanBeDisabledAndBoundaryDoesNotMove() {
        var viewport = WaveformViewport(duration: 7_200)
        viewport.setRange(7_110, 7_200)
        XCTAssertFalse(viewport.updatePlayhead(7_201))
        XCTAssertEqual(viewport.start, 7_110)

        viewport.setRange(1_980, 2_070)
        viewport.setFollowsPlayhead(false)
        XCTAssertFalse(viewport.updatePlayhead(2_071))
        XCTAssertEqual(viewport.start, 1_980)
        XCTAssertEqual(viewport.end, 2_070)
    }

    func testVisibleRangeMappingRoundTripsAtBoundaries() {
        var viewport = WaveformViewport(duration: 95, minimumSpan: 3)
        viewport.setSpan(6, centeredAt: 0)
        XCTAssertEqual(viewport.timeRange, 0...6)
        XCTAssertEqual(viewport.normalizedTime(for: 0), 0)
        XCTAssertEqual(viewport.normalizedTime(for: 1), 6)

        XCTAssertTrue(viewport.centerPlayhead(15, anchorFraction: 0.5))
        XCTAssertEqual(viewport.timeRange, 12...18)
        for fraction in [0.0, 0.25, 0.5, 1.0] {
            let time = viewport.normalizedTime(for: fraction)
            XCTAssertEqual(viewport.fraction(for: time) ?? -1, fraction, accuracy: 0.000_001)
        }
        XCTAssertEqual(viewport.normalizedTime(for: -0.5), 12)
        XCTAssertEqual(viewport.normalizedTime(for: 1.5), 18)
        XCTAssertNil(viewport.fraction(for: 11.999))
        XCTAssertNil(viewport.fraction(for: 18.001))
    }

    func testPlaybackAndSkipFollowVisibleRange() {
        var viewport = WaveformViewport(duration: 95, minimumSpan: 3)
        viewport.setSpan(6, centeredAt: 0)

        XCTAssertTrue(viewport.centerPlayhead(18.1, anchorFraction: 0.5))
        XCTAssertEqual(viewport.start, 15.1, accuracy: 0.000_001)
        XCTAssertEqual(viewport.end, 21.1, accuracy: 0.000_001)
        XCTAssertEqual(viewport.fraction(for: 18.1) ?? -1, 0.5, accuracy: 0.000_001)

        _ = viewport.centerPlayhead(95, anchorFraction: 0.5)
        XCTAssertEqual(viewport.timeRange, 89...95)
        XCTAssertEqual(viewport.fraction(for: 95) ?? -1, 1, accuracy: 0.000_001)

        _ = viewport.centerPlayhead(0, anchorFraction: 0.5)
        XCTAssertEqual(viewport.timeRange, 0...6)
        XCTAssertEqual(viewport.fraction(for: 0) ?? -1, 0, accuracy: 0.000_001)
    }

    func testRulerUsesVisibleRangeAndAvailableWidth() {
        let short = WaveformViewport(duration: 0.3)
        let shortRuler = short.ruler(width: 300)
        XCTAssertEqual(shortRuler.step, 0.1, accuracy: 0.000_001)
        XCTAssertEqual(shortRuler.times.count, 4)
        for (actual, expected) in zip(shortRuler.times, [0.0, 0.1, 0.2, 0.3]) {
            XCTAssertEqual(actual, expected, accuracy: 0.000_001)
        }

        var viewport = WaveformViewport(duration: 95, minimumSpan: 3)
        viewport.setSpan(6, centeredAt: 15)
        let ruler = viewport.ruler(width: 240)
        XCTAssertEqual(ruler.step, 2, accuracy: 0.000_001)
        XCTAssertEqual(ruler.times, [12, 14, 16, 18])
        for (left, right) in zip(ruler.times, ruler.times.dropFirst()) {
            let leftX = viewport.fraction(for: left)! * 240
            let rightX = viewport.fraction(for: right)! * 240
            XCTAssertGreaterThanOrEqual(rightX - leftX, 64)
        }

        var long = WaveformViewport(duration: 7_200)
        long.setRange(3_597, 3_603)
        let longRuler = long.ruler(width: 240)
        XCTAssertEqual(longRuler.step, 2, accuracy: 0.000_001)
        XCTAssertEqual(longRuler.times, [3_598, 3_600, 3_602])
        XCTAssertTrue(WaveformViewport(duration: 95).ruler(width: 0).times.isEmpty)
        XCTAssertTrue(WaveformViewport(duration: 95).ruler(width: 240, minimumLabelSpacing: 0).times.isEmpty)
    }

    func testMinimumSpanAndInvalidInputsAreSafe() {
        var viewport = WaveformViewport(duration: 3)
        viewport.setRange(1, 1)
        XCTAssertEqual(viewport.start, 0)
        XCTAssertEqual(viewport.end, 3)

        viewport.setRange(.nan, .infinity)
        XCTAssertEqual(viewport.start, 0)
        XCTAssertEqual(viewport.end, 3)
        viewport.zoom(by: .nan, anchor: 1)
        viewport.pan(by: .infinity)
        XCTAssertEqual(viewport.start, 0)
        XCTAssertEqual(viewport.end, 3)
        XCTAssertEqual(viewport.normalizedTime(for: 0.5), 1.5)
        XCTAssertNil(viewport.fraction(for: 4))
    }
}
