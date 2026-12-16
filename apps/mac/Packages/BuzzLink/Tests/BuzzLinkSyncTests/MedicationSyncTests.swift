import BuzzLink
import BuzzLinkCore
import BuzzLinkSimCore
import BuzzLinkSync
import BuzzLinkTestSupport
import Foundation
import XCTest

/// 用药对账服务（W1 T4.2）：能力门禁、计划对账/冲突、事件拉取分页+ACK 纪律、
/// PUT 仅当前日、storeEpoch 重置、dropped 告警与旧固件不发 MED_*。
final class MedicationSyncTests: XCTestCase {

    private let slotID = "0123456789abcdef0123456789abcdef"
    private let itemID = "fedcba9876543210fedcba9876543210"
    private let item2 = "00112233445566778899aabbccddeeff"
    private let deviceID = "00000000BEEF"
    private let today = "2026-12-16"
    private let nowMs: Int64 = 1_797_350_700_000

    private struct Fixture {
        let transport: SimEngineTransport
        let client: BuzzLinkClient
        let store: MedicationStore
        let sync: MedicationSync
        let fileURL: URL
    }

    private func makeFixture(medSupported: Bool = true, commandTimeout: TimeInterval = 2.0) -> Fixture {
        let profile = SimDeviceProfile(deviceID: deviceID, medicationSupported: medSupported)
        let transport = SimEngineTransport(engine: SimEngine(profile: profile))
        let client = BuzzLinkClient(transport: transport, commandTimeout: commandTimeout)
        let url = FileManager.default.temporaryDirectory
            .appendingPathComponent("med-sync-\(UUID().uuidString)", isDirectory: true)
            .appendingPathComponent("state.json")
        let store = MedicationStore(fileURL: url)
        let fixedNow = nowMs
        let sync = MedicationSync(client: client, store: store, nowSource: { (fixedNow, 480) })
        return Fixture(transport: transport, client: client, store: store, sync: sync, fileURL: url)
    }

    private func clean(_ f: Fixture) async {
        await f.client.disconnect()
        try? FileManager.default.removeItem(at: f.fileURL.deletingLastPathComponent())
    }

    private func slot(label: String = "早餐后", version: UInt32? = nil) -> BuzzLinkMedicationSlot {
        BuzzLinkMedicationSlot(
            slotId: slotID, label: label, localTime: "08:00", daysMask: 127, enabled: true,
            items: [BuzzLinkMedicationItem(itemId: itemID, name: "维生素 D3", dose: "1 粒")]
        )
    }

    private func plan(_ version: UInt32, label: String = "设备计划") -> BuzzLinkMedicationPlan {
        BuzzLinkMedicationPlan(planVersion: version, slots: [slot(label: label)])
    }

    private func deviceEvent(
        seq: UInt32, item: String? = nil, date: String? = nil, status: BuzzLinkMedStatus = .taken,
        revision: UInt32 = 1, updatedAt: Int64? = nil
    ) -> BuzzLinkMedicationEvent {
        BuzzLinkMedicationEvent(
            eventId: String(format: "%032x", seq), slotId: slotID, itemId: item ?? itemID,
            localDate: date ?? today, status: status, auto: false, revision: revision,
            updatedAtEpochMs: updatedAt ?? (nowMs + Int64(seq) * 1000),
            updatedUtcOffsetMin: 480, origin: .device, seq: seq
        )
    }

    private func connectInfo(_ f: Fixture) async throws -> BuzzLinkDeviceInfo {
        try await f.client.connect()
        return try await f.client.getDeviceInfo()
    }

    private func medFrames(_ f: Fixture) -> Int {
        f.transport.receivedFrameTypeCounts.filter { (0x60...0x6B).contains($0.key) }.values.reduce(0, +)
    }

    func testUnsupportedDeviceSendsNoMedFramesAndCreatesNoEntries() async throws {
        let f = makeFixture(medSupported: false)
        let info = try await connectInfo(f)
        XCTAssertFalse(info.supportsMedication)
        let outcome = try await f.sync.sync(deviceInfo: info)
        XCTAssertFalse(outcome.supported)
        XCTAssertEqual(medFrames(f), 0)
        let count = await f.store.deviceCount()
        XCTAssertEqual(count, 0)
        await f.client.disconnect()
    }

