import BuzzLinkTranscription
import Foundation

final class NativeFireRedDecoder: ASRDecoding, @unchecked Sendable {
    private let recognizer: OpaquePointer
    private let punctuation: OpaquePointer
    private let queue = DispatchQueue(label: "com.beeuc.beecord.firered-decoder", qos: .userInitiated)

    init(model: ModelInstallation, punctuationModelURL: URL, threads: Int32 = 2) throws {
        var error = [CChar](repeating: 0, count: 1024)
        let pointer = model.fileURL("encoder.int8.onnx").path.withCString { encoder in
            model.fileURL("decoder.int8.onnx").path.withCString { decoder in
                model.fileURL("tokens.txt").path.withCString { tokens in
                    beecord_asr_create(encoder, decoder, tokens, threads, &error, error.count)
                }
            }
        }
        guard let pointer else {
            throw TranscriptionError.modelLoadFailed(Self.message(error))
        }
        let punctuationPointer = punctuationModelURL.path.withCString {
            beecord_punctuation_create($0, &error, error.count)
        }
        guard let punctuationPointer else {
            beecord_asr_destroy(pointer)
            throw TranscriptionError.modelLoadFailed(Self.message(error))
        }
        recognizer = pointer
        punctuation = punctuationPointer
    }

    deinit {
        beecord_punctuation_destroy(punctuation)
        beecord_asr_destroy(recognizer)
    }

    func decode(_ segment: SpeechSegment, request: TranscriptionRequest) async throws -> String {
        try Task.checkCancellation()
        let pcm = segment.samples.map { sample -> Int16 in
            let clamped = max(-1, min(1, sample))
            return Int16((clamped * 32_767).rounded())
        }
        return try await withCheckedThrowingContinuation { continuation in
            queue.async {
                if Task.isCancelled {
                    continuation.resume(throwing: CancellationError())
                    return
                }
                var text: UnsafeMutablePointer<CChar>?
                var error = [CChar](repeating: 0, count: 1024)
                let status = pcm.withUnsafeBytes { raw in
                    beecord_asr_decode_pcm16(
                        self.recognizer,
                        raw.bindMemory(to: Int16.self).baseAddress,
                        pcm.count,
                        &text,
                        &error,
                        error.count
                    )
                }
                guard status == 0, let text else {
                    continuation.resume(throwing: TranscriptionError.inferenceFailed(Self.message(error)))
                    return
                }
                defer { beecord_asr_free_text(text) }
                let rawResult = String(
                    decoding: UnsafeBufferPointer(start: text, count: Int(strlen(text))).map { UInt8(bitPattern: $0) },
                    as: UTF8.self
                )
                let punctuated = rawResult.withCString { input in
                    beecord_punctuation_add(self.punctuation, input, &error, error.count)
                }
                guard let punctuated else {
                    continuation.resume(throwing: TranscriptionError.inferenceFailed(Self.message(error)))
                    return
                }
                defer { beecord_punctuation_free_text(punctuated) }
                let result = String(
                    decoding: UnsafeBufferPointer(start: punctuated, count: Int(strlen(punctuated))).map { UInt8(bitPattern: $0) },
                    as: UTF8.self
                )
                continuation.resume(returning: result)
            }
        }
    }

    private static func message(_ buffer: [CChar]) -> String {
        String(decoding: buffer.prefix { $0 != 0 }.map { UInt8(bitPattern: $0) }, as: UTF8.self)
    }
}

struct SileroSpeechSegmenter: SpeechSegmenting {
    var modelURL: URL
    var threads: Int32

    init(modelURL: URL, threads: Int32 = 1) {
        self.modelURL = modelURL
        self.threads = threads
    }

