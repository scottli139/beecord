import BuzzLink
import BuzzLinkCore
import BuzzLinkSync
import Foundation
import XCTest

/// 2.16 实机用药全链路活体验收（W1 T5.2；默认跳过，CI 不触发蓝牙扫描）。
///
/// 设备需前台开启 BLE 广播，并按阶段配合 USB REPL / NVS 故障注入完成
/// `docs/MEDICATION_PLAN.md` §12.8 的验收步骤：
/// ```
/// BLE_LIVE_MEDICATION=1 \
/// BLE_LIVE_MEDICATION_PHASE=primary|conflict-adopt|conflict-overwrite|epoch-reset \
/// BLE_LIVE_MEDICATION_STORE=/tmp/beecord-med-live/state.json \
/// BLE_LIVE_MEDICATION_DEVICE=BCD-XXXX \
/// swift test --filter MedicationLiveTests
/// ```
/// `primary` 会让设备计划版本 +1 并写入今日 Studio 事件；其余阶段依赖同一 store
/// 文件与阶段之间由 REPL / CLI 完成的设备状态变更。
final class MedicationLiveTests: XCTestCase {

    private struct Phase {
        let deviceName: String?
        let storeURL: URL
    }

    private func requirePhase(_ name: String) throws -> Phase {
        let env = ProcessInfo.processInfo.environment
        guard env["BLE_LIVE_MEDICATION"] == "1" else {
            throw XCTSkip("未设置 BLE_LIVE_MEDICATION=1（需 2.16 实机开启 BLE 广播）")
        }
        guard env["BLE_LIVE_MEDICATION_PHASE"] == name else {
            throw XCTSkip("BLE_LIVE_MEDICATION_PHASE != \(name)")
        }
        let storePath = env["BLE_LIVE_MEDICATION_STORE"] ?? ""
        let storeURL: URL
        if storePath.isEmpty {
            storeURL = FileManager.default.temporaryDirectory
                .appendingPathComponent("med-live-\(UUID().uuidString)", isDirectory: true)
                .appendingPathComponent("state.json")
        } else {
            storeURL = URL(fileURLWithPath: storePath)
        }
        let expected = env["BLE_LIVE_MEDICATION_DEVICE"] ?? ""
        return Phase(deviceName: expected.isEmpty ? nil : expected, storeURL: storeURL)
    }

    private func connect(_ phase: Phase) async throws -> (BuzzLinkClient, BuzzLinkDeviceInfo) {
        let transport = await MainActor.run { BLETransport() }
        transport.scanTimeout = 25
        let client = BuzzLinkClient(transport: transport)
        try await client.connect()
        let info = try await client.getDeviceInfo()
        if let expected = phase.deviceName {
            XCTAssertEqual(info.deviceName, expected, "连接到了非目标设备")
        }
        XCTAssertTrue(info.supportsMedication, "2.16 新固件应宣告 INFO.med.supported")
        return (client, info)
    }

    private func now() -> (epochMs: Int64, offsetMin: Int) {
        let date = Date()
        return (
            Int64(date.timeIntervalSince1970 * 1000),
            TimeZone.current.secondsFromGMT(for: date) / 60
        )
    }

    private func latestDeviceEvent(
        _ client: BuzzLinkClient, slotId: String, itemId: String, localDate: String
    ) async throws -> BuzzLinkMedicationEvent? {
        var cursor: UInt32 = 0
        var match: BuzzLinkMedicationEvent?
        for _ in 0..<32 {
            let page = try await client.listMedEvents(sinceSeq: cursor, limit: 12)
            if let event = page.events.last(where: {
                $0.slotId == slotId && $0.itemId == itemId && $0.localDate == localDate
            }) {
                match = event
            }
            if page.events.isEmpty || page.nextSinceSeq <= cursor { break }
            cursor = page.nextSinceSeq
        }
        return match
    }

    private func makeSync(_ client: BuzzLinkClient, store: MedicationStore) -> MedicationSync {
        let fixed = now()
        return MedicationSync(client: client, store: store, nowSource: { fixed })
    }

    // MARK: - primary：首次拉取／计划修改下发／今日补登与回改／断连重连

