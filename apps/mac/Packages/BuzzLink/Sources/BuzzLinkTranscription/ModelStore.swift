import CryptoKit
import Foundation

public struct ModelInstallation: Sendable, Equatable {
    public let model: ModelDefinition
    public let directoryURL: URL
    public let installedAt: Date

    public init(model: ModelDefinition, directoryURL: URL, installedAt: Date) {
        self.model = model
        self.directoryURL = directoryURL
        self.installedAt = installedAt
    }

    public func fileURL(_ relativePath: String) -> URL {
        directoryURL.appendingPathComponent(relativePath)
    }
}

public enum ModelStoreError: Error, LocalizedError, Sendable, Equatable {
    case invalidModel(String)
    case insufficientDiskSpace(required: Int64, available: Int64)
    case downloadFailed(String)
    case invalidResponse(String)
    case checksumMismatch(expected: String, actual: String)
    case extractionFailed(String)
    case fileMissing(String)
    case fileSizeMismatch(path: String, expected: Int64, actual: Int64)
    case installationFailed(String)

    public var errorDescription: String? {
        switch self {
        case .invalidModel(let message): return "模型定义无效：\(message)"
        case .insufficientDiskSpace(let required, let available):
            return "磁盘空间不足：需要 \(required) 字节，可用 \(available) 字节"
        case .downloadFailed(let message): return "模型下载失败：\(message)"
        case .invalidResponse(let message): return "模型下载响应无效：\(message)"
        case .checksumMismatch(let expected, let actual):
            return "SHA256 不匹配：期望 \(expected)，实际 \(actual)"
        case .extractionFailed(let message): return "模型解压失败：\(message)"
        case .fileMissing(let path): return "模型文件缺失：\(path)"
        case .fileSizeMismatch(let path, let expected, let actual):
            return "模型文件大小不匹配：\(path)，期望 \(expected)，实际 \(actual)"
        case .installationFailed(let message): return "模型安装失败：\(message)"
        }
    }
}

