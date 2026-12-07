import BuzzLink
import BuzzLinkCore
import BuzzLinkSimCore
import BuzzLinkSync
import XCTest

/// 设备文件批量删除：串行顺序、确定错误停止、超时/断连对账、Mac 库不变与全量分页。
final class SyncEngineDeleteTests: XCTestCase {

    private func files(_ count: Int = 3) -> [SimFile] {
        (1...count).map {
            SyncTestSupport.makeFile(id: String(format: "REC_%04d.OGG", $0),
                                     size: 100 + $0, seed: UInt64($0))
        }
    }

    private func fixture(
        files: [SimFile], faults: SimFaults = SimFaults(), autoSync: Bool = false,
        reconnectDelays: [TimeInterval] = [0.02], commandTimeout: TimeInterval = 0.5
    ) -> SyncFixture {
        var config = SyncConfig.testDefault
        config.autoSyncEnabled = autoSync
        config.reconnectDelays = reconnectDelays
        return makeSyncFixture(files: files, faults: faults, config: config,
                               commandTimeout: commandTimeout)
    }

    private func connect(_ fixture: SyncFixture, expectedRows: Int? = nil) async throws {
        await fixture.engine.connect()
        let ready = await pollUntil(timeout: 5) {
            let snapshot = await fixture.engine.snapshot
            return snapshot.state == .ready &&
                (expectedRows == nil || snapshot.rows.count == expectedRows!)
        }
        XCTAssertTrue(ready)
    }

    private func seedLibrary(_ file: SimFile, fixture: SyncFixture) throws -> URL {
        let partial = try fixture.store.preparePartial(for: file.id)
        try file.data.write(to: partial)
        _ = try fixture.store.commitPartial(from: partial, meta: SyncTestSupport.makeMeta(
            fileID: file.id, size: file.data.count, crc16: file.crc16,
            durationMs: file.durationMs
        ))
        return fixture.store.libraryURL.appendingPathComponent(file.id).appendingPathComponent("audio.ogg")
    }

    private func waitForResult(_ fixture: SyncFixture, reconciled: Bool = true) async -> DeviceDeleteResult? {
        _ = await pollUntil(timeout: 5) {
            let snapshot = await fixture.engine.snapshot
            return snapshot.state == .ready &&
                snapshot.deleteResult?.isReconciled == reconciled
        }
        return await fixture.engine.snapshot.deleteResult
    }

    private func unwrapResult(_ result: DeviceDeleteResult?) throws -> DeviceDeleteResult {
        try XCTUnwrap(result)
    }

    func testMixedDeletionIsSerialAndPreservesMacOriginals() async throws {
        let files = files()
        let fixture = fixture(files: files)
        defer { try? FileManager.default.removeItem(at: fixture.root) }
        let originalURL = try seedLibrary(files[0], fixture: fixture)
        try await connect(fixture, expectedRows: 3)
        var snapshot = await fixture.engine.snapshot
        XCTAssertEqual(snapshot.rows.first { $0.id == files[0].id }?.status, .verified)

        await fixture.engine.deleteSelected([files[0].id, files[1].id])
        let result = try unwrapResult(await waitForResult(fixture))
        XCTAssertEqual(result.reason, .completed)
        XCTAssertEqual(result.deletedIDs, [files[1].id, files[0].id], "按当前列表顺序串行，而非调用方 Set 顺序")
        XCTAssertEqual(result.remainingIDs, [])
        XCTAssertEqual(result.releasedBytes, files[0].data.count + files[1].data.count)
        XCTAssertEqual(fixture.transport.receivedDeleteRequestIDs, [files[1].id, files[0].id])
        snapshot = await fixture.engine.snapshot
        XCTAssertEqual(snapshot.rows.map(\.id), [files[2].id])
        XCTAssertEqual(try Data(contentsOf: originalURL), files[0].data)
        XCTAssertEqual(try fixture.store.existingSourceKeys(), ["legacy:BCD-DEMO:REC_0001.OGG"])
        await fixture.engine.disconnect()
    }