    func testPlanPushFromDraftAndPlanGetOnEmptyLocal() async throws {
        let f = makeFixture()
        // 未连接草稿：首次连接绑定并下发
        _ = try await f.store.savePlan(deviceID: nil, slots: [slot(label: "早餐后")], nowMs: 1000, offsetMin: 480)
        let info = try await connectInfo(f)
        let outcome = try await f.sync.sync(deviceInfo: info)
        XCTAssertTrue(outcome.supported)
        XCTAssertTrue(outcome.synced)
        XCTAssertNil(outcome.conflict)
        let devicePlan = f.transport.withEngine { $0.medication.plan }
        XCTAssertEqual(devicePlan?.planVersion, 1)
        let stored = await f.store.deviceState(deviceID)
        XCTAssertEqual(stored?.plan?.planVersion, 1)
        XCTAssertEqual(stored?.planPendingPush, false)
        XCTAssertEqual(stored?.planHistory.count, 1)

        // 本机清空后（新 store 同设备 ID）应通过 MED_PLAN_GET 采用设备计划
        let otherURL = f.fileURL.deletingLastPathComponent().appendingPathComponent("other.json")
        let fresh = MedicationStore(fileURL: otherURL)
        let fixedNow = nowMs
        let sync2 = MedicationSync(client: f.client, store: fresh, nowSource: { (fixedNow, 480) })
        let outcome2 = try await sync2.sync(deviceInfo: info)
        XCTAssertTrue(outcome2.synced)
        let adopted = await fresh.deviceState(deviceID)
        XCTAssertEqual(adopted?.plan?.planVersion, 1)
        XCTAssertEqual(adopted?.plan?.slots.first?.label, "早餐后")
        try? FileManager.default.removeItem(at: otherURL.deletingLastPathComponent())
        await f.client.disconnect()
    }

    func testPullPagingAndAckDiscipline() async throws {
        let f = makeFixture()
        let info = try await connectInfo(f)
        _ = try await f.sync.sync(deviceInfo: info)
        // 预置 15 条不同逻辑键事件（每页最多 12 条）
        var events: [BuzzLinkMedicationEvent] = []
        for i in 1...15 {
            let item = String(format: "%032x", 0x1000 + i)
            events.append(deviceEvent(seq: UInt32(i), item: item))
        }
        f.transport.mutateEngine { engine in
            engine.medication.events = events
            engine.medication.nextSeq = 16
            engine.medication.ackedSeq = 0
            engine.faults.medicationTimeValid = true
            engine.faults.medicationTimeSuspect = false
            engine.faults.medicationCurrentDate = self.today
        }
        var pulled = 0
        for _ in 0..<4 {
            let outcome = try await f.sync.sync(deviceInfo: info)
            pulled += outcome.pulledEvents
            if outcome.lastAckedSeq == 15 { break }
        }
        XCTAssertEqual(pulled, 15)
        let stored = await f.store.deviceState(deviceID)
        XCTAssertEqual(stored?.events.count, 15)
        XCTAssertEqual(stored?.lastAckedSeq, 15)
        let engineAcked = f.transport.withEngine { $0.medication.ackedSeq }
        XCTAssertEqual(engineAcked, 15)
    }

