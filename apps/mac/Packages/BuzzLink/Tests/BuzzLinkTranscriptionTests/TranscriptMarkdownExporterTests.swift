import BuzzLinkTranscription
import XCTest

final class TranscriptMarkdownExporterTests: XCTestCase {
    private func makeDocument(
        recordingID: String = "recording-1",
        segments: [TranscriptSegment]? = nil,
        revision: String? = "2026-02-26"
    ) -> TranscriptDocument {
        TranscriptDocument(
            recordingID: recordingID,
            segments: segments ?? [
                TranscriptSegment(id: "segment-1", startMs: 0, endMs: 4_000, text: "好，那我们开始今天的周会。"),
                TranscriptSegment(id: "segment-2", startMs: 85_000, endMs: 90_000, text: "首先是协议进展。")
            ],
            language: "zh",
            provenance: TranscriptDocument.Provenance(
                providerID: "local",
                modelID: "FireRedASR2-AED",
                modelRevision: revision,
                runtimeVersion: "runtime-1",
                pipelineVersion: "pipeline-1"
            ),
            inputFingerprint: "fingerprint-1",
            createdAt: Date(timeIntervalSince1970: 1_760_000_000)
        )
    }

    private func makeMetadata(
        recordingID: String = "recording-1",
        title: String = "产品讨论录音",
        durationMs: UInt32 = 1_938_000,
        recordedAt: Date? = ISO8601DateFormatter().date(from: "2026-12-14T06:30:00Z"),
        utcOffsetMin: Int? = 480
    ) -> TranscriptMarkdownMetadata {
        TranscriptMarkdownMetadata(
            recordingID: recordingID,
            title: title,
            durationMs: durationMs,
            recordedAt: recordedAt,
            recordedAtUtcOffsetMin: utcOffsetMin
        )
    }

    private func makeTemporaryDirectory() throws -> URL {
        let url = FileManager.default.temporaryDirectory
            .appendingPathComponent("transcript-markdown-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: url, withIntermediateDirectories: true)
        return url
    }

    func testRenderProducesReadableMarkdownWithOriginalRecordingOffset() {
        let markdown = TranscriptMarkdownExporter.render(
            document: makeDocument(),
            metadata: makeMetadata(),
            timeZone: TimeZone(secondsFromGMT: 0)!
        )
        XCTAssertEqual(markdown, """
        # 产品讨论录音

        - 录制时间：2026-12-14 14:30:00 +08:00
        - 时长：00:32:18
        - 转写模型：FireRedASR2-AED（2026-02-26）

        ## 转写正文

        [00:00:00] 好，那我们开始今天的周会。

        [00:01:25] 首先是协议进展。

        """)
    }

    func testRenderNormalizesSpecialTextAndFormatsLongRecording() {
        let document = makeDocument(
            segments: [
                TranscriptSegment(id: "blank", startMs: 0, endMs: 1_000, text: "  \n"),
                TranscriptSegment(
                    id: "multiline",
                    startMs: 3_723_000,
                    endMs: 3_724_000,
                    text: "  第一行\r\n第二行\n\n第三行 *重点*  "
                )
            ],
            revision: nil
        )
        let markdown = TranscriptMarkdownExporter.render(
            document: document,
            metadata: makeMetadata(
                title: "  产品\n讨论  ",
                durationMs: 3_723_000,
                recordedAt: nil,
                utcOffsetMin: nil
            )
        )
        XCTAssertEqual(markdown, """
        # 产品 讨论

        - 录制时间：未知
        - 时长：01:02:03
        - 转写模型：FireRedASR2-AED

        ## 转写正文

        [01:02:03] 第一行 第二行 第三行 *重点*

        """)
    }

    func testRenderMarksEmptyTranscript() {
        let markdown = TranscriptMarkdownExporter.render(
            document: makeDocument(segments: []),
            metadata: makeMetadata()
        )
        XCTAssertTrue(markdown.contains("## 转写正文\n\n未识别到语音内容\n"))
        XCTAssertFalse(markdown.contains("[00:"))
    }

    func testPreferredFileNameSanitizesTitleAndFallsBackToRecordingID() {
        XCTAssertEqual(
            TranscriptMarkdownExporter.preferredFileName(title: "周会/产品:评审", recordingID: "recording-1"),
            "周会-产品-评审-转写.md"
        )
        XCTAssertEqual(
            TranscriptMarkdownExporter.preferredFileName(title: " \n ", recordingID: "recording/1"),
            "recording-1-转写.md"
        )
        XCTAssertEqual(
            TranscriptMarkdownExporter.preferredFileName(title: "", recordingID: ""),
            "录音-转写.md"
        )
    }

    func testExportReadsPersistedDocumentAndWritesUTF8Atomically() throws {
        let root = try makeTemporaryDirectory()
        defer { try? FileManager.default.removeItem(at: root) }
        let document = makeDocument()
        let metadata = makeMetadata()
        try TranscriptStore(directoryURL: root).write(document)
        let destination = root.appendingPathComponent("导出.md")
        try Data("旧内容".utf8).write(to: destination)

        try TranscriptMarkdownExporter.export(
            sourceDirectory: root,
            metadata: metadata,
            destination: destination,
            timeZone: TimeZone(secondsFromGMT: 0)!
        )

        let data = try Data(contentsOf: destination)
        let expected = TranscriptMarkdownExporter.render(
            document: document,
            metadata: metadata,
            timeZone: TimeZone(secondsFromGMT: 0)!
        )
        XCTAssertEqual(data, Data(expected.utf8))
        XCTAssertFalse(data.starts(with: [0xEF, 0xBB, 0xBF]))
    }

    func testExportRejectsMismatchedRecordingWithoutCreatingFile() throws {
        let root = try makeTemporaryDirectory()
        defer { try? FileManager.default.removeItem(at: root) }
        try TranscriptStore(directoryURL: root).write(makeDocument(recordingID: "another-recording"))
        let destination = root.appendingPathComponent("导出.md")

        XCTAssertThrowsError(try TranscriptMarkdownExporter.export(
            sourceDirectory: root,
            metadata: makeMetadata(),
            destination: destination
        )) { error in
            XCTAssertEqual(
                error as? TranscriptMarkdownExportError,
                .recordingMismatch(expected: "recording-1", actual: "another-recording")
            )
        }
        XCTAssertFalse(FileManager.default.fileExists(atPath: destination.path))
    }

    func testExportRejectsCorruptedTranscriptWithoutCreatingFile() throws {
        let root = try makeTemporaryDirectory()
        defer { try? FileManager.default.removeItem(at: root) }
        try Data("{".utf8).write(to: root.appendingPathComponent("transcript.json"))
        let destination = root.appendingPathComponent("导出.md")

        XCTAssertThrowsError(try TranscriptMarkdownExporter.export(
            sourceDirectory: root,
            metadata: makeMetadata(),
            destination: destination
        ))
        XCTAssertFalse(FileManager.default.fileExists(atPath: destination.path))
    }
}