    func testStorageFailureStopsRemainingCommands() async throws {
        let files = files()
        var faults = SimFaults()
        faults.deleteStorageErrorIDs = [files[1].id]
        let fixture = fixture(files: files, faults: faults)
        defer { try? FileManager.default.removeItem(at: fixture.root) }
        try await connect(fixture, expectedRows: 3)

        await fixture.engine.deleteSelected(files.map(\.id))
        let result = try unwrapResult(await waitForResult(fixture))
        XCTAssertEqual(result.reason, .storage)
        XCTAssertEqual(result.deletedIDs, [files[2].id])
        XCTAssertEqual(result.failures.map(\.fileID), [files[1].id])
        XCTAssertEqual(result.unexecutedIDs, [files[0].id])
        XCTAssertEqual(result.remainingIDs, [files[1].id, files[0].id])
        XCTAssertEqual(fixture.transport.receivedDeleteRequestIDs, [files[2].id, files[1].id])
        await fixture.engine.disconnect()
    }

    func testLegacyUnsupportedStopsAtFirstAndKeepsAllRemaining() async throws {
        let files = files()
        var faults = SimFaults()
        faults.deleteUnsupported = true
        let fixture = fixture(files: files, faults: faults)
        defer { try? FileManager.default.removeItem(at: fixture.root) }
        try await connect(fixture, expectedRows: 3)

        await fixture.engine.deleteSelected(files.map(\.id))
        let result = try unwrapResult(await waitForResult(fixture))
        XCTAssertEqual(result.reason, .unsupported)
        XCTAssertEqual(result.deletedIDs, [])
        XCTAssertEqual(result.failures.first?.message, "当前固件不支持删除手表文件")
        XCTAssertEqual(result.remainingIDs, files.map(\.id).sorted().reversed())
        XCTAssertEqual(fixture.transport.receivedDeleteRequestIDs, [files[2].id])
        await fixture.engine.disconnect()
    }

    func testTimeoutReconcilesWithoutResendingOrContinuing() async throws {
        let files = files(2)
        var faults = SimFaults()
        faults.deleteSilentAt = 1
        let fixture = fixture(files: files, faults: faults, commandTimeout: 0.05)
        defer { try? FileManager.default.removeItem(at: fixture.root) }
        try await connect(fixture, expectedRows: 2)

        await fixture.engine.deleteSelected(files.map(\.id))
        let result = try unwrapResult(await waitForResult(fixture))
        XCTAssertEqual(result.reason, .timeout)
        XCTAssertEqual(result.deletedIDs, [files[1].id], "LIST 证实当前项已删除")
        XCTAssertEqual(result.remainingIDs, [files[0].id])
        XCTAssertEqual(result.unexecutedIDs, [files[0].id])
        XCTAssertEqual(fixture.transport.receivedDeleteRequestIDs, [files[1].id])
        await fixture.engine.disconnect()
    }

    func testDisconnectReconnectOnlyReconcilesAndNeverResumesDeletion() async throws {
        let files = files()
        var faults = SimFaults()
        faults.disconnectAfterDelete = 1
        let fixture = fixture(files: files, faults: faults, autoSync: true)
        defer { try? FileManager.default.removeItem(at: fixture.root) }
        try await connect(fixture, expectedRows: 3)
        let synced = await pollUntil(timeout: 5) {
            await fixture.engine.snapshot.rows.allSatisfy { $0.status == .verified }
        }
        XCTAssertTrue(synced)
        let downloadsBefore = fixture.transport.receivedFrameTypeCounts[BuzzLinkFrameType.dlBeginReq.rawValue] ?? 0

        await fixture.engine.deleteSelected(files.map(\.id))
        let result = try unwrapResult(await waitForResult(fixture))
        XCTAssertEqual(result.reason, .disconnected)
        XCTAssertEqual(result.deletedIDs, [files[2].id])
        XCTAssertEqual(result.remainingIDs, [files[1].id, files[0].id])
        XCTAssertEqual(result.unexecutedIDs, [files[1].id, files[0].id])
        XCTAssertEqual(fixture.transport.receivedDeleteRequestIDs, [files[2].id], "重连不得自动续删")
        XCTAssertEqual(fixture.transport.connectAttemptCount, 2)
        XCTAssertEqual(fixture.transport.receivedFrameTypeCounts[BuzzLinkFrameType.dlBeginReq.rawValue] ?? 0,
                       downloadsBefore, "删除对账轮不隐式启动新下载")
        await fixture.engine.disconnect()
    }

