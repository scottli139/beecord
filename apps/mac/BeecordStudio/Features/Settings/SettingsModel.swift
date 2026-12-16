import Foundation
import os

/// 设置页模型：UserDefaults 持久化（key 统一前缀 `settings.`）+ API Key 走 Keychain。
/// 存储为普通属性 + didSet 直写（@Observable 不支持属性包装器；didSet 保证观测与持久化同时生效）。
@MainActor
@Observable
final class SettingsModel {

    /// UserDefaults key 常量（前缀 `settings.`）。
    enum Keys {
        static let downloadDir = "settings.downloadDir"
        static let downloadDirBookmark = "settings.downloadDir.bookmark"
        static let autoSyncEnabled = "settings.autoSyncEnabled"
        static let developerMode = "settings.developerMode"
        static let transportMode = "settings.transportMode"
        static let aiProvider = "settings.aiProvider"
        static let aiBaseURL = "settings.aiBaseURL"
        static let aiModel = "settings.aiModel"
        static let aiFeatureSummary = "settings.aiFeature.summary"
        static let aiFeatureMeeting = "settings.aiFeature.meeting"
        static let aiFeatureTodo = "settings.aiFeature.todo"
        static let aiFeatureTranslate = "settings.aiFeature.translate"
        static let transcriptionProvider = "settings.transcription.provider"
        static let transcriptionLanguage = "settings.transcription.language"
        static let transcriptionCloudBaseURL = "settings.transcription.cloud.baseURL"
        static let transcriptionCloudModel = "settings.transcription.cloud.model"
        static let transcriptionCloudAPIKey = "settings.transcription.cloud.apiKey"
    }

    // MARK: - 通用

    /// 下载目录路径字符串（展示用；持久化授权走 downloadDirBookmark）。
    var downloadDir: String { didSet { Self.store(downloadDir, forKey: Keys.downloadDir) } }
    /// 下载目录安全书签（settings.downloadDir.bookmark）；nil = 用默认容器。
    var downloadDirBookmark: Data? { didSet { Self.store(downloadDirBookmark, forKey: Keys.downloadDirBookmark) } }
    /// 自动同步开关（默认开）。
    var autoSyncEnabled: Bool { didSet { Self.store(autoSyncEnabled, forKey: Keys.autoSyncEnabled) } }
    /// 开发者模式（默认关）：开启后侧栏显示协议控制台。
    var developerMode: Bool { didSet { Self.store(developerMode, forKey: Keys.developerMode) } }
    /// 传输方式 raw（init 已按“已保存偏好 > 构建配置默认”解析，必为合法 raw 值；
    /// 默认值策略见 TransportModeDefault）。
    var transportMode: String { didSet { Self.store(transportMode, forKey: Keys.transportMode) } }

    /// 当前生效的连接方式：设置显示与 transport 创建共用的唯一解析口。
    var transportModeValue: TransportMode {
        TransportModeDefault.resolve(savedRawValue: transportMode)
    }

    // MARK: - AI 服务

    /// 服务商预设 raw 值（默认 Kimi）。
    var aiProviderRaw: String { didSet { Self.store(aiProviderRaw, forKey: Keys.aiProvider) } }
    var aiBaseURL: String { didSet { Self.store(aiBaseURL, forKey: Keys.aiBaseURL) } }
    var aiModel: String { didSet { Self.store(aiModel, forKey: Keys.aiModel) } }
    var aiFeatureSummary: Bool { didSet { Self.store(aiFeatureSummary, forKey: Keys.aiFeatureSummary) } }
    var aiFeatureMeeting: Bool { didSet { Self.store(aiFeatureMeeting, forKey: Keys.aiFeatureMeeting) } }
    var aiFeatureTodo: Bool { didSet { Self.store(aiFeatureTodo, forKey: Keys.aiFeatureTodo) } }
    var aiFeatureTranslate: Bool { didSet { Self.store(aiFeatureTranslate, forKey: Keys.aiFeatureTranslate) } }

    // MARK: - 转写

