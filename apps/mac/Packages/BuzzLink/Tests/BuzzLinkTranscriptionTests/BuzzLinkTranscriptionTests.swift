import BuzzLinkTranscription
import XCTest

final class BuzzLinkTranscriptionTests: XCTestCase {
    private func makeRequest(id: UUID = UUID()) -> TranscriptionRequest {
        TranscriptionRequest(
            id: id,
            recordingID: "recording-1",
            audioURL: URL(fileURLWithPath: "/tmp/audio.m4a"),
            durationMs: 2_000,
            inputFingerprint: "fingerprint-1",
            languageHint: "zh"
        )
    }

    private func makeSegment(id: String = "segment-1", text: String = "测试") -> TranscriptSegment {
        TranscriptSegment(id: id, startMs: 0, endMs: 1_000, text: text)
    }

    private func makeDocument(text: String = "测试") -> TranscriptDocument {
        TranscriptDocument(
            recordingID: "recording-1",
            segments: [makeSegment(text: text)],
            language: "zh",
            provenance: TranscriptDocument.Provenance(
                providerID: "mock",
                modelID: "mock-model",
                modelRevision: "revision-1",
                runtimeVersion: "runtime-1",
                pipelineVersion: "pipeline-1"
            ),
            inputFingerprint: "fingerprint-1",
            createdAt: Date(timeIntervalSince1970: 1_760_000_000)
        )
    }

    func testTranscriptDocumentCodableRoundTrip() throws {
        let document = makeDocument()
        let encoder = JSONEncoder()
        encoder.dateEncodingStrategy = .iso8601
        let data = try encoder.encode(document)
        let decoder = JSONDecoder()
        decoder.dateDecodingStrategy = .iso8601
        let decoded = try decoder.decode(TranscriptDocument.self, from: data)
        XCTAssertEqual(decoded, document)
    }

