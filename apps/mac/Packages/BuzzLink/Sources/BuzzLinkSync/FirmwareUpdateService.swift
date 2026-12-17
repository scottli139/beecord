import BuzzLink
import BuzzLinkCore
import CryptoKit
import Foundation
import os

public enum FirmwareUpdateError: Error, Sendable, Equatable, LocalizedError {
    case missingPublicKey
    case manifestInvalid
    case signatureInvalid
    case downloadFailed(String)
    case imageMismatch
    case migrationRequired
    case rolledBack
    case invalidState(String)

    public var errorDescription: String? {
        switch self {
        case .missingPublicKey: return "尚未配置固件清单公钥"
        case .manifestInvalid: return "固件清单格式或版本不兼容"
        case .signatureInvalid: return "固件清单签名验证失败"
        case .downloadFailed(let message): return "固件下载失败：\(message)"
        case .imageMismatch: return "固件大小或 SHA-256 与清单不匹配"
        case .migrationRequired: return "此版本需要先用 USB 建立 A/B 分区并刷入签名过渡固件"
        case .rolledBack: return "新固件未通过首启健康检查，已恢复旧版本"
        case .invalidState(let message): return message
        }
    }
}

public protocol FirmwareArtifactFetching: Sendable {
    func data(from url: URL, maxBytes: Int) async throws -> Data
}

public struct URLSessionFirmwareFetcher: FirmwareArtifactFetching {
    public let session: URLSession
    private let logger = Logger(subsystem: "com.beeuc.beecord.buzzlink", category: "firmware")

    public init(session: URLSession? = nil) {
        if let session {
            self.session = session
        } else {
            let configuration = URLSessionConfiguration.ephemeral
            configuration.timeoutIntervalForRequest = 10
            configuration.timeoutIntervalForResource = 120
            self.session = URLSession(configuration: configuration)
        }
    }

    public func data(from url: URL, maxBytes: Int) async throws -> Data {
        guard url.scheme == "https" else {
            throw FirmwareUpdateError.downloadFailed("只允许 HTTPS 发布地址")
        }
        let startedAt = ProcessInfo.processInfo.systemUptime
        logger.info("下载固件发布资产：\(url.absoluteString, privacy: .public)")
        do {
            let (data, response) = try await session.data(from: url)
            guard let http = response as? HTTPURLResponse, http.statusCode == 200 else {
                throw FirmwareUpdateError.downloadFailed("发布服务器返回非成功状态")
            }
            guard data.count <= maxBytes else {
                throw FirmwareUpdateError.imageMismatch
            }
            let elapsed = ProcessInfo.processInfo.systemUptime - startedAt
            logger.info("固件发布资产下载完成：\(data.count) 字节，\(elapsed, format: .fixed(precision: 2))s")
            return data
        } catch {
            let elapsed = ProcessInfo.processInfo.systemUptime - startedAt
            if Task.isCancelled {
                logger.debug("固件发布资产下载已取消：\(url.absoluteString, privacy: .public)，\(elapsed, format: .fixed(precision: 2))s")
                throw CancellationError()
            }
            logger.error("固件发布资产下载失败：\(url.absoluteString, privacy: .public)，\(elapsed, format: .fixed(precision: 2))s，\(error.localizedDescription, privacy: .public)")
            throw error
        }
    }
}

public struct FirmwareManifestLoader: Sendable {
    public let primaryManifest: URL
    public let primarySignature: URL
    public let mirrorManifest: URL
    public let mirrorSignature: URL
    public let publicKey: Data
    public let fetcher: any FirmwareArtifactFetching

    public init(primaryManifest: URL, primarySignature: URL, mirrorManifest: URL,
                mirrorSignature: URL, publicKey: Data, fetcher: any FirmwareArtifactFetching) {
        self.primaryManifest = primaryManifest
        self.primarySignature = primarySignature
        self.mirrorManifest = mirrorManifest
        self.mirrorSignature = mirrorSignature
        self.publicKey = publicKey
        self.fetcher = fetcher
    }

