import Foundation

/// 录音库写入层抽象（studio-tech-design §5.2/§5.3：文件系统即数据库）。
///
/// 线程模型：全部方法声明为 async，允许 actor 化实现；调用方（SyncEngine）串行访问。
/// 语义契约：
/// - `.partial` 目录中的文件视为"未完成"，``purgeStalePartials()`` 负责清理（P0 无断点续传，
///   重连后整文件重下）；
/// - 幂等键为 `RecordingMeta.sourceKeys`：新记录使用 recordingID，旧记录使用设备+文件 ID；
///   recording-id（库目录名，冲突后缀不可推导）不是同步身份。
public protocol LibraryStore: Sendable {

    /// 当前具有有效原始音频的录音来源键（recordingID 优先，旧记录含设备名兼容别名）。
    /// 实现须排除原件缺失、0 字节或大小与 meta 不符的记录，避免误称 Mac 副本已校验。
    func existingSourceKeys() async throws -> Set<String>

    /// 为 fileID 准备 `.partial` 临时文件（清掉同名残留），返回其路径。
    func preparePartial(for fileID: String) async throws -> URL

    /// 原子入库：`.partial` 文件 move 为 `Library/<recording-id>/audio.ogg` 并原子写
    /// `meta.json`（`meta.id` 由本方法按实际分配的 recording-id 覆写）。
    /// - Returns: 分配的 recording-id（= 目录名；冲突时带 `-2`/`-3` 短后缀）
    func commitPartial(from partial: URL, meta: RecordingMeta) async throws -> String

    /// 丢弃 fileID 对应的 `.partial` 临时文件（不存在则无事发生）。
    func discardPartial(for fileID: String) async throws

    /// 清理全部 `.partial` 残留（启动时调用；存在即未完成）。
    func purgeStalePartials() async throws

    // MARK: - read 侧（T6 录音库；read 方法不改变写入语义）

    /// 全量录音元数据（录音库列表数据源；**不保证顺序**，排序由上层决定）。
    func listRecordings() async throws -> [RecordingMeta]

    /// 按 recording-id 读取单条元数据；不存在返回 nil。
    func recording(id: String) async throws -> RecordingMeta?

    /// 删除整目录（audio.ogg / audio.m4a / meta.json / 波形缓存等）；不存在则无事发生。
    func deleteRecording(id: String) async throws

    /// 原子更新 meta.json（重命名标题等）；目录不存在抛 ``LibraryStoreError/writeFailed``。
    func updateMeta(_ meta: RecordingMeta) async throws
}

/// 录音库错误
public enum LibraryStoreError: Error, LocalizedError, Sendable, Equatable {
    /// 写入失败（携带描述）
    case writeFailed(String)

    public var errorDescription: String? {
        switch self {
        case .writeFailed(let message):
            return "录音库写入失败：\(message)"
        }
    }
}