    func testLivePrimary() async throws {
        let phase = try requirePhase("primary")
        try? FileManager.default.removeItem(at: phase.storeURL.deletingLastPathComponent())
        let store = MedicationStore(fileURL: phase.storeURL)
        let (client, info) = try await connect(phase)
        defer { Task { await client.disconnect() } }
        guard info.supportsMedication else {
            await client.disconnect()
            return
        }
        let deviceID = info.deviceID ?? info.deviceName
        let sync = makeSync(client, store: store)

        // 1) 首次对账：拉取设备已有事件、采用设备计划并 ACK 到 maxSeq
        let beforeState = try await client.medState()
        let first = try await sync.sync(deviceInfo: info)
        XCTAssertTrue(first.supported)
        XCTAssertTrue(first.synced, "本机无计划时应采用设备计划")
        XCTAssertNil(first.conflict)
        XCTAssertFalse(first.storeEpochChanged)
        let afterFirstState = try await client.medState()
        XCTAssertEqual(first.lastAckedSeq, beforeState.maxSeq, "拉空后显式 ACK 到设备 maxSeq")
        XCTAssertEqual(afterFirstState.ackedSeq, beforeState.maxSeq)
        let adoptedValue = await store.deviceState(deviceID)
        let adopted = try XCTUnwrap(adoptedValue)
        XCTAssertEqual(adopted.lastStoreEpoch, beforeState.storeEpoch)
        XCTAssertEqual(adopted.events.count, Int(beforeState.bufferedCount), "设备缓冲事件应全部落库")
        XCTAssertEqual(adopted.plan?.planVersion, beforeState.planVersion)
        XCTAssertEqual(adopted.planDigest, beforeState.planDigest)
        XCTAssertFalse(adopted.planPendingPush)
        guard let adoptedPlan = adopted.plan,
              let firstSlot = adoptedPlan.slots.first,
              let firstItem = firstSlot.items.first else {
            XCTFail("实机计划为空或没有药品项，无法继续 primary 活体验收")
            await client.disconnect()
            return
        }

        // 2) 计划修改下发：版本 +1，设备 MED_STATE / MED_PLAN_GET 一致
        let (nowMs, offsetMin) = now()
        let marker = String(format: "%04X", UInt16.random(in: 0...0xFFFF))
        var slots = adoptedPlan.slots
        slots[0].label = "活体验收\(marker)"
        let saved = try await store.savePlan(
            deviceID: deviceID, slots: slots, nowMs: nowMs + 1000, offsetMin: offsetMin
        )
        XCTAssertEqual(saved.planVersion, beforeState.planVersion + 1)
        let planOutcome = try await sync.sync(deviceInfo: info)
        XCTAssertTrue(planOutcome.synced)
        let stateAfterPlan = try await client.medState()
        XCTAssertEqual(stateAfterPlan.planVersion, saved.planVersion)
        XCTAssertEqual(stateAfterPlan.planDigest, MedicationPlanDigest.planDigestHex(of: saved))
        let devicePlan = try await client.getMedPlan()
        XCTAssertEqual(devicePlan.planVersion, saved.planVersion)
        XCTAssertEqual(devicePlan.slots.first?.label, slots[0].label)
        let storedAfterPlan = await store.deviceState(deviceID)
        XCTAssertEqual(storedAfterPlan?.planPendingPush, false)

        // 3) 今日补登：PUT → 重新拉空 → ACK，设备出现 Studio 胜者
        let liveState = try await client.medState()
        XCTAssertTrue(liveState.timeValid)
        XCTAssertFalse(liveState.timeSuspect)
        let localDate = liveState.localDate
        XCTAssertFalse(localDate.isEmpty, "时间有效时设备应返回本地日期")
        let edit1 = try await store.recordLocalEdit(
            deviceID: deviceID, localDate: localDate, slotId: firstSlot.slotId, itemId: firstItem.itemId,
            status: .taken, nowMs: nowMs + 2000, offsetMin: offsetMin, deviceToday: localDate
        )
        XCTAssertTrue(edit1.pendingPush)
        let putOutcome = try await sync.sync(deviceInfo: info)
        XCTAssertEqual(putOutcome.pushedEvents, 1)
        XCTAssertEqual(putOutcome.pendingPushCount, 0)
        XCTAssertGreaterThanOrEqual(putOutcome.pulledEvents, 1, "PUT 后应重新拉取新 seq")
        let stateAfterPut = try await client.medState()
        XCTAssertGreaterThan(stateAfterPut.maxSeq, liveState.maxSeq)
        XCTAssertEqual(stateAfterPut.ackedSeq, stateAfterPut.maxSeq, "PUT 后拉空再 ACK 到 maxSeq")
        XCTAssertEqual(putOutcome.lastAckedSeq, stateAfterPut.maxSeq)
        let winner1Value = try await latestDeviceEvent(
            client, slotId: firstSlot.slotId, itemId: firstItem.itemId, localDate: localDate
        )
        let winner1 = try XCTUnwrap(winner1Value)
        XCTAssertEqual(winner1.status, .taken)
        XCTAssertEqual(winner1.origin, .studio)
        XCTAssertEqual(winner1.revision, 1)
        XCTAssertEqual(winner1.eventId, edit1.event.eventId)

        // 4) 回改：同键 revision+1，设备只保留唯一胜者且 ACK 跟上
        let edit2 = try await store.recordLocalEdit(
            deviceID: deviceID, localDate: localDate, slotId: firstSlot.slotId, itemId: firstItem.itemId,
            status: .skipped, nowMs: nowMs + 3000, offsetMin: offsetMin, deviceToday: localDate
        )
        XCTAssertEqual(edit2.event.revision, 2)
        let amendOutcome = try await sync.sync(deviceInfo: info)
        XCTAssertEqual(amendOutcome.pushedEvents, 1)
        XCTAssertEqual(amendOutcome.pendingPushCount, 0)
        let stateAfterAmend = try await client.medState()
        XCTAssertEqual(stateAfterAmend.ackedSeq, stateAfterAmend.maxSeq)
        XCTAssertEqual(amendOutcome.lastAckedSeq, stateAfterAmend.maxSeq)
        let winner2Value = try await latestDeviceEvent(
            client, slotId: firstSlot.slotId, itemId: firstItem.itemId, localDate: localDate
        )
        let winner2 = try XCTUnwrap(winner2Value)
        XCTAssertEqual(winner2.eventId, edit2.event.eventId)
        XCTAssertEqual(winner2.status, .skipped)
        XCTAssertEqual(winner2.revision, 2)
        XCTAssertEqual(winner2.seq, stateAfterAmend.maxSeq)
        let localForDay = await store.events(deviceID: deviceID, localDate: localDate).filter {
            $0.event.slotId == firstSlot.slotId && $0.event.itemId == firstItem.itemId
        }
        XCTAssertEqual(localForDay.count, 1)
        XCTAssertEqual(localForDay.first?.event.status, .skipped)
        XCTAssertEqual(localForDay.first?.pendingPush, false)

        // 5) 断连重连：再次对账幂等，不产生重复记录
        let localCountBeforeReconnect = await store.deviceState(deviceID)?.events.count ?? 0
        await client.disconnect()
        try? await Task.sleep(for: .milliseconds(800))
        try await client.connect()
        let info2 = try await client.getDeviceInfo()
        let reconnectOutcome = try await sync.sync(deviceInfo: info2)
        XCTAssertTrue(reconnectOutcome.supported)
        XCTAssertTrue(reconnectOutcome.synced)
        XCTAssertEqual(reconnectOutcome.pushedEvents, 0)
        XCTAssertEqual(reconnectOutcome.pendingPushCount, 0)
        let reconnectedState = try await client.medState()
        XCTAssertEqual(reconnectedState.ackedSeq, reconnectedState.maxSeq)
        let stateAfterReconnect = await store.deviceState(deviceID)
        XCTAssertEqual(stateAfterReconnect?.events.count, localCountBeforeReconnect)
        await client.disconnect()
    }

