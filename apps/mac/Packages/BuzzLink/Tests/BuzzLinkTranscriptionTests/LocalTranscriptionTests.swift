import BuzzLinkTranscription
import XCTest

final class LocalTranscriptionTests: XCTestCase {
    private func makeRequest(
        workDirectory: URL? = nil,
        durationMs: UInt32 = 2_000,
        audioURL: URL = URL(fileURLWithPath: "/tmp/audio.m4a")
    ) -> TranscriptionRequest {
        TranscriptionRequest(
            recordingID: "recording-1",
            audioURL: audioURL,
            durationMs: durationMs,
            inputFingerprint: "fingerprint-1",
            languageHint: "zh",
            workDirectoryURL: workDirectory
        )
    }

    private func makeProvider(
        reader: any PCMReading,
        decoder: any ASRDecoding,
        checkpointStore: TranscriptionCheckpointStore
    ) -> LocalPipelineProvider {
        LocalPipelineProvider(
            id: "local-test",
            displayName: "Local Test",
            capabilities: TranscriptionCapabilities(
                languages: ["zh", "en"],
                supportsWordTimestamps: false,
                supportsConfidence: false,
                supportsSpeakerDiarization: false,
                supportsStreaming: false,
                requiresNetwork: false
            ),
            reader: reader,
            segmenter: FixedWindowSpeechSegmenter(windowFrames: 16_000, minimumFrames: 1_600),
            decoder: decoder,
            provenance: TranscriptDocument.Provenance(
                providerID: "local-test",
                modelID: "mock-model",
                modelRevision: "revision-1",
                runtimeVersion: "runtime-1",
                pipelineVersion: "pipeline-1"
            ),
            checkpointStore: checkpointStore
        )
    }

    private func collect(_ stream: AsyncThrowingStream<TranscriptionEvent, Error>) async throws -> [TranscriptionEvent] {
        var events: [TranscriptionEvent] = []
        for try await event in stream { events.append(event) }
        return events
    }

    func testStreamingPCMReaderReadsMonoWAV() async throws {
        let audio = try XCTUnwrap(Bundle.module.url(forResource: "mono-16k", withExtension: "wav"))
        let request = makeRequest(audioURL: audio)
        let reader = StreamingPCMReader(inputBufferFrames: 1_024)
        let stream = reader.chunks(for: request)
        var sampleCount = 0
        var peak: Float = 0
        for try await chunk in stream {
            sampleCount += chunk.samples.count
            peak = max(peak, chunk.samples.map(abs).max() ?? 0)
        }
        XCTAssertEqual(sampleCount, 4_000)
        XCTAssertGreaterThan(peak, 0.1)
    }

    func testStreamingPCMReaderDownmixesAndResamples() async throws {
        let audio = try XCTUnwrap(Bundle.module.url(forResource: "stereo-48k", withExtension: "wav"))
        let request = makeRequest(audioURL: audio)
        let stream = StreamingPCMReader(inputBufferFrames: 4_096).chunks(for: request)
        var sampleCount = 0
        for try await chunk in stream { sampleCount += chunk.samples.count }
        XCTAssertEqual(sampleCount, 400, accuracy: 2)
    }

    func testPipelineEmitsSegmentsProgressAndCheckpoint() async throws {
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("pipeline-\(UUID().uuidString)", isDirectory: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let reader = MockPCMReader(chunks: [
            PCMChunk(samples: [Float](repeating: 0.1, count: 16_000), startSample: 0),
            PCMChunk(samples: [Float](repeating: 0.1, count: 16_000), startSample: 16_000)
        ])
        let decoder = MockDecoder()
        let store = TranscriptionCheckpointStore(directoryURL: root)
        let provider = makeProvider(reader: reader, decoder: decoder, checkpointStore: store)
        let events = try await collect(await provider.transcribe(request: makeRequest(workDirectory: root)))

        let segments = events.compactMap { event -> TranscriptSegment? in
            if case .segment(let segment) = event { return segment }
            return nil
        }
        XCTAssertEqual(segments.map(\.text), ["段1", "段2"])
        XCTAssertEqual(segments.map(\.startMs), [0, 1_000])
        XCTAssertEqual(segments.map(\.endMs), [1_000, 2_000])
        XCTAssertTrue(events.contains { if case .progress = $0 { return true }; return false })
        guard case .completed(let document)? = events.last else {
            return XCTFail("期望 completed")
        }
        XCTAssertEqual(document.segments, segments)
        let checkpoint = try store.load(inputFingerprint: "fingerprint-1", pipelineVersion: "pipeline-1")
        XCTAssertEqual(checkpoint?.segments, segments)
        let calls = await decoder.callCount
        XCTAssertEqual(calls, 2)
    }

    func testPipelineResumesWithoutRekeyingCompletedSegments() async throws {
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("pipeline-resume-\(UUID().uuidString)", isDirectory: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let reader = MockPCMReader(chunks: [
            PCMChunk(samples: [Float](repeating: 0.1, count: 16_000), startSample: 0),
            PCMChunk(samples: [Float](repeating: 0.1, count: 16_000), startSample: 16_000)
        ])
        let decoder = MockDecoder()
        let store = TranscriptionCheckpointStore(directoryURL: root)
        let provider = makeProvider(reader: reader, decoder: decoder, checkpointStore: store)
        _ = try await collect(await provider.transcribe(request: makeRequest(workDirectory: root)))
        let events = try await collect(await provider.transcribe(request: makeRequest(workDirectory: root)))

        let segments = events.compactMap { event -> TranscriptSegment? in
            if case .segment(let segment) = event { return segment }
            return nil
        }
        XCTAssertEqual(segments.count, 2)
        let calls = await decoder.callCount
        XCTAssertEqual(calls, 2)
    }

    func testPipelineFailurePreservesPartialCheckpoint() async throws {
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("pipeline-failure-\(UUID().uuidString)", isDirectory: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let reader = MockPCMReader(chunks: [
            PCMChunk(samples: [Float](repeating: 0.1, count: 16_000), startSample: 0),
            PCMChunk(samples: [Float](repeating: 0.1, count: 16_000), startSample: 16_000)
        ])
        let decoder = MockDecoder(failAt: 2)
        let store = TranscriptionCheckpointStore(directoryURL: root)
        let provider = makeProvider(reader: reader, decoder: decoder, checkpointStore: store)

        do {
            _ = try await collect(await provider.transcribe(request: makeRequest(workDirectory: root)))
            XCTFail("期望推理失败")
        } catch let error as TranscriptionError {
            XCTAssertEqual(error, .inferenceFailed("mock failure"))
        }
        let checkpoint = try store.load(inputFingerprint: "fingerprint-1", pipelineVersion: "pipeline-1")
        XCTAssertEqual(checkpoint?.segments.count, 1)
    }

}

private struct MockPCMReader: PCMReading {
    var chunks: [PCMChunk]

    func chunks(for request: TranscriptionRequest) -> AsyncThrowingStream<PCMChunk, Error> {
        AsyncThrowingStream { continuation in
            for chunk in chunks { continuation.yield(chunk) }
            continuation.finish()
        }
    }
}

private actor MockDecoder: ASRDecoding {
    private(set) var callCount = 0
    private var failAt: Int?

    init(failAt: Int? = nil) {
        self.failAt = failAt
    }

    func decode(_ segment: SpeechSegment, request: TranscriptionRequest) async throws -> String {
        callCount += 1
        if callCount == failAt { throw TranscriptionError.inferenceFailed("mock failure") }
        return "段\(callCount)"
    }
}