    func testReconnectExhaustionKeepsPendingUntilManualConnect() async throws {
        let files = files(2)
        var faults = SimFaults()
        faults.disconnectAfterDelete = 1
        let fixture = fixture(files: files, faults: faults, reconnectDelays: [])
        defer { try? FileManager.default.removeItem(at: fixture.root) }
        try await connect(fixture, expectedRows: 2)

        await fixture.engine.deleteSelected(files.map(\.id))
        let exhausted = await pollUntil(timeout: 5) {
            let snapshot = await fixture.engine.snapshot
            return snapshot.state == .idle && snapshot.deleteResult?.isReconciled == false
        }
        XCTAssertTrue(exhausted)
        var result = try unwrapResult(await fixture.engine.snapshot.deleteResult)
        XCTAssertEqual(result.deletedIDs, [], "未对账前不把当前项算成功")
        XCTAssertEqual(result.unresolvedIDs, [files[1].id])
        XCTAssertEqual(result.unexecutedIDs, [files[0].id])
        XCTAssertEqual(fixture.transport.receivedDeleteRequestIDs, [files[1].id])

        await fixture.engine.connect()
        result = try unwrapResult(await waitForResult(fixture))
        XCTAssertEqual(result.deletedIDs, [files[1].id])
        XCTAssertEqual(result.remainingIDs, [files[0].id])
        XCTAssertEqual(fixture.transport.receivedDeleteRequestIDs, [files[1].id])
        await fixture.engine.disconnect()
    }

    func testDeleteAllSupportsMoreThan128Files() async throws {
        let files = files(132)
        let fixture = fixture(files: files)
        defer { try? FileManager.default.removeItem(at: fixture.root) }
        try await connect(fixture, expectedRows: 132)

        await fixture.engine.deleteSelected(files.map(\.id))
        let result = try unwrapResult(await waitForResult(fixture))
        XCTAssertEqual(result.deletedIDs.count, 132)
        XCTAssertEqual(result.remainingIDs, [])
        XCTAssertEqual(fixture.transport.receivedDeleteRequestIDs.count, 132)
        let snapshot = await fixture.engine.snapshot
        XCTAssertEqual(snapshot.rows, [])
        await fixture.engine.disconnect()
    }

