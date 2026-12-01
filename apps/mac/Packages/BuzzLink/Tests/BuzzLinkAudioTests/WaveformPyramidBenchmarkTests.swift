@testable import BuzzLinkAudio
import XCTest

final class WaveformPyramidBenchmarkTests: XCTestCase {
    func testTwoHourExtractionBenchmark() async throws {
        guard let path = ProcessInfo.processInfo.environment["WAVEFORM_BENCHMARK_M4A"] else {
            throw XCTSkip("设置 WAVEFORM_BENCHMARK_M4A 后运行 2 小时音频基准")
        }
        let url = URL(fileURLWithPath: path)
        let start = Date()
        let pyramid = try await WaveformExtractor.pyramid(m4aURL: url)
        let elapsed = Date().timeIntervalSince(start)
        let cacheURL = url.deletingLastPathComponent().appendingPathComponent(WaveformPyramid.cacheFileName)
        let cacheSize = (try? FileManager.default.attributesOfItem(atPath: cacheURL.path)[.size] as? Int) ?? 0
        let detail = pyramid.fixedTimeColumns()

        print("WAVEFORM_BENCHMARK duration=\(pyramid.duration) base=\(pyramid.baseColumns.count) detail=\(detail.count) levels=\(pyramid.levels.count) cache=\(cacheSize) elapsed=\(elapsed)")
        XCTAssertEqual(pyramid.baseColumns.count, 720_000, accuracy: 2)
        XCTAssertEqual(detail.count, 360_000, accuracy: 1)
        XCTAssertLessThan(cacheSize, 16 * 1_024 * 1_024)
        XCTAssertLessThan(elapsed, 30)
    }
}
