import Foundation

public struct TranscriptionCapabilities: Sendable, Equatable {
    public var languages: Set<String>
    public var supportsWordTimestamps: Bool
    public var supportsConfidence: Bool
    public var supportsSpeakerDiarization: Bool
    public var supportsStreaming: Bool
    public var requiresNetwork: Bool

    public init(
        languages: Set<String>,
        supportsWordTimestamps: Bool,
        supportsConfidence: Bool,
        supportsSpeakerDiarization: Bool,
        supportsStreaming: Bool,
        requiresNetwork: Bool
    ) {
        self.languages = languages
        self.supportsWordTimestamps = supportsWordTimestamps
        self.supportsConfidence = supportsConfidence
        self.supportsSpeakerDiarization = supportsSpeakerDiarization
        self.supportsStreaming = supportsStreaming
        self.requiresNetwork = requiresNetwork
    }
}

public enum TranscriptionUnavailabilityReason: String, Sendable, Codable, Equatable {
    case modelNotInstalled
    case unsupportedArchitecture
    case insufficientDiskSpace
    case networkUnavailable
    case notConfigured
    case unknown
}

public enum TranscriptionAvailability: Sendable, Equatable {
    case ready
    case unavailable(reason: TranscriptionUnavailabilityReason, message: String)
}

public struct TranscriptionRequest: Sendable, Equatable {
    public struct Options: Sendable, Equatable {
        public var enableWordTimestamps: Bool
        public var enableSpeakerDiarization: Bool

        public init(enableWordTimestamps: Bool = false, enableSpeakerDiarization: Bool = false) {
            self.enableWordTimestamps = enableWordTimestamps
            self.enableSpeakerDiarization = enableSpeakerDiarization
        }
    }

    public let id: UUID
    public let recordingID: String
    public let audioURL: URL
    public let durationMs: UInt32
    public let inputFingerprint: String
    public var languageHint: String?
    public var options: Options
    public var workDirectoryURL: URL?

    public init(
        id: UUID = UUID(),
        recordingID: String,
        audioURL: URL,
        durationMs: UInt32,
        inputFingerprint: String,
        languageHint: String? = nil,
        options: Options = Options(),
        workDirectoryURL: URL? = nil
    ) {
        self.id = id
        self.recordingID = recordingID
        self.audioURL = audioURL
        self.durationMs = durationMs
        self.inputFingerprint = inputFingerprint
        self.languageHint = languageHint
        self.options = options
        self.workDirectoryURL = workDirectoryURL
    }
}

public struct TranscriptionProgress: Sendable, Equatable {
    public let requestID: UUID
    public let processedDurationMs: UInt32
    public let totalDurationMs: UInt32
    public let segmentCount: Int

    public init(
        requestID: UUID,
        processedDurationMs: UInt32,
        totalDurationMs: UInt32,
        segmentCount: Int
    ) {
        self.requestID = requestID
        self.processedDurationMs = processedDurationMs
        self.totalDurationMs = totalDurationMs
        self.segmentCount = segmentCount
    }

    public var fraction: Double {
        guard totalDurationMs > 0 else { return 0 }
        return min(1, Double(processedDurationMs) / Double(totalDurationMs))
    }
}

public enum TranscriptionError: Error, LocalizedError, Sendable, Equatable {
    case invalidRequest(String)
    case unavailable(TranscriptionUnavailabilityReason)
    case modelLoadFailed(String)
    case audioDecodeFailed(String)
    case inferenceFailed(String)
    case storageFailed(String)
    case cancelled
    case unknown(String)

    public var errorDescription: String? {
        switch self {
        case .invalidRequest(let message): return "转写请求无效：\(message)"
        case .unavailable(let reason): return "转写 Provider 不可用：\(reason.rawValue)"
        case .modelLoadFailed(let message): return "模型加载失败：\(message)"
        case .audioDecodeFailed(let message): return "音频解码失败：\(message)"
        case .inferenceFailed(let message): return "语音识别失败：\(message)"
        case .storageFailed(let message): return "转写产物写入失败：\(message)"
        case .cancelled: return "转写已取消"
        case .unknown(let message): return "转写失败：\(message)"
        }
    }
}

public enum TranscriptionEvent: Sendable, Equatable {
    case progress(TranscriptionProgress)
    case segment(TranscriptSegment)
    case completed(TranscriptDocument)
    case failed(TranscriptionError)
}

public protocol TranscriptionProvider: Sendable {
    var id: String { get }
    var displayName: String { get }
    var capabilities: TranscriptionCapabilities { get }

    func availability() async -> TranscriptionAvailability
    func transcribe(request: TranscriptionRequest) async -> AsyncThrowingStream<TranscriptionEvent, Error>
    func cancel(requestID: UUID) async
}

public extension TranscriptionProvider {
    func cancel(requestID: UUID) async {}
}