    func testPutLocalEditOnlyCurrentDayAndPastStaysLocal() async throws {
        let f = makeFixture()
        let info = try await connectInfo(f)
        _ = try await f.sync.sync(deviceInfo: info)
        f.transport.mutateEngine { engine in
            engine.faults.medicationTimeValid = true
            engine.faults.medicationTimeSuspect = false
            engine.faults.medicationCurrentDate = self.today
        }
        // 今日编辑：PUT 并回拉 ACK
        _ = try await f.store.recordLocalEdit(
            deviceID: deviceID, localDate: today, slotId: slotID, itemId: itemID,
            status: .taken, nowMs: nowMs, offsetMin: 480, deviceToday: today
        )
        // 过去日期：连接时改为仅本机历史，不下发
        _ = try await f.store.recordLocalEdit(
            deviceID: deviceID, localDate: "2026-12-15", slotId: slotID, itemId: itemID,
            status: .skipped, nowMs: nowMs, offsetMin: 480, deviceToday: nil
        )
        let outcome = try await f.sync.sync(deviceInfo: info)
        XCTAssertEqual(outcome.pushedEvents, 1)
        let deviceEvents = f.transport.withEngine { $0.medication.events }
        XCTAssertEqual(deviceEvents.count, 1)
        XCTAssertEqual(deviceEvents.first?.origin, .studio)
        XCTAssertEqual(deviceEvents.first?.status, .taken)
        XCTAssertNotNil(deviceEvents.first?.seq)
        let stored = await f.store.deviceState(deviceID)
        let todayEvent = stored?.events.first { $0.event.localDate == today }
        XCTAssertEqual(todayEvent?.pendingPush, false)
        XCTAssertEqual(todayEvent?.event.seq, deviceEvents.first?.seq)
        let pastEvent = stored?.events.first { $0.event.localDate == "2026-12-15" }
        XCTAssertEqual(pastEvent?.pendingPush, false)
        XCTAssertEqual(pastEvent?.localOnly, true)
        XCTAssertEqual(f.transport.withEngine { $0.medication.ackedSeq }, deviceEvents.first?.seq)
        await f.client.disconnect()
    }

    func testTimeUntrustedSkipsPutAndKeepsPending() async throws {
        let f = makeFixture()
        let info = try await connectInfo(f)
        _ = try await f.sync.sync(deviceInfo: info)
        f.transport.mutateEngine { engine in
            engine.faults.medicationTimeValid = false
            engine.faults.medicationCurrentDate = ""
        }
        _ = try await f.store.recordLocalEdit(
            deviceID: deviceID, localDate: today, slotId: slotID, itemId: itemID,
            status: .taken, nowMs: nowMs, offsetMin: 480, deviceToday: nil
        )
        let outcome = try await f.sync.sync(deviceInfo: info)
        XCTAssertFalse(outcome.timeValid)
        XCTAssertEqual(outcome.pushedEvents, 0)
        XCTAssertEqual(outcome.pendingPushCount, 1)
        let stored = await f.store.events(deviceID: deviceID, localDate: today).first
        XCTAssertEqual(stored?.pendingPush, true)
        let deviceEvents = f.transport.withEngine { $0.medication.events }
        XCTAssertTrue(deviceEvents.isEmpty)
        await f.client.disconnect()
    }

    func testConflictAdoptAndOverwrite() async throws {
        let f = makeFixture()
        let info = try await connectInfo(f)
        _ = try await f.sync.sync(deviceInfo: info)
        // 本机保存 v1；设备预置 v3
        _ = try await f.store.savePlan(deviceID: deviceID, slots: [slot(label: "本机")], nowMs: 2000, offsetMin: 480)
        let devPlan = plan(3, label: "设备 v3")
        let devDigest = MedicationPlanDigest.planDigestHex(of: devPlan)!
        f.transport.mutateEngine { engine in
            engine.medication.plan = devPlan
            engine.medication.planDigest = devDigest
            engine.faults.medicationCurrentDate = self.today
        }
        let conflictOutcome = try await f.sync.sync(deviceInfo: info)
        XCTAssertFalse(conflictOutcome.synced)
        XCTAssertEqual(conflictOutcome.conflict?.reason, "device_newer")
        XCTAssertEqual(conflictOutcome.conflict?.devicePlan?.planVersion, 3)
        XCTAssertEqual(conflictOutcome.conflict?.localPlan?.planVersion, 1)
        // 冲突不改写本机计划
        let beforeAdopt = await f.store.deviceState(deviceID)
        XCTAssertEqual(beforeAdopt?.plan?.planVersion, 1)

        // 采用设备计划
        let adopted = try await f.sync.adoptDevicePlan(deviceID: deviceID, snapshot: conflictOutcome.conflict!.devicePlan!)
        XCTAssertEqual(adopted?.planVersion, 3)
        let afterAdopt = try await f.sync.sync(deviceInfo: info)
        XCTAssertTrue(afterAdopt.synced)
        XCTAssertNil(afterAdopt.conflict)

        // 以本机覆盖：设备预置 v4 → 本机提升为 v5 并下发
        let devPlan4 = plan(4, label: "设备 v4")
        let devDigest4 = MedicationPlanDigest.planDigestHex(of: devPlan4)!
        f.transport.mutateEngine { engine in
            engine.medication.plan = devPlan4
            engine.medication.planDigest = devDigest4
        }
        let result = try await f.sync.overwriteDevicePlan(deviceID: deviceID)
        XCTAssertEqual(result.planVersion, 5)
        let deviceAfter = f.transport.withEngine { $0.medication.plan }
        XCTAssertEqual(deviceAfter?.planVersion, 5)
        XCTAssertEqual(deviceAfter?.slots.first?.label, "设备 v3") // 沿用采用后的本机 slots
        await f.client.disconnect()
    }

