import Foundation

public struct SpeechSegment: Sendable, Equatable {
    public var samples: [Float]
    public var startSample: Int64

    public init(samples: [Float], startSample: Int64) {
        self.samples = samples
        self.startSample = startSample
    }

    public var endSample: Int64 { startSample + Int64(samples.count) }
}

public protocol SpeechSegmenting: Sendable {
    func segments(
        from chunks: AsyncThrowingStream<PCMChunk, Error>
    ) -> AsyncThrowingStream<SpeechSegment, Error>
}

public protocol ASRDecoding: Sendable {
    func decode(
        _ segment: SpeechSegment,
        request: TranscriptionRequest
    ) async throws -> String
}

public struct FixedWindowSpeechSegmenter: SpeechSegmenting {
    public var windowFrames: Int
    public var minimumFrames: Int

    public init(windowFrames: Int = 16_000, minimumFrames: Int = 1_600) {
        self.windowFrames = windowFrames
        self.minimumFrames = minimumFrames
    }

    public func segments(
        from chunks: AsyncThrowingStream<PCMChunk, Error>
    ) -> AsyncThrowingStream<SpeechSegment, Error> {
        AsyncThrowingStream { continuation in
            let task = Task {
                var buffer: [Float] = []
                var bufferStart: Int64 = 0
                do {
                    for try await chunk in chunks {
                        try Task.checkCancellation()
                        if buffer.isEmpty { bufferStart = chunk.startSample }
                        buffer.append(contentsOf: chunk.samples)
                        while buffer.count >= windowFrames {
                            let samples = Array(buffer.prefix(windowFrames))
                            buffer.removeFirst(windowFrames)
                            bufferStart += Int64(windowFrames)
                            continuation.yield(SpeechSegment(samples: samples, startSample: bufferStart - Int64(windowFrames)))
                        }
                    }
                    try Task.checkCancellation()
                    if buffer.count >= minimumFrames {
                        continuation.yield(SpeechSegment(samples: buffer, startSample: bufferStart))
                    }
                    continuation.finish()
                } catch {
                    continuation.finish(throwing: error)
                }
            }
            continuation.onTermination = { _ in task.cancel() }
        }
    }
}

public struct LocalTranscriptionCheckpoint: Codable, Sendable, Equatable {
    public var schemaVersion: Int
    public var inputFingerprint: String
    public var pipelineVersion: String
    public var segments: [TranscriptSegment]
    public var processedSampleCount: Int64

    public init(
        schemaVersion: Int = 1,
        inputFingerprint: String,
        pipelineVersion: String,
        segments: [TranscriptSegment],
        processedSampleCount: Int64
    ) {
        self.schemaVersion = schemaVersion
        self.inputFingerprint = inputFingerprint
        self.pipelineVersion = pipelineVersion
        self.segments = segments
        self.processedSampleCount = processedSampleCount
    }
}

public struct TranscriptionCheckpointStore: Sendable {
    public var directoryURL: URL?

    public init(directoryURL: URL?) {
        self.directoryURL = directoryURL
    }

    private var fileURL: URL? {
        directoryURL?.appendingPathComponent(".transcription-checkpoint.json")
    }

    public func load(inputFingerprint: String, pipelineVersion: String) throws -> LocalTranscriptionCheckpoint? {
        guard let fileURL else { return nil }
        guard FileManager.default.fileExists(atPath: fileURL.path) else { return nil }
        let checkpoint = try JSONDecoder().decode(LocalTranscriptionCheckpoint.self, from: Data(contentsOf: fileURL))
        guard checkpoint.schemaVersion == 1,
              checkpoint.inputFingerprint == inputFingerprint,
              checkpoint.pipelineVersion == pipelineVersion else {
            return nil
        }
        return checkpoint
    }

    public func save(_ checkpoint: LocalTranscriptionCheckpoint) throws {
        guard let fileURL else { return }
        try FileManager.default.createDirectory(at: fileURL.deletingLastPathComponent(), withIntermediateDirectories: true)
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        try encoder.encode(checkpoint).write(to: fileURL, options: .atomic)
    }

