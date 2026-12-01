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
