import Foundation

public struct TranscriptMarkdownMetadata: Sendable, Equatable {
    public var recordingID: String
    public var title: String
    public var durationMs: UInt32
    public var recordedAt: Date?
    public var recordedAtUtcOffsetMin: Int?

    public init(
        recordingID: String,
        title: String,
        durationMs: UInt32,
        recordedAt: Date?,
        recordedAtUtcOffsetMin: Int?
    ) {
        self.recordingID = recordingID
        self.title = title
        self.durationMs = durationMs
        self.recordedAt = recordedAt
        self.recordedAtUtcOffsetMin = recordedAtUtcOffsetMin
    }
}

public enum TranscriptMarkdownExportError: Error, LocalizedError, Sendable, Equatable {
    case recordingMismatch(expected: String, actual: String)
    case writeFailed(String)

    public var errorDescription: String? {
        switch self {
        case .recordingMismatch(let expected, let actual):
            "转写文档与录音不匹配：期望 \(expected)，实际 \(actual)"
        case .writeFailed(let message):
            "Markdown 写入失败：\(message)"
        }
    }
}

public enum TranscriptMarkdownExporter {
    public static func render(
        document: TranscriptDocument,
        metadata: TranscriptMarkdownMetadata,
        timeZone: TimeZone = .current
    ) -> String {
        let title = nonEmptyInline(metadata.title) ?? nonEmptyInline(metadata.recordingID) ?? "录音"
        let revision = nonEmptyInline(document.provenance.modelRevision ?? "")
        let model = nonEmptyInline(document.provenance.modelID) ?? "未知"
        let modelDescription = revision.map { "\(model)（\($0)）" } ?? model
        var lines = [
            "# \(title)",
            "",
            "- 录制时间：\(recordedAtText(metadata.recordedAt, utcOffsetMin: metadata.recordedAtUtcOffsetMin, timeZone: timeZone))",
            "- 时长：\(timestamp(metadata.durationMs))",
            "- 转写模型：\(modelDescription)",
            "",
            "## 转写正文",
            ""
        ]
        let segments = document.segments.compactMap { segment -> String? in
            guard let text = nonEmptyInline(segment.text) else { return nil }
            return "[\(timestamp(segment.startMs))] \(text)"
        }
        if segments.isEmpty {
            lines.append("未识别到语音内容")
        } else {
            for (index, segment) in segments.enumerated() {
                if index > 0 { lines.append("") }
                lines.append(segment)
            }
        }
        return lines.joined(separator: "\n") + "\n"
    }

    public static func export(
        sourceDirectory: URL,
        metadata: TranscriptMarkdownMetadata,
        destination: URL,
        timeZone: TimeZone = .current
    ) throws {
        let document = try TranscriptStore(directoryURL: sourceDirectory).read()
        guard document.recordingID == metadata.recordingID else {
            throw TranscriptMarkdownExportError.recordingMismatch(
                expected: metadata.recordingID,
                actual: document.recordingID
            )
        }
        let markdown = render(document: document, metadata: metadata, timeZone: timeZone)
        do {
            try Data(markdown.utf8).write(to: destination, options: .atomic)
        } catch {
            throw TranscriptMarkdownExportError.writeFailed(error.localizedDescription)
        }
    }

    public static func preferredFileName(title: String, recordingID: String) -> String {
        let titleComponent = safeFileComponent(title)
        let idComponent = safeFileComponent(recordingID)
        let basename = titleComponent.isEmpty ? (idComponent.isEmpty ? "录音" : idComponent) : titleComponent
        return "\(basename)-转写.md"
    }

    private static func recordedAtText(_ date: Date?, utcOffsetMin: Int?, timeZone: TimeZone) -> String {
        guard let date else { return "未知" }
        let resolvedTimeZone: TimeZone
        let offsetMin: Int
        if let utcOffsetMin, (-1_440...1_440).contains(utcOffsetMin),
           let original = TimeZone(secondsFromGMT: utcOffsetMin * 60) {
            resolvedTimeZone = original
            offsetMin = utcOffsetMin
        } else {
            resolvedTimeZone = timeZone
            offsetMin = timeZone.secondsFromGMT(for: date) / 60
        }
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.calendar = Calendar(identifier: .gregorian)
        formatter.timeZone = resolvedTimeZone
        formatter.dateFormat = "yyyy-MM-dd HH:mm:ss"
        let sign = offsetMin < 0 ? "-" : "+"
        let absoluteOffset = abs(offsetMin)
        let offset = String(format: "%@%02d:%02d", sign, absoluteOffset / 60, absoluteOffset % 60)
        return "\(formatter.string(from: date)) \(offset)"
    }

    private static func timestamp(_ milliseconds: UInt32) -> String {
        let seconds = Int(milliseconds / 1_000)
        return String(format: "%02d:%02d:%02d", seconds / 3_600, (seconds % 3_600) / 60, seconds % 60)
    }

    private static func nonEmptyInline(_ value: String) -> String? {
        let normalized = value
            .replacingOccurrences(of: "\r\n", with: "\n")
            .replacingOccurrences(of: "\r", with: "\n")
            .components(separatedBy: .newlines)
            .map { $0.trimmingCharacters(in: .whitespaces) }
            .filter { !$0.isEmpty }
            .joined(separator: " ")
        return normalized.isEmpty ? nil : normalized
    }

    private static func safeFileComponent(_ value: String) -> String {
        let inline = nonEmptyInline(value) ?? ""
        let invalid = CharacterSet(charactersIn: "\\/:*?\"<>|")
        let mapped = inline.map { character -> Character in
            if character.unicodeScalars.contains(where: { invalid.contains($0) || CharacterSet.controlCharacters.contains($0) }) {
                return "-"
            }
            return character
        }
        return String(mapped).trimmingCharacters(in: CharacterSet(charactersIn: " ."))
    }
}