    // MARK: - conflict-adopt：阶段前置条件为设备计划版本高于本机

    func testLiveConflictAdopt() async throws {
        let phase = try requirePhase("conflict-adopt")
        let store = MedicationStore(fileURL: phase.storeURL)
        let (client, info) = try await connect(phase)
        defer { Task { await client.disconnect() } }
        guard info.supportsMedication else {
            await client.disconnect()
            return
        }
        let deviceID = info.deviceID ?? info.deviceName
        let deviceState = try await client.medState()
        let localBeforeValue = await store.deviceState(deviceID)
        let localBefore = try XCTUnwrap(localBeforeValue)
        let localPlan = try XCTUnwrap(localBefore.plan)
        XCTAssertLessThan(localPlan.planVersion, deviceState.planVersion, "设备计划版本应已高于本机")
        let sync = makeSync(client, store: store)

        let outcome = try await sync.sync(deviceInfo: info)
        XCTAssertTrue(outcome.supported)
        XCTAssertFalse(outcome.synced)
        let conflict = try XCTUnwrap(outcome.conflict)
        XCTAssertEqual(conflict.reason, "device_newer")
        XCTAssertEqual(conflict.deviceVersion, deviceState.planVersion)
        XCTAssertEqual(conflict.deviceDigest, deviceState.planDigest)
        let devicePlan = try XCTUnwrap(conflict.devicePlan)
        XCTAssertEqual(devicePlan.planVersion, deviceState.planVersion)
        XCTAssertEqual(devicePlan.planDigest, deviceState.planDigest)
        let unchangedValue = await store.deviceState(deviceID)
        let unchanged = try XCTUnwrap(unchangedValue)
        XCTAssertEqual(unchanged.plan?.planVersion, localPlan.planVersion, "冲突不得自动覆盖本机计划")

        let adopted = try await sync.adoptDevicePlan(deviceID: deviceID, snapshot: devicePlan)
        XCTAssertEqual(adopted?.planVersion, devicePlan.planVersion)
        XCTAssertEqual(adopted?.slots.map(\.slotId), devicePlan.slots.map(\.slotId))
        XCTAssertEqual(adopted?.slots.map(\.label), devicePlan.slots.map(\.label))
        let after = try await sync.sync(deviceInfo: info)
        XCTAssertTrue(after.synced)
        XCTAssertNil(after.conflict)
        let storedAfterValue = await store.deviceState(deviceID)
        let storedAfter = try XCTUnwrap(storedAfterValue)
        XCTAssertEqual(storedAfter.plan?.planVersion, devicePlan.planVersion)
        XCTAssertEqual(storedAfter.planPendingPush, false)
        await client.disconnect()
    }