    /// 两个固定发布源并发请求，第一份通过完整验签的清单胜出。
    public func load() async throws -> FirmwareManifest {
        try Task.checkCancellation()
        return try await withThrowingTaskGroup(of: FirmwareManifest.self) { group in
            for (manifest, signature) in [(primaryManifest, primarySignature), (mirrorManifest, mirrorSignature)] {
                group.addTask { try await self.load(manifest, signature: signature) }
            }
            var firstError: (any Error)?
            while let result = await group.nextResult() {
                switch result {
                case .success(let manifest):
                    try Task.checkCancellation()
                    group.cancelAll()
                    return manifest
                case .failure(let error):
                    if firstError == nil { firstError = error }
                }
            }
            try Task.checkCancellation()
            throw firstError ?? FirmwareUpdateError.downloadFailed("没有可用固件清单")
        }
    }

    private func load(_ manifestURL: URL, signature signatureURL: URL) async throws -> FirmwareManifest {
        let manifestData = try await fetcher.data(from: manifestURL, maxBytes: 64 * 1024)
        let signature = try await fetcher.data(from: signatureURL, maxBytes: 128)
        guard publicKey.count == 32, signature.count == 64,
              let key = try? Curve25519.Signing.PublicKey(rawRepresentation: publicKey),
              key.isValidSignature(signature, for: manifestData) else {
            throw FirmwareUpdateError.signatureInvalid
        }
        do {
            let manifest = try JSONDecoder().decode(FirmwareManifest.self, from: manifestData)
            guard manifest.schema == "beecord-firmware/1", manifest.channel == "stable" else {
                throw FirmwareUpdateError.manifestInvalid
            }
            return manifest
        } catch let error as FirmwareUpdateError {
            throw error
        } catch {
            throw FirmwareUpdateError.manifestInvalid
        }
    }
}

public struct FirmwarePackage: Sendable, Equatable {
    public let image: FirmwareImageManifest
    public let data: Data
    public let fileURL: URL
}

public struct FirmwarePackageDownloader: Sendable {
    public let fetcher: any FirmwareArtifactFetching
    public let cacheDirectory: URL
    public let maximumImageSize: Int

    public init(fetcher: any FirmwareArtifactFetching, cacheDirectory: URL,
                maximumImageSize: Int = 4 * 1024 * 1024) {
        self.fetcher = fetcher
        self.cacheDirectory = cacheDirectory
        self.maximumImageSize = maximumImageSize
    }

    public func download(_ image: FirmwareImageManifest) async throws -> FirmwarePackage {
        guard image.hasValidSHA256 else {
            throw FirmwareUpdateError.manifestInvalid
        }
        var lastError: any Error = FirmwareUpdateError.downloadFailed("没有可用镜像地址")
        for address in image.urls {
            try Task.checkCancellation()
            guard let url = URL(string: address) else { continue }
            do {
                let data = try await fetcher.data(from: url, maxBytes: maximumImageSize)
                guard UInt32(data.count) == image.size else {
                    throw FirmwareUpdateError.imageMismatch
                }
                let digest = SHA256.hash(data: data).map { String(format: "%02x", $0) }.joined()
                guard digest == image.sha256 else {
                    throw FirmwareUpdateError.imageMismatch
                }
                let directory = cacheDirectory.appendingPathComponent(image.boardId, isDirectory: true)
                    .appendingPathComponent(String(image.build), isDirectory: true)
                try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
                let fileURL = directory.appendingPathComponent("\(image.sha256).bin")
                let temporary = directory.appendingPathComponent("\(UUID().uuidString).partial")
                try data.write(to: temporary, options: .atomic)
                if FileManager.default.fileExists(atPath: fileURL.path) {
                    try FileManager.default.removeItem(at: fileURL)
                }
                try FileManager.default.moveItem(at: temporary, to: fileURL)
                return FirmwarePackage(image: image, data: data, fileURL: fileURL)
            } catch is CancellationError {
                throw CancellationError()
            } catch {
                lastError = error
            }
        }
        throw FirmwareUpdateError.downloadFailed(lastError.localizedDescription)
    }
}

