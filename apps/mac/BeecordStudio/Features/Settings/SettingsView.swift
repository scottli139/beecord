import AppKit
import BuzzLinkCore
import Foundation
import os
import SwiftUI

/// 设置窗口：通用 / AI 服务 / 转写（P1 占位，整组 disabled）/ 关于。
/// 字段真实持久化：AppStorage（key 前缀 `settings.`）+ API Key 走 Keychain。
struct SettingsView: View {
    @Bindable var settingsModel: SettingsModel
    var transcriptionController: TranscriptionController
    @ObservedObject var appUpdateController: AppUpdateController
    /// 连接方式变化通知；默认空实现保证 Preview 与独立测试无需装配应用级重建逻辑。
    var onTransportModeChange: (TransportMode) -> Void = { _ in }

    private let logger = Logger(subsystem: "com.beeuc.beecord.studio", category: "settings")

    var body: some View {
        Form {
            generalSection
            aiSection
            transcriptionSection
            aboutSection
        }
        .formStyle(.grouped)
        .frame(width: DesignTokens.Layout.settingsWidth)
    }

    // MARK: - 通用

    private var generalSection: some View {
        Section("通用") {
            Picker("连接方式", selection: Binding(
                get: { settingsModel.transportModeValue },
                set: { mode in
                    guard mode.rawValue != settingsModel.transportMode else { return }
                    settingsModel.setTransportMode(mode)
                    onTransportModeChange(mode)
                }
            )) {
                ForEach(TransportMode.allCases) { mode in
                    Text(mode.displayName).tag(mode)
                }
            }
            .accessibilityIdentifier("settings.transportPicker")
            .accessibilityAddTraits(.isButton)
            DSFieldRow(title: "下载目录") {
                HStack(spacing: DesignTokens.Space.s2) {
                    Text(settingsModel.downloadDir.isEmpty ? "未选择" : settingsModel.downloadDir)
                        .foregroundStyle(settingsModel.downloadDir.isEmpty ? DesignTokens.ColorToken.textSecondary : DesignTokens.ColorToken.textPrimary)
                        .lineLimit(1)
                        .truncationMode(.middle)
                        .accessibilityIdentifier("settings.downloadDir")
                    DSButton(title: "选择…", style: .secondary, accessibilityID: "settings.downloadDir.chooseButton") {
                        chooseDownloadDirectory()
                    }
                    .fixedSize()
                }
            }
            Toggle("自动同步", isOn: Binding(
                get: { settingsModel.autoSyncEnabled },
                set: { settingsModel.setAutoSyncEnabled($0) }
            ))
            .accessibilityIdentifier("settings.autoSyncToggle")
            Toggle("开发者模式", isOn: Binding(
                get: { settingsModel.developerMode },
                set: { settingsModel.setDeveloperMode($0) }
            ))
            .accessibilityIdentifier("settings.developerModeToggle")
            Text("开启后在侧栏显示协议控制台。")
                .font(DesignTokens.FontToken.caption)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
        }
    }

    // MARK: - AI 服务

    private var aiSection: some View {
        Section("AI 服务") {
            Picker("服务商", selection: Binding(
                get: { settingsModel.aiProvider },
                set: { settingsModel.setAIProvider($0) }
            )) {
                ForEach(AIProvider.allCases) { provider in
                    Text(provider.displayName).tag(provider)
                }
            }
            .accessibilityIdentifier("settings.aiProviderPicker")
            .accessibilityAddTraits(.isButton)
            DSFieldRow(title: "Base URL") {
                TextField("", text: Binding(
                    get: { settingsModel.aiBaseURL },
                    set: { settingsModel.setAIBaseURL($0) }
                ))
                .textFieldStyle(.roundedBorder)
                .accessibilityIdentifier("settings.aiBaseURL")
            }
            DSFieldRow(title: "API Key") {
                SecureField("", text: Binding(
                    get: { settingsModel.apiKey },
                    set: { settingsModel.setAPIKey($0) }
                ))
                .textFieldStyle(.roundedBorder)
                .accessibilityIdentifier("settings.aiAPIKey")
            }
            DSFieldRow(title: "模型") {
                TextField("", text: Binding(
                    get: { settingsModel.aiModel },
                    set: { settingsModel.setAIModel($0) }
                ))
                .textFieldStyle(.roundedBorder)
                .accessibilityIdentifier("settings.aiModel")
            }
            Section {
                Toggle("生成摘要", isOn: Binding(
                    get: { settingsModel.aiFeatureSummary },
                    set: { settingsModel.setAIFeatureSummary($0) }
                ))
                .accessibilityIdentifier("settings.aiFeature.summary")
                Toggle("会议纪要", isOn: Binding(
                    get: { settingsModel.aiFeatureMeeting },
                    set: { settingsModel.setAIFeatureMeeting($0) }
                ))
                .accessibilityIdentifier("settings.aiFeature.meeting")
                Toggle("待办提取", isOn: Binding(
                    get: { settingsModel.aiFeatureTodo },
                    set: { settingsModel.setAIFeatureTodo($0) }
                ))
                .accessibilityIdentifier("settings.aiFeature.todo")
                Toggle("翻译", isOn: Binding(
                    get: { settingsModel.aiFeatureTranslate },
                    set: { settingsModel.setAIFeatureTranslate($0) }
                ))
                .accessibilityIdentifier("settings.aiFeature.translate")
            } header: {
                Text("功能")
            }
            HStack {
                Spacer()
                DSButton(title: "测试连接", style: .secondary, isEnabled: false, accessibilityID: "settings.aiTestButton") {}
                    .fixedSize()
                    .help("P1 可用")
            }
        }
    }

