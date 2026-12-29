import AVFoundation
import BuzzLinkAudio
import XCTest

/// 音频导出回归：AAC m4a → WAV 采样率／声道数取自 ASBD 而非 nominalFrameRate，
/// 参数非法或源文件损坏时抛 Swift Error，绝不在 AVAssetReaderTrackOutput 构造处闪退。
final class AudioExporterTests: XCTestCase {

    private var workDir: URL!

    override func setUpWithError() throws {
        workDir = FileManager.default.temporaryDirectory
            .appendingPathComponent("audio-exporter-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: workDir, withIntermediateDirectories: true)
    }

    override func tearDownWithError() throws {
        try? FileManager.default.removeItem(at: workDir)
    }

    private struct WavHeader {
        let riffSize: UInt32
        let audioFormat: UInt16
        let channels: UInt16
        let sampleRate: UInt32
        let byteRate: UInt32
        let blockAlign: UInt16
        let bitsPerSample: UInt16
        let dataSize: UInt32
    }

    private func parseWavHeader(_ data: Data) throws -> WavHeader {
        guard data.count >= 44 else {
            throw NSError(domain: "AudioExporterTests", code: 1)
        }
        func tag(_ range: Range<Int>) -> String {
            String(data: data.subdata(in: range), encoding: .ascii) ?? ""
        }
        func le16(_ offset: Int) -> UInt16 {
            UInt16(data[offset]) | (UInt16(data[offset + 1]) << 8)
        }
        func le32(_ offset: Int) -> UInt32 {
            UInt32(data[offset]) | (UInt32(data[offset + 1]) << 8) | (UInt32(data[offset + 2]) << 16) | (UInt32(data[offset + 3]) << 24)
        }
        XCTAssertEqual(tag(0..<4), "RIFF")
        XCTAssertEqual(tag(8..<12), "WAVE")
        XCTAssertEqual(tag(12..<16), "fmt ")
        XCTAssertEqual(tag(36..<40), "data")
        return WavHeader(
            riffSize: le32(4),
            audioFormat: le16(20),
            channels: le16(22),
            sampleRate: le32(24),
            byteRate: le32(28),
            blockAlign: le16(32),
            bitsPerSample: le16(34),
            dataSize: le32(40)
        )
    }

    private func makeTranscodedSourceDir() async throws -> URL {
        let oggFixture = try XCTUnwrap(Bundle.module.url(forResource: "sample-05s", withExtension: "ogg"))
        let sourceDir = workDir.appendingPathComponent("src-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: sourceDir, withIntermediateDirectories: true)
        try FileManager.default.copyItem(at: oggFixture, to: sourceDir.appendingPathComponent("audio.ogg"))
        let m4aURL = sourceDir.appendingPathComponent("audio.m4a")
        let result = await Transcoder().transcribe(oggURL: oggFixture, m4aURL: m4aURL)
        guard case .success(.transcribed) = result else {
            throw NSError(domain: "AudioExporterTests", code: 2, userInfo: [NSLocalizedDescriptionKey: "transcode failed: \(result)"])
        }
        return sourceDir
    }

    func testWAVExportFromTranscodedAACProducesValidPCM() async throws {
        let sourceDir = try await makeTranscodedSourceDir()
        let m4aURL = sourceDir.appendingPathComponent("audio.m4a")
        let asset = AVURLAsset(url: m4aURL)
        let expectedDuration = try await asset.load(.duration).seconds
        let tracks = try await asset.loadTracks(withMediaType: .audio)
        let track = try XCTUnwrap(tracks.first)
        let formatDescriptions = try await track.load(.formatDescriptions)
        let fd = try XCTUnwrap(formatDescriptions.first)
        let asbd = try XCTUnwrap(CMAudioFormatDescriptionGetStreamBasicDescription(fd)?.pointee)
        let expectedRate = Int(asbd.mSampleRate.rounded())
        let expectedChannels = Int(asbd.mChannelsPerFrame)
        XCTAssertGreaterThan(expectedRate, 8_000)

        let destURL = workDir.appendingPathComponent("out.wav")
        try await AudioExporter.export(sourceDirectory: sourceDir, format: "wav", destination: destURL)

        let wavData = try Data(contentsOf: destURL)
        let h = try parseWavHeader(wavData)
        XCTAssertEqual(h.audioFormat, 1)
        XCTAssertEqual(h.channels, UInt16(expectedChannels))
        XCTAssertEqual(h.sampleRate, UInt32(expectedRate))
        XCTAssertEqual(h.bitsPerSample, 16)
        XCTAssertEqual(h.blockAlign, UInt16(expectedChannels * 2))
        XCTAssertEqual(h.byteRate, h.sampleRate * UInt32(h.blockAlign))
        XCTAssertEqual(Int(h.dataSize), wavData.count - 44)
        XCTAssertEqual(Int(h.riffSize), wavData.count - 8)
        let wavDuration = Double(h.dataSize) / Double(h.byteRate)
        XCTAssertEqual(wavDuration, expectedDuration, accuracy: 0.5)
        XCTAssertTrue(wavData.dropFirst(44).contains(where: { $0 != 0 }), "PCM 数据不应全为零")

        let leftovers = try FileManager.default.contentsOfDirectory(atPath: workDir.path)
            .filter { $0.hasPrefix(".audio-export-") || $0.hasSuffix(".tmp") }
        XCTAssertTrue(leftovers.isEmpty, "成功后不应残留临时文件：\(leftovers)")
    }

    func testWAVExportReplacesExistingDestination() async throws {
        let sourceDir = try await makeTranscodedSourceDir()
        let destURL = workDir.appendingPathComponent("existing.wav")
        try Data("OLD-CONTENT".utf8).write(to: destURL)

        try await AudioExporter.export(sourceDirectory: sourceDir, format: "wav", destination: destURL)
        let data = try Data(contentsOf: destURL)
        XCTAssertGreaterThan(data.count, 44)
        _ = try parseWavHeader(data)
    }

    func testWAVExportCorruptSourceThrowsWithoutCrashingAndPreservesDestination() async throws {
        let sourceDir = workDir.appendingPathComponent("corrupt-src", isDirectory: true)
        try FileManager.default.createDirectory(at: sourceDir, withIntermediateDirectories: true)
        var junk = Data(count: 4096)
        for i in 0..<junk.count { junk[i] = UInt8((i * 37 + 11) & 0xFF) }
        try junk.write(to: sourceDir.appendingPathComponent("audio.m4a"))

        let destURL = workDir.appendingPathComponent("keep-me.wav")
        let sentinel = Data("KEEP-OLD".utf8)
        try sentinel.write(to: destURL)

        do {
            try await AudioExporter.export(sourceDirectory: sourceDir, format: "wav", destination: destURL)
            XCTFail("损坏源应抛错")
        } catch {
            // 预期抛出 Swift Error（非 Objective-C 未捕获异常），且目标旧文件未被破坏
        }
        XCTAssertEqual(try Data(contentsOf: destURL), sentinel)
    }

    func testWAVExportMissingSourceThrowsAndPreservesDestination() async throws {
        let sourceDir = workDir.appendingPathComponent("empty-src", isDirectory: true)
        try FileManager.default.createDirectory(at: sourceDir, withIntermediateDirectories: true)
        let destURL = workDir.appendingPathComponent("keep-me-too.wav")
        let sentinel = Data("STILL-HERE".utf8)
        try sentinel.write(to: destURL)

        do {
            try await AudioExporter.export(sourceDirectory: sourceDir, format: "wav", destination: destURL)
            XCTFail("缺失源应抛错")
        } catch let error as AudioExporter.ExportError {
            if case .sourceUnreadable = error {} else {
                XCTFail("预期 sourceUnreadable，实际 \(error)")
            }
        }
        XCTAssertEqual(try Data(contentsOf: destURL), sentinel)
    }

    func testExportCreatesNoSiblingTempFilesAndCleansContainerTemp() async throws {
        let sourceDir = try await makeTranscodedSourceDir()
        let destDir = workDir.appendingPathComponent("dest-only", isDirectory: true)
        try FileManager.default.createDirectory(at: destDir, withIntermediateDirectories: true)
        let tmpRoot = FileManager.default.temporaryDirectory
        let beforeTemp = Set((try? FileManager.default.contentsOfDirectory(atPath: tmpRoot.path)) ?? [])
            .filter { $0.hasPrefix("audio-export-") }

        try await AudioExporter.export(
            sourceDirectory: sourceDir, format: "wav", destination: destDir.appendingPathComponent("a.wav")
        )
        try await AudioExporter.export(
            sourceDirectory: sourceDir, format: "m4a", destination: destDir.appendingPathComponent("a.m4a")
        )

        let destEntries = try FileManager.default.contentsOfDirectory(atPath: destDir.path).sorted()
        XCTAssertEqual(destEntries, ["a.m4a", "a.wav"], "目标目录只出现最终导出文件，无临时文件旁路写入")
        let afterTemp = Set((try? FileManager.default.contentsOfDirectory(atPath: tmpRoot.path)) ?? [])
            .filter { $0.hasPrefix("audio-export-") }
        XCTAssertEqual(afterTemp, beforeTemp, "temporaryDirectory 中的临时导出子目录均已清理")
    }

    func testM4AMissingSourcePreservesExistingDestination() async throws {
        let emptyDir = workDir.appendingPathComponent("no-m4a-src", isDirectory: true)
        try FileManager.default.createDirectory(at: emptyDir, withIntermediateDirectories: true)
        let destURL = workDir.appendingPathComponent("keep.m4a")
        let sentinel = Data("KEEP-M4A".utf8)
        try sentinel.write(to: destURL)

        do {
            try await AudioExporter.export(sourceDirectory: emptyDir, format: "m4a", destination: destURL)
            XCTFail("缺失 m4a 源应抛错")
        } catch let error as AudioExporter.ExportError {
            if case .sourceUnreadable = error {} else { XCTFail("预期 sourceUnreadable，实际 \(error)") }
        }
        XCTAssertEqual(try Data(contentsOf: destURL), sentinel)
    }

    func testM4AAndOGGCopyAndUnknownFormatRejected() async throws {
        let sourceDir = try await makeTranscodedSourceDir()
        for format in ["m4a", "ogg"] {
            let dest = workDir.appendingPathComponent("copy.\(format)")
            try await AudioExporter.export(sourceDirectory: sourceDir, format: format, destination: dest)
            XCTAssertEqual(try Data(contentsOf: dest), try Data(contentsOf: sourceDir.appendingPathComponent("audio.\(format)")))
        }
        do {
            try await AudioExporter.export(sourceDirectory: sourceDir, format: "flac", destination: workDir.appendingPathComponent("x.flac"))
            XCTFail("不支持格式应抛错")
        } catch let error as AudioExporter.ExportError {
            if case .writeFailed = error {} else { XCTFail("预期 writeFailed，实际 \(error)") }
        }
    }
}
