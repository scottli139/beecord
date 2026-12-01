@testable import BuzzLinkAudio
import XCTest

final class WaveformPyramidTests: XCTestCase {

    func testLevelsPreserveExtremaAndHalveCounts() {
        let base = syntheticColumns(count: 4_096)
        let levels = WaveformPyramid.makeLevels(base: base, framesPerBucket: 160)

        XCTAssertEqual(levels.count, 4)
        XCTAssertEqual(levels.map(\.columns.count), [4_096, 2_048, 1_024, 512])
        XCTAssertEqual(levels.map(\.bucketFrames), [160, 320, 640, 1_280])
        XCTAssertEqual(levels.last?.columns.map(\.min).min(), base.map(\.min).min())
        XCTAssertEqual(levels.last?.columns.map(\.max).max(), base.map(\.max).max())
    }

    func testRangeAggregationMatchesDirectBaseScan() {
        let base = syntheticColumns(count: 4_096)
        let pyramid = makePyramid(base: base, duration: 40.96)
        let range = 3.21...37.89
        let targetCount = 97
        let actual = pyramid.columns(timeRange: range, targetCount: targetCount)
        let expected = directAggregate(base, duration: 40.96, range: range, targetCount: targetCount)

        XCTAssertEqual(actual, expected)
    }

    func testQueryClampsRangesAndHandlesEmptyRange() {
        let base = syntheticColumns(count: 1_000)
        let pyramid = makePyramid(base: base, duration: 10)

        XCTAssertEqual(
            pyramid.columns(timeRange: -20...20, targetCount: 41),
            pyramid.columns(timeRange: 0...10, targetCount: 41)
        )
        let empty = pyramid.columns(timeRange: 0.5...0.5, targetCount: 7)
        XCTAssertEqual(empty.count, 7)
        XCTAssertTrue(empty.allSatisfy { $0.min == 0 && $0.max == 0 })
        XCTAssertTrue(pyramid.columns(timeRange: (-Double.infinity)...Double.infinity, targetCount: 7).isEmpty)
    }

    func testFixedTimeColumnsUseStableAbsoluteBuckets() {
        let base = (0..<10).map { index in
            WaveformExtractor.Column(min: -Float(index + 1), max: Float(index + 1))
        }
        let pyramid = makePyramid(base: base, duration: 0.1)

        let columns = pyramid.fixedTimeColumns()

        XCTAssertEqual(columns.count, 5)
        XCTAssertEqual(columns.first, .init(min: -2, max: 2))
        XCTAssertEqual(columns.last, .init(min: -10, max: 10))
        XCTAssertEqual(columns, pyramid.fixedTimeColumns())
    }

    func testFixedTimeColumnsKeepDurationAcrossRecordings() {
        let short = makePyramid(base: syntheticColumns(count: 100), duration: 1)
        let long = makePyramid(base: syntheticColumns(count: 200), duration: 2)

        let shortColumns = short.fixedTimeColumns()
        let longColumns = long.fixedTimeColumns()

        XCTAssertEqual(shortColumns.count, 50)
        XCTAssertEqual(longColumns.count, 100)
        XCTAssertEqual(Array(longColumns.prefix(shortColumns.count)), shortColumns)
    }

    func testBinaryRoundTripAndTruncatedData() {
        let pyramid = makePyramid(base: syntheticColumns(count: 2_048), duration: 20.48)
        let data = pyramid.encoded()

        XCTAssertEqual(WaveformPyramid.decode(from: data), pyramid)
        XCTAssertNil(WaveformPyramid.decode(from: data.dropLast(8)))
        XCTAssertNil(WaveformPyramid.decode(from: Data()))
        var extraByte = data
        extraByte.append(0)
        XCTAssertNil(WaveformPyramid.decode(from: extraByte))
    }