    public func clear() throws {
        guard let fileURL else { return }
        try? FileManager.default.removeItem(at: fileURL)
    }
}

public struct LocalPipelineProvider: TranscriptionProvider {
    public var id: String
    public var displayName: String
    public var capabilities: TranscriptionCapabilities
    public var reader: any PCMReading
    public var segmenter: any SpeechSegmenting
    public var decoder: any ASRDecoding
    public var provenance: TranscriptDocument.Provenance
    public var checkpointStore: TranscriptionCheckpointStore

    public init(
        id: String,
        displayName: String,
        capabilities: TranscriptionCapabilities,
        reader: any PCMReading,
        segmenter: any SpeechSegmenting,
        decoder: any ASRDecoding,
        provenance: TranscriptDocument.Provenance,
        checkpointStore: TranscriptionCheckpointStore = TranscriptionCheckpointStore(directoryURL: nil)
    ) {
        self.id = id
        self.displayName = displayName
        self.capabilities = capabilities
        self.reader = reader
        self.segmenter = segmenter
        self.decoder = decoder
        self.provenance = provenance
        self.checkpointStore = checkpointStore
    }

    public func availability() async -> TranscriptionAvailability {
        .ready
    }

    public func transcribe(request: TranscriptionRequest) async -> AsyncThrowingStream<TranscriptionEvent, Error> {
        AsyncThrowingStream { continuation in
            let task = Task {
                do {
                    let activeCheckpointStore = TranscriptionCheckpointStore(
                        directoryURL: request.workDirectoryURL ?? checkpointStore.directoryURL
                    )
                    let checkpoint = try activeCheckpointStore.load(
                        inputFingerprint: request.inputFingerprint,
                        pipelineVersion: provenance.pipelineVersion
                    )
                    var segments = checkpoint?.segments ?? []
                    var processedSamples = checkpoint?.processedSampleCount ?? 0
                    for segment in segments {
                        continuation.yield(.segment(segment))
                    }
                    if let last = segments.last {
                        continuation.yield(.progress(TranscriptionProgress(
                            requestID: request.id,
                            processedDurationMs: last.endMs,
                            totalDurationMs: request.durationMs,
                            segmentCount: segments.count
                        )))
                    }

                    let chunks = reader.chunks(for: request)
                    let speechSegments = segmenter.segments(from: chunks)
                    for try await speechSegment in speechSegments {
                        try Task.checkCancellation()
                        if speechSegment.endSample <= processedSamples { continue }
                        let text = try await decoder.decode(speechSegment, request: request)
                        try Task.checkCancellation()
                        let segment = TranscriptSegment(
                            id: "segment-\(segments.count + 1)",
                            startMs: Self.milliseconds(fromSamples: speechSegment.startSample),
                            endMs: Self.milliseconds(fromSamples: speechSegment.endSample),
                            text: text
                        )
                        segments.append(segment)
                        processedSamples = speechSegment.endSample
                        continuation.yield(.segment(segment))
                        continuation.yield(.progress(TranscriptionProgress(
                            requestID: request.id,
                            processedDurationMs: segment.endMs,
                            totalDurationMs: request.durationMs,
                            segmentCount: segments.count
                        )))
                        try activeCheckpointStore.save(LocalTranscriptionCheckpoint(
                            inputFingerprint: request.inputFingerprint,
                            pipelineVersion: provenance.pipelineVersion,
                            segments: segments,
                            processedSampleCount: processedSamples
                        ))
                    }
                    try Task.checkCancellation()
                    let document = TranscriptDocument(
                        recordingID: request.recordingID,
                        segments: segments,
                        language: request.languageHint,
                        provenance: provenance,
                        inputFingerprint: request.inputFingerprint
                    )
                    continuation.yield(.completed(document))
                    continuation.finish()
                } catch is CancellationError {
                    continuation.finish()
                } catch {
                    continuation.finish(throwing: error)
                }
            }
            continuation.onTermination = { _ in task.cancel() }
        }
    }

    private static func milliseconds(fromSamples samples: Int64) -> UInt32 {
        UInt32(max(0, samples * 1_000 / 16_000))
    }
}
