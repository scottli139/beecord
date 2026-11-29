import BuzzLinkTranscription
import XCTest

final class CloudTranscriptionProviderTests: XCTestCase {
    private func makeRequest() -> TranscriptionRequest {
        TranscriptionRequest(
            recordingID: "recording-cloud",
            audioURL: URL(fileURLWithPath: "/tmp/audio.m4a"),
            durationMs: 120_000,
            inputFingerprint: "fingerprint-cloud",
            languageHint: "zh"
        )
    }

    private func makeProvider(
        session: URLSession,
        chunker: any CloudAudioChunking
    ) -> CloudTranscriptionProvider {
        CloudTranscriptionProvider(
            config: CloudTranscriptionProvider.Config(
                baseURL: URL(string: "https://example.com/v1")!,
                model: "cloud-asr-1"
            ),
            credential: { "test-key" },
            session: session,
            chunker: chunker,
            provenance: TranscriptDocument.Provenance(
                providerID: "cloud-openai-compatible",
                modelID: "placeholder",
                runtimeVersion: "test",
                pipelineVersion: "cloud-test"
            )
        )
    }

    func testCloudProviderParsesSegmentsAndProvenance() async throws {
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("cloud-provider-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let audio = root.appendingPathComponent("audio.m4a")
        try Data("audio".utf8).write(to: audio)
        CloudURLProtocol.storage.respond { _ in
            let json = #"{"segments":[{"start":0.5,"end":2.0,"text":"你好"}]}"#
            return (200, Data(json.utf8))
        }
        defer { CloudURLProtocol.storage.reset() }
        let config = URLSessionConfiguration.ephemeral
        config.protocolClasses = [CloudURLProtocol.self]
        let provider = makeProvider(
            session: URLSession(configuration: config),
            chunker: MockChunker(chunks: [CloudAudioChunk(url: audio, offsetMs: 0, durationMs: 120_000)])
        )
        let stream = await provider.transcribe(request: makeRequest())
        var events: [TranscriptionEvent] = []
        for try await event in stream { events.append(event) }

        guard case .completed(let document)? = events.last else {
            return XCTFail("期望 completed")
        }
        XCTAssertEqual(document.provenance.modelID, "cloud-asr-1")
        XCTAssertEqual(document.segments.first?.text, "你好")
        XCTAssertEqual(document.segments.first?.startMs, 500)
        XCTAssertEqual(document.segments.first?.endMs, 2_000)
    }

    func testCloudProviderOffsetsMultipleChunks() async throws {
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("cloud-chunks-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let first = root.appendingPathComponent("first.m4a")
        let second = root.appendingPathComponent("second.m4a")
        try Data("one".utf8).write(to: first)
        try Data("two".utf8).write(to: second)
        CloudURLProtocol.storage.respond { _ in
            let json = #"{"segments":[{"start":0,"end":1,"text":"段"}]}"#
            return (200, Data(json.utf8))
        }
        defer { CloudURLProtocol.storage.reset() }
        let config = URLSessionConfiguration.ephemeral
        config.protocolClasses = [CloudURLProtocol.self]
        let provider = makeProvider(
            session: URLSession(configuration: config),
            chunker: MockChunker(chunks: [
                CloudAudioChunk(url: first, offsetMs: 0, durationMs: 60_000),
                CloudAudioChunk(url: second, offsetMs: 60_000, durationMs: 60_000)
            ])
        )
        let stream = await provider.transcribe(request: makeRequest())
        var events: [TranscriptionEvent] = []
        for try await event in stream { events.append(event) }
        let segments = events.compactMap { event -> TranscriptSegment? in
            if case .segment(let segment) = event { return segment }
            return nil
        }
        XCTAssertEqual(segments.map(\.startMs), [0, 60_000])
    }

    func testCloudProviderMapsHTTPFailure() async {
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("cloud-error-\(UUID().uuidString)", isDirectory: true)
        try? FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let audio = root.appendingPathComponent("audio.m4a")
        try? Data("audio".utf8).write(to: audio)
        CloudURLProtocol.storage.respond { _ in (401, Data("unauthorized".utf8)) }
        defer { CloudURLProtocol.storage.reset() }
        let config = URLSessionConfiguration.ephemeral
        config.protocolClasses = [CloudURLProtocol.self]
        let provider = makeProvider(
            session: URLSession(configuration: config),
            chunker: MockChunker(chunks: [CloudAudioChunk(url: audio, offsetMs: 0, durationMs: 120_000)])
        )
        let stream = await provider.transcribe(request: makeRequest())
        do {
            for try await _ in stream {}
            XCTFail("期望 HTTP 失败")
        } catch let error as TranscriptionError {
            guard case .unknown(let message) = error else {
                return XCTFail("实际错误：\(error)")
            }
            XCTAssertTrue(message.contains("401"))
        } catch {
            XCTFail("意外错误：\(error)")
        }
    }
}

private struct MockChunker: CloudAudioChunking {
    var chunks: [CloudAudioChunk]

    func chunks(for request: TranscriptionRequest, config: CloudTranscriptionProvider.Config) async throws -> [CloudAudioChunk] {
        chunks
    }
}

private final class CloudURLProtocol: URLProtocol, @unchecked Sendable {
    final class Storage: @unchecked Sendable {
        private let lock = NSLock()
        private var handler: ((URLRequest) -> (Int, Data))?
        func respond(_ handler: @escaping (URLRequest) -> (Int, Data)) {
            lock.withLock { self.handler = handler }
        }
        func reset() {
            lock.withLock { handler = nil }
        }
        func response(for request: URLRequest) -> (Int, Data) {
            lock.withLock { handler?(request) ?? (500, Data()) }
        }
    }
    static let storage = Storage()
    override class func canInit(with request: URLRequest) -> Bool { true }
    override class func canonicalRequest(for request: URLRequest) -> URLRequest { request }
    override func startLoading() {
        let (status, data) = Self.storage.response(for: request)
        let response = HTTPURLResponse(url: request.url!, statusCode: status, httpVersion: "HTTP/1.1", headerFields: nil)!
        client?.urlProtocol(self, didReceive: response, cacheStoragePolicy: .notAllowed)
        client?.urlProtocol(self, didLoad: data)
        client?.urlProtocolDidFinishLoading(self)
    }
    override func stopLoading() {}
}
