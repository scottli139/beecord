import BuzzLinkTranscription
import CryptoKit
import XCTest

final class ModelStoreTests: XCTestCase {
    private func sha256(_ data: Data) -> String {
        SHA256.hash(data: data).map { String(format: "%02x", $0) }.joined()
    }

    private func makeModel(
        archive: Data,
        files: [String: Data],
        archiveSHA256: String? = nil
    ) -> ModelDefinition {
        ModelDefinition(
            id: "test-model",
            displayName: "Test Model",
            providerID: "test-provider",
            revision: "revision-1",
            license: "Apache-2.0",
            archive: ModelArchiveDefinition(
                filename: "model.tar.bz2",
                sizeBytes: Int64(archive.count),
                sha256: archiveSHA256 ?? sha256(archive),
                urls: [URL(string: "https://example.com/model.tar.bz2")!]
            ),
            files: files.map { path, data in
                ModelFileDefinition(path: path, sizeBytes: Int64(data.count), sha256: sha256(data))
            }.sorted { $0.path < $1.path },
            runtime: ModelRuntimeDefinition(
                sherpaOnnxVersion: "test",
                sampleRate: 16_000,
                channels: 1,
                bitsPerSample: 16,
                featureDim: 80,
                decodingMethod: "greedy_search",
                recommendedMaxSpeechSeconds: 20,
                upstreamMaxSpeechSeconds: 60
            )
        )
    }

    private func makeExtractor(files: [String: Data]) -> @Sendable (URL, URL) throws -> Void {
        { _, destination in
            try FileManager.default.createDirectory(at: destination, withIntermediateDirectories: true)
            for (path, data) in files {
                let url = destination.appendingPathComponent(path)
                try FileManager.default.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
                try data.write(to: url)
            }
        }
    }

    func testBundledCatalogLoadsFireRedModel() throws {
        let catalog = try ModelCatalog.load()
        XCTAssertEqual(catalog.models.count, 3)
        XCTAssertEqual(try catalog.model(id: "fireredasr2-aed-int8-2026-02-26").archive.sizeBytes, 838_589_068)
        XCTAssertEqual(try catalog.model(id: "silero-vad-2026-11-23").archive.sizeBytes, 643_854)
        XCTAssertEqual(
            try catalog.model(id: "sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12-int8").archive.sizeBytes,
            64_717_756
        )
    }

