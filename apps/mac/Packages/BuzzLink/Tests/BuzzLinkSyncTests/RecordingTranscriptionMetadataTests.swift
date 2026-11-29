import BuzzLinkSync
import BuzzLinkTranscription
import XCTest

final class RecordingTranscriptionMetadataTests: XCTestCase {
    private func makeDocument(recordingID: String = "recording-1") -> TranscriptDocument {
        TranscriptDocument(
            recordingID: recordingID,
            segments: [
                TranscriptSegment(id: "segment-1", startMs: 0, endMs: 1_000, text: "测试")
            ],
            language: "zh",
            provenance: TranscriptDocument.Provenance(
                providerID: "mock",
                modelID: "mock-model",
                modelRevision: "revision-1",
                runtimeVersion: "runtime-1",
                pipelineVersion: "pipeline-1"
            ),
            inputFingerprint: "fingerprint-1",
            createdAt: Date(timeIntervalSince1970: 1_760_000_000)
        )
    }

    func testApplyTranscriptionUpdatesSchemaStatusAndProvenance() {
        var meta = SyncTestSupport.makeMeta(
            fileID: "REC_0001.OGG", size: 100, crc16: 123, durationMs: 1_000
        )
        let document = makeDocument()
        meta.applyTranscription(document, transcriptFile: "transcript.json")

        XCTAssertEqual(meta.schemaVersion, 3)
        XCTAssertEqual(meta.transcribe.status, "done")
        XCTAssertEqual(meta.transcription?.provenance, document.provenance)
        XCTAssertEqual(meta.transcription?.inputFingerprint, "fingerprint-1")
        XCTAssertEqual(meta.transcription?.transcriptFile, "transcript.json")
        XCTAssertEqual(meta.transcription?.createdAt, document.createdAt)
    }

    func testSchema3RoundTripPreservesTranscription() throws {
        var meta = SyncTestSupport.makeMeta(
            fileID: "REC_0001.OGG", size: 100, crc16: 123, durationMs: 1_000
        )
        meta.applyTranscription(makeDocument(), transcriptFile: "transcript.json")
        let encoder = JSONEncoder()
        encoder.dateEncodingStrategy = .iso8601
        let data = try encoder.encode(meta)
        let decoder = JSONDecoder()
        decoder.dateDecodingStrategy = .iso8601
        let decoded = try decoder.decode(RecordingMeta.self, from: data)

        XCTAssertEqual(decoded, meta)
        XCTAssertEqual(decoded.schemaVersion, 3)
        XCTAssertNotNil(decoded.transcription)
    }

    func testSchema2WithoutTranscriptionStillDecodes() throws {
        var meta = SyncTestSupport.makeMeta(
            fileID: "REC_0001.OGG", size: 100, crc16: 123, durationMs: 1_000
        )
        meta.schemaVersion = 2
        meta.transcription = nil
        let encoder = JSONEncoder()
        encoder.dateEncodingStrategy = .iso8601
        let data = try encoder.encode(meta)
        let object = try XCTUnwrap(JSONSerialization.jsonObject(with: data) as? [String: Any])
        XCTAssertNil(object["transcription"])

        let decoder = JSONDecoder()
        decoder.dateDecodingStrategy = .iso8601
        let decoded = try decoder.decode(RecordingMeta.self, from: data)
        XCTAssertEqual(decoded.schemaVersion, 2)
        XCTAssertNil(decoded.transcription)
    }
}
