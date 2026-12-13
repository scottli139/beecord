import Foundation

public struct FirmwareImageManifest: Codable, Sendable, Equatable {
    public var boardId: String
    public var version: String
    public var build: UInt32
    public var partitionSchema: String
    public var size: UInt32
    public var sha256: String
    public var urls: [String]
    public var minimumAppBuild: Int
    public var releaseNotes: String?

    public init(boardId: String, version: String, build: UInt32, partitionSchema: String,
                size: UInt32, sha256: String, urls: [String], minimumAppBuild: Int,
                releaseNotes: String? = nil) {
        self.boardId = boardId
        self.version = version
        self.build = build
        self.partitionSchema = partitionSchema
        self.size = size
        self.sha256 = sha256
        self.urls = urls
        self.minimumAppBuild = minimumAppBuild
        self.releaseNotes = releaseNotes
    }

    public var hasValidSHA256: Bool {
        sha256.count == 64 && sha256 == sha256.lowercased() && sha256.allSatisfy(\.isHexDigit)
    }
}

public struct FirmwareManifest: Codable, Sendable, Equatable {
    public var schema: String
    public var channel: String
    public var images: [FirmwareImageManifest]

    public init(schema: String = "beecord-firmware/1", channel: String = "stable",
                images: [FirmwareImageManifest]) {
        self.schema = schema
        self.channel = channel
        self.images = images
    }

    public func candidate(boardId: String, partitionSchema: String, currentBuild: UInt32,
                          appBuild: Int) -> FirmwareImageManifest? {
        images.filter {
            $0.boardId == boardId && $0.partitionSchema == partitionSchema &&
            $0.build > currentBuild && $0.minimumAppBuild <= appBuild && $0.hasValidSHA256
        }.max { $0.build < $1.build }
    }
}

public struct BuzzLinkFirmwareStatus: Codable, Sendable, Equatable {
    public var status: String
    public var boardId: String
    public var fwVersion: String
    public var fwBuild: UInt32
    public var partitionSchema: String
    public var ota: BuzzLinkOTACapability
    public var code: Int?
    public var message: String?

    public init(status: String, boardId: String, fwVersion: String, fwBuild: UInt32,
                partitionSchema: String, ota: BuzzLinkOTACapability,
                code: Int? = nil, message: String? = nil) {
        self.status = status
        self.boardId = boardId
        self.fwVersion = fwVersion
        self.fwBuild = fwBuild
        self.partitionSchema = partitionSchema
        self.ota = ota
        self.code = code
        self.message = message
    }
}

public struct BuzzLinkFirmwareResponse: Codable, Sendable, Equatable {
    public var status: String
    public var state: String?
    public var targetSlot: String?
    public var bootSlot: String?
    public var nextOffset: UInt32?
    public var chunkSize: Int?
    public var size: UInt32?
    public var sha256: String?
    public var code: Int?
    public var message: String?

    public init(status: String, state: String? = nil, targetSlot: String? = nil,
                bootSlot: String? = nil, nextOffset: UInt32? = nil, chunkSize: Int? = nil,
                size: UInt32? = nil, sha256: String? = nil, code: Int? = nil,
                message: String? = nil) {
        self.status = status
        self.state = state
        self.targetSlot = targetSlot
        self.bootSlot = bootSlot
        self.nextOffset = nextOffset
        self.chunkSize = chunkSize
        self.size = size
        self.sha256 = sha256
        self.code = code
        self.message = message
    }
}