    func segments(from chunks: AsyncThrowingStream<PCMChunk, Error>) -> AsyncThrowingStream<SpeechSegment, Error> {
        AsyncThrowingStream { continuation in
            let task = Task.detached {
                do {
                    let vad = try makeVAD(modelURL: modelURL, threads: threads)
                    defer { beecord_vad_destroy(vad) }
                    for try await chunk in chunks {
                        try Task.checkCancellation()
                        let pcm = chunk.samples.map { sample -> Int16 in
                            let clamped = max(-1, min(1, sample))
                            return Int16((clamped * 32_767).rounded())
                        }
                        var error = [CChar](repeating: 0, count: 1024)
                        let status = pcm.withUnsafeBytes { raw in
                            beecord_vad_accept_pcm16(
                                vad,
                                raw.bindMemory(to: Int16.self).baseAddress,
                                pcm.count,
                                &error,
                                error.count
                            )
                        }
                        guard status == 0 else {
                            throw TranscriptionError.inferenceFailed(Self.message(error))
                        }
                        try drain(vad, continuation: continuation)
                    }
                    var error = [CChar](repeating: 0, count: 1024)
                    guard beecord_vad_flush(vad, &error, error.count) == 0 else {
                        throw TranscriptionError.inferenceFailed(Self.message(error))
                    }
                    try drain(vad, continuation: continuation)
                    continuation.finish()
                } catch {
                    continuation.finish(throwing: error)
                }
            }
            continuation.onTermination = { _ in task.cancel() }
        }
    }

    private func makeVAD(modelURL: URL, threads: Int32) throws -> OpaquePointer {
        var error = [CChar](repeating: 0, count: 1024)
        let pointer = modelURL.path.withCString {
            beecord_vad_create($0, threads, &error, error.count)
        }
        guard let pointer else {
            throw TranscriptionError.modelLoadFailed(Self.message(error))
        }
        return pointer
    }

    private func drain(
        _ vad: OpaquePointer,
        continuation: AsyncThrowingStream<SpeechSegment, Error>.Continuation
    ) throws {
        while true {
            try Task.checkCancellation()
            var samples: UnsafeMutablePointer<Float>?
            var count: Int = 0
            var start: Int64 = 0
            var error = [CChar](repeating: 0, count: 1024)
            let status = beecord_vad_next_segment(vad, &samples, &count, &start, &error, error.count)
            if status == 1 { return }
            guard status == 0, let samples else {
                throw TranscriptionError.inferenceFailed(Self.message(error))
            }
            defer { beecord_vad_free_samples(samples) }
            let segment = SpeechSegment(
                samples: Array(UnsafeBufferPointer(start: samples, count: count)),
                startSample: start
            )
            continuation.yield(segment)
        }
    }

    private static func message(_ buffer: [CChar]) -> String {
        String(decoding: buffer.prefix { $0 != 0 }.map { UInt8(bitPattern: $0) }, as: UTF8.self)
    }
}

enum FireRedLocalProvider {
    static func make(
        modelStore: ModelStore,
        catalog: ModelCatalog? = nil,
        threads: Int32 = 2
    ) async throws -> any TranscriptionProvider {
        let resolvedCatalog: ModelCatalog
        if let catalog {
            resolvedCatalog = catalog
        } else {
            resolvedCatalog = try ModelCatalog.load()
        }
        let fireRed = try resolvedCatalog.model(id: "fireredasr2-aed-int8-2026-02-26")
        let silero = try resolvedCatalog.model(id: "silero-vad-2026-11-23")
        let punctuation = try resolvedCatalog.model(id: "sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12-int8")
        let fireRedInstallation = try await modelStore.install(model: fireRed)
        let sileroInstallation = try await modelStore.install(model: silero)
        let punctuationInstallation = try await modelStore.install(model: punctuation)
        let decoder = try NativeFireRedDecoder(
            model: fireRedInstallation,
            punctuationModelURL: punctuationInstallation.fileURL("model.int8.onnx"),
            threads: threads
        )
        let segmenter = SileroSpeechSegmenter(
            modelURL: sileroInstallation.fileURL("silero_vad.onnx"),
            threads: 1
        )
        return LocalPipelineProvider(
            id: "fireredasr2-aed",
            displayName: "FireRedASR2-AED（本地）",
            capabilities: TranscriptionCapabilities(
                languages: ["zh", "en"],
                supportsWordTimestamps: false,
                supportsConfidence: false,
                supportsSpeakerDiarization: false,
                supportsStreaming: false,
                requiresNetwork: false
            ),
            reader: StreamingPCMReader(),
            segmenter: segmenter,
            decoder: decoder,
            provenance: TranscriptDocument.Provenance(
                providerID: "fireredasr2-aed",
                modelID: fireRed.id,
                modelRevision: fireRed.revision,
                runtimeVersion: "sherpa-onnx 2.0.3",
                pipelineVersion: "beecord-local-v2"
            )
        )
    }
}