    func testImportArchivePublishesAndValidates() async throws {
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("model-import-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let archive = Data("archive".utf8)
        let files = ["encoder.onnx": Data("encoder".utf8), "tokens.txt": Data("tokens".utf8)]
        let model = makeModel(archive: archive, files: files)
        let source = root.appendingPathComponent("source.tar.bz2")
        try archive.write(to: source)
        let store = ModelStore(
            rootURL: root.appendingPathComponent("models"),
            extractor: makeExtractor(files: files),
            availableCapacity: { 1_000_000_000 }
        )

        let installation = try await store.importArchive(from: source, model: model)
        XCTAssertEqual(try Data(contentsOf: installation.fileURL("encoder.onnx")), files["encoder.onnx"])
        XCTAssertTrue(FileManager.default.fileExists(atPath: installation.directoryURL.appendingPathComponent(".beecord-model.json").path))
        try await store.validateInstallation(installation)
        let again = try await store.importArchive(from: source, model: model)
        XCTAssertEqual(again.directoryURL, installation.directoryURL)
        XCTAssertEqual(again.model, installation.model)
        XCTAssertLessThan(abs(again.installedAt.timeIntervalSince(installation.installedAt)), 0.001)
        try await store.delete(modelID: model.id, revision: model.revision)
        let afterDelete = try await store.installation(for: model)
        XCTAssertNil(afterDelete)
    }

    func testRangeDownloadResumesFromPartialFile() async throws {
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("model-download-\(UUID().uuidString)", isDirectory: true)
        defer {
            RangeURLProtocol.storage.remove(url: "https://example.com/model.tar.bz2")
            try? FileManager.default.removeItem(at: root)
        }
        let archive = Data((0..<10).map { UInt8($0) })
        let files = ["encoder.onnx": Data("encoder".utf8)]
        let model = makeModel(archive: archive, files: files)
        RangeURLProtocol.storage.register(data: archive, url: model.archive.urls[0])
        let partial = root.appendingPathComponent("models/.partial/test-model/model.tar.bz2")
        try FileManager.default.createDirectory(at: partial.deletingLastPathComponent(), withIntermediateDirectories: true)
        try archive.prefix(4).write(to: partial)
        let config = URLSessionConfiguration.ephemeral
        config.protocolClasses = [RangeURLProtocol.self]
        let store = ModelStore(
            rootURL: root.appendingPathComponent("models"),
            session: URLSession(configuration: config),
            chunkSize: 4,
            extractor: makeExtractor(files: files),
            availableCapacity: { 1_000_000_000 }
        )

        let installation = try await store.install(model: model)
        XCTAssertEqual(try Data(contentsOf: installation.fileURL("encoder.onnx")), files["encoder.onnx"])
        XCTAssertEqual(RangeURLProtocol.storage.ranges(), ["bytes=4-7", "bytes=8-9"])
        XCTAssertFalse(FileManager.default.fileExists(atPath: partial.path))
    }

    func testCancelledDownloadKeepsPartialForResume() async throws {
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("model-cancel-\(UUID().uuidString)", isDirectory: true)
        defer {
            RangeURLProtocol.storage.remove(url: "https://example.com/model.tar.bz2")
            try? FileManager.default.removeItem(at: root)
        }
        let archive = Data((0..<12).map { UInt8($0) })
        let files = ["encoder.onnx": Data("encoder".utf8)]
        let model = makeModel(archive: archive, files: files)
        let paused = expectation(description: "second range request paused")
        RangeURLProtocol.storage.register(
            data: archive,
            url: model.archive.urls[0],
            pauseRange: "bytes=4-7",
            onPause: { paused.fulfill() }
        )
        let config = URLSessionConfiguration.ephemeral
        config.protocolClasses = [RangeURLProtocol.self]
        let store = ModelStore(
            rootURL: root.appendingPathComponent("models"),
            session: URLSession(configuration: config),
            chunkSize: 4,
            extractor: makeExtractor(files: files),
            availableCapacity: { 1_000_000_000 }
        )

        let task = Task { try await store.install(model: model) }
        await fulfillment(of: [paused], timeout: 5)
        task.cancel()
        do {
            _ = try await task.value
            XCTFail("期望取消中断下载")
        } catch is CancellationError {
        }
        let partial = root.appendingPathComponent("models/.partial/test-model/model.tar.bz2")
        XCTAssertEqual(try Data(contentsOf: partial), archive.prefix(4))
        let installed = try await store.installation(for: model)
        XCTAssertNil(installed)
    }

    func testFullResponseDownloadReplacesPartialFile() async throws {
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("model-full-response-\(UUID().uuidString)", isDirectory: true)
        defer {
            RangeURLProtocol.storage.remove(url: "https://example.com/model.tar.bz2")
            try? FileManager.default.removeItem(at: root)
        }
        let archive = Data((0..<12).map { UInt8($0) })
        let files = ["encoder.onnx": Data("encoder".utf8)]
        let model = makeModel(archive: archive, files: files)
        RangeURLProtocol.storage.register(data: archive, url: model.archive.urls[0], ignoreRange: true)
        let partial = root.appendingPathComponent("models/.partial/test-model/model.tar.bz2")
        try FileManager.default.createDirectory(at: partial.deletingLastPathComponent(), withIntermediateDirectories: true)
        try archive.prefix(4).write(to: partial)
        let config = URLSessionConfiguration.ephemeral
        config.protocolClasses = [RangeURLProtocol.self]
        let store = ModelStore(
            rootURL: root.appendingPathComponent("models"),
            session: URLSession(configuration: config),
            chunkSize: 4,
            extractor: makeExtractor(files: files),
            availableCapacity: { 1_000_000_000 }
        )

        let installation = try await store.install(model: model)
        XCTAssertEqual(try Data(contentsOf: installation.fileURL("encoder.onnx")), files["encoder.onnx"])
        XCTAssertEqual(RangeURLProtocol.storage.ranges(), ["bytes=4-7"])
        XCTAssertFalse(FileManager.default.fileExists(atPath: partial.path))
    }

    func testImportRawSingleFileModel() async throws {
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("model-raw-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let raw = Data("raw-model".utf8)
        var model = makeModel(archive: raw, files: ["silero_vad.onnx": raw])
        model.archive.filename = "silero_vad.onnx"
        let source = root.appendingPathComponent("silero_vad.onnx")
        try raw.write(to: source)
        let store = ModelStore(
            rootURL: root.appendingPathComponent("models"),
            availableCapacity: { 1_000_000_000 }
        )

        let installation = try await store.importArchive(from: source, model: model)
        XCTAssertEqual(try Data(contentsOf: installation.fileURL("silero_vad.onnx")), raw)
        try await store.validateInstallation(installation)
    }

    func testChecksumMismatchRejectsArchive() async throws {
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("model-checksum-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let archive = Data("archive".utf8)
        let model = makeModel(archive: archive, files: ["encoder.onnx": Data("encoder".utf8)], archiveSHA256: String(repeating: "0", count: 64))
        let source = root.appendingPathComponent("source.tar.bz2")
        try archive.write(to: source)
        let store = ModelStore(
            rootURL: root.appendingPathComponent("models"),
            extractor: makeExtractor(files: ["encoder.onnx": Data("encoder".utf8)]),
            availableCapacity: { 1_000_000_000 }
        )

        do {
            _ = try await store.importArchive(from: source, model: model)
            XCTFail("期望校验失败")
        } catch let error as ModelStoreError {
            guard case .checksumMismatch = error else {
                return XCTFail("实际错误：\(error)")
            }
        }
        let installed = try await store.installation(for: model)
        XCTAssertNil(installed)
    }

    func testInsufficientDiskSpaceRejectsBeforeDownload() async throws {
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("model-space-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let model = makeModel(archive: Data("archive".utf8), files: ["encoder.onnx": Data("encoder".utf8)])
        let modelRoot = root.appendingPathComponent("models")
        let store = ModelStore(
            rootURL: modelRoot,
            extractor: makeExtractor(files: ["encoder.onnx": Data("encoder".utf8)]),
            availableCapacity: { 0 }
        )
        XCTAssertFalse(FileManager.default.fileExists(atPath: modelRoot.path))

        do {
            _ = try await store.install(model: model)
            XCTFail("期望空间不足")
        } catch let error as ModelStoreError {
            guard case .insufficientDiskSpace = error else {
                return XCTFail("实际错误：\(error)")
            }
        }
        XCTAssertTrue(FileManager.default.fileExists(atPath: modelRoot.path), "容量检查前必须创建模型根目录")
    }
}

final class ArchiveExtractorTests: XCTestCase {
    func testExtractsSafeTarBzip2() throws {
        let archiveData = Data(base64Encoded: "QlpoOTFBWSZTWV+PWKcAAHn9gMqAAEBAA/UAAADuB55ACAggAFQyiaaDQB6jRtJ6gklGTQADTIB97cUIQauQhGXTQM7a6kCGBiUPMXiewjd5D9OTkJJE4CdEUWTdRnQjWqpb5crQgzS3JIH4u5IpwoSC/HrFOA==")!
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("archive-safe-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let archive = root.appendingPathComponent("model.tar.bz2")
        try archiveData.write(to: archive)
        try ArchiveExtractor.extract(archive: archive, to: root.appendingPathComponent("extracted"))
        let file = root.appendingPathComponent("extracted/root/encoder.onnx")
        XCTAssertEqual(try Data(contentsOf: file), Data("model-data".utf8))
    }

    func testExtractsLargeFileOnConcurrencyThread() async throws {
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("archive-large-\(UUID().uuidString)", isDirectory: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let payload = Data(repeating: 0xAB, count: 2 * 1024 * 1024)
        let sourceDirectory = root.appendingPathComponent("source", isDirectory: true)
        try FileManager.default.createDirectory(at: sourceDirectory, withIntermediateDirectories: true)
        try payload.write(to: sourceDirectory.appendingPathComponent("large.bin"))
        let archive = root.appendingPathComponent("large.tar.bz2")
        let tar = Process()
        tar.executableURL = URL(fileURLWithPath: "/usr/bin/tar")
        tar.arguments = ["--format=ustar", "-cjf", archive.path, "-C", sourceDirectory.path, "large.bin"]
        try tar.run()
        tar.waitUntilExit()
        XCTAssertEqual(tar.terminationStatus, 0)

        let destination = root.appendingPathComponent("extracted", isDirectory: true)
        try await Task.detached {
            try ArchiveExtractor.extract(archive: archive, to: destination)
        }.value
        XCTAssertEqual(try Data(contentsOf: destination.appendingPathComponent("large.bin")), payload)
    }

    func testRejectsTarPathTraversal() throws {
        let archiveData = Data(base64Encoded: "QlpoOTFBWSZTWUNdpXAAAFt7gMmAAADAAf8ACAB+AF5ACAggAFQyppiGTQep6gZPUEkoaAaNBpiB93iVIQdWIQh9IXkMsLkCGBjPSbauE5hCuIS8cJRYRPfnLWrargnzRVpUJIH4u5IpwoSCGu0rgA==")!
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("archive-unsafe-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: root) }
        let archive = root.appendingPathComponent("model.tar.bz2")
        try archiveData.write(to: archive)
        XCTAssertThrowsError(try ArchiveExtractor.extract(archive: archive, to: root.appendingPathComponent("extracted")))
        XCTAssertFalse(FileManager.default.fileExists(atPath: root.appendingPathComponent("escape.txt").path))
    }
}

private final class RangeURLProtocol: URLProtocol, @unchecked Sendable {
    final class Storage: @unchecked Sendable {
        private let lock = NSLock()
        private var dataByURL: [String: Data] = [:]
        private var requestedRanges: [String] = []
        private var pauseRange: String?
        private var pauseHandler: (() -> Void)?
        private var ignoreRange = false

        func register(data: Data, url: URL, pauseRange: String? = nil, ignoreRange: Bool = false, onPause: (() -> Void)? = nil) {
            lock.withLock {
                dataByURL[url.absoluteString] = data
                self.pauseRange = pauseRange
                self.ignoreRange = ignoreRange
                pauseHandler = onPause
            }
        }

        func remove(url: String) {
            lock.withLock {
                dataByURL.removeValue(forKey: url)
                requestedRanges.removeAll()
                pauseRange = nil
                pauseHandler = nil
                ignoreRange = false
            }
        }

        func ignoresRange() -> Bool {
            lock.withLock { ignoreRange }
        }

        func shouldPause(range: String) -> Bool {
            lock.withLock { pauseRange == range }
        }

        func handlePause() {
            lock.withLock { pauseHandler?() }
        }

        func ranges() -> [String] {
            lock.withLock { requestedRanges }
        }

        func dataAndRange(for request: URLRequest) -> (Data, String)? {
            lock.withLock {
                guard let data = dataByURL[request.url?.absoluteString ?? ""],
                      let range = request.value(forHTTPHeaderField: "Range") else {
                    return nil
                }
                requestedRanges.append(range)
                return (data, range)
            }
        }
    }

    static let storage = Storage()
    private var paused = false

    override class func canInit(with request: URLRequest) -> Bool { true }
    override class func canonicalRequest(for request: URLRequest) -> URLRequest { request }

    override func startLoading() {
        guard let (data, range) = Self.storage.dataAndRange(for: request),
              range.hasPrefix("bytes=") else {
            client?.urlProtocol(self, didFailWithError: URLError(.badURL))
            return
        }
        let bounds = range.dropFirst("bytes=".count).split(separator: "-")
        guard bounds.count == 2,
              let start = Int(bounds[0]),
              let end = Int(bounds[1]),
              start >= 0, end >= start, end < data.count else {
            client?.urlProtocol(self, didFailWithError: URLError(.badURL))
            return
        }
        let ignoresRange = Self.storage.ignoresRange()
        let payload = ignoresRange ? data : data.subdata(in: start..<(end + 1))
        if Self.storage.shouldPause(range: range) {
            paused = true
            Self.storage.handlePause()
            return
        }
        let response = HTTPURLResponse(
            url: request.url!,
            statusCode: ignoresRange ? 200 : 206,
            httpVersion: "HTTP/1.1",
            headerFields: ignoresRange
                ? ["Content-Length": "\(data.count)"]
                : ["Content-Range": "bytes \(start)-\(end)/\(data.count)"]
        )!
        client?.urlProtocol(self, didReceive: response, cacheStoragePolicy: .notAllowed)
        client?.urlProtocol(self, didLoad: payload)
        client?.urlProtocolDidFinishLoading(self)
    }

    override func stopLoading() {
        if paused {
            paused = false
            client?.urlProtocol(self, didFailWithError: URLError(.cancelled))
        }
    }
}
