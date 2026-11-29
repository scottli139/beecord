import Foundation

public struct ModelArchiveDefinition: Sendable, Codable, Equatable {
    public var filename: String
    public var sizeBytes: Int64
    public var sha256: String
    public var urls: [URL]

    public init(filename: String, sizeBytes: Int64, sha256: String, urls: [URL]) {
        self.filename = filename
        self.sizeBytes = sizeBytes
        self.sha256 = sha256
        self.urls = urls
    }
}

public struct ModelFileDefinition: Sendable, Codable, Equatable {
    public var path: String
    public var sizeBytes: Int64
    public var sha256: String

    public init(path: String, sizeBytes: Int64, sha256: String) {
        self.path = path
        self.sizeBytes = sizeBytes
        self.sha256 = sha256
    }
}

public struct ModelRuntimeDefinition: Sendable, Codable, Equatable {
    public var sherpaOnnxVersion: String
    public var sampleRate: Int
    public var channels: Int
    public var bitsPerSample: Int
    public var featureDim: Int
    public var decodingMethod: String
    public var recommendedMaxSpeechSeconds: Int
    public var upstreamMaxSpeechSeconds: Int

    public init(
        sherpaOnnxVersion: String,
        sampleRate: Int,
        channels: Int,
        bitsPerSample: Int,
        featureDim: Int,
        decodingMethod: String,
        recommendedMaxSpeechSeconds: Int,
        upstreamMaxSpeechSeconds: Int
    ) {
        self.sherpaOnnxVersion = sherpaOnnxVersion
        self.sampleRate = sampleRate
        self.channels = channels
        self.bitsPerSample = bitsPerSample
        self.featureDim = featureDim
        self.decodingMethod = decodingMethod
        self.recommendedMaxSpeechSeconds = recommendedMaxSpeechSeconds
        self.upstreamMaxSpeechSeconds = upstreamMaxSpeechSeconds
    }
}

public struct ModelDefinition: Sendable, Codable, Equatable {
    public var id: String
    public var displayName: String
    public var providerID: String
    public var revision: String
    public var license: String
    public var archive: ModelArchiveDefinition
    public var files: [ModelFileDefinition]
    public var runtime: ModelRuntimeDefinition

    public init(
        id: String,
        displayName: String,
        providerID: String,
        revision: String,
        license: String,
        archive: ModelArchiveDefinition,
        files: [ModelFileDefinition],
        runtime: ModelRuntimeDefinition
    ) {
        self.id = id
        self.displayName = displayName
        self.providerID = providerID
        self.revision = revision
        self.license = license
        self.archive = archive
        self.files = files
        self.runtime = runtime
    }
}

public struct ModelCatalog: Sendable, Codable, Equatable {
    public var schemaVersion: Int
    public var models: [ModelDefinition]

    public init(schemaVersion: Int, models: [ModelDefinition]) {
        self.schemaVersion = schemaVersion
        self.models = models
    }

    public static func load() throws -> ModelCatalog {
        try load(bundle: .module)
    }

    public static func load(bundle: Bundle) throws -> ModelCatalog {
        guard let url = bundle.url(forResource: "models.lock", withExtension: "json") else {
            throw ModelCatalogError.resourceMissing
        }
        return try load(url: url)
    }

    public static func load(url: URL) throws -> ModelCatalog {
        do {
            let catalog = try JSONDecoder().decode(ModelCatalog.self, from: Data(contentsOf: url))
            try catalog.validate()
            return catalog
        } catch let error as ModelCatalogError {
            throw error
        } catch {
            throw ModelCatalogError.decodeFailed(error.localizedDescription)
        }
    }

    public func model(id: String) throws -> ModelDefinition {
        guard let model = models.first(where: { $0.id == id }) else {
            throw ModelCatalogError.modelNotFound(id)
        }
        return model
    }

    public func validate() throws {
        guard schemaVersion == 1 else {
            throw ModelCatalogError.unsupportedSchema(schemaVersion)
        }
        var ids = Set<String>()
        for model in models {
            guard !model.id.isEmpty, ids.insert(model.id).inserted else {
                throw ModelCatalogError.invalidModel("模型 ID 为空或重复：\(model.id)")
            }
            guard !model.revision.isEmpty, !model.providerID.isEmpty else {
                throw ModelCatalogError.invalidModel("模型 \(model.id) 缺少 provider 或 revision")
            }
            guard URL(fileURLWithPath: model.archive.filename).lastPathComponent == model.archive.filename,
                  !model.archive.filename.isEmpty else {
                throw ModelCatalogError.invalidModel("模型 \(model.id) 归档文件名不安全")
            }
            guard model.archive.sizeBytes > 0, model.archive.sha256.isSHA256,
                  !model.archive.urls.isEmpty else {
                throw ModelCatalogError.invalidModel("模型 \(model.id) 归档元数据无效")
            }
            guard model.archive.urls.allSatisfy({ $0.scheme == "https" }) else {
                throw ModelCatalogError.invalidModel("模型 \(model.id) 下载地址必须使用 HTTPS")
            }
            guard !model.files.isEmpty else {
                throw ModelCatalogError.invalidModel("模型 \(model.id) 没有文件清单")
            }
            var paths = Set<String>()
            for file in model.files {
                let path = URL(fileURLWithPath: file.path)
                guard !file.path.isEmpty, path.lastPathComponent == file.path,
                      paths.insert(file.path).inserted, file.sizeBytes > 0, file.sha256.isSHA256 else {
                    throw ModelCatalogError.invalidModel("模型 \(model.id) 文件项无效：\(file.path)")
                }
            }
        }
    }
}

private extension String {
    var isSHA256: Bool {
        count == 64 && allSatisfy { $0.isHexDigit }
    }
}

public enum ModelCatalogError: Error, LocalizedError, Sendable, Equatable {
    case resourceMissing
    case decodeFailed(String)
    case unsupportedSchema(Int)
    case modelNotFound(String)
    case invalidModel(String)

    public var errorDescription: String? {
        switch self {
        case .resourceMissing: return "模型清单资源缺失"
        case .decodeFailed(let message): return "模型清单解析失败：\(message)"
        case .unsupportedSchema(let version): return "不支持的模型清单 schema：\(version)"
        case .modelNotFound(let id): return "模型不存在：\(id)"
        case .invalidModel(let message): return "模型清单无效：\(message)"
        }
    }
}
