import Foundation

public struct TranscriptWord: Sendable, Codable, Equatable {
    public var text: String
    public var startMs: UInt32
    public var endMs: UInt32
    public var confidence: Float?

    public init(text: String, startMs: UInt32, endMs: UInt32, confidence: Float? = nil) {
        self.text = text
        self.startMs = startMs
        self.endMs = endMs
        self.confidence = confidence
    }
}

public struct TranscriptSegment: Sendable, Codable, Equatable {
    public var id: String
    public var startMs: UInt32
    public var endMs: UInt32
    public var text: String
    public var confidence: Float?
    public var words: [TranscriptWord]
    public var speakerID: String?

    public init(
        id: String,
        startMs: UInt32,
        endMs: UInt32,
        text: String,
        confidence: Float? = nil,
        words: [TranscriptWord] = [],
        speakerID: String? = nil
    ) {
        self.id = id
        self.startMs = startMs
        self.endMs = endMs
        self.text = text
        self.confidence = confidence
        self.words = words
        self.speakerID = speakerID
    }
}

public struct TranscriptDocument: Sendable, Codable, Equatable {
    public struct Provenance: Sendable, Codable, Equatable {
        public var providerID: String
        public var modelID: String
        public var modelRevision: String?
        public var runtimeVersion: String?
        public var pipelineVersion: String

        public init(
            providerID: String,
            modelID: String,
            modelRevision: String? = nil,
            runtimeVersion: String? = nil,
            pipelineVersion: String
        ) {
            self.providerID = providerID
            self.modelID = modelID
            self.modelRevision = modelRevision
            self.runtimeVersion = runtimeVersion
            self.pipelineVersion = pipelineVersion
        }
    }

    public static let currentSchemaVersion = 1

    public var schemaVersion: Int
    public var recordingID: String
    public var segments: [TranscriptSegment]
    public var language: String?
    public var provenance: Provenance
    public var inputFingerprint: String
    public var createdAt: Date

    public init(
        schemaVersion: Int = currentSchemaVersion,
        recordingID: String,
        segments: [TranscriptSegment],
        language: String? = nil,
        provenance: Provenance,
        inputFingerprint: String,
        createdAt: Date = Date()
    ) {
        self.schemaVersion = schemaVersion
        self.recordingID = recordingID
        self.segments = segments
        self.language = language
        self.provenance = provenance
        self.inputFingerprint = inputFingerprint
        self.createdAt = createdAt
    }

    public func validate() throws {
        guard schemaVersion == Self.currentSchemaVersion else {
            throw TranscriptionError.storageFailed("不支持的 transcript schema：\(schemaVersion)")
        }
        guard !recordingID.isEmpty else {
            throw TranscriptionError.storageFailed("recordingID 不能为空")
        }
        guard !inputFingerprint.isEmpty else {
            throw TranscriptionError.storageFailed("inputFingerprint 不能为空")
        }
        guard !provenance.providerID.isEmpty, !provenance.modelID.isEmpty,
              !provenance.pipelineVersion.isEmpty else {
            throw TranscriptionError.storageFailed("转写来源字段不能为空")
        }
        var previousStart: UInt32?
        var ids = Set<String>()
        for segment in segments {
            guard !segment.id.isEmpty, ids.insert(segment.id).inserted else {
                throw TranscriptionError.storageFailed("分段 ID 为空或重复：\(segment.id)")
            }
            guard segment.startMs <= segment.endMs else {
                throw TranscriptionError.storageFailed("分段结束时间早于开始时间：\(segment.id)")
            }
            if let previousStart, segment.startMs < previousStart {
                throw TranscriptionError.storageFailed("分段未按时间排序：\(segment.id)")
            }
            previousStart = segment.startMs
            for word in segment.words {
                guard word.startMs <= word.endMs,
                      word.startMs >= segment.startMs, word.endMs <= segment.endMs else {
                    throw TranscriptionError.storageFailed("词级时间戳越界：\(segment.id)")
                }
            }
        }
    }
}
