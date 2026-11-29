import Foundation

public struct MockTranscriptionProvider: TranscriptionProvider {
    public var id: String
    public var displayName: String
    public var capabilities: TranscriptionCapabilities
    public var segments: [TranscriptSegment]
    public var failure: TranscriptionError?
    public var delayNanoseconds: UInt64
    public var provenance: TranscriptDocument.Provenance

    public init(
        id: String = "mock",
        displayName: String = "Mock",
        capabilities: TranscriptionCapabilities = TranscriptionCapabilities(
            languages: ["zh", "en"],
            supportsWordTimestamps: true,
            supportsConfidence: true,
            supportsSpeakerDiarization: false,
            supportsStreaming: false,
            requiresNetwork: false
        ),
        segments: [TranscriptSegment] = [],
        failure: TranscriptionError? = nil,
        delayNanoseconds: UInt64 = 0,
        provenance: TranscriptDocument.Provenance = TranscriptDocument.Provenance(
            providerID: "mock",
            modelID: "mock-model",
            modelRevision: "test",
            runtimeVersion: "test",
            pipelineVersion: "test"
        )
    ) {
        self.id = id
        self.displayName = displayName
        self.capabilities = capabilities
        self.segments = segments
        self.failure = failure
        self.delayNanoseconds = delayNanoseconds
        self.provenance = provenance
    }

    public func availability() async -> TranscriptionAvailability {
        .ready
    }

    public func transcribe(request: TranscriptionRequest) async -> AsyncThrowingStream<TranscriptionEvent, Error> {
        AsyncThrowingStream { continuation in
            let task = Task {
                if delayNanoseconds > 0 {
                    try? await Task.sleep(nanoseconds: delayNanoseconds)
                }
                guard !Task.isCancelled else {
                    continuation.finish()
                    return
                }
                continuation.yield(.progress(TranscriptionProgress(
                    requestID: request.id,
                    processedDurationMs: 0,
                    totalDurationMs: request.durationMs,
                    segmentCount: 0
                )))
                for (index, segment) in segments.enumerated() {
                    continuation.yield(.segment(segment))
                    continuation.yield(.progress(TranscriptionProgress(
                        requestID: request.id,
                        processedDurationMs: segment.endMs,
                        totalDurationMs: request.durationMs,
                        segmentCount: index + 1
                    )))
                }
                if let failure {
                    continuation.finish(throwing: failure)
                    return
                }
                let document = TranscriptDocument(
                    recordingID: request.recordingID,
                    segments: segments,
                    language: request.languageHint,
                    provenance: provenance,
                    inputFingerprint: request.inputFingerprint
                )
                continuation.yield(.completed(document))
                continuation.finish()
            }
            continuation.onTermination = { _ in task.cancel() }
        }
    }
}
