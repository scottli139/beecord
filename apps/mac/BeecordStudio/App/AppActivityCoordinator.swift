import Foundation

@MainActor
@Observable
final class AppActivityCoordinator {
    enum Kind: String, CaseIterable, Sendable {
        case deviceSync
        case deviceDelete
        case deviceFirmware
        case deviceTransition
        case transcription
        case modelManagement
        case audioExport
        case transcriptExport
        case audioTranscode

        var title: String {
            switch self {
            case .deviceSync: "设备同步"
            case .deviceDelete: "设备文件删除"
            case .deviceFirmware: "设备固件更新"
            case .deviceTransition: "设备连接切换"
            case .transcription: "本地或云端转写"
            case .modelManagement: "模型下载或管理"
            case .audioExport: "音频导出"
            case .transcriptExport: "转写 Markdown 导出"
            case .audioTranscode: "音频转码"
            }
        }
    }

    struct Activity: Identifiable, Equatable, Sendable {
        let id: UUID
        let kind: Kind
        let detail: String?

        var displayText: String {
            if let detail, !detail.isEmpty {
                return "\(kind.title) · \(detail)"
            }
            return kind.title
        }
    }

    enum ActivityError: LocalizedError {
        case terminationInProgress

        var errorDescription: String? {
            "App 正在准备安装更新并重启，请稍后再试"
        }
    }

    private(set) var activities: [UUID: Activity] = [:]
    private(set) var isUpdateTerminationRequested = false

    var activeActivities: [Activity] {
        activities.values.sorted {
            if $0.kind.rawValue == $1.kind.rawValue {
                return $0.id.uuidString < $1.id.uuidString
            }
            return $0.kind.rawValue < $1.kind.rawValue
        }
    }

    var isBusy: Bool { !activities.isEmpty }

    @discardableResult
    func begin(_ kind: Kind, detail: String? = nil) -> UUID? {
        guard !isUpdateTerminationRequested else { return nil }
        let token = UUID()
        activities[token] = Activity(id: token, kind: kind, detail: detail)
        return token
    }

    func end(_ token: UUID?) {
        guard let token else { return }
        activities.removeValue(forKey: token)
    }

    func reconcile(_ token: inout UUID?, active: Bool, kind: Kind, detail: String? = nil) {
        guard active else {
            end(token)
            token = nil
            return
        }
        if let token, let current = activities[token] {
            if current.kind == kind, current.detail == detail {
                return
            }
            end(token)
        }
        token = begin(kind, detail: detail)
    }

    func withActivity<T>(_ kind: Kind, detail: String? = nil, operation: () async throws -> T) async throws -> T {
        guard let token = begin(kind, detail: detail) else {
            throw ActivityError.terminationInProgress
        }
        defer { end(token) }
        return try await operation()
    }

    func requestUpdateTermination() -> Bool {
        guard !isBusy else { return false }
        isUpdateTerminationRequested = true
        return true
    }

    func cancelUpdateTermination() {
        isUpdateTerminationRequested = false
    }
}