    func testDecodeRejectsInconsistentMetadata() {
        let base = syntheticColumns(count: 2_048)
        let levels = WaveformPyramid.makeLevels(base: base, framesPerBucket: 160)
        let inconsistent = WaveformPyramid(
            sampleRate: 16_000,
            framesPerBucket: 160,
            frameCount: 327_680,
            duration: 1_000,
            levels: levels,
            sourceSize: 1,
            sourceModifiedAt: 2
        )
        let nonFinite = WaveformPyramid(
            sampleRate: 16_000,
            framesPerBucket: 160,
            frameCount: 327_680,
            duration: .nan,
            levels: levels,
            sourceSize: 1,
            sourceModifiedAt: 2
        )
        XCTAssertNil(WaveformPyramid.decode(from: inconsistent.encoded()))
        XCTAssertNil(WaveformPyramid.decode(from: nonFinite.encoded()))
    }

    func testLegacyColumnsPadAboveBaseResolution() {
        let base = syntheticColumns(count: 5)
        let pyramid = makePyramid(base: base, duration: 0.05)
        let columns = pyramid.legacyColumns(columnCount: 1_200)

        XCTAssertEqual(columns.count, 1_200)
        XCTAssertEqual(Array(columns.prefix(5)), base)
        XCTAssertTrue(columns.dropFirst(5).allSatisfy { $0.min == 0 && $0.max == 0 })
    }

    func testLegacyColumnsPadShortAudio() {
        let base = syntheticColumns(count: 5)
        let pyramid = makePyramid(base: base, duration: 0.05)
        let columns = pyramid.legacyColumns(columnCount: 600)

        XCTAssertEqual(columns.count, 600)
        XCTAssertEqual(Array(columns.prefix(5)), base)
        XCTAssertTrue(columns.dropFirst(5).allSatisfy { $0.min == 0 && $0.max == 0 })
    }

    func testTwoHourPyramidStaysCompact() {
        let base = syntheticColumns(count: 720_000)
        let pyramid = makePyramid(base: base, duration: 7_200)
        let data = pyramid.encoded()

        XCTAssertLessThan(data.count, 16 * 1_024 * 1_024)
        XCTAssertLessThanOrEqual(pyramid.levels.last?.columns.count ?? 0, WaveformPyramid.maximumOverviewColumns)
        XCTAssertEqual(pyramid.columns(timeRange: 0...7_200, targetCount: 600).count, 600)
        let detail = pyramid.columns(timeRange: 1_980...2_070, targetCount: 141)
        XCTAssertEqual(detail.count, 141)
        XCTAssertTrue(detail.allSatisfy { $0.min <= $0.max })
    }

    private func syntheticColumns(count: Int) -> [WaveformExtractor.Column] {
        var columns: [WaveformExtractor.Column] = []
        columns.reserveCapacity(count)
        for index in 0..<count {
            let minValue = -Float((index % 17) + 1) / 20
            let maxValue = Float((index % 23) + 1) / 25
            columns.append(.init(min: minValue, max: maxValue))
        }
        return columns
    }

    private func makePyramid(
        base: [WaveformExtractor.Column],
        duration: Double
    ) -> WaveformPyramid {
        WaveformPyramid(
            sampleRate: 16_000,
            framesPerBucket: 160,
            frameCount: Int((duration * 16_000).rounded()),
            duration: duration,
            levels: WaveformPyramid.makeLevels(base: base, framesPerBucket: 160),
            sourceSize: 1,
            sourceModifiedAt: 2
        )
    }

    private func directAggregate(
        _ base: [WaveformExtractor.Column],
        duration: Double,
        range: ClosedRange<Double>,
        targetCount: Int
    ) -> [WaveformExtractor.Column] {
        let bucketDuration = 160.0 / 16_000.0
        let span = (range.upperBound - range.lowerBound) / Double(targetCount)
        return (0..<targetCount).map { index in
            let startTime = range.lowerBound + span * Double(index)
            let endTime = index == targetCount - 1 ? range.upperBound : range.lowerBound + span * Double(index + 1)
            let start = min(max(Int(floor(startTime / bucketDuration)), 0), base.count - 1)
            let end = min(max(Int(ceil(endTime / bucketDuration)), start + 1), base.count)
            let slice = base[start..<end]
            return WaveformExtractor.Column(
                min: slice.map(\.min).min() ?? 0,
                max: slice.map(\.max).max() ?? 0
            )
        }
    }
}
