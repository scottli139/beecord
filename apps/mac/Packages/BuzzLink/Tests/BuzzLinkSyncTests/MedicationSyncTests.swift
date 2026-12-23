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

    func testAckLossRecoveryAcksPersistedCursorWithoutNewEvents() async throws {
        let f = makeFixture()
        let info = try await connectInfo(f)
        _ = try await f.sync.sync(deviceInfo: info)
        var events: [BuzzLinkMedicationEvent] = []
        for i in 1...5 {
            events.append(deviceEvent(seq: UInt32(i), item: String(format: "%032x", 0x2000 + i)))
        }
        f.transport.mutateEngine { engine in
            engine.medication.events = events
            engine.medication.nextSeq = 6
            engine.medication.ackedSeq = 0
            engine.faults.medicationDropAckOnce = true
            engine.faults.medicationCurrentDate = self.today
        }
        do {
            _ = try await f.sync.sync(deviceInfo: info)
            XCTFail("ACK 响应丢失应导致命令超时")
        } catch let error as BuzzLinkError {
            guard case .commandTimeout = error else {
                XCTFail("期望 commandTimeout，实际 \(error)")
                return
            }
        }
        let afterTimeout = await f.store.deviceState(deviceID)
        XCTAssertEqual(afterTimeout?.events.count, 5, "事件须在发 ACK 前已持久化")
        XCTAssertEqual(afterTimeout?.sinceSeq, 5)
        XCTAssertEqual(afterTimeout?.lastAckedSeq, 0)
        XCTAssertEqual(f.transport.withEngine { $0.medication.ackedSeq }, 0)

        // 清除丢帧后重试：没有新事件也要补确认已持久化的游标
        f.transport.mutateEngine { $0.faults.medicationDropAckOnce = false }
        let outcome = try await f.sync.sync(deviceInfo: info)
        XCTAssertEqual(outcome.pulledEvents, 0)
        XCTAssertEqual(outcome.lastAckedSeq, 5)
        XCTAssertEqual(f.transport.withEngine { $0.medication.ackedSeq }, 5)
        let stored = await f.store.deviceState(deviceID)
        XCTAssertEqual(stored?.events.count, 5)
        XCTAssertEqual(stored?.lastAckedSeq, 5)
        await f.client.disconnect()
    }

    func testTimeUntrustedSkipsPutAndKeepsPending() async throws {
        let f = makeFixture()
        let info = try await connectInfo(f)
        _ = try await f.sync.sync(deviceInfo: info)
        // 拉取到的设备记录与计划对账在时间不可信期间仍继续
        f.transport.mutateEngine { engine in
            engine.faults.medicationTimeValid = false
            engine.faults.medicationCurrentDate = ""
            engine.medication.events = [self.deviceEvent(seq: 1, status: .skipped, updatedAt: self.nowMs - 60_000)]
            engine.medication.nextSeq = 2
            engine.medication.ackedSeq = 0
        }
        _ = try await f.store.savePlan(
            deviceID: deviceID, slots: [slot(label: "早餐后")], nowMs: 2000, offsetMin: 480
        )
        _ = try await f.store.recordLocalEdit(
            deviceID: deviceID, localDate: today, slotId: slotID, itemId: itemID,
            status: .taken, nowMs: nowMs, offsetMin: 480, deviceToday: nil
        )
        let outcome = try await f.sync.sync(deviceInfo: info)
        XCTAssertFalse(outcome.timeValid)
        XCTAssertEqual(outcome.pulledEvents, 1)
        XCTAssertEqual(outcome.lastAckedSeq, 1)
        XCTAssertEqual(outcome.pushedEvents, 0)
        XCTAssertEqual(outcome.pendingPushCount, 1)
        XCTAssertEqual(outcome.conflict, nil)
        XCTAssertEqual(f.transport.withEngine { $0.medication.plan?.planVersion }, 1)
        XCTAssertEqual(f.transport.withEngine { $0.medication.ackedSeq }, 1)
        let deviceEvents = f.transport.withEngine { $0.medication.events }
        XCTAssertEqual(deviceEvents.count, 1)
        XCTAssertEqual(deviceEvents.first?.origin, .device)
        let storedAfterPull = await f.store.events(deviceID: deviceID, localDate: today).first
        XCTAssertEqual(storedAfterPull?.pendingPush, true)
        XCTAssertEqual(storedAfterPull?.event.status, .taken)

        // 时间可疑：同样跳过 PUT，待同步状态保留
        f.transport.mutateEngine { engine in
            engine.faults.medicationTimeValid = true
            engine.faults.medicationTimeSuspect = true
            engine.faults.medicationCurrentDate = self.today
        }
        let suspectOutcome = try await f.sync.sync(deviceInfo: info)
        XCTAssertTrue(suspectOutcome.timeSuspect)
        XCTAssertEqual(suspectOutcome.pushedEvents, 0)
        XCTAssertEqual(suspectOutcome.pendingPushCount, 1)
        XCTAssertEqual(f.transport.withEngine { $0.medication.events.count }, 1)

        // 对时恢复后自动重试下发
        f.transport.mutateEngine { engine in
            engine.faults.medicationTimeSuspect = false
        }
        let recovered = try await f.sync.sync(deviceInfo: info)
        XCTAssertTrue(recovered.timeValid)
        XCTAssertFalse(recovered.timeSuspect)
        XCTAssertEqual(recovered.pushedEvents, 1)
        XCTAssertEqual(recovered.pendingPushCount, 0)
        XCTAssertEqual(recovered.lastAckedSeq, 2)
        let recoveredDeviceEvents = f.transport.withEngine { $0.medication.events }
        XCTAssertEqual(recoveredDeviceEvents.count, 1)
        XCTAssertEqual(recoveredDeviceEvents.first?.seq, 2)
        XCTAssertEqual(recoveredDeviceEvents.first?.status, .taken)
        XCTAssertEqual(recoveredDeviceEvents.first?.origin, .studio)
        await f.client.disconnect()
    }

    func testBusyAndStorageErrorsKeepDirtyStateForRetry() async throws {
        let f = makeFixture()
        _ = try await f.store.savePlan(
            deviceID: nil, slots: [slot(label: "本机草稿")], nowMs: 1000, offsetMin: 480
        )
        let info = try await connectInfo(f)
        let failures: [(busy: Bool, storage: Bool, expected: BuzzLinkError)] = [
            (true, false, .busy),
            (false, true, .storage),
        ]
        for failure in failures {
            f.transport.mutateEngine { engine in
                engine.faults.medicationBusy = failure.busy
                engine.faults.medicationStorageError = failure.storage
            }
            do {
                _ = try await f.sync.sync(deviceInfo: info)
                XCTFail("计划下发应返回 \(failure.expected)")
            } catch let error as BuzzLinkError {
                XCTAssertEqual(error, failure.expected)
            }
            let state = await f.store.deviceState(deviceID)
            XCTAssertEqual(state?.plan?.slots.first?.label, "本机草稿")
            XCTAssertEqual(state?.planPendingPush, true)
            XCTAssertEqual(state?.planHistory.isEmpty, false)
            XCTAssertNil(f.transport.withEngine { $0.medication.plan })
        }
        f.transport.mutateEngine { engine in
            engine.faults.medicationBusy = false
            engine.faults.medicationStorageError = false
        }
        let planOutcome = try await f.sync.sync(deviceInfo: info)
        XCTAssertTrue(planOutcome.synced)
        let afterPlan = await f.store.deviceState(deviceID)
        XCTAssertEqual(afterPlan?.planPendingPush, false)
        XCTAssertEqual(f.transport.withEngine { $0.medication.plan?.planVersion }, 1)

        _ = try await f.store.recordLocalEdit(
            deviceID: deviceID, localDate: today, slotId: slotID, itemId: itemID,
            status: .taken, nowMs: nowMs, offsetMin: 480, deviceToday: today
        )
        for failure in failures {
            f.transport.mutateEngine { engine in
                engine.faults.medicationBusy = failure.busy
                engine.faults.medicationStorageError = failure.storage
            }
            do {
                _ = try await f.sync.sync(deviceInfo: info)
                XCTFail("事件 PUT 应返回 \(failure.expected)")
            } catch let error as BuzzLinkError {
                XCTAssertEqual(error, failure.expected)
            }
            let pending = await f.store.events(deviceID: deviceID, localDate: today).first
            XCTAssertEqual(pending?.pendingPush, true)
            XCTAssertTrue(f.transport.withEngine { $0.medication.events.isEmpty })
        }
        f.transport.mutateEngine { engine in
            engine.faults.medicationBusy = false
            engine.faults.medicationStorageError = false
        }
        let eventOutcome = try await f.sync.sync(deviceInfo: info)
        XCTAssertEqual(eventOutcome.pushedEvents, 1)
        XCTAssertEqual(eventOutcome.pendingPushCount, 0)
        let stored = await f.store.events(deviceID: deviceID, localDate: today).first
        XCTAssertEqual(stored?.pendingPush, false)
        XCTAssertEqual(f.transport.withEngine { $0.medication.events.count }, 1)
        await f.client.disconnect()
    }

    func testPutAfterPendingDeviceEventsPullsAndAcksWithoutLoss() async throws {
        let f = makeFixture()
        let info = try await connectInfo(f)
        _ = try await f.sync.sync(deviceInfo: info)
        let localEdit = try await f.store.recordLocalEdit(
            deviceID: deviceID, localDate: today, slotId: slotID, itemId: itemID,
            status: .taken, nowMs: nowMs, offsetMin: 480, deviceToday: today
        )
        // 断连期间设备先写入同一 occurrence 的较旧记录（seq1），本机回改较新
        f.transport.mutateEngine { engine in
            engine.medication.events = [self.deviceEvent(
                seq: 1, status: .skipped, revision: 1, updatedAt: self.nowMs - 60_000
            )]
            engine.medication.nextSeq = 2
            engine.medication.ackedSeq = 0
            engine.faults.medicationTimeValid = true
            engine.faults.medicationTimeSuspect = false
            engine.faults.medicationCurrentDate = self.today
        }
        let outcome = try await f.sync.sync(deviceInfo: info)
        XCTAssertEqual(outcome.pulledEvents, 2, "应先拉取 seq1，再拉取 PUT 产生的 seq2")
        XCTAssertEqual(outcome.pushedEvents, 1)
        XCTAssertEqual(outcome.lastAckedSeq, 2)
        XCTAssertEqual(outcome.pendingPushCount, 0)
        XCTAssertEqual(f.transport.withEngine { $0.medication.ackedSeq }, 2)
        let deviceEvents = f.transport.withEngine { $0.medication.events }
        XCTAssertEqual(deviceEvents.count, 1, "同一逻辑键只保留唯一胜者")
        XCTAssertEqual(deviceEvents.first?.seq, 2)
        XCTAssertEqual(deviceEvents.first?.status, .taken)
        XCTAssertEqual(deviceEvents.first?.origin, .studio)
        XCTAssertEqual(deviceEvents.first?.revision, 1)
        XCTAssertEqual(deviceEvents.first?.updatedAtEpochMs, nowMs)
        let stored = await f.store.events(deviceID: deviceID, localDate: today)
        XCTAssertEqual(stored.count, 1)
        XCTAssertEqual(stored.first?.event.eventId, localEdit.event.eventId)
        XCTAssertEqual(stored.first?.event.seq, 2)
        XCTAssertEqual(stored.first?.pendingPush, false)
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
        XCTAssertEqual(gapOutcome.droppedDelta, 4)
        let afterGap = await f.store.deviceState(deviceID)
        XCTAssertEqual(afterGap?.lastDropped, 4)
        XCTAssertEqual(afterGap?.events.count, 2)

        let steady = try await f.sync.sync(deviceInfo: info)
        XCTAssertFalse(steady.droppedWarning)
        XCTAssertEqual(steady.dropped, 4)
        XCTAssertEqual(steady.droppedDelta, 0)
        await f.client.disconnect()
    }

    func testDroppedDeltaReportsOnlyRoundIncrease() async throws {
        let f = makeFixture()
        let info = try await connectInfo(f)
        let initial = try await f.sync.sync(deviceInfo: info)
        XCTAssertFalse(initial.droppedWarning)
        XCTAssertEqual(initial.droppedDelta, 0)

        // 累计计数 0→3（含游标缺口）：本轮增量为 3
        f.transport.mutateEngine { engine in
            engine.faults.medicationCurrentDate = self.today
            engine.medication.events = [self.deviceEvent(seq: 5, item: self.item2)]
            engine.medication.nextSeq = 6
            engine.medication.ackedSeq = 0
            engine.medication.dropped = 3
        }
        let firstDrop = try await f.sync.sync(deviceInfo: info)
        XCTAssertTrue(firstDrop.droppedWarning)
        XCTAssertEqual(firstDrop.dropped, 3)
        XCTAssertEqual(firstDrop.droppedDelta, 3)

        // 累计计数 3→5（游标未落后、无缺口）：本轮增量只算新增的 2 条，而不是累计 5 条
        f.transport.mutateEngine { engine in
            engine.medication.events = [
                self.deviceEvent(seq: 5, item: self.item2),
                self.deviceEvent(seq: 7, item: self.itemID),
            ]
            engine.medication.nextSeq = 8
            engine.medication.ackedSeq = 5
            engine.medication.dropped = 5
        }
        let secondDrop = try await f.sync.sync(deviceInfo: info)
        XCTAssertTrue(secondDrop.droppedWarning)
        XCTAssertEqual(secondDrop.dropped, 5)
        XCTAssertEqual(secondDrop.droppedDelta, 2)

        // 无新增淘汰时下一轮不再告警，即使累计计数仍为 5
        let steady = try await f.sync.sync(deviceInfo: info)
        XCTAssertFalse(steady.droppedWarning)
        XCTAssertEqual(steady.dropped, 5)
        XCTAssertEqual(steady.droppedDelta, 0)
        await f.client.disconnect()
    }

    func testCursorRewindWhenDeviceSequenceRollsBackWithoutEpochChange() async throws {
        let f = makeFixture()
        let info = try await connectInfo(f)
        var initial: [BuzzLinkMedicationEvent] = []
        for i in 1...17 {
            initial.append(deviceEvent(seq: UInt32(i), item: String(format: "%032x", 0x2000 + i)))
        }
        f.transport.mutateEngine { engine in
            engine.faults.medicationCurrentDate = self.today
            engine.medication.events = initial
            engine.medication.nextSeq = 18
            engine.medication.ackedSeq = 0
        }
        let first = try await f.sync.sync(deviceInfo: info)
        XCTAssertEqual(first.pulledEvents, 17)
        let before = await f.store.deviceState(deviceID)
        XCTAssertEqual(before?.sinceSeq, 17)
        XCTAssertEqual(before?.lastAckedSeq, 17)

        // 设备恢复到早期事件快照：storeEpoch 未变，maxSeq=2 小于本机游标 17。
        let rolledBack = (1...2).map { i in
            deviceEvent(seq: UInt32(i), item: String(format: "%032x", 0x3000 + i))
        }
        f.transport.mutateEngine { engine in
            engine.medication.events = rolledBack
            engine.medication.nextSeq = 3
            engine.medication.ackedSeq = 0
        }
        let second = try await f.sync.sync(deviceInfo: info)
        XCTAssertTrue(second.cursorRewound)
        XCTAssertEqual(second.pulledEvents, 2)
        XCTAssertEqual(second.lastAckedSeq, 2)
        let after = await f.store.deviceState(deviceID)
        XCTAssertEqual(after?.sinceSeq, 2)
        XCTAssertEqual(after?.lastAckedSeq, 2)
        XCTAssertEqual(after?.events.count, 19)
        XCTAssertEqual(f.transport.withEngine { $0.medication.ackedSeq }, 2)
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