    // MARK: - 转写

    private var transcriptionSection: some View {
        Section("转写") {
            Picker("Provider", selection: Binding(
                get: { settingsModel.transcriptionProvider },
                set: { settingsModel.setTranscriptionProvider($0) }
            )) {
                ForEach(TranscriptionProviderKind.allCases) { provider in
                    Text(provider.displayName).tag(provider)
                }
            }
            .accessibilityIdentifier("settings.transcription.provider")

            if settingsModel.transcriptionProvider == .local {
                DSFieldRow(title: "模型") {
                    Text(modelStatusText)
                        .foregroundStyle(modelStatusColor)
                        .accessibilityIdentifier("settings.transcription.modelStatus")
                }
                DSFieldRow(title: "资源", help: "模型按需下载，内容不出本机") {
                    Text("约 1.31GB · 峰值内存约 1.5GB · Apple silicon")
                        .font(DesignTokens.FontToken.caption)
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                }
                HStack(spacing: DesignTokens.Space.s2) {
                    DSButton(title: "下载模型", style: .primary, isEnabled: !transcriptionController.isBusy,
                             accessibilityID: "settings.transcription.downloadButton") {
                        Task { await transcriptionController.downloadModels() }
                    }
                    .fixedSize()
                    DSButton(title: "导入离线包…", style: .secondary, isEnabled: !transcriptionController.isBusy,
                             accessibilityID: "settings.transcription.importButton") {
                        importModelArchive()
                    }
                    .fixedSize()
                    DSButton(title: "删除模型", style: .destructive,
                             isEnabled: !transcriptionController.isBusy && transcriptionController.modelState == .ready && transcriptionController.activeTranscriptionCount == 0,
                             accessibilityID: "settings.transcription.deleteButton") {
                        Task { await transcriptionController.deleteModels() }
                    }
                    .fixedSize()
                    .help(transcriptionController.activeTranscriptionCount > 0 ? "请先取消正在进行的转写" : "删除本地模型")
                }
                if case .downloading(let progress) = transcriptionController.modelState {
                    HStack {
                        ProgressView(value: progress)
                            .accessibilityIdentifier("settings.transcription.downloadProgress")
                        DSButton(title: "暂停", style: .secondary, accessibilityID: "settings.transcription.pauseDownloadButton") {
                            transcriptionController.pauseDownload()
                        }
                        .fixedSize()
                    }
                }
            } else {
                DSFieldRow(title: "Base URL") {
                    TextField("", text: Binding(
                        get: { settingsModel.transcriptionCloudBaseURL },
                        set: { settingsModel.setTranscriptionCloudBaseURL($0) }
                    ))
                    .textFieldStyle(.roundedBorder)
                    .accessibilityIdentifier("settings.transcription.cloudBaseURL")
                }
                DSFieldRow(title: "API Key") {
                    SecureField("", text: Binding(
                        get: { settingsModel.transcriptionAPIKey },
                        set: { settingsModel.setTranscriptionAPIKey($0) }
                    ))
                    .textFieldStyle(.roundedBorder)
                    .accessibilityIdentifier("settings.transcription.cloudAPIKey")
                }
                DSFieldRow(title: "模型") {
                    TextField("", text: Binding(
                        get: { settingsModel.transcriptionCloudModel },
                        set: { settingsModel.setTranscriptionCloudModel($0) }
                    ))
                    .textFieldStyle(.roundedBorder)
                    .accessibilityIdentifier("settings.transcription.cloudModel")
                }
                Text("云端转写会上传完整录音；本地失败不会自动上传。")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
            }

            Picker("语言", selection: Binding(
                get: { settingsModel.transcriptionLanguage },
                set: { settingsModel.setTranscriptionLanguage($0) }
            )) {
                Text("自动检测").tag("auto")
                Text("中文").tag("zh")
                Text("English").tag("en")
            }
            .accessibilityIdentifier("settings.transcription.language")
        }
    }

    private var modelStatusText: String {
        switch transcriptionController.modelState {
        case .unknown: "检查中…"
        case .notInstalled: "未下载"
        case .downloading(let progress): "下载中 \(Int(progress * 100))%"
        case .verifying: "校验中…"
        case .ready: "已就绪"
        case .failed(let message): "失败：\(message)"
        }
    }

    private var modelStatusColor: Color {
        switch transcriptionController.modelState {
        case .downloading: DesignTokens.ColorToken.accentText
        case .ready: DesignTokens.ColorToken.stateSuccess
        default: DesignTokens.ColorToken.textSecondary
        }
    }

