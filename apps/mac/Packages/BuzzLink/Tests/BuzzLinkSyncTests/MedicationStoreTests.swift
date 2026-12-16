import BuzzLinkCore
import BuzzLinkSync
import Foundation
import XCTest

/// Studio 用药本地存储（W1 T4.1）：原子写、设备绑定、计划版本历史、事件本机编辑/合并、清除。
final class MedicationStoreTests: XCTestCase {

    private let slotID = "0123456789abcdef0123456789abcdef"
    private let itemID = "fedcba9876543210fedcba9876543210"
    private let deviceA = "A1B2C3D4E5F6"
    private let deviceB = "001122334455"

    private func makeTempURL() -> URL {
        FileManager.default.temporaryDirectory
            .appendingPathComponent("med-store-\(UUID().uuidString)", isDirectory: true)
            .appendingPathComponent("state.json")
    }

    private func slot(label: String = "早餐后") -> BuzzLinkMedicationSlot {
        BuzzLinkMedicationSlot(
            slotId: slotID, label: label, localTime: "08:00", daysMask: 127, enabled: true,
            items: [
                BuzzLinkMedicationItem(itemId: itemID, name: "维生素 D3", dose: "1 粒"),
                BuzzLinkMedicationItem(itemId: "00112233445566778899aabbccddeeff", name: "鱼油", dose: "1 粒"),
            ]
        )
    }

    func testAtomicWriteAndReload() async throws {
        let url = makeTempURL()
        defer { try? FileManager.default.removeItem(at: url.deletingLastPathComponent()) }
        let store = MedicationStore(fileURL: url)
        _ = try await store.savePlan(deviceID: nil, slots: [slot()], nowMs: 1_797_350_700_000, offsetMin: 480)
        let draft = await store.currentDraft()
        XCTAssertNotNil(draft)
        XCTAssertEqual(draft?.plan.planVersion, 1)
        XCTAssertTrue(FileManager.default.fileExists(atPath: url.path))
        let entries = try FileManager.default.contentsOfDirectory(atPath: url.deletingLastPathComponent().path)
        XCTAssertFalse(entries.contains { $0.contains(".tmp-") }, "原子替换后不应残留临时文件")

        let reloaded = MedicationStore(fileURL: url)
        let again = await reloaded.currentDraft()
        XCTAssertEqual(again?.planDigest, draft?.planDigest)
        XCTAssertEqual(again?.plan.slots.first?.label, "早餐后")
    }

    func testBindDraftToFirstDeviceAndSecondDeviceIsEmpty() async throws {
        let url = makeTempURL()
        defer { try? FileManager.default.removeItem(at: url.deletingLastPathComponent()) }
        let store = MedicationStore(fileURL: url)
        _ = try await store.savePlan(deviceID: nil, slots: [slot()], nowMs: 1000, offsetMin: 480)
        let first = try await store.bindDeviceIfNeeded(deviceID: deviceA, deviceName: "BCD-A", nowMs: 2000, offsetMin: 480)
        XCTAssertEqual(first.plan?.planVersion, 1)
        XCTAssertTrue(first.planPendingPush)
        XCTAssertEqual(first.boundAtEpochMs, 2000)
        XCTAssertEqual(first.planHistory.count, 1)
        let draftAfterBind = await store.currentDraft()
        XCTAssertNil(draftAfterBind)

        let second = try await store.bindDeviceIfNeeded(deviceID: deviceB, deviceName: "BCD-B", nowMs: 3000, offsetMin: 480)
        XCTAssertNil(second.plan)
        XCTAssertEqual(second.planHistory.count, 0)
        let count = await store.deviceCount()
        XCTAssertEqual(count, 2)
        // 再次绑定同一设备幂等且不覆盖
        let again = try await store.bindDeviceIfNeeded(deviceID: deviceA, deviceName: "BCD-A2", nowMs: 4000, offsetMin: 480)
        XCTAssertEqual(again.plan?.planVersion, 1)
        XCTAssertEqual(again.deviceName, "BCD-A2")
    }