public actor FirmwareUpdateEngine {
    private let client: BuzzLinkClient
    private let loader: FirmwareManifestLoader
    private let downloader: FirmwarePackageDownloader
    private let appBuild: Int
    private let logger = Logger(subsystem: "com.beeuc.beecord.buzzlink", category: "firmware")
    private var candidate: FirmwareImageManifest?
    private var package: FirmwarePackage?

    public init(client: BuzzLinkClient, loader: FirmwareManifestLoader,
                downloader: FirmwarePackageDownloader, appBuild: Int) {
        self.client = client
        self.loader = loader
        self.downloader = downloader
        self.appBuild = appBuild
    }

    public func check() async throws -> FirmwareImageManifest? {
        logger.info("固件检查：请求 INFO")
        let info = try await client.getDeviceInfo()
        logger.info("固件检查：INFO 返回，build=\(info.fwBuild ?? 0)，board=\(info.boardId ?? "nil", privacy: .public)")
        guard info.ota?.supported == true, info.boardId != nil, info.fwBuild != nil,
              info.partitionSchema != nil else {
            throw FirmwareUpdateError.migrationRequired
        }
        logger.info("固件检查：请求 FW_STATUS")
        let status = try await client.getFirmwareStatus()
        logger.info("固件检查：FW_STATUS 返回，build=\(status.fwBuild)，state=\(status.ota.state, privacy: .public)")
        guard status.ota.supported else {
            throw FirmwareUpdateError.migrationRequired
        }
        logger.info("固件检查：加载发布清单")
        let manifest = try await loader.load()
        let selected = manifest.candidate(boardId: status.boardId,
                                          partitionSchema: status.partitionSchema,
                                          currentBuild: status.fwBuild, appBuild: appBuild)
        logger.info("固件检查：清单有效，候选 build=\(selected?.build ?? 0)")
        candidate = selected
        package = nil
        return selected
    }

    public func prepare() async throws -> FirmwarePackage {
        guard let candidate else {
            throw FirmwareUpdateError.invalidState("请先检查固件更新")
        }
        let downloaded = try await downloader.download(candidate)
        package = downloaded
        return downloaded
    }

    public func transfer(progress: @Sendable (Double) -> Void,
                         verifying: @Sendable () -> Void = {}) async throws {
        guard let package else {
            throw FirmwareUpdateError.invalidState("请先下载并校验固件包")
        }
        let image = package.image
        let begin = try await client.beginFirmwareUpdate(image)
        var offset = Int(begin.nextOffset ?? 0)
        let data = package.data
        while offset < data.count {
            try Task.checkCancellation()
            let end = min(offset + 224, data.count)
            let next = try await client.writeFirmwareChunk(
                offset: UInt32(offset), data: data.subdata(in: offset..<end)
            )
            guard Int(next) == end else {
                throw BuzzLinkError.protocolViolation("FW_CHUNK 确认位置 \(next)，期望 \(end)")
            }
            offset = Int(next)
            progress(Double(offset) / Double(data.count))
        }
        verifying()
        let result = try await client.endFirmwareUpdate()
        guard result.size == image.size, result.sha256 == image.sha256 else {
            throw FirmwareUpdateError.imageMismatch
        }
    }

    public func apply() async throws -> BuzzLinkFirmwareResponse {
        guard package != nil else {
            throw FirmwareUpdateError.invalidState("固件尚未完成校验")
        }
        return try await client.applyFirmwareUpdate()
    }

    public func confirm() async throws -> Bool {
        guard let candidate else {
            throw FirmwareUpdateError.invalidState("没有待确认的更新")
        }
        let status = try await client.getFirmwareStatus()
        if status.ota.state == "rolledBack" {
            throw FirmwareUpdateError.rolledBack
        }
        if status.fwBuild == candidate.build && status.ota.state == "idle" {
            return true
        }
        if status.ota.state == "pendingVerify" {
            return false
        }
        throw FirmwareUpdateError.invalidState("设备版本或更新状态不符合预期：\(status.ota.state)")
    }

    public func cancel() async {
        try? await client.abortFirmwareUpdate()
    }
}