    /// 显式传入本轮创建的测试 ID 才运行；BLE_LIVE_DELETE_INTERRUPT=1 时在首条成功后
    /// 主动断连，再经用户重新选择/确认删完剩余项。隔离库仅保存前三条的原始副本。
    func testRealBLEDeleteExplicitTestFiles() async throws {
        guard let raw = ProcessInfo.processInfo.environment["BLE_LIVE_DELETE_IDS"] else {
            throw XCTSkip("未提供 BLE_LIVE_DELETE_IDS；真实删除测试默认关闭")
        }
        let ids = raw.split(separator: ",").map { $0.trimmingCharacters(in: .whitespaces) }
            .filter { !$0.isEmpty }
        XCTAssertGreaterThanOrEqual(ids.count, 20, "真实批量验收至少需要 20 个明确的测试 ID")
        XCTAssertEqual(Set(ids).count, ids.count, "测试 ID 不得重复")
        guard ids.count >= 20, Set(ids).count == ids.count else { return }

        let transport = await MainActor.run { BLETransport() }
        transport.scanTimeout = 20
        let client = BuzzLinkClient(transport: transport)
        let root = SyncTestSupport.makeTempRoot()
        let store = FileLibraryStore(rootURL: root)
        var config = SyncConfig.testDefault
        config.autoSyncEnabled = false
        config.reconnectDelays = [0.2, 0.5, 1]
        let engine = SyncEngine(client: client, store: store, config: config)
        defer {
            try? FileManager.default.removeItem(at: root)
            Task { await engine.disconnect() }
        }

        await engine.connect()
        let listed = await pollUntil(timeout: 30) {
            let snapshot = await engine.snapshot
            return snapshot.state == .ready && !snapshot.rows.isEmpty
        }
        XCTAssertTrue(listed)
        let listedIDs = await Set(engine.snapshot.rows.map(\.id))
        let missingIDs = Set(ids).subtracting(listedIDs)
        XCTAssertTrue(missingIDs.isEmpty,
                      "目标必须全部存在，缺失=\(missingIDs.sorted())，实际列表数=\(listedIDs.count)")
        guard Set(ids).isSubset(of: listedIDs) else {
            await engine.disconnect()
            return
        }

        let verifiedIDs = Array(ids.prefix(3))
        await engine.downloadSelected(verifiedIDs)
        let downloaded = await pollUntil(timeout: 60) {
            let snapshot = await engine.snapshot
            return snapshot.state == .ready && verifiedIDs.allSatisfy { id in
                snapshot.rows.first { $0.id == id }?.status == .verified
            }
        }
        XCTAssertTrue(downloaded)
        await engine.refresh()
        let refreshed = await pollUntil(timeout: 30) {
            let snapshot = await engine.snapshot
            return snapshot.state == .ready && verifiedIDs.allSatisfy { id in
                snapshot.rows.first { $0.id == id }?.status == .verified
            }
        }
        XCTAssertTrue(refreshed, "刷新后仍须由本地原件判定已校验")
        let metas = try store.listRecordings()
        XCTAssertEqual(metas.count, 3)
        var originals: [String: Data] = [:]
        for id in verifiedIDs {
            let meta = try XCTUnwrap(metas.first { $0.source.fileID == id })
            originals[id] = try Data(contentsOf: store.libraryURL
                .appendingPathComponent(meta.id).appendingPathComponent(meta.audio.ogg))
        }

        let settledBeforeDelete = await pollUntil(timeout: 30) {
            await engine.snapshot.state == .ready
        }
        XCTAssertTrue(settledBeforeDelete)
        let beforeDelete = await engine.snapshot
        XCTAssertEqual(beforeDelete.state, .ready)
        guard beforeDelete.state == .ready else {
            await engine.disconnect()
            return
        }
        await engine.deleteSelected(ids)
        if ProcessInfo.processInfo.environment["BLE_LIVE_DELETE_INTERRUPT"] == "1" {
            let progressed = await pollUntil(timeout: 10) {
                let snapshot = await engine.snapshot
                return (snapshot.deleteProgress?.completedFiles ?? 0) >= 1 || snapshot.deleteResult != nil
            }
            let progressSnapshot = await engine.snapshot
            guard progressed, progressSnapshot.deleteResult == nil,
                  (progressSnapshot.deleteProgress?.completedFiles ?? 0) >= 1 else {
                XCTFail("应抓住真实删除中的断连窗口；state=\(progressSnapshot.state)，result=\(String(describing: progressSnapshot.deleteResult))")
                await engine.disconnect()
                return
            }
            transport.disconnect()
            let interrupted = await pollUntil(timeout: 30) {
                let snapshot = await engine.snapshot
                return snapshot.state == .ready && snapshot.deleteResult?.reason == .disconnected &&
                    snapshot.deleteResult?.isReconciled == true
            }
            XCTAssertTrue(interrupted)
            let first = try unwrapResult(await engine.snapshot.deleteResult)
            XCTAssertFalse(first.remainingIDs.isEmpty)
            XCTAssertLessThan(first.deletedIDs.count, ids.count)
            let changed = await pollUntil(timeout: 0.5) {
                await engine.snapshot.deleteResult != first
            }
            XCTAssertFalse(changed, "重连对账后不得自动续删")
            await engine.deleteSelected(first.remainingIDs)
        }

        let completed = await pollUntil(timeout: 120) {
            let snapshot = await engine.snapshot
            return snapshot.state == .ready && snapshot.deleteResult?.isReconciled == true &&
                snapshot.deleteResult?.remainingIDs.isEmpty == true
        }
        XCTAssertTrue(completed)
        let final = try unwrapResult(await engine.snapshot.deleteResult)
        XCTAssertEqual(final.failures, [])
        let remainingTargets = await engine.snapshot.rows.filter { ids.contains($0.id) }
        XCTAssertEqual(remainingTargets, [])
        for (id, original) in originals {
            let meta = try XCTUnwrap(metas.first { $0.source.fileID == id })
            let current = try Data(contentsOf: store.libraryURL
                .appendingPathComponent(meta.id).appendingPathComponent(meta.audio.ogg))
            XCTAssertEqual(current, original, "Mac 原件不得变化：\(id)")
        }
        await engine.disconnect()
    }

    func testRefreshDowngradesVerifiedRowWhenMacOriginalIsMissing() async throws {
        let file = files(1)[0]
        let fixture = fixture(files: [file])
        defer { try? FileManager.default.removeItem(at: fixture.root) }
        let original = try seedLibrary(file, fixture: fixture)
        try await connect(fixture, expectedRows: 1)
        let status = await fixture.engine.snapshot.rows.first?.status
        XCTAssertEqual(status, .verified)

        try FileManager.default.removeItem(at: original)
        await fixture.engine.refresh()
        let downgraded = await pollUntil(timeout: 5) {
            let snapshot = await fixture.engine.snapshot
            return snapshot.state == .ready && snapshot.rows.first?.status == .notDownloaded
        }
        XCTAssertTrue(downgraded, "本地原件消失后不得继续宣称已校验")
        await fixture.engine.disconnect()
    }
}