    func testTranscriptStoreWritesAtomicallyAndReadsBack() throws {
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("transcript-store-\(UUID().uuidString)", isDirectory: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let store = TranscriptStore(directoryURL: root)
        let document = makeDocument()

        let url = try store.write(document)
        XCTAssertEqual(url.lastPathComponent, "transcript.json")
        XCTAssertEqual(try store.read(), document)
        let files = try FileManager.default.contentsOfDirectory(atPath: root.path)
        XCTAssertEqual(files, ["transcript.json"])
    }

    func testTranscriptStorePreservesHistoryOnExplicitOverwrite() throws {
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("transcript-history-\(UUID().uuidString)", isDirectory: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let store = TranscriptStore(directoryURL: root)
        try store.write(makeDocument(text: "旧正文"))
        XCTAssertThrowsError(try store.write(makeDocument(text: "未确认覆盖"))) { error in
            XCTAssertEqual(error as? TranscriptStoreError, .alreadyExists)
        }

        try store.write(makeDocument(text: "新正文"), overwrite: true)
        XCTAssertEqual(try store.read().segments.first?.text, "新正文")
        let history = try FileManager.default.contentsOfDirectory(
            at: root.appendingPathComponent("History", isDirectory: true),
            includingPropertiesForKeys: nil
        )
        XCTAssertEqual(history.count, 1)
    }

    func testMockProviderEmitsProgressSegmentAndCompletion() async throws {
        let provider = MockTranscriptionProvider(segments: [makeSegment()])
        let stream = await provider.transcribe(request: makeRequest())
        var events: [TranscriptionEvent] = []
        for try await event in stream {
            events.append(event)
        }

        XCTAssertTrue(events.contains { if case .progress = $0 { return true }; return false })
        XCTAssertTrue(events.contains { if case .segment = $0 { return true }; return false })
        guard case .completed(let document)? = events.last else {
            return XCTFail("期望 completed，实际 \(events)")
        }
        XCTAssertEqual(document.segments, [makeSegment()])
    }

    func testCoordinatorTurnsProviderFailureIntoEvent() async {
        let provider = MockTranscriptionProvider(failure: .inferenceFailed("boom"))
        let coordinator = TranscriptionCoordinator()
        let collector = EventCollector()
        _ = await coordinator.run(provider: provider, request: makeRequest()) {
            await collector.append($0)
        }
        await waitUntil { await collector.events.contains { if case .failed = $0 { return true }; return false } }

        guard case .failed(let error)? = await collector.events.last else {
            return XCTFail("期望 failed 事件")
        }
        XCTAssertEqual(error, .inferenceFailed("boom"))
    }

    func testCoordinatorFiltersLateEventsFromPreviousRequest() async {
        let provider = ControlledTranscriptionProvider()
        let coordinator = TranscriptionCoordinator()
        let collector = EventCollector()
        let oldRequest = makeRequest()
        let newRequest = makeRequest()
        _ = await coordinator.run(provider: provider, request: oldRequest) {
            await collector.append($0)
        }
        _ = await coordinator.run(provider: provider, request: newRequest) {
            await collector.append($0)
        }

        await provider.emit(.segment(makeSegment(text: "旧请求")), requestID: oldRequest.id)
        await provider.emit(.segment(makeSegment(text: "新请求")), requestID: newRequest.id)
        await provider.finish(requestID: oldRequest.id)
        await provider.finish(requestID: newRequest.id)
        await waitUntil { await collector.events.count == 1 }

        let segments = await collector.events.compactMap { event -> TranscriptSegment? in
            if case .segment(let segment) = event { return segment }
            return nil
        }
        XCTAssertEqual(segments.map(\.text), ["新请求"])
    }

    func testCoordinatorCancellationStopsEventDelivery() async {
        let provider = ControlledTranscriptionProvider()
        let coordinator = TranscriptionCoordinator()
        let noEvents = expectation(description: "取消后不得投递事件")
        noEvents.isInverted = true
        let request = makeRequest()
        _ = await coordinator.run(provider: provider, request: request) { _ in
            noEvents.fulfill()
        }

        await coordinator.cancelAll()
        await provider.emit(.segment(makeSegment()), requestID: request.id)
        await provider.finish(requestID: request.id)
        await fulfillment(of: [noEvents], timeout: 0.2)
    }

    private func waitUntil(timeout: TimeInterval = 2, _ predicate: @escaping () async -> Bool) async {
        let deadline = ProcessInfo.processInfo.systemUptime + timeout
        while ProcessInfo.processInfo.systemUptime < deadline {
            if await predicate() { return }
            try? await Task.sleep(for: .milliseconds(10))
        }
        let satisfied = await predicate()
        XCTAssertTrue(satisfied, "条件在超时前未满足")
    }
}

private actor EventCollector {
    private(set) var events: [TranscriptionEvent] = []

    func append(_ event: TranscriptionEvent) {
        events.append(event)
    }
}

private actor ControlledTranscriptionProvider: TranscriptionProvider {
    let id = "controlled"
    let displayName = "Controlled"
    let capabilities = TranscriptionCapabilities(
        languages: ["zh", "en"],
        supportsWordTimestamps: false,
        supportsConfidence: false,
        supportsSpeakerDiarization: false,
        supportsStreaming: false,
        requiresNetwork: false
    )

    private var continuations: [UUID: AsyncThrowingStream<TranscriptionEvent, Error>.Continuation] = [:]

    func availability() async -> TranscriptionAvailability {
        .ready
    }

    func transcribe(request: TranscriptionRequest) async -> AsyncThrowingStream<TranscriptionEvent, Error> {
        AsyncThrowingStream { continuation in
            continuations[request.id] = continuation
        }
    }

    func emit(_ event: TranscriptionEvent, requestID: UUID) {
        continuations[requestID]?.yield(event)
    }

    func finish(requestID: UUID) {
        continuations.removeValue(forKey: requestID)?.finish()
    }

    func cancel(requestID: UUID) async {
        finish(requestID: requestID)
    }
}
