import BuzzLinkTranscription
import Foundation
import os

@MainActor
@Observable
final class TranscriptionController {
    enum ModelState: Equatable {
        case unknown
        case notInstalled
        case downloading(Double)
        case verifying
        case ready
        case failed(String)
    }

    private(set) var modelState: ModelState = .unknown
    private(set) var isBusy = false
    private(set) var activeTranscriptionCount = 0

    let settings: SettingsModel
    let modelStore: ModelStore
    private let activityCoordinator: AppActivityCoordinator
    private var catalog: ModelCatalog?
    private var downloadTask: Task<Void, Never>?
    private let logger = Logger(subsystem: "com.beeuc.beecord.studio", category: "transcription")

    init(
        settings: SettingsModel,
        activityCoordinator: AppActivityCoordinator = AppActivityCoordinator(),
        rootURL: URL? = nil
    ) {
        self.settings = settings
        self.activityCoordinator = activityCoordinator
        let base: URL
        if let rootURL {
            base = rootURL
        } else if let modelRoot = LaunchOptions.modelRoot {
            base = URL(fileURLWithPath: modelRoot, isDirectory: true)
        } else {
            base = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
                .appendingPathComponent("Beecord/Models", isDirectory: true)
        }
        self.modelStore = ModelStore(rootURL: base)
        Task { await refresh() }
    }

    func refresh() async {
        do {
            let loaded = try ModelCatalog.load()
            catalog = loaded
            let fireRed = try loaded.model(id: "fireredasr2-aed-int8-2026-02-26")
            let silero = try loaded.model(id: "silero-vad-2026-11-23")
            let punctuation = try loaded.model(id: "sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12-int8")
            let fireRedInstallation = try await modelStore.installation(for: fireRed)
            let sileroInstallation = try await modelStore.installation(for: silero)
            let punctuationInstallation = try await modelStore.installation(for: punctuation)
            if fireRedInstallation != nil, sileroInstallation != nil, punctuationInstallation != nil {
                modelState = .ready
            } else {
                modelState = .notInstalled
            }
        } catch {
            modelState = .failed(error.localizedDescription)
        }
    }

    func downloadModels() async {
        guard !isBusy else { return }
        let task = Task { @MainActor [weak self] in
            guard let self else { return }
            await self.performDownload()
        }
        downloadTask = task
        await task.value
    }

    func pauseDownload() {
        downloadTask?.cancel()
    }

    private func performDownload() async {
        guard let activity = activityCoordinator.begin(.modelManagement, detail: "下载模型") else {
            modelState = .failed(AppActivityCoordinator.ActivityError.terminationInProgress.localizedDescription)
            downloadTask = nil
            return
        }
        isBusy = true
        defer {
            activityCoordinator.end(activity)
            isBusy = false
            downloadTask = nil
        }
        do {
            let loaded = try ModelCatalog.load()
            catalog = loaded
            let fireRed = try loaded.model(id: "fireredasr2-aed-int8-2026-02-26")
            let silero = try loaded.model(id: "silero-vad-2026-11-23")
            let punctuation = try loaded.model(id: "sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12-int8")
            modelState = .downloading(0)
            _ = try await modelStore.install(model: fireRed) { [weak self] progress in
                Task { @MainActor in
                    guard let self, self.isBusy else { return }
                    self.modelState = .downloading(progress * 0.9)
                }
            }
            modelState = .verifying
            _ = try await modelStore.install(model: silero) { [weak self] progress in
                Task { @MainActor in
                    guard let self, self.isBusy else { return }
                    self.modelState = .downloading(0.9 + progress * 0.05)
                }
            }
            modelState = .verifying
            _ = try await modelStore.install(model: punctuation) { [weak self] progress in
                Task { @MainActor in
                    guard let self, self.isBusy else { return }
                    self.modelState = .downloading(0.95 + progress * 0.05)
                }
            }
            modelState = .ready
        } catch is CancellationError {
            modelState = .notInstalled
            logger.notice("模型下载已暂停，partial 文件保留用于续传")
        } catch {
            modelState = .failed(error.localizedDescription)
            logger.error("模型下载失败：\(error.localizedDescription)")
        }
    }

    func deleteModels() async {
        guard !isBusy, activeTranscriptionCount == 0 else { return }
        guard let activity = activityCoordinator.begin(.modelManagement, detail: "删除模型") else {
            modelState = .failed(AppActivityCoordinator.ActivityError.terminationInProgress.localizedDescription)
            return
        }
        isBusy = true
        defer {
            activityCoordinator.end(activity)
            isBusy = false
        }
        do {
            let loaded = try ModelCatalog.load()
            try await modelStore.delete(modelID: "fireredasr2-aed-int8-2026-02-26", revision: "2026-02-26")
            try await modelStore.delete(modelID: "silero-vad-2026-11-23", revision: "2026-11-23")
            try await modelStore.delete(
                modelID: "sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12-int8",
                revision: "2024-04-12"
            )
            catalog = loaded
            modelState = .notInstalled
        } catch {
            modelState = .failed(error.localizedDescription)
        }
    }

    func importModel(from url: URL) async {
        guard !isBusy else { return }
        guard let activity = activityCoordinator.begin(.modelManagement, detail: "导入模型") else {
            modelState = .failed(AppActivityCoordinator.ActivityError.terminationInProgress.localizedDescription)
            return
        }
        isBusy = true
        defer {
            activityCoordinator.end(activity)
            isBusy = false
        }
        do {
            let loaded = try ModelCatalog.load()
            catalog = loaded
            let fireRed = try loaded.model(id: "fireredasr2-aed-int8-2026-02-26")
            let silero = try loaded.model(id: "silero-vad-2026-11-23")
            let punctuation = try loaded.model(id: "sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12-int8")
            let started = url.startAccessingSecurityScopedResource()
            defer { if started { url.stopAccessingSecurityScopedResource() } }
            modelState = .verifying
            _ = try await modelStore.importArchive(from: url, model: fireRed)
            _ = try await modelStore.install(model: silero)
            _ = try await modelStore.install(model: punctuation)
            modelState = .ready
        } catch {
            modelState = .failed(error.localizedDescription)
        }
    }

    func transcriptionDidStart() {
        activeTranscriptionCount += 1
    }

    func transcriptionDidEnd() {
        activeTranscriptionCount = max(0, activeTranscriptionCount - 1)
    }

    func makeProvider() async throws -> any TranscriptionProvider {
        switch settings.transcriptionProvider {
        case .local:
            return try await FireRedLocalProvider.make(modelStore: modelStore, catalog: try ModelCatalog.load())
        case .cloud:
            guard let baseURL = URL(string: settings.transcriptionCloudBaseURL), baseURL.scheme == "https" else {
                throw TranscriptionError.invalidRequest("请配置有效的 HTTPS 云端转写 Endpoint")
            }
            let settings = settings
            return CloudTranscriptionProvider(
                config: CloudTranscriptionProvider.Config(
                    baseURL: baseURL,
                    model: settings.transcriptionCloudModel,
                    languageHint: settings.transcriptionLanguage == "auto" ? nil : settings.transcriptionLanguage
                ),
                credential: {
                    await MainActor.run { settings.transcriptionAPIKey }
                },
                provenance: TranscriptDocument.Provenance(
                    providerID: "cloud-openai-compatible",
                    modelID: settings.transcriptionCloudModel,
                    runtimeVersion: "openai-compatible",
                    pipelineVersion: "beecord-cloud-v1"
                )
            )
        }
    }
}