    var transcriptionProviderRaw: String { didSet { Self.store(transcriptionProviderRaw, forKey: Keys.transcriptionProvider) } }
    var transcriptionLanguage: String { didSet { Self.store(transcriptionLanguage, forKey: Keys.transcriptionLanguage) } }
    var transcriptionCloudBaseURL: String { didSet { Self.store(transcriptionCloudBaseURL, forKey: Keys.transcriptionCloudBaseURL) } }
    var transcriptionCloudModel: String { didSet { Self.store(transcriptionCloudModel, forKey: Keys.transcriptionCloudModel) } }
    private(set) var transcriptionAPIKey = ""

    /// AI API Key（内存态；持久化走 KeychainStore，不落 UserDefaults）。
    private(set) var apiKey = ""

    private let logger = Logger(subsystem: "com.beeuc.beecord.studio", category: "settings")
    private let keychainService = "com.beeuc.beecord.studio.ai"
    private let keychainAccount = "apikey"
    private let transcriptionKeychainAccount = "transcription-apikey"

    init() {
        let defaults = UserDefaults.standard
        downloadDir = defaults.string(forKey: Keys.downloadDir) ?? ""
        downloadDirBookmark = defaults.data(forKey: Keys.downloadDirBookmark)
        autoSyncEnabled = defaults.object(forKey: Keys.autoSyncEnabled) as? Bool ?? true
        developerMode = defaults.object(forKey: Keys.developerMode) as? Bool ?? false
        transportMode = TransportModeDefault.resolve(
            savedRawValue: defaults.string(forKey: Keys.transportMode),
            fallback: LaunchOptions.transportDefaultOverride ?? TransportModeDefault.buildDefault
        ).rawValue
        aiProviderRaw = defaults.string(forKey: Keys.aiProvider) ?? AIProvider.kimi.rawValue
        aiBaseURL = defaults.string(forKey: Keys.aiBaseURL) ?? AIProvider.kimi.defaultBaseURL
        aiModel = defaults.string(forKey: Keys.aiModel) ?? AIProvider.kimi.defaultModel
        aiFeatureSummary = defaults.object(forKey: Keys.aiFeatureSummary) as? Bool ?? true
        aiFeatureMeeting = defaults.object(forKey: Keys.aiFeatureMeeting) as? Bool ?? true
        aiFeatureTodo = defaults.object(forKey: Keys.aiFeatureTodo) as? Bool ?? true
        aiFeatureTranslate = defaults.object(forKey: Keys.aiFeatureTranslate) as? Bool ?? false
        transcriptionProviderRaw = LaunchOptions.transcriptionProviderOverride
            ?? defaults.string(forKey: Keys.transcriptionProvider)
            ?? TranscriptionProviderKind.local.rawValue
        transcriptionLanguage = defaults.string(forKey: Keys.transcriptionLanguage) ?? "auto"
        transcriptionCloudBaseURL = defaults.string(forKey: Keys.transcriptionCloudBaseURL) ?? ""
        transcriptionCloudModel = defaults.string(forKey: Keys.transcriptionCloudModel) ?? ""
        if LaunchOptions.isRunningTests {
            // 测试启动（含 UITest）不访问登录 Keychain：本地 ad-hoc 签名随构建变化会触发
            // 系统钥匙串授权弹窗并阻塞启动（CI 无既有条目不受影响）；测试也不需要真实密钥。
            transcriptionAPIKey = ""
            apiKey = ""
        } else {
            transcriptionAPIKey = (try? KeychainStore.read(service: keychainService, account: transcriptionKeychainAccount)) ?? ""
            apiKey = (try? KeychainStore.read(service: keychainService, account: keychainAccount)) ?? ""
        }
    }

    // MARK: - 意图方法

    var aiProvider: AIProvider {
        get { AIProvider(rawValue: aiProviderRaw) ?? .kimi }
        set {
            aiProviderRaw = newValue.rawValue
            // 切换预设自动带出 baseURL + model（可再改）
            aiBaseURL = newValue.defaultBaseURL
            aiModel = newValue.defaultModel
        }
    }

    var transcriptionProvider: TranscriptionProviderKind {
        get { TranscriptionProviderKind(rawValue: transcriptionProviderRaw) ?? .local }
        set { transcriptionProviderRaw = newValue.rawValue }
    }