    // MARK: - conflict-overwrite：阶段前置条件为设备计划版本高于本机（且本机有可覆盖计划）

    func testLiveConflictOverwrite() async throws {
        let phase = try requirePhase("conflict-overwrite")
        let store = MedicationStore(fileURL: phase.storeURL)
        let (client, info) = try await connect(phase)
        defer { Task { await client.disconnect() } }
        guard info.supportsMedication else {
            await client.disconnect()
            return
        }
        let deviceID = info.deviceID ?? info.deviceName
        let deviceState = try await client.medState()
        let localBeforeValue = await store.deviceState(deviceID)
        let localBefore = try XCTUnwrap(localBeforeValue)
        let localPlan = try XCTUnwrap(localBefore.plan)
        XCTAssertLessThan(localPlan.planVersion, deviceState.planVersion, "设备计划版本应已高于本机")
        let sync = makeSync(client, store: store)

        let outcome = try await sync.sync(deviceInfo: info)
        XCTAssertFalse(outcome.synced)
        XCTAssertEqual(outcome.conflict?.reason, "device_newer")
        let beforeOverwriteValue = await store.deviceState(deviceID)
        let beforeOverwrite = try XCTUnwrap(beforeOverwriteValue)
        XCTAssertEqual(beforeOverwrite.plan?.planVersion, localPlan.planVersion)

        let result = try await sync.overwriteDevicePlan(deviceID: deviceID)
        XCTAssertEqual(result.planVersion, deviceState.planVersion + 1)
        let devicePlan = try await client.getMedPlan()
        XCTAssertEqual(devicePlan.planVersion, result.planVersion)
        XCTAssertEqual(devicePlan.planDigest, result.planDigest)
        XCTAssertEqual(devicePlan.slots.map(\.slotId), localPlan.slots.map(\.slotId), "覆盖应保留本机计划内容")
        XCTAssertEqual(devicePlan.slots.map(\.label), localPlan.slots.map(\.label))
        let after = try await sync.sync(deviceInfo: info)
        XCTAssertTrue(after.synced)
        XCTAssertNil(after.conflict)
        let storedAfterValue = await store.deviceState(deviceID)
        let storedAfter = try XCTUnwrap(storedAfterValue)
        XCTAssertEqual(storedAfter.plan?.planVersion, result.planVersion)
        XCTAssertEqual(storedAfter.planPendingPush, false)
        await client.disconnect()
    }