public actor ModelStore {
    private struct InstallationMarker: Codable, Sendable {
        var modelID: String
        var revision: String
        var archiveSHA256: String
        var installedAtEpoch: Double
    }

    public let rootURL: URL
    private let session: URLSession
    private let extractor: @Sendable (URL, URL) throws -> Void
    private let availableCapacity: @Sendable () throws -> Int64
    private let chunkSize: Int

    public init(
        rootURL: URL,
        session: URLSession = .shared,
        chunkSize: Int = 4 * 1024 * 1024,
        extractor: @escaping @Sendable (URL, URL) throws -> Void = ArchiveExtractor.extract,
        availableCapacity: (@Sendable () throws -> Int64)? = nil
    ) {
        self.rootURL = rootURL
        self.session = session
        self.chunkSize = chunkSize
        self.extractor = extractor
        self.availableCapacity = availableCapacity ?? { try Self.volumeAvailableCapacity(at: rootURL) }
    }

    public func install(
        model: ModelDefinition,
        progress: @escaping @Sendable (Double) -> Void = { _ in }
    ) async throws -> ModelInstallation {
        try Task.checkCancellation()
        try validate(model)
        if let existing = try installation(for: model) {
            try? FileManager.default.removeItem(at: partialURL(for: model))
            return existing
        }
        try checkCapacity(for: model)
        let staging = try makeStaging(for: model)
        defer { try? FileManager.default.removeItem(at: staging) }
        let archiveURL = partialURL(for: model)
        try FileManager.default.createDirectory(at: archiveURL.deletingLastPathComponent(), withIntermediateDirectories: true)
        try await downloadArchive(model: model, to: archiveURL, progress: progress)
        let installation = try publish(model: model, archiveURL: archiveURL, staging: staging, progress: progress)
        try? FileManager.default.removeItem(at: archiveURL)
        return installation
    }

    public func importArchive(
        from source: URL,
        model: ModelDefinition,
        progress: @escaping @Sendable (Double) -> Void = { _ in }
    ) async throws -> ModelInstallation {
        try Task.checkCancellation()
        try validate(model)
        if let existing = try installation(for: model) {
            try? FileManager.default.removeItem(at: partialURL(for: model))
            return existing
        }
        try checkCapacity(for: model)
        let staging = try makeStaging(for: model)
        defer { try? FileManager.default.removeItem(at: staging) }
        let archiveURL = partialURL(for: model)
        try FileManager.default.createDirectory(at: archiveURL.deletingLastPathComponent(), withIntermediateDirectories: true)
        if FileManager.default.fileExists(atPath: archiveURL.path) {
            try FileManager.default.removeItem(at: archiveURL)
        }
        try FileManager.default.copyItem(at: source, to: archiveURL)
        try verifySHA256(of: archiveURL, expected: model.archive.sha256)
        progress(0.7)
        let installation = try publish(model: model, archiveURL: archiveURL, staging: staging, progress: progress)
        try? FileManager.default.removeItem(at: archiveURL)
        return installation
    }

    public func delete(modelID: String, revision: String) throws {
        try FileManager.default.removeItem(at: installationDirectory(modelID: modelID, revision: revision))
        let partialRoot = rootURL.appendingPathComponent(".partial", isDirectory: true)
            .appendingPathComponent(modelID, isDirectory: true)
        try? FileManager.default.removeItem(at: partialRoot)
    }

    public func installation(for model: ModelDefinition) throws -> ModelInstallation? {
        let directory = installationDirectory(modelID: model.id, revision: model.revision)
        let markerURL = directory.appendingPathComponent(".beecord-model.json")
        guard FileManager.default.fileExists(atPath: markerURL.path) else { return nil }
        do {
            let marker = try JSONDecoder().decode(
                InstallationMarker.self,
                from: Data(contentsOf: markerURL)
            )
            guard marker.modelID == model.id, marker.revision == model.revision,
                  marker.archiveSHA256 == model.archive.sha256 else {
                return nil
            }
            for file in model.files {
                let url = directory.appendingPathComponent(file.path)
                guard FileManager.default.fileExists(atPath: url.path) else { return nil }
                let size = try FileManager.default.attributesOfItem(atPath: url.path)[.size] as? Int64
                if size != file.sizeBytes { return nil }
            }
            return ModelInstallation(
                model: model,
                directoryURL: directory,
                installedAt: Date(timeIntervalSince1970: marker.installedAtEpoch)
            )
        } catch {
            return nil
        }
    }

    public func validateInstallation(_ installation: ModelInstallation) throws {
        for file in installation.model.files {
            let url = installation.fileURL(file.path)
            guard FileManager.default.fileExists(atPath: url.path) else {
                throw ModelStoreError.fileMissing(file.path)
            }
            let size = try FileManager.default.attributesOfItem(atPath: url.path)[.size] as? Int64
            if size != file.sizeBytes {
                throw ModelStoreError.fileSizeMismatch(path: file.path, expected: file.sizeBytes, actual: size ?? -1)
            }
            try verifySHA256(of: url, expected: file.sha256)
        }
    }

    private func validate(_ model: ModelDefinition) throws {
        do {
            try ModelCatalog(schemaVersion: 1, models: [model]).validate()
        } catch let error as ModelCatalogError {
            throw ModelStoreError.invalidModel(error.localizedDescription)
        }
    }

    private func checkCapacity(for model: ModelDefinition) throws {
        try FileManager.default.createDirectory(at: rootURL, withIntermediateDirectories: true)
        let extractedSize = model.files.reduce(Int64(0)) { $0 + $1.sizeBytes }
        let required = model.archive.sizeBytes + extractedSize + 100 * 1024 * 1024
        let available = try availableCapacity()
        guard available >= required else {
            throw ModelStoreError.insufficientDiskSpace(required: required, available: available)
        }
    }

    private func makeStaging(for model: ModelDefinition) throws -> URL {
        let base = rootURL.appendingPathComponent(".staging", isDirectory: true)
        try FileManager.default.createDirectory(at: base, withIntermediateDirectories: true)
        let staging = base.appendingPathComponent("\(model.id)-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: staging, withIntermediateDirectories: true)
        return staging
    }

    private func downloadArchive(
        model: ModelDefinition,
        to destination: URL,
        progress: @escaping @Sendable (Double) -> Void
    ) async throws {
        var lastError: Error = ModelStoreError.downloadFailed("没有可用下载地址")
        for (index, url) in model.archive.urls.enumerated() {
            try Task.checkCancellation()
            do {
                try await downloadOneURL(url, expected: model.archive, to: destination, progress: progress)
                try verifySHA256(of: destination, expected: model.archive.sha256)
                return
            } catch let error as ModelStoreError {
                lastError = error
                if case .checksumMismatch = error {
                    try? FileManager.default.removeItem(at: destination)
                }
            } catch {
                if error is CancellationError || (error as? URLError)?.code == .cancelled {
                    throw CancellationError()
                }
                lastError = error
            }
            if index + 1 < model.archive.urls.count {
                progress(0)
            }
        }
        if let error = lastError as? ModelStoreError {
            throw error
        }
        throw ModelStoreError.downloadFailed(lastError.localizedDescription)
    }

    private func downloadOneURL(
        _ url: URL,
        expected: ModelArchiveDefinition,
        to destination: URL,
        progress: @escaping @Sendable (Double) -> Void
    ) async throws {
        try FileManager.default.createDirectory(at: destination.deletingLastPathComponent(), withIntermediateDirectories: true)
        let fileManager = FileManager.default
        let existingSize = (try? fileManager.attributesOfItem(atPath: destination.path)[.size] as? Int64) ?? 0
        var offset = existingSize
        if !fileManager.fileExists(atPath: destination.path) {
            guard fileManager.createFile(atPath: destination.path, contents: nil) else {
                throw ModelStoreError.downloadFailed("无法创建 partial 文件")
            }
        } else if offset > expected.sizeBytes {
            try fileManager.removeItem(at: destination)
            guard fileManager.createFile(atPath: destination.path, contents: nil) else {
                throw ModelStoreError.downloadFailed("无法重建 partial 文件")
            }
            offset = 0
        }
        progress(Double(offset) / Double(expected.sizeBytes) * 0.7)

        while offset < expected.sizeBytes {
            try Task.checkCancellation()
            let end = min(offset + Int64(chunkSize) - 1, expected.sizeBytes - 1)
            var request = URLRequest(url: url)
            request.cachePolicy = .reloadIgnoringLocalCacheData
            request.timeoutInterval = 30
            request.setValue("bytes=\(offset)-\(end)", forHTTPHeaderField: "Range")
            let (temporaryURL, response) = try await session.download(for: request)
            defer { try? fileManager.removeItem(at: temporaryURL) }
            guard let http = response as? HTTPURLResponse else {
                throw ModelStoreError.invalidResponse("不是 HTTP 响应")
            }
            if http.statusCode == 200 {
                let size = (try fileManager.attributesOfItem(atPath: temporaryURL.path)[.size] as? Int64) ?? -1
                guard size == expected.sizeBytes else {
                    throw ModelStoreError.invalidResponse("完整响应长度不匹配：期望 \(expected.sizeBytes)，实际 \(size)")
                }
                let replacement = destination.appendingPathExtension("complete")
                try? fileManager.removeItem(at: replacement)
                try fileManager.copyItem(at: temporaryURL, to: replacement)
                if fileManager.fileExists(atPath: destination.path) {
                    _ = try fileManager.replaceItemAt(destination, withItemAt: replacement)
                } else {
                    try fileManager.moveItem(at: replacement, to: destination)
                }
                offset = expected.sizeBytes
                progress(0.7)
                return
            }
            if http.statusCode == 416, offset == expected.sizeBytes {
                break
            }
            guard http.statusCode == 206 else {
                throw ModelStoreError.invalidResponse("服务器未返回 206：HTTP \(http.statusCode)")
            }
            let contentRange = http.value(forHTTPHeaderField: "Content-Range") ?? ""
            let parts = contentRange.split(separator: " ")
            guard parts.count == 2, parts[0] == "bytes" else {
                throw ModelStoreError.invalidResponse("Content-Range 无效：\(contentRange)")
            }
            let rangeAndTotal = parts[1].split(separator: "/")
            guard rangeAndTotal.count == 2 else {
                throw ModelStoreError.invalidResponse("Content-Range 无效：\(contentRange)")
            }
            let rangeParts = rangeAndTotal[0].split(separator: "-")
            guard rangeParts.count == 2,
                  let rangeStart = Int64(rangeParts[0]),
                  let total = Int64(rangeAndTotal[1]) else {
                throw ModelStoreError.invalidResponse("Content-Range 无效：\(contentRange)")
            }
            guard rangeStart == offset, total == expected.sizeBytes else {
                throw ModelStoreError.invalidResponse("Content-Range 与请求不一致：\(contentRange)")
            }
            let data = try Data(contentsOf: temporaryURL)
            let expectedCount = end - offset + 1
            guard Int64(data.count) == expectedCount else {
                throw ModelStoreError.invalidResponse("分块长度不匹配：期望 \(expectedCount)，实际 \(data.count)")
            }
            let handle = try FileHandle(forWritingTo: destination)
            defer { try? handle.close() }
            try handle.seek(toOffset: UInt64(offset))
            try handle.write(contentsOf: data)
            try handle.synchronize()
            offset += Int64(data.count)
            progress(Double(offset) / Double(expected.sizeBytes) * 0.7)
        }
    }

    private func publish(
        model: ModelDefinition,
        archiveURL: URL,
        staging: URL,
        progress: @escaping @Sendable (Double) -> Void
    ) throws -> ModelInstallation {
        progress(0.72)
        let extracted = staging.appendingPathComponent("extracted", isDirectory: true)
        do {
            try extractor(archiveURL, extracted)
        } catch {
            guard model.files.count == 1,
                  model.files[0].sizeBytes == model.archive.sizeBytes,
                  model.files[0].sha256 == model.archive.sha256 else {
                throw error
            }
            try? FileManager.default.removeItem(at: extracted)
            let rawFile = extracted.appendingPathComponent(model.files[0].path)
            try FileManager.default.createDirectory(at: rawFile.deletingLastPathComponent(), withIntermediateDirectories: true)
            try FileManager.default.copyItem(at: archiveURL, to: rawFile)
        }
        progress(0.82)
        let payload = staging.appendingPathComponent("payload", isDirectory: true)
        try FileManager.default.createDirectory(at: payload, withIntermediateDirectories: true)

        for file in model.files {
            guard let source = try locateFile(file.path, under: extracted) else {
                throw ModelStoreError.fileMissing(file.path)
            }
            let size = try FileManager.default.attributesOfItem(atPath: source.path)[.size] as? Int64
            if size != file.sizeBytes {
                throw ModelStoreError.fileSizeMismatch(path: file.path, expected: file.sizeBytes, actual: size ?? -1)
            }
            try verifySHA256(of: source, expected: file.sha256)
            let destination = payload.appendingPathComponent(file.path)
            try FileManager.default.createDirectory(at: destination.deletingLastPathComponent(), withIntermediateDirectories: true)
            try FileManager.default.moveItem(at: source, to: destination)
        }

        let installedAt = Date()
        let marker = InstallationMarker(
            modelID: model.id,
            revision: model.revision,
            archiveSHA256: model.archive.sha256,
            installedAtEpoch: installedAt.timeIntervalSince1970
        )
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        try encoder.encode(marker).write(
            to: payload.appendingPathComponent(".beecord-model.json"),
            options: .atomic
        )
        progress(0.95)

        let directory = installationDirectory(modelID: model.id, revision: model.revision)
        try FileManager.default.createDirectory(at: directory.deletingLastPathComponent(), withIntermediateDirectories: true)
        if FileManager.default.fileExists(atPath: directory.path) {
            try FileManager.default.removeItem(at: directory)
        }
        try FileManager.default.moveItem(at: payload, to: directory)
        progress(1)
        return ModelInstallation(model: model, directoryURL: directory, installedAt: installedAt)
    }

    private func locateFile(_ path: String, under root: URL) throws -> URL? {
        let direct = root.appendingPathComponent(path)
        if FileManager.default.fileExists(atPath: direct.path) { return direct }
        guard let enumerator = FileManager.default.enumerator(at: root, includingPropertiesForKeys: nil) else {
            return nil
        }
        var matches: [URL] = []
        for case let url as URL in enumerator where url.lastPathComponent == path {
            if FileManager.default.fileExists(atPath: url.path) { matches.append(url) }
        }
        return matches.count == 1 ? matches[0] : nil
    }

    private func partialURL(for model: ModelDefinition) -> URL {
        rootURL.appendingPathComponent(".partial", isDirectory: true)
            .appendingPathComponent(model.id, isDirectory: true)
            .appendingPathComponent(model.archive.filename)
    }

    private func installationDirectory(modelID: String, revision: String) -> URL {
        rootURL.appendingPathComponent(modelID, isDirectory: true)
            .appendingPathComponent(revision, isDirectory: true)
    }

    private func verifySHA256(of url: URL, expected: String) throws {
        let handle = try FileHandle(forReadingFrom: url)
        defer { try? handle.close() }
        var hash = SHA256()
        while let chunk = try handle.read(upToCount: 1024 * 1024), !chunk.isEmpty {
            hash.update(data: chunk)
        }
        let actual = hash.finalize().map { String(format: "%02x", $0) }.joined()
        guard actual == expected else {
            throw ModelStoreError.checksumMismatch(expected: expected, actual: actual)
        }
    }

    private static func volumeAvailableCapacity(at url: URL) throws -> Int64 {
        let values = try url.resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey])
        guard let available = values.volumeAvailableCapacityForImportantUsage else {
            throw ModelStoreError.installationFailed("无法读取可用磁盘空间")
        }
        return available
    }
}