    func setTranscriptionProvider(_ provider: TranscriptionProviderKind) {
        transcriptionProvider = provider
    }

    func setTranscriptionLanguage(_ value: String) { transcriptionLanguage = value }
    func setTranscriptionCloudBaseURL(_ value: String) { transcriptionCloudBaseURL = value }
    func setTranscriptionCloudModel(_ value: String) { transcriptionCloudModel = value }
    func setTranscriptionAPIKey(_ value: String) {
        transcriptionAPIKey = value
        guard !LaunchOptions.isRunningTests else { return }
        do {
            try KeychainStore.write(value, service: keychainService, account: transcriptionKeychainAccount)
        } catch {
            logger.error("转写 API Key 写入 Keychain 失败：\(error.localizedDescription)")
        }
    }

    func setDownloadDir(_ path: String) { downloadDir = path }
    func setDownloadDirBookmark(_ data: Data?) { downloadDirBookmark = data }
    func setAutoSyncEnabled(_ value: Bool) { autoSyncEnabled = value }
    func setDeveloperMode(_ value: Bool) { developerMode = value }
    func setTransportMode(_ mode: TransportMode) { transportMode = mode.rawValue }
    func setAIProvider(_ provider: AIProvider) { aiProvider = provider }
    func setAIBaseURL(_ value: String) { aiBaseURL = value }
    func setAIModel(_ value: String) { aiModel = value }
    func setAIFeatureSummary(_ value: Bool) { aiFeatureSummary = value }
    func setAIFeatureMeeting(_ value: Bool) { aiFeatureMeeting = value }
    func setAIFeatureTodo(_ value: Bool) { aiFeatureTodo = value }
    func setAIFeatureTranslate(_ value: Bool) { aiFeatureTranslate = value }

    /// 更新 API Key 并同步写入 Keychain；空串视为清除。
    func setAPIKey(_ value: String) {
        apiKey = value
        guard !LaunchOptions.isRunningTests else { return }
        do {
            try KeychainStore.write(value, service: keychainService, account: keychainAccount)
        } catch {
            logger.error("API Key 写入 Keychain 失败：\(error.localizedDescription)")
        }
    }

    // MARK: - 持久化

    private nonisolated static func store(_ value: Any?, forKey key: String) {
        UserDefaults.standard.set(value, forKey: key)
    }
}

enum TranscriptionProviderKind: String, CaseIterable, Identifiable {
    case local
    case cloud

    var id: String { rawValue }

    var displayName: String {
        switch self {
        case .local: "本地 · FireRedASR2-AED"
        case .cloud: "云端 · OpenAI 兼容音频转写"
        }
    }
}

/// 设备连接传输方式（Release 构建缺省 BLE 实体设备链路；Debug/UITest 构建缺省
/// loopback 本机调试——默认值策略见 TransportModeDefault）。
enum TransportMode: String, CaseIterable, Identifiable {
    /// 本机回环（127.0.0.1:40404，TESTING.md §4）
    case loopback
    /// 蓝牙 BLE（实体设备链路）
    case ble

    var id: String { rawValue }

    var displayName: String {
        switch self {
        case .loopback: "Loopback（本机调试）"
        case .ble: "蓝牙（BLE）"
        }
    }
}

/// 连接方式默认值策略：未保存偏好时按构建配置取默认——Debug（含 UITest 宿主）
/// 默认 loopback（本机调试，不依赖蓝牙权限与实体设备）；Release 默认 BLE
/// （面向实体设备开箱即用）。已保存的合法偏好始终优先，升级不被默认值覆盖。
enum TransportModeDefault {
    /// 构建配置默认值。
    static var buildDefault: TransportMode {
        #if DEBUG
        return .loopback
        #else
        return .ble
        #endif
    }

    /// 解析生效值：已保存的合法偏好优先；缺失或非法值回退默认。
    /// - Parameter fallback: 默认注入点（UITest 经 `-transportDefault` 覆盖以验证
    ///   另一构建配置的默认语义）；缺省为当前构建配置默认值。
    static func resolve(savedRawValue: String?, fallback: TransportMode = buildDefault) -> TransportMode {
        savedRawValue.flatMap(TransportMode.init(rawValue:)) ?? fallback
    }
}