    func testSavePlanVersioningHistoryDedupAndTruncation() async throws {
        let url = makeTempURL()
        defer { try? FileManager.default.removeItem(at: url.deletingLastPathComponent()) }
        let store = MedicationStore(fileURL: url, historyLimit: 3)
        _ = try await store.bindDeviceIfNeeded(deviceID: deviceA, deviceName: nil, nowMs: 0, offsetMin: 480)
        let p1 = try await store.savePlan(deviceID: deviceA, slots: [slot(label: "A")], nowMs: 1_000, offsetMin: 480)
        XCTAssertEqual(p1.planVersion, 1)
        // 同内容保存：不递增版本、不新增历史
        let same = try await store.savePlan(deviceID: deviceA, slots: [slot(label: "A")], nowMs: 2_000, offsetMin: 480)
        XCTAssertEqual(same.planVersion, 1)
        var state = await store.deviceState(deviceA)
        XCTAssertEqual(state?.planHistory.count, 1)

        // 历史上限 3：连续 4 次变更 → 保留最近 3 条并记录截断日期
        let p2 = try await store.savePlan(deviceID: deviceA, slots: [slot(label: "B")], nowMs: 86_400_000 * 2, offsetMin: 480)
        XCTAssertEqual(p2.planVersion, 2)
        _ = try await store.savePlan(deviceID: deviceA, slots: [slot(label: "C")], nowMs: 86_400_000 * 3, offsetMin: 480)
        _ = try await store.savePlan(deviceID: deviceA, slots: [slot(label: "D")], nowMs: 86_400_000 * 4, offsetMin: 480)
        state = await store.deviceState(deviceA)
        XCTAssertEqual(state?.planHistory.count, 3)
        XCTAssertEqual(state?.planHistory.first?.plan.slots.first?.label, "B")
        XCTAssertEqual(state?.planHistoryTruncatedFromDate, "1970-01-01")
        // 校验失败不写 store
        do {
            _ = try await store.savePlan(deviceID: deviceA, slots: [], nowMs: 10, offsetMin: 480)
            XCTFail("空计划应校验失败")
        } catch is MedicationStoreError {
            // ok
        }
        let unchanged = await store.deviceState(deviceA)
        XCTAssertEqual(unchanged?.plan?.planVersion, 4)
    }

    func testLocalEditRevisionNoOpAndPastLocalOnly() async throws {
        let url = makeTempURL()
        defer { try? FileManager.default.removeItem(at: url.deletingLastPathComponent()) }
        let store = MedicationStore(fileURL: url)
        _ = try await store.bindDeviceIfNeeded(deviceID: deviceA, deviceName: nil, nowMs: 0, offsetMin: 480)
        // 连接中编辑设备当前日：待同步
        let first = try await store.recordLocalEdit(
            deviceID: deviceA, localDate: "2026-12-16", slotId: slotID, itemId: itemID,
            status: .taken, nowMs: 1000, offsetMin: 480, deviceToday: "2026-12-16"
        )
        XCTAssertEqual(first.event.revision, 1)
        XCTAssertTrue(first.pendingPush)
        XCTAssertFalse(first.localOnly)
        // 重复同状态：不产生新 revision
        let again = try await store.recordLocalEdit(
            deviceID: deviceA, localDate: "2026-12-16", slotId: slotID, itemId: itemID,
            status: .taken, nowMs: 2000, offsetMin: 480, deviceToday: "2026-12-16"
        )
        XCTAssertEqual(again.event.revision, 1)
        XCTAssertEqual(again.event.eventId, first.event.eventId)
        // 回改：revision+1，eventId 稳定
        let amended = try await store.recordLocalEdit(
            deviceID: deviceA, localDate: "2026-12-16", slotId: slotID, itemId: itemID,
            status: .skipped, nowMs: 3000, offsetMin: 480, deviceToday: "2026-12-16"
        )
        XCTAssertEqual(amended.event.revision, 2)
        XCTAssertEqual(amended.event.eventId, first.event.eventId)
        XCTAssertEqual(amended.event.origin, .studio)
        XCTAssertEqual(amended.event.status, .skipped)

        // 过去日期：仅本机历史，不下发
        let past = try await store.recordLocalEdit(
            deviceID: deviceA, localDate: "2026-12-15", slotId: slotID, itemId: itemID,
            status: .taken, nowMs: 4000, offsetMin: 480, deviceToday: "2026-12-16"
        )
        XCTAssertFalse(past.pendingPush)
        XCTAssertTrue(past.localOnly)
        XCTAssertEqual(past.event.localDate, "2026-12-15")
    }

