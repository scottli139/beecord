import Foundation

public enum TranscriptStoreError: Error, LocalizedError, Sendable, Equatable {
    case alreadyExists
    case invalidDocument(String)
    case readFailed(String)
    case writeFailed(String)

    public var errorDescription: String? {
        switch self {
        case .alreadyExists:
            return "transcript.json 已存在"
        case .invalidDocument(let message):
            return "转写文档无效：\(message)"
        case .readFailed(let message):
            return "转写文档读取失败：\(message)"
        case .writeFailed(let message):
            return "转写文档写入失败：\(message)"
        }
    }
}

public struct TranscriptStore: Sendable {
    public static let fileName = "transcript.json"

    public let directoryURL: URL

    public init(directoryURL: URL) {
        self.directoryURL = directoryURL
    }

    public var transcriptURL: URL {
        directoryURL.appendingPathComponent(Self.fileName, isDirectory: false)
    }

    @discardableResult
    public func write(_ document: TranscriptDocument, overwrite: Bool = false) throws -> URL {
        do {
            try document.validate()
        } catch let error as TranscriptionError {
            throw TranscriptStoreError.invalidDocument(error.localizedDescription)
        }

        let fileManager = FileManager.default
        try fileManager.createDirectory(at: directoryURL, withIntermediateDirectories: true)
        let destination = transcriptURL
        let exists = fileManager.fileExists(atPath: destination.path)
        if exists && !overwrite {
            throw TranscriptStoreError.alreadyExists
        }

        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        encoder.dateEncodingStrategy = .iso8601
        let data = try encoder.encode(document)
        let temporary = directoryURL.appendingPathComponent(".transcript-\(UUID().uuidString).tmp")
        try data.write(to: temporary, options: .atomic)
        defer { try? fileManager.removeItem(at: temporary) }

        if exists {
            let history = directoryURL.appendingPathComponent("History", isDirectory: true)
            try fileManager.createDirectory(at: history, withIntermediateDirectories: true)
            let archived = history.appendingPathComponent("transcript-\(UUID().uuidString).json")
            try fileManager.moveItem(at: destination, to: archived)
        }
        try fileManager.moveItem(at: temporary, to: destination)
        return destination
    }

    public func read() throws -> TranscriptDocument {
        do {
            let data = try Data(contentsOf: transcriptURL)
            let decoder = JSONDecoder()
            decoder.dateDecodingStrategy = .iso8601
            let document = try decoder.decode(TranscriptDocument.self, from: data)
            try document.validate()
            return document
        } catch let error as TranscriptStoreError {
            throw error
        } catch let error as TranscriptionError {
            throw TranscriptStoreError.invalidDocument(error.localizedDescription)
        } catch {
            throw TranscriptStoreError.readFailed(error.localizedDescription)
        }
    }
}
