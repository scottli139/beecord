import AVFoundation
import Foundation

public struct CloudAudioChunk: Sendable, Equatable {
    public var url: URL
    public var offsetMs: UInt32
    public var durationMs: UInt32
    public var isTemporary: Bool

    public init(url: URL, offsetMs: UInt32, durationMs: UInt32, isTemporary: Bool = false) {
        self.url = url
        self.offsetMs = offsetMs
        self.durationMs = durationMs
        self.isTemporary = isTemporary
    }
}

public protocol CloudAudioChunking: Sendable {
    func chunks(for request: TranscriptionRequest, config: CloudTranscriptionProvider.Config) async throws -> [CloudAudioChunk]
}

public struct AVFoundationCloudAudioChunker: CloudAudioChunking {
    public init() {}

    public func chunks(for request: TranscriptionRequest, config: CloudTranscriptionProvider.Config) async throws -> [CloudAudioChunk] {
        let attributes = try FileManager.default.attributesOfItem(atPath: request.audioURL.path)
        let size = (attributes[.size] as? NSNumber)?.int64Value ?? 0
        if size > 0, size <= config.maxUploadBytes {
            return [CloudAudioChunk(url: request.audioURL, offsetMs: 0, durationMs: request.durationMs)]
        }
        let asset = AVURLAsset(url: request.audioURL)
        let duration = try await asset.load(.duration).seconds
        guard duration.isFinite, duration > 0 else {
            throw TranscriptionError.audioDecodeFailed("无法读取音频时长")
        }
        let chunkSeconds = max(1, config.chunkDurationSeconds)
        let chunkCount = Int(ceil(duration / chunkSeconds))
        let directory = FileManager.default.temporaryDirectory
            .appendingPathComponent("beecord-cloud-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        var chunks: [CloudAudioChunk] = []
        do {
            for index in 0..<chunkCount {
                let start = Double(index) * chunkSeconds
                let length = min(chunkSeconds, duration - start)
                let output = directory.appendingPathComponent("chunk-\(index).m4a")
                guard let exporter = AVAssetExportSession(asset: asset, presetName: AVAssetExportPresetAppleM4A) else {
                    throw TranscriptionError.audioDecodeFailed("无法创建音频分块导出器")
                }
                exporter.timeRange = CMTimeRange(start: CMTime(seconds: start, preferredTimescale: 1_000), duration: CMTime(seconds: length, preferredTimescale: 1_000))
                exporter.outputURL = output
                exporter.outputFileType = .m4a
                do {
                    try await exporter.export(to: output, as: .m4a)
                } catch {
                    throw TranscriptionError.audioDecodeFailed(error.localizedDescription)
                }
                chunks.append(CloudAudioChunk(
                    url: output,
                    offsetMs: UInt32(start * 1_000),
                    durationMs: UInt32(length * 1_000),
                    isTemporary: true
                ))
            }
            return chunks
        } catch {
            try? FileManager.default.removeItem(at: directory)
            throw error
        }
    }
}

public struct CloudTranscriptionProvider: TranscriptionProvider {
    public struct Config: Sendable, Equatable {
        public var baseURL: URL
        public var model: String
        public var maxUploadBytes: Int64
        public var chunkDurationSeconds: Double
        public var languageHint: String?

        public init(
            baseURL: URL,
            model: String,
            maxUploadBytes: Int64 = 24 * 1024 * 1024,
            chunkDurationSeconds: Double = 600,
            languageHint: String? = nil
        ) {
            self.baseURL = baseURL
            self.model = model
            self.maxUploadBytes = maxUploadBytes
            self.chunkDurationSeconds = chunkDurationSeconds
            self.languageHint = languageHint
        }
    }

    public var id: String { "cloud-openai-compatible" }
    public var displayName: String { "云端音频转写" }
    public var capabilities: TranscriptionCapabilities {
        TranscriptionCapabilities(
            languages: [],
            supportsWordTimestamps: true,
            supportsConfidence: false,
            supportsSpeakerDiarization: false,
            supportsStreaming: false,
            requiresNetwork: true
        )
    }

    public var config: Config
    public var credential: @Sendable () async throws -> String
    public var session: URLSession
    public var chunker: any CloudAudioChunking
    public var provenance: TranscriptDocument.Provenance

    public init(
        config: Config,
        credential: @escaping @Sendable () async throws -> String,
        session: URLSession = .shared,
        chunker: any CloudAudioChunking = AVFoundationCloudAudioChunker(),
        provenance: TranscriptDocument.Provenance = TranscriptDocument.Provenance(
            providerID: "cloud-openai-compatible",
            modelID: "cloud-model",
            runtimeVersion: "openai-compatible",
            pipelineVersion: "beecord-cloud-v1"
        )
    ) {
        self.config = config
        self.credential = credential
        self.session = session
        self.chunker = chunker
        self.provenance = provenance
    }

    public func availability() async -> TranscriptionAvailability {
        .ready
    }