    func testPendingPastCleanupAndMergeDeviceEvents() async throws {
        let url = makeTempURL()
        defer { try? FileManager.default.removeItem(at: url.deletingLastPathComponent()) }
        let store = MedicationStore(fileURL: url)
        _ = try await store.bindDeviceIfNeeded(deviceID: deviceA, deviceName: nil, nowMs: 0, offsetMin: 480)
        _ = try await store.recordLocalEdit(
            deviceID: deviceA, localDate: "2026-12-15", slotId: slotID, itemId: itemID,
            status: .taken, nowMs: 1000, offsetMin: 480, deviceToday: nil
        )
        let cleared = try await store.markPastPendingEditsLocalOnly(deviceID: deviceA, deviceToday: "2026-12-16")
        XCTAssertEqual(cleared, 1)
        let pastStored = await store.events(deviceID: deviceA, localDate: "2026-12-15").first
        XCTAssertFalse(pastStored?.pendingPush ?? true)
        XCTAssertTrue(pastStored?.localOnly ?? false)

        // 合并设备事件：旧事件不覆盖新；完全相等幂等
        let local = try await store.recordLocalEdit(
            deviceID: deviceA, localDate: "2026-12-16", slotId: slotID, itemId: itemID,
            status: .taken, nowMs: 5000, offsetMin: 480, deviceToday: "2026-12-16"
        )
        var deviceOlder = local.event
        deviceOlder.updatedAtEpochMs = 4000
        deviceOlder.revision = 1
        deviceOlder.origin = .device
        deviceOlder.seq = 9
        let mergedOld = try await store.mergeDeviceEvents(deviceID: deviceA, events: [deviceOlder])
        XCTAssertEqual(mergedOld, 0)
        let afterOld = await store.events(deviceID: deviceA, localDate: "2026-12-16").first
        XCTAssertEqual(afterOld?.event.origin, .studio)
        XCTAssertEqual(afterOld?.pendingPush, true)

        var deviceNewer = local.event
        deviceNewer.updatedAtEpochMs = 6000
        deviceNewer.revision = 3
        deviceNewer.origin = .device
        deviceNewer.seq = 12
        let mergedNew = try await store.mergeDeviceEvents(deviceID: deviceA, events: [deviceNewer])
        XCTAssertEqual(mergedNew, 1)
        let afterNew = await store.events(deviceID: deviceA, localDate: "2026-12-16").first
        XCTAssertEqual(afterNew?.event.seq, 12)
        XCTAssertEqual(afterNew?.event.revision, 3)
        XCTAssertEqual(afterNew?.pendingPush, false)
        let idempotent = try await store.mergeDeviceEvents(deviceID: deviceA, events: [deviceNewer])
        XCTAssertEqual(idempotent, 0)
    }

    func testAdoptOverwriteAndClear() async throws {
        let url = makeTempURL()
        defer { try? FileManager.default.removeItem(at: url.deletingLastPathComponent()) }
        let store = MedicationStore(fileURL: url)
        _ = try await store.bindDeviceIfNeeded(deviceID: deviceA, deviceName: "BCD-A", nowMs: 0, offsetMin: 480)
        _ = try await store.savePlan(deviceID: deviceA, slots: [slot(label: "A")], nowMs: 1000, offsetMin: 480)
        let adopted = try await store.adoptDevicePlan(
            deviceID: deviceA, planVersion: 4, slots: [slot(label: "设备计划")],
            nowMs: 2000, offsetMin: 480
        )
        XCTAssertEqual(adopted?.planVersion, 4)
        let stateAfterAdopt = await store.deviceState(deviceA)
        XCTAssertEqual(stateAfterAdopt?.plan?.slots.first?.label, "设备计划")
        XCTAssertEqual(stateAfterAdopt?.planPendingPush, false)
        XCTAssertEqual(stateAfterAdopt?.planHistory.count, 2)
        // 以本机覆盖：版本提升到高于设备
        let bumped = try await store.bumpPlanForOverwrite(
            deviceID: deviceA, minimumVersion: 4, nowMs: 3000, offsetMin: 480
        )
        XCTAssertEqual(bumped.planVersion, 5)
        XCTAssertEqual(bumped.slots.first?.label, "设备计划")
        // 清除当前设备与全部
        try await store.clearDevice(deviceA)
        let afterClear = await store.deviceCount()
        XCTAssertEqual(afterClear, 0)
        _ = try await store.bindDeviceIfNeeded(deviceID: deviceA, deviceName: nil, nowMs: 0, offsetMin: 480)
        try await store.clearAll()
        let all = await store.deviceCount()
        let draft = await store.currentDraft()
        XCTAssertEqual(all, 0)
        XCTAssertNil(draft)
    }

    func testCorruptLoadStartsEmptyWithError() async throws {
        let url = makeTempURL()
        defer { try? FileManager.default.removeItem(at: url.deletingLastPathComponent()) }
        try FileManager.default.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
        try Data("not json".utf8).write(to: url)
        let store = MedicationStore(fileURL: url)
        let err = await store.loadErrorDescription
        XCTAssertNotNil(err)
        let count = await store.deviceCount()
        XCTAssertEqual(count, 0)
    }
}