    func testStoreEpochResetAndDroppedGapWarning() async throws {
        let f = makeFixture()
        let info = try await connectInfo(f)
        _ = try await f.sync.sync(deviceInfo: info)
        f.transport.mutateEngine { engine in
            engine.faults.medicationCurrentDate = self.today
            engine.medication.events = [self.deviceEvent(seq: 1)]
            engine.medication.nextSeq = 2
            engine.medication.ackedSeq = 0
        }
        _ = try await f.sync.sync(deviceInfo: info)
        let before = await f.store.deviceState(deviceID)
        XCTAssertEqual(before?.lastAckedSeq, 1)
        XCTAssertEqual(before?.lastStoreEpoch, 1)

        // 设备记录重置（storeEpoch 1→2，事件清空）：本机历史保留，游标归零
        f.transport.mutateEngine { engine in
            engine.simResetMedicationStore()
        }
        let resetOutcome = try await f.sync.sync(deviceInfo: info)
        XCTAssertTrue(resetOutcome.storeEpochChanged)
        let afterReset = await f.store.deviceState(deviceID)
        XCTAssertEqual(afterReset?.lastStoreEpoch, 2)
        XCTAssertEqual(afterReset?.events.count, 1) // 本机历史不受影响
        XCTAssertEqual(afterReset?.lastAckedSeq, 0)

        // 设备从 seq5 开始（1..4 被淘汰）：首拉 gap 告警 + dropped 计数
        f.transport.mutateEngine { engine in
            engine.medication.events = [self.deviceEvent(seq: 5, item: self.item2)]
            engine.medication.nextSeq = 6
            engine.medication.ackedSeq = 0
            engine.medication.dropped = 4
        }
        let gapOutcome = try await f.sync.sync(deviceInfo: info)
        XCTAssertTrue(gapOutcome.droppedWarning)
        XCTAssertEqual(gapOutcome.dropped, 4)
        let afterGap = await f.store.deviceState(deviceID)
        XCTAssertEqual(afterGap?.lastDropped, 4)
        XCTAssertEqual(afterGap?.events.count, 2)
        await f.client.disconnect()
    }

    func testSyncEngineIntegrationPublishesMedicationOutcome() async throws {
        let profile = SimDeviceProfile(deviceID: deviceID, medicationSupported: true)
        let transport = SimEngineTransport(engine: SimEngine(profile: profile))
        let client = BuzzLinkClient(transport: transport, commandTimeout: 1.0)
        let root = SyncTestSupport.makeTempRoot()
        defer { try? FileManager.default.removeItem(at: root) }
        let library = FileLibraryStore(rootURL: root)
        let medURL = root.appendingPathComponent("Medication/state.json")
        let medStore = MedicationStore(fileURL: medURL)
        let medSync = MedicationSync(client: client, store: medStore)
        let engine = SyncEngine(client: client, store: library, config: .testDefault, medicationSync: medSync)
        await engine.connect()
        let ready = await pollUntil(timeout: 3.0) { (await engine.snapshot.state) == .ready }
        XCTAssertTrue(ready)
        var outcome: MedicationSyncOutcome?
        for _ in 0..<50 {
            if let o = await engine.snapshot.medicationOutcome { outcome = o; break }
            try await Task.sleep(for: .milliseconds(20))
        }
        XCTAssertEqual(outcome?.supported, true)
        XCTAssertEqual(outcome?.synced, true)
        await engine.disconnect()
    }
}