    public func transcribe(request: TranscriptionRequest) async -> AsyncThrowingStream<TranscriptionEvent, Error> {
        AsyncThrowingStream { continuation in
            let task = Task {
                do {
                    let apiKey = try await credential()
                    guard !apiKey.isEmpty else {
                        throw TranscriptionError.unavailable(.notConfigured)
                    }
                    var resolvedProvenance = provenance
                    resolvedProvenance.modelID = config.model
                    let chunks = try await chunker.chunks(for: request, config: config)
                    defer {
                        for chunk in chunks where chunk.isTemporary {
                            try? FileManager.default.removeItem(at: chunk.url)
                        }
                    }
                    var segments: [TranscriptSegment] = []
                    for (index, chunk) in chunks.enumerated() {
                        try Task.checkCancellation()
                        let response = try await upload(chunk, request: request, apiKey: apiKey)
                        let chunkSegments = try Self.parse(response, offsetMs: chunk.offsetMs)
                        segments.append(contentsOf: chunkSegments)
                        for segment in chunkSegments {
                            continuation.yield(.segment(segment))
                        }
                        let processed = min(request.durationMs, chunk.offsetMs + chunk.durationMs)
                        continuation.yield(.progress(TranscriptionProgress(
                            requestID: request.id,
                            processedDurationMs: processed,
                            totalDurationMs: request.durationMs,
                            segmentCount: segments.count
                        )))
                        if index + 1 < chunks.count {
                            try Task.checkCancellation()
                        }
                    }
                    let document = TranscriptDocument(
                        recordingID: request.recordingID,
                        segments: segments,
                        language: config.languageHint ?? request.languageHint,
                        provenance: resolvedProvenance,
                        inputFingerprint: request.inputFingerprint
                    )
                    continuation.yield(.completed(document))
                    continuation.finish()
                } catch {
                    continuation.finish(throwing: error)
                }
            }
            continuation.onTermination = { _ in
                task.cancel()
            }
        }
    }

    private func upload(_ chunk: CloudAudioChunk, request: TranscriptionRequest, apiKey: String) async throws -> Data {
        guard config.baseURL.scheme == "https" else {
            throw TranscriptionError.invalidRequest("云端转写 Endpoint 必须使用 HTTPS")
        }
        let endpoint = config.baseURL.appendingPathComponent("audio/transcriptions")
        let boundary = "beecord-\(UUID().uuidString)"
        var body = Data()
        func appendField(_ name: String, _ value: String) {
            body.append(contentsOf: "--\(boundary)\r\nContent-Disposition: form-data; name=\"\(name)\"\r\n\r\n".utf8)
            body.append(contentsOf: value.utf8)
            body.append(contentsOf: "\r\n".utf8)
        }
        appendField("model", config.model)
        appendField("response_format", "verbose_json")
        appendField("timestamp_granularities[]", "segment")
        if let language = config.languageHint ?? request.languageHint {
            appendField("language", language)
        }
        body.append(contentsOf: "--\(boundary)\r\nContent-Disposition: form-data; name=\"file\"; filename=\"\(chunk.url.lastPathComponent)\"\r\nContent-Type: audio/mp4\r\n\r\n".utf8)
        body.append(try Data(contentsOf: chunk.url))
        body.append(contentsOf: "\r\n--\(boundary)--\r\n".utf8)

        var request = URLRequest(url: endpoint)
        request.httpMethod = "POST"
        request.setValue("Bearer \(apiKey)", forHTTPHeaderField: "Authorization")
        request.setValue("multipart/form-data; boundary=\(boundary)", forHTTPHeaderField: "Content-Type")
        request.httpBody = body
        let (data, response) = try await session.data(for: request)
        guard let http = response as? HTTPURLResponse else {
            throw TranscriptionError.unknown("云端转写响应无效")
        }
        guard (200..<300).contains(http.statusCode) else {
            throw TranscriptionError.unknown("云端转写 HTTP \(http.statusCode)")
        }
        return data
    }

    private static func parse(_ data: Data, offsetMs: UInt32) throws -> [TranscriptSegment] {
        struct Response: Decodable {
            var segments: [Segment]?
            var text: String?
            struct Segment: Decodable {
                var start: Double
                var end: Double
                var text: String
            }
        }
        let response: Response
        do {
            response = try JSONDecoder().decode(Response.self, from: data)
        } catch {
            throw TranscriptionError.unknown("云端转写响应解析失败：\(error.localizedDescription)")
        }
        if let segments = response.segments {
            return segments.enumerated().map { index, segment in
                TranscriptSegment(
                    id: "cloud-\(offsetMs)-\(index)",
                    startMs: offsetMs + UInt32(max(0, segment.start * 1_000)),
                    endMs: offsetMs + UInt32(max(0, segment.end * 1_000)),
                    text: segment.text
                )
            }
        }
        guard let text = response.text, !text.isEmpty else {
            throw TranscriptionError.unknown("云端转写响应没有正文")
        }
        return [TranscriptSegment(id: "cloud-\(offsetMs)", startMs: offsetMs, endMs: offsetMs, text: text)]
    }
}