    // MARK: - 关于

    private var aboutSection: some View {
        Section("关于") {
            DSFieldRow(title: "版本") {
                Text(appVersion)
                    .accessibilityIdentifier("settings.about.version")
                    .accessibilityValue(appVersion)
            }
            DSFieldRow(title: "协议") {
                Text("BuzzLink \(protocolVersion)")
                    .accessibilityIdentifier("settings.about.protocolVersion")
            }
            DSFieldRow(title: "许可证") {
                Text("Apache-2.0")
                    .accessibilityIdentifier("settings.about.license")
            }
            DSFieldRow(title: "官网") {
                Link(BeecordLinks.website.absoluteString, destination: BeecordLinks.website)
                    .accessibilityIdentifier("settings.about.website")
            }
            DSFieldRow(title: "软件更新") {
                DSButton(
                    title: "检查更新…",
                    style: .primary,
                    isEnabled: appUpdateController.canCheckForUpdates,
                    accessibilityID: "settings.about.checkAppUpdatesButton"
                ) {
                    appUpdateController.checkForUpdates()
                }
                .fixedSize()
            }
            DSFieldRow(title: "自动检查") {
                Toggle("", isOn: Binding(
                    get: { appUpdateController.automaticallyChecksForUpdates },
                    set: { appUpdateController.automaticallyChecksForUpdates = $0 }
                ))
                .labelsHidden()
                .accessibilityIdentifier("settings.about.automaticAppUpdateChecksToggle")
            }
            DSFieldRow(title: "最近检查") {
                Text(lastAppUpdateCheckText)
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .accessibilityIdentifier("settings.about.lastAppUpdateCheck")
                    .accessibilityValue(lastAppUpdateCheckText)
            }
            Text(appUpdateStrategyText)
                .font(DesignTokens.FontToken.caption)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .accessibilityIdentifier("settings.about.appUpdateStrategy")
            Text("本地优先：录音与转写默认留在本机，仅在设备同步时经你许可传输。")
                .font(DesignTokens.FontToken.caption)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .accessibilityIdentifier("settings.about.tagline")
        }
    }

    // MARK: - 值

    private var appVersion: String {
        let version = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "0.1.0"
        let build = Bundle.main.object(forInfoDictionaryKey: "CFBundleVersion") as? String ?? "1"
        return "\(version)（build \(build)）"
    }

    private var lastAppUpdateCheckText: String {
        guard let date = appUpdateController.lastUpdateCheckDate else { return "从未检查" }
        if Calendar.current.isDateInToday(date) {
            return "今天 \(Self.timeFormatter.string(from: date))"
        }
        return Self.dateFormatter.string(from: date)
    }

    private var appUpdateStrategyText: String {
        appUpdateController.automaticallyChecksForUpdates
            ? "App 运行期间每 24 小时检查一次；到点时未运行，则下次启动后检查。下载、安装和重启始终询问。"
            : "已关闭自动检查；仍可随时手动检查。下载、安装和重启始终询问。"
    }

    private static let timeFormatter: DateFormatter = {
        let formatter = DateFormatter()
        formatter.dateFormat = "HH:mm"
        return formatter
    }()

    private static let dateFormatter: DateFormatter = {
        let formatter = DateFormatter()
        formatter.dateFormat = "yyyy-MM-dd HH:mm"
        return formatter
    }()

    private var protocolVersion: String {
        String(format: "0x%02X", BuzzLinkConstants.version)
    }

    // MARK: - 动作

    private func importModelArchive() {
        let panel = NSOpenPanel()
        panel.canChooseFiles = true
        panel.canChooseDirectories = false
        panel.allowsMultipleSelection = false
        panel.message = "选择 FireRedASR2-AED 模型归档"
        guard panel.runModal() == .OK, let url = panel.url else { return }
        Task { await transcriptionController.importModel(from: url) }
    }

    private func chooseDownloadDirectory() {
        let panel = NSOpenPanel()
        panel.canChooseFiles = false
        panel.canChooseDirectories = true
        panel.allowsMultipleSelection = false
        panel.message = "选择录音下载目录"
        guard panel.runModal() == .OK, let url = panel.url else { return }
        guard let bookmark = SecurityScopedBookmark.makeBookmark(for: url) else {
            logger.error("下载目录安全书签生成失败：\(url.path)")
            return
        }
        settingsModel.setDownloadDirBookmark(bookmark)
        settingsModel.setDownloadDir(url.path)
    }
}

#Preview("浅色") {
    let settings = SettingsModel()
    return SettingsView(
        settingsModel: settings,
        transcriptionController: TranscriptionController(settings: settings),
        appUpdateController: AppUpdateController(activityCoordinator: AppActivityCoordinator())
    )
}

#Preview("深色") {
    let settings = SettingsModel()
    return SettingsView(
        settingsModel: settings,
        transcriptionController: TranscriptionController(settings: settings),
        appUpdateController: AppUpdateController(activityCoordinator: AppActivityCoordinator())
    )
    .preferredColorScheme(.dark)
}