    // MARK: - epoch-reset：阶段前置条件为设备 meta 损坏后重启（storeEpoch +1、事件清空）

    func testLiveEpochReset() async throws {
        let phase = try requirePhase("epoch-reset")
        let store = MedicationStore(fileURL: phase.storeURL)
        let (client, info) = try await connect(phase)
        defer { Task { await client.disconnect() } }
        guard info.supportsMedication else {
            await client.disconnect()
            return
        }
        let deviceID = info.deviceID ?? info.deviceName
        let localBeforeValue = await store.deviceState(deviceID)
        let localBefore = try XCTUnwrap(localBeforeValue)
        let deviceState = try await client.medState()
        XCTAssertEqual(deviceState.storeEpoch, localBefore.lastStoreEpoch + 1,
                       "需先注入 meta 损坏并重启，使 storeEpoch +1")
        XCTAssertEqual(deviceState.ackedSeq, 0, "meta 损坏后确认水位归零")
        XCTAssertEqual(deviceState.planVersion, localBefore.plan?.planVersion, "meta 损坏不清计划")
        let localEventCount = localBefore.events.count
        XCTAssertGreaterThan(localEventCount, 0)
        let sync = makeSync(client, store: store)

        let outcome = try await sync.sync(deviceInfo: info)
        XCTAssertTrue(outcome.supported)
        XCTAssertTrue(outcome.storeEpochChanged)
        XCTAssertTrue(outcome.synced)
        XCTAssertEqual(outcome.pulledEvents, Int(deviceState.bufferedCount),
                       "按新 epoch 从 0 全量重拉（含重启后推导的 auto missed）")
        XCTAssertEqual(outcome.lastAckedSeq, deviceState.maxSeq)
        XCTAssertEqual(outcome.pushedEvents, 0)
        let stateAfter = try await client.medState()
        XCTAssertEqual(stateAfter.ackedSeq, stateAfter.maxSeq)
        let localAfterValue = await store.deviceState(deviceID)
        let localAfter = try XCTUnwrap(localAfterValue)
        XCTAssertGreaterThanOrEqual(localAfter.events.count, localEventCount, "设备记录重置不得清空本机历史")
        let localAfterIDs = Set(localAfter.events.map(\.event.eventId))
        for event in localBefore.events {
            XCTAssertTrue(localAfterIDs.contains(event.event.eventId), "本机历史记录应保留：\(event.event.eventId)")
        }
        XCTAssertEqual(localAfter.lastStoreEpoch, deviceState.storeEpoch)
        XCTAssertEqual(localAfter.lastAckedSeq, stateAfter.maxSeq)

        // 重置后新编辑按新 epoch 继续递增 seq 并可正常 ACK
        guard let slot = localAfter.plan?.slots.first, let item = slot.items.first else {
            XCTFail("实机计划为空，无法继续 epoch-reset 活体验收")
            await client.disconnect()
            return
        }
        let (nowMs, offsetMin) = now()
        let localDate = stateAfter.localDate
        XCTAssertFalse(localDate.isEmpty)
        _ = try await store.recordLocalEdit(
            deviceID: deviceID, localDate: localDate, slotId: slot.slotId, itemId: item.itemId,
            status: .taken, nowMs: nowMs, offsetMin: offsetMin, deviceToday: localDate
        )
        let postReset = try await sync.sync(deviceInfo: info)
        XCTAssertEqual(postReset.pushedEvents, 1)
        XCTAssertEqual(postReset.pendingPushCount, 0)
        let finalState = try await client.medState()
        XCTAssertEqual(finalState.maxSeq, deviceState.maxSeq + 1, "新 epoch 继续递增 seq")
        XCTAssertEqual(finalState.ackedSeq, finalState.maxSeq)
        XCTAssertEqual(finalState.storeEpoch, deviceState.storeEpoch)
        let winnerValue = try await latestDeviceEvent(
            client, slotId: slot.slotId, itemId: item.itemId, localDate: localDate
        )
        let winner = try XCTUnwrap(winnerValue)
        XCTAssertEqual(winner.status, .taken)
        XCTAssertEqual(winner.origin, .studio)
        XCTAssertEqual(winner.auto, false)
        XCTAssertEqual(winner.seq, finalState.maxSeq)
        await client.disconnect()
    }
}
