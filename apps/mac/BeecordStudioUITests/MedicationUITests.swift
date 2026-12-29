import AppKit
import BuzzLinkCore
import BuzzLinkSimCore
import XCTest

/// 用药提醒页 UI 测试（W1 T4.5；TESTING.md §4：AX 树驱动）。
/// 设备源 = 进程内 UITestSimServer（loopback 40404，同 DeviceSyncUITests/ConsoleUITests）；
/// 每用例独立库根与用药存储路径（`-medicationStorePath`），端口被占用时 XCTSkip。
/// 全部判定走有界轮询，禁固定长 sleep。
@MainActor
final class MedicationUITests: XCTestCase {

    // MARK: - 固定测试数据（32 位小写 hex ID）

    private let deviceID = "00000000BEEF"
    private let deviceName = "BCD-DEMO"
    private let breakfastSlot = "11111111111111111111111111111111"
    private let lunchSlot = "22222222222222222222222222222222"
    private let bedtimeSlot = "33333333333333333333333333333333"
    private let vitaminDItem = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
    private let fishOilItem = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
    private let b12Item = "cccccccccccccccccccccccccccccccc"
    private let magnesiumItem = "dddddddddddddddddddddddddddddddd"

    private var app: XCUIApplication!
    private var server: UITestSimServer?
    private var tempRoot: URL?
    private var storeURL: URL?
    private var exportURL: URL?

    override func tearDownWithError() throws {
        server?.stop()
        server = nil
        if let tempRoot {
            try? FileManager.default.removeItem(at: tempRoot)
        }
        tempRoot = nil
        storeURL = nil
        exportURL = nil
    }

    // MARK: - 基础查询

    private func element(_ identifier: String) -> XCUIElement {
        app.descendants(matching: .any).matching(identifier: identifier).firstMatch
    }

    @discardableResult
    private func waitForExistence(_ identifier: String, timeout: TimeInterval = 15) -> Bool {
        poll(timeout: timeout, interval: 0.2) { self.element(identifier).exists }
    }

    @discardableResult
    private func waitForNonExistence(_ identifier: String, timeout: TimeInterval = 15) -> Bool {
        poll(timeout: timeout, interval: 0.2) { !self.element(identifier).exists }
    }

    private func axText(_ target: XCUIElement) -> String {
        if let value = target.value as? String, !value.isEmpty { return value }
        return target.label
    }

    @discardableResult
    private func waitForElementText(_ identifier: String, contains text: String, timeout: TimeInterval = 15) -> Bool {
        poll(timeout: timeout, interval: 0.2) {
            let target = self.element(identifier)
            guard target.exists else { return false }
            let value = (target.value as? String) ?? ""
            return value.contains(text) || target.label.contains(text)
        }
    }

    @discardableResult
    private func waitForElementTextEqual(_ identifier: String, _ text: String, timeout: TimeInterval = 15) -> Bool {
        poll(timeout: timeout, interval: 0.2) {
            let target = self.element(identifier)
            guard target.exists else { return false }
            let value = (target.value as? String) ?? ""
            return value == text || (value.isEmpty && target.label == text)
        }
    }

    @discardableResult
    private func waitForStaticText(containing text: String, timeout: TimeInterval = 15) -> Bool {
        poll(timeout: timeout, interval: 0.25) {
            let predicate = NSPredicate(format: "label CONTAINS %@ OR value CONTAINS %@", text, text)
            return self.app.staticTexts.matching(predicate).count > 0
        }
    }

    @discardableResult
    private func poll(
        timeout: TimeInterval = 15,
        interval: TimeInterval = 0.2,
        _ condition: @escaping () -> Bool
    ) -> Bool {
        let deadline = Date().addingTimeInterval(timeout)
        while Date() < deadline {
            if condition() { return true }
            Thread.sleep(forTimeInterval: interval)
        }
        return condition()
    }

    private func historyActionButton(title: String) -> XCUIElement {
        app.buttons.matching(identifier: "medication.history.itemAction")
            .matching(NSPredicate(format: "label == %@", title))
            .firstMatch
    }

    private func dayHeaderCount() -> Int {
        app.descendants(matching: .any)
            .matching(NSPredicate(format: "identifier BEGINSWITH %@", "medication.history.dayHeader."))
            .count
    }

    // MARK: - 日期与种子数据

    private func localDateString(daysAgo: Int = 0) -> String {
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = .current
        let date = calendar.date(byAdding: .day, value: -daysAgo, to: Date()) ?? Date()
        let c = calendar.dateComponents([.year, .month, .day], from: date)
        return String(format: "%04d-%02d-%02d", c.year ?? 1970, c.month ?? 1, c.day ?? 1)
    }

    private func localOffsetMin() -> Int {
        TimeZone.current.secondsFromGMT() / 60
    }

    private func nowMs() -> Int64 {
        Int64(Date().timeIntervalSince1970 * 1000)
    }

    private func makePlanV3() -> BuzzLinkMedicationPlan {
        BuzzLinkMedicationPlan(planVersion: 3, slots: [
            BuzzLinkMedicationSlot(
                slotId: breakfastSlot, label: "早餐后", localTime: "08:00", daysMask: 0x7F, enabled: true,
                items: [
                    BuzzLinkMedicationItem(itemId: vitaminDItem, name: "维生素 D3", dose: "1 粒"),
                    BuzzLinkMedicationItem(itemId: fishOilItem, name: "鱼油", dose: "1 粒")
                ]
            ),
            BuzzLinkMedicationSlot(
                slotId: lunchSlot, label: "午餐后", localTime: "12:30", daysMask: 0x7F, enabled: true,
                items: [
                    BuzzLinkMedicationItem(itemId: b12Item, name: "维生素 B12", dose: "1 片")
                ]
            )
        ])
    }

    private func makeDevicePlanV2() -> BuzzLinkMedicationPlan {
        BuzzLinkMedicationPlan(planVersion: 2, slots: [
            BuzzLinkMedicationSlot(
                slotId: breakfastSlot, label: "早餐后", localTime: "08:00", daysMask: 0x7F, enabled: true,
                items: [
                    BuzzLinkMedicationItem(itemId: vitaminDItem, name: "维生素 D3", dose: "1 粒")
                ]
            ),
            BuzzLinkMedicationSlot(
                slotId: bedtimeSlot, label: "睡前", localTime: "21:30", daysMask: 0x7F, enabled: true,
                items: [
                    BuzzLinkMedicationItem(itemId: magnesiumItem, name: "镁", dose: "1 片")
                ]
            )
        ])
    }

    private func makeLocalPlanV1() -> BuzzLinkMedicationPlan {
        BuzzLinkMedicationPlan(planVersion: 1, slots: [
            BuzzLinkMedicationSlot(
                slotId: breakfastSlot, label: "旧早餐", localTime: "07:30", daysMask: 0x7F, enabled: true,
                items: [
                    BuzzLinkMedicationItem(itemId: vitaminDItem, name: "维生素 D3", dose: "1 粒")
                ]
            )
        ])
    }

    private func makeEvent(
        id: String,
        slotId: String,
        itemId: String,
        date: String,
        status: BuzzLinkMedStatus,
        auto: Bool = false,
        revision: UInt32 = 1,
        updatedAtMs: Int64,
        origin: BuzzLinkMedOrigin = .device,
        seq: UInt32?
    ) -> BuzzLinkMedicationEvent {
        BuzzLinkMedicationEvent(
            eventId: id, slotId: slotId, itemId: itemId, localDate: date,
            status: status, auto: auto, revision: revision,
            updatedAtEpochMs: updatedAtMs, updatedUtcOffsetMin: localOffsetMin(),
            origin: origin, seq: seq
        )
    }

    private func digest(of plan: BuzzLinkMedicationPlan) -> String {
        MedicationPlanDigest.planDigestHex(of: plan) ?? "00000000"
    }

    /// 今日固定事件：早餐维生素 D3 已服用（seq 1）、午餐维生素 B12 自动错过（seq 2）。
    private func makeTodayEvents(date: String) -> [BuzzLinkMedicationEvent] {
        let now = nowMs()
        return [
            makeEvent(
                id: String(format: "%032x", 1), slotId: breakfastSlot, itemId: vitaminDItem,
                date: date, status: .taken, updatedAtMs: now - 5 * 60_000, seq: 1
            ),
            makeEvent(
                id: String(format: "%032x", 2), slotId: lunchSlot, itemId: b12Item,
                date: date, status: .missed, auto: true, updatedAtMs: now - 10 * 60_000, seq: 2
            )
        ]
    }

    private func makeEngine(
        plan: BuzzLinkMedicationPlan?,
        events: [BuzzLinkMedicationEvent] = [],
        supported: Bool = true,
        currentDate: String,
        currentTime: String = "23:30",
        timeValid: Bool = true,
        timeSuspect: Bool = false
    ) -> SimEngine {
        var profile = SimDeviceProfile()
        profile.medicationSupported = supported
        profile.deviceID = deviceID
        profile.deviceName = deviceName
        var faults = SimFaults()
        faults.medicationCurrentDate = currentDate
        faults.medicationCurrentTime = currentTime
        faults.medicationTimeValid = timeValid
        faults.medicationTimeSuspect = timeSuspect
        var engine = SimEngine(profile: profile, files: [], faults: faults)
        if let plan {
            engine.medication.plan = plan
            engine.medication.planDigest = digest(of: plan)
        }
        if !events.isEmpty {
            engine.medication.events = events
            engine.medication.nextSeq = UInt32(events.count + 1)
            engine.medication.ackedSeq = 0
        }
        return engine
    }

    // MARK: - 本地存储种子（JSON 结构与 MedicationStore 一致）

    private struct SeedStoreFile: Encodable {
        var schemaVersion = 1
        var devices: [String: SeedDeviceState]
        var draft: SeedDraft?
    }

    private struct SeedDraft: Encodable {
        var plan: BuzzLinkMedicationPlan
        var planDigest: String
        var updatedAtEpochMs: Int64
        var updatedUtcOffsetMin: Int
    }

    private struct SeedDeviceState: Encodable {
        var deviceID: String
        var deviceName: String?
        var plan: BuzzLinkMedicationPlan?
        var planDigest: String
        var planPendingPush = false
        var planHistory: [SeedPlanHistoryEntry] = []
        var planHistoryTruncatedFromDate: String?
        var events: [SeedStoredEvent] = []
        var sinceSeq: UInt32 = 0
        var lastAckedSeq: UInt32 = 0
        var lastStoreEpoch: UInt32 = 1
        var lastSyncedAtEpochMs: Int64?
        var lastDropped: UInt32 = 0
        var boundAtEpochMs: Int64?
    }

    private struct SeedPlanHistoryEntry: Encodable {
        var plan: BuzzLinkMedicationPlan
        var savedAtEpochMs: Int64
        var savedUtcOffsetMin: Int
        var planDigest: String
    }

    private struct SeedStoredEvent: Encodable {
        var event: BuzzLinkMedicationEvent
        var pendingPush: Bool
        var localOnly: Bool
    }

    private func makeSeedDeviceState(
        plan: BuzzLinkMedicationPlan,
        historyDaysAgo: Int,
        events: [SeedStoredEvent] = [],
        pendingPush: Bool = false
    ) -> SeedDeviceState {
        let savedAt = nowMs() - Int64(historyDaysAgo) * 86_400_000
        let entry = SeedPlanHistoryEntry(
            plan: plan, savedAtEpochMs: savedAt, savedUtcOffsetMin: localOffsetMin(),
            planDigest: digest(of: plan)
        )
        return SeedDeviceState(
            deviceID: deviceID,
            deviceName: deviceName,
            plan: plan,
            planDigest: digest(of: plan),
            planPendingPush: pendingPush,
            planHistory: [entry],
            events: events,
            lastStoreEpoch: 1,
            boundAtEpochMs: savedAt
        )
    }

    // MARK: - 启动与导航

    private func startServerOrSkip(engine: SimEngine) throws {
        let server = UITestSimServer(engine: engine)
        for attempt in 1...3 {
            do {
                try server.start()
                self.server = server
                return
            } catch {
                if attempt == 3 {
                    throw XCTSkip("UITestSimServer 无法启动：\(error.localizedDescription)")
                }
                RunLoop.current.run(until: Date().addingTimeInterval(0.5))
            }
        }
    }

    private func launchApp(seed: SeedStoreFile? = nil, additionalArguments: [String] = []) throws {
        let root = FileManager.default.temporaryDirectory
            .appendingPathComponent("medication-uitest-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        tempRoot = root
        let store = root.appendingPathComponent("medication/state.json")
        storeURL = store
        if let seed {
            let encoder = JSONEncoder()
            encoder.outputFormatting = [.sortedKeys]
            try FileManager.default.createDirectory(
                at: store.deletingLastPathComponent(), withIntermediateDirectories: true
            )
            try encoder.encode(seed).write(to: store, options: .atomic)
        }
        let application = XCUIApplication()
        dismissSystemBluetoothAlert()
        application.launchArguments = [
            "-resetSettings", "-libraryRoot", root.path,
            "-medicationStorePath", store.path, "-uiTestWindow"
        ] + additionalArguments
        application.launch()
        application.activate()
        app = application
        if !element("sidebar.navItem.devices").waitForExistence(timeout: 10) {
            app.activate()
            app.typeKey("n", modifierFlags: .command)
            _ = element("sidebar.navItem.devices").waitForExistence(timeout: 5)
        }
        ensureSidebarVisible()
    }

    private func ensureSidebarVisible() {
        let sidebar = element("sidebar.navItem.devices")
        if sidebar.waitForExistence(timeout: 3) { return }
        let viewMenu = app.menuBars.menuBarItems["显示"]
        if viewMenu.exists {
            viewMenu.click()
            let toggle = viewMenu.menuItems.matching(
                NSPredicate(format: "title CONTAINS '边栏' OR title CONTAINS 'Sidebar'")
            ).firstMatch
            if toggle.exists { toggle.click() }
        }
        _ = sidebar.waitForExistence(timeout: 5)
    }

    private func openMedicationPage() {
        XCTAssertTrue(waitForExistence("sidebar.navItem.medication", timeout: 10), "侧栏应有用药提醒入口")
        element("sidebar.navItem.medication").click()
        XCTAssertTrue(waitForExistence("medication.pageTitle", timeout: 10), "用药提醒页应出现")
    }

    private func openSettingsViaMenu() {
        // 优先走侧栏设置齿轮（真实用户入口，不依赖系统菜单栏打开通知）；
        // 菜单路径仅作侧栏缺失时兜底，避免 CI 偶发 menu-open 超时。
        let gear = element("sidebar.settingsButton")
        if gear.waitForExistence(timeout: 3) {
            gear.click()
            return
        }
        let appMenu = app.menuBars.menuBarItems.element(boundBy: 1)
        appMenu.click()
        let item = appMenu.menuItems.matching(
            NSPredicate(format: "title CONTAINS '设置' OR title CONTAINS 'Settings'")
        ).firstMatch
        XCTAssertTrue(item.waitForExistence(timeout: 5), "应用菜单应含设置项")
        item.click()
    }

    private func closeSettingsWindow() {
        let win = app.windows.matching(
            NSPredicate(format: "title CONTAINS '设置' OR title CONTAINS 'Settings'")
        ).firstMatch
        if win.waitForExistence(timeout: 3) {
            win.buttons.element(boundBy: 0).click()
        }
    }

    private func clickDeveloperModeToggleUntilOn(_ toggle: XCUIElement) {
        func isOn() -> Bool {
            guard toggle.exists, let value = toggle.value else { return false }
            if let b = value as? Bool { return b }
            if let number = value as? NSNumber { return number.boolValue }
            if let text = value as? String { return text == "1" || text.lowercased() == "true" }
            return false
        }
        for _ in 0..<3 where !isOn() {
            if toggle.exists { toggle.click() }
            let deadline = Date().addingTimeInterval(2)
            while Date() < deadline, !isOn() {
                Thread.sleep(forTimeInterval: 0.1)
            }
        }
    }


    // MARK: - 存储 JSON 断言辅助

    private func readStoreJSON() -> [String: Any]? {
        guard let storeURL, let data = try? Data(contentsOf: storeURL) else { return nil }
        return (try? JSONSerialization.jsonObject(with: data)) as? [String: Any]
    }

    private func deviceStateJSON(_ json: [String: Any]) -> [String: Any]? {
        (json["devices"] as? [String: Any])?[deviceID] as? [String: Any]
    }

    private func pollDeviceState(
        timeout: TimeInterval = 12,
        _ condition: @escaping ([String: Any]) -> Bool
    ) -> Bool {
        poll(timeout: timeout, interval: 0.25) {
            guard let json = self.readStoreJSON(), let state = self.deviceStateJSON(json) else { return false }
            return condition(state)
        }
    }

    // MARK: - 1. 侧栏入口与未连接空态

    func testSidebarMedicationEntryNavigationAndEmptyState() throws {
        try launchApp()
        let medItem = element("sidebar.navItem.medication")
        XCTAssertTrue(medItem.waitForExistence(timeout: 10), "侧栏应有用药提醒项（无需开发者模式）")
        XCTAssertTrue(medItem.label.contains("用药提醒") || waitForStaticText(containing: "用药提醒", timeout: 5),
                      "侧栏项文案应为 用药提醒")
        XCTAssertFalse(element("sidebar.navItem.console").exists, "未开启开发者模式时控制台入口不可见")

        medItem.click()
        XCTAssertTrue(waitForExistence("medication.pageTitle", timeout: 10), "点击后进入用药提醒页")
        XCTAssertTrue(waitForElementTextEqual("medication.pageTitle", "用药提醒", timeout: 5))
        XCTAssertTrue(waitForElementText("medication.connectionStatus", contains: "未连接设备", timeout: 15),
                      "未连接状态应显示 未连接设备")
        XCTAssertTrue(waitForExistence("medication.banner.connection", timeout: 10), "未连接状态横幅存在")
        XCTAssertTrue(waitForElementText("medication.banner.connection", contains: "在设备「同步」页开启蓝牙", timeout: 5),
                      "未连接横幅应包含开启蓝牙指引")
        XCTAssertTrue(waitForExistence("medication.plan.emptyState", timeout: 10), "空计划空态卡存在")
        XCTAssertTrue(waitForExistence("medication.plan.newPlan", timeout: 5), "新建用药计划按钮存在")
        XCTAssertTrue(waitForElementText("medication.footer.medical", contains: "仅用于记录与提醒，不替代医嘱或专业医疗判断", timeout: 5),
                      "医疗声明固定文案存在")
        XCTAssertTrue(waitForElementText("medication.footer.privacy", contains: "脱敏", timeout: 5),
                      "隐私说明含控制台脱敏说明")
    }

    // MARK: - 2. 已连接已同步：计划卡 + 三层历史与聚合徽标

    func testConnectedSyncedPlanAndHistory() throws {
        let today = localDateString()
        let plan = makePlanV3()
        let engine = makeEngine(plan: plan, events: makeTodayEvents(date: today), currentDate: today)
        try startServerOrSkip(engine: engine)
        try launchApp()
        openMedicationPage()

        XCTAssertTrue(waitForElementTextEqual("medication.plan.subtitle", "设备版本 v3 · 已同步", timeout: 60),
                      "连接 2.16 后计划应同步完成")
        XCTAssertTrue(waitForElementTextEqual("medication.plan.versionBadge", "v3", timeout: 5))
        XCTAssertTrue(waitForStaticText(containing: "早餐后", timeout: 5), "计划时段名称展示")
        XCTAssertTrue(waitForStaticText(containing: "午餐后", timeout: 5), "计划第二时段展示")
        XCTAssertTrue(waitForElementText("medication.binding.info", contains: "本机共有 1 台设备的用药数据", timeout: 5),
                      "绑定信息显示设备数量")

        XCTAssertTrue(waitForExistence("medication.history.card", timeout: 10), "已绑定设备后显示记录卡")
        XCTAssertTrue(waitForElementText("medication.history.badge", contains: "今天", timeout: 5))
        XCTAssertTrue(waitForElementTextEqual("medication.history.aggregate.\(breakfastSlot)", "部分记录（1/2）", timeout: 5),
                      "早餐组聚合徽标应为 部分记录（1/2）")
        XCTAssertTrue(waitForElementTextEqual("medication.history.aggregate.\(lunchSlot)", "错过", timeout: 5),
                      "午餐组聚合徽标应为 错过")
        XCTAssertTrue(waitForElementTextEqual("medication.history.status.\(vitaminDItem)", "已服用", timeout: 5))
        XCTAssertTrue(waitForElementTextEqual("medication.history.status.\(b12Item)", "错过 · 自动", timeout: 5),
                      "自动错过应标注 自动")
        XCTAssertTrue(waitForStaticText(containing: "来源 设备", timeout: 5), "记录行显示来源设备")
        XCTAssertTrue(waitForStaticText(containing: "自动记为错过", timeout: 5), "自动错过记录附说明")
        XCTAssertTrue(waitForElementText("medication.footer.medical", contains: "仅用于记录与提醒，不替代医嘱或专业医疗判断", timeout: 5))
    }

    // MARK: - 3. 历史视图切换与日期导航

    func testHistoryModesAndNavigation() throws {
        let today = localDateString()
        let plan = makePlanV3()
        let engine = makeEngine(plan: plan, events: makeTodayEvents(date: today), currentDate: today)
        try startServerOrSkip(engine: engine)
        try launchApp()
        openMedicationPage()

        XCTAssertTrue(waitForElementTextEqual("medication.plan.subtitle", "设备版本 v3 · 已同步", timeout: 60))
        XCTAssertTrue(waitForExistence("medication.history.card", timeout: 10))

        // 单日：默认今天，「后一天」「今天」禁用
        XCTAssertTrue(waitForExistence("medication.history.prev", timeout: 5))
        XCTAssertTrue(waitForExistence("medication.history.datePicker", timeout: 5))
        XCTAssertTrue(waitForExistence("medication.history.next", timeout: 5))
        XCTAssertTrue(waitForExistence("medication.history.today", timeout: 5))
        XCTAssertFalse(element("medication.history.next").isEnabled, "今天时 后一天 应禁用")
        XCTAssertFalse(element("medication.history.today").isEnabled, "今天时 今天 应禁用")
        XCTAssertTrue(element("medication.history.prev").isEnabled, "今天时 前一天 可用")

        // 前一天 → 昨天（无计划版本 → 当日没有计划）；后一天回今天
        element("medication.history.prev").click()
        let yesterday = localDateString(daysAgo: 1)
        XCTAssertTrue(waitForElementText("medication.history.badge", contains: String(yesterday.dropFirst(5)), timeout: 5),
                      "前一天后徽标显示昨天日期")
        XCTAssertTrue(waitForElementText("medication.history.note", contains: "过去日期的修改只保存在本机", timeout: 5),
                      "过去日期展示仅本机提示")
        XCTAssertTrue(waitForExistence("medication.history.emptyTitle", timeout: 5), "无计划日期显示空态")
        XCTAssertTrue(waitForElementTextEqual("medication.history.emptyTitle", "当日没有计划", timeout: 5))
        XCTAssertTrue(element("medication.history.next").isEnabled, "昨天时 后一天 可用")
        XCTAssertTrue(element("medication.history.today").isEnabled, "昨天时 今天 可用")
        element("medication.history.next").click()
        XCTAssertTrue(waitForElementText("medication.history.badge", contains: "今天", timeout: 5), "后一天回到今天")
        XCTAssertFalse(element("medication.history.next").isEnabled, "回到今天后 后一天 再次禁用")

        // 近 7 天：7 个日期头（含空日），导航按钮禁用；点日期头回到该日单日
        element("medication.history.mode.range7").click()
        XCTAssertTrue(poll(timeout: 10) { self.dayHeaderCount() == 7 }, "近 7 天应渲染 7 个日期头，实际 \(dayHeaderCount())")
        XCTAssertTrue(waitForElementTextEqual("medication.history.badge", "最近 7 天", timeout: 5))
        XCTAssertFalse(element("medication.history.prev").isEnabled, "范围模式前一天禁用")
        XCTAssertFalse(element("medication.history.next").isEnabled, "范围模式后一天禁用")
        XCTAssertTrue(element("medication.history.dayHeader.\(yesterday)").exists, "范围模式含昨天日期头")
        XCTAssertTrue(waitForStaticText(containing: "当日没有计划", timeout: 5), "范围模式空日显示 当日没有计划")
        element("medication.history.dayHeader.\(yesterday)").click()
        XCTAssertTrue(waitForElementText("medication.history.badge", contains: String(yesterday.dropFirst(5)), timeout: 5),
                      "点击日期头回到该日单日视图")
        XCTAssertTrue(waitForExistence("medication.history.emptyTitle", timeout: 5))

        // 近 30 天：30 个日期头；切回单日后保留所选日期（昨天），再点「今天」回今日
        element("medication.history.mode.range30").click()
        XCTAssertTrue(poll(timeout: 15) { self.dayHeaderCount() == 30 }, "近 30 天应渲染 30 个日期头，实际 \(dayHeaderCount())")
        XCTAssertTrue(waitForElementTextEqual("medication.history.badge", "最近 30 天", timeout: 5))
        element("medication.history.mode.day").click()
        XCTAssertTrue(waitForElementText("medication.history.badge", contains: String(yesterday.dropFirst(5)), timeout: 5),
                      "单日回到当前选中日（昨天）")
        XCTAssertTrue(waitForExistence("medication.history.emptyTitle", timeout: 5))
        element("medication.history.today").click()
        XCTAssertTrue(waitForElementText("medication.history.badge", contains: "今天", timeout: 5), "今天按钮回到今天单日")
        XCTAssertTrue(waitForExistence("medication.history.aggregate.\(breakfastSlot)", timeout: 5))
        XCTAssertFalse(element("medication.history.today").isEnabled, "回到今天后 今天 禁用")
    }

    // MARK: - 4. 计划编辑器：字节计数、校验失败不写库、保存并同步

    func testPlanEditorByteCountAndSave() throws {
        let today = localDateString()
        let plan = makePlanV3()
        let engine = makeEngine(plan: plan, events: makeTodayEvents(date: today), currentDate: today)
        try startServerOrSkip(engine: engine)
        try launchApp()
        openMedicationPage()
        XCTAssertTrue(waitForElementTextEqual("medication.plan.subtitle", "设备版本 v3 · 已同步", timeout: 60))
        XCTAssertTrue(pollDeviceState { state in
            (state["plan"] as? [String: Any])?["planVersion"] as? Int == 3
        }, "同步后本机存储应已写入 v3 计划")

        // 编辑已有首时段：实时字节计数（早餐后=9，维生素 D3=12，1 粒=5）
        let editButtons = app.buttons.matching(identifier: "medication.plan.editSlot")
        XCTAssertTrue(editButtons.firstMatch.waitForExistence(timeout: 5), "计划行应有编辑按钮")
        editButtons.firstMatch.click()
        XCTAssertTrue(waitForExistence("medication.editor.card", timeout: 10), "编辑器出现")
        XCTAssertTrue(waitForElementTextEqual("medication.editor.slotLabelCount", "9 / 24", timeout: 5),
                      "时段名实时计数 9 / 24")
        XCTAssertTrue(waitForElementTextEqual("medication.editor.itemNameCount.0", "12 / 32", timeout: 5),
                      "药品名实时计数 12 / 32")
        XCTAssertTrue(waitForElementTextEqual("medication.editor.itemDoseCount.0", "5 / 16", timeout: 5),
                      "剂量实时计数 5 / 16")
        XCTAssertTrue(waitForExistence("medication.editor.slotTime", timeout: 5), "时间选择器存在")
        XCTAssertTrue(waitForExistence("medication.editor.day.一", timeout: 5), "星期一按钮存在")
        XCTAssertTrue(waitForElementText("medication.editor.sizeCount", contains: "/ 3600", timeout: 5),
                      "计划内容长度实时计数存在")
        XCTAssertFalse(element("medication.editor.error.slotLabel").exists, "合法内容无内联错误")

        // 取消星期日（bit6：127 → 63）→ 保存：写库 v4 + 同步到设备
        element("medication.editor.day.日").click()
        element("medication.editor.save").click()
        XCTAssertTrue(waitForNonExistence("medication.editor.card", timeout: 10), "保存后退出编辑器")
        XCTAssertTrue(pollDeviceState { state in
            guard let plan = state["plan"] as? [String: Any],
                  let slots = plan["slots"] as? [[String: Any]],
                  let first = slots.first else { return false }
            return plan["planVersion"] as? Int == 4
                && slots.count == 2
                && first["label"] as? String == "早餐后"
                && first["daysMask"] as? Int == 0x3F
        }, "保存后本机存储应更新为 v4 且时段星期掩码变为 63")
        XCTAssertTrue(waitForElementTextEqual("medication.plan.versionBadge", "v4", timeout: 15),
                      "保存并同步后计划徽标更新为 v4")
        XCTAssertTrue(waitForElementTextEqual("medication.plan.subtitle", "设备版本 v4 · 已同步", timeout: 30),
                      "新计划下发设备后回到已同步")
        XCTAssertEqual(server?.withEngine { $0.medication.plan?.slots.first?.daysMask }, 0x3F,
                       "设备侧计划应同步为新掩码")
    }

    // MARK: - 4b. 超长内容内联校验：保存被拒且不写库

    func testPlanEditorOverlongContentBlocksSave() throws {
        let overlongLabel = "abcdefghijklmnopqrstuvwxyz"
        let invalidPlan = BuzzLinkMedicationPlan(planVersion: 1, slots: [
            BuzzLinkMedicationSlot(
                slotId: breakfastSlot, label: overlongLabel, localTime: "08:00", daysMask: 0x7F, enabled: true,
                items: [BuzzLinkMedicationItem(itemId: vitaminDItem, name: "维生素 D3", dose: "1 粒")]
            )
        ])
        let draft = SeedDraft(
            plan: invalidPlan, planDigest: "00000000",
            updatedAtEpochMs: nowMs(), updatedUtcOffsetMin: localOffsetMin()
        )
        // 不启动 Sim：未连接只编辑本机草稿（草稿内容仅测试注入，不经过保存校验）
        try launchApp(seed: SeedStoreFile(devices: [:], draft: draft))
        openMedicationPage()
        XCTAssertTrue(waitForElementTextEqual("medication.plan.versionBadge", "草稿", timeout: 15),
                      "未连接时显示草稿计划")

        let editButton = app.buttons.matching(identifier: "medication.plan.editSlot").firstMatch
        XCTAssertTrue(editButton.waitForExistence(timeout: 5), "草稿计划行应有编辑按钮")
        editButton.click()
        XCTAssertTrue(waitForExistence("medication.editor.card", timeout: 10), "编辑器出现")
        XCTAssertTrue(waitForElementTextEqual("medication.editor.slotLabelCount", "26 / 24", timeout: 5),
                      "超长时段名实时计数 26 / 24")
        XCTAssertTrue(waitForElementTextEqual("medication.editor.error.slotLabel", "过长，请缩短", timeout: 5),
                      "超长内联错误出现")
        XCTAssertTrue(waitForElementText("medication.editor.sizeCount", contains: "/ 3600", timeout: 5))

        element("medication.editor.save").click()
        XCTAssertTrue(waitForExistence("medication.banner.validation", timeout: 5), "校验失败横幅出现")
        XCTAssertTrue(waitForElementText("medication.banner.validation", contains: "有内容超出长度限制，未保存", timeout: 5))
        XCTAssertTrue(element("medication.editor.card").exists, "校验失败应停留在编辑器")

        // 不写库：草稿仍为 v1 且超长内容保持原样（未被保存为新版本）
        let json = readStoreJSON()
        let draftJSON = json?["draft"] as? [String: Any]
        let planJSON = draftJSON?["plan"] as? [String: Any]
        let slots = planJSON?["slots"] as? [[String: Any]]
        XCTAssertEqual(planJSON?["planVersion"] as? Int, 1, "校验失败不得写入新版本")
        XCTAssertEqual(slots?.first?["label"] as? String, overlongLabel)
        element("medication.editor.cancel").click()
        XCTAssertTrue(waitForNonExistence("medication.editor.card", timeout: 5))
    }

    // MARK: - 5. 补登（过去日期仅本机）与回改（今日覆盖设备与 Studio）

    func testBackfillAndAmendFlow() throws {
        let today = localDateString()
        let yesterday = localDateString(daysAgo: 1)
        let plan = makePlanV3()
        let engine = makeEngine(plan: plan, events: makeTodayEvents(date: today), currentDate: today)
        try startServerOrSkip(engine: engine)
        let seedState = makeSeedDeviceState(plan: plan, historyDaysAgo: 2)
        try launchApp(seed: SeedStoreFile(devices: [deviceID: seedState]))
        openMedicationPage()
        XCTAssertTrue(waitForElementTextEqual("medication.plan.subtitle", "设备版本 v3 · 已同步", timeout: 60))
        XCTAssertTrue(waitForExistence("medication.history.card", timeout: 10))

        // 过去日期（昨天）：派生未记录行（不自动标记错过），点「补登」
        element("medication.history.prev").click()
        XCTAssertTrue(waitForElementText("medication.history.badge", contains: String(yesterday.dropFirst(5)), timeout: 5))
        let backfillButton = historyActionButton(title: "补登")
        XCTAssertTrue(backfillButton.waitForExistence(timeout: 10), "昨天未记录行应有 补登 按钮")
        XCTAssertTrue(waitForElementTextEqual("medication.history.status.\(vitaminDItem)", "未记录", timeout: 5),
                      "无事件行应显示 未记录 而非 错过")
        backfillButton.click()
        XCTAssertTrue(waitForExistence("medication.confirm.dialog", timeout: 5), "补登确认弹窗出现")
        XCTAssertTrue(waitForElementTextEqual("medication.confirm.title", "补登打卡记录？", timeout: 5))
        XCTAssertTrue(waitForElementText("medication.confirm.copy", contains: "只影响这一项", timeout: 5),
                      "弹窗说明只影响这一项")
        XCTAssertTrue(waitForElementText("medication.confirm.copy", contains: "仅更新本机历史，不下发设备", timeout: 5),
                      "过去日期弹窗说明仅更新本机历史")
        XCTAssertTrue(waitForElementTextEqual("medication.confirm.targetDisplay", "已服用", timeout: 5))
        element("medication.confirm.target.skipped").click()
        XCTAssertTrue(waitForElementTextEqual("medication.confirm.targetDisplay", "已跳过", timeout: 5),
                      "目标状态可切换为已跳过")
        element("medication.confirm.target.taken").click()
        XCTAssertTrue(waitForElementTextEqual("medication.confirm.targetDisplay", "已服用", timeout: 5))
        element("medication.confirm.confirm").click()
        XCTAssertTrue(waitForNonExistence("medication.confirm.dialog", timeout: 5), "确认后弹窗关闭")
        XCTAssertTrue(waitForElementText("medication.banner.flash", contains: "已保存到本机历史", timeout: 5),
                      "过去日期保存提示仅本机历史")
        XCTAssertTrue(waitForElementTextEqual("medication.history.status.\(vitaminDItem)", "已服用", timeout: 5))
        XCTAssertTrue(waitForStaticText(containing: "来源 Studio", timeout: 5), "记录来源更新为 Studio")
        XCTAssertTrue(waitForStaticText(containing: "仅保存在本机历史", timeout: 5), "过去日期记录标注仅本机历史")
        XCTAssertTrue(pollDeviceState { state in
            guard let events = state["events"] as? [[String: Any]] else { return false }
            return events.contains { entry in
                guard let event = entry["event"] as? [String: Any] else { return false }
                return event["localDate"] as? String == yesterday
                    && event["itemId"] as? String == self.vitaminDItem
                    && event["status"] as? String == "taken"
                    && entry["localOnly"] as? Bool == true
                    && entry["pendingPush"] as? Bool == false
            }
        }, "过去日期补登应仅保存在本机（localOnly=true, pendingPush=false）")

        // 今天：回改已服用记录 → 默认目标已跳过；确认后覆盖设备与 Studio
        element("medication.history.today").click()
        XCTAssertTrue(waitForElementText("medication.history.badge", contains: "今天", timeout: 5))
        let amendButton = historyActionButton(title: "回改")
        XCTAssertTrue(amendButton.waitForExistence(timeout: 10), "今日已记录行应有 回改 按钮")
        amendButton.click()
        XCTAssertTrue(waitForExistence("medication.confirm.dialog", timeout: 5), "回改确认弹窗出现")
        XCTAssertTrue(waitForElementTextEqual("medication.confirm.title", "回改打卡记录？", timeout: 5))
        XCTAssertTrue(waitForElementText("medication.confirm.copy", contains: "将覆盖设备与 Studio 中该条记录", timeout: 5),
                      "今日回改弹窗说明将覆盖设备与 Studio")
        XCTAssertTrue(waitForElementTextEqual("medication.confirm.targetDisplay", "已跳过", timeout: 5),
                      "已服用记录默认目标为已跳过")
        element("medication.confirm.confirm").click()
        XCTAssertTrue(waitForNonExistence("medication.confirm.dialog", timeout: 5))
        XCTAssertTrue(waitForElementText("medication.banner.flash", contains: "已保存", timeout: 5))
        XCTAssertTrue(waitForElementTextEqual("medication.history.status.\(vitaminDItem)", "已跳过", timeout: 10),
                      "回改后状态显示已跳过")
        XCTAssertTrue(pollDeviceState { state in
            guard let events = state["events"] as? [[String: Any]] else { return false }
            return events.contains { entry in
                guard let event = entry["event"] as? [String: Any] else { return false }
                return event["localDate"] as? String == today
                    && event["itemId"] as? String == self.vitaminDItem
                    && event["status"] as? String == "skipped"
                    && event["origin"] as? String == "studio"
                    && event["revision"] as? Int == 2
                    && entry["pendingPush"] as? Bool == false
            }
        }, "今日回改应写入 Studio 事件并同步到设备（revision 2，pendingPush 清除）")
        // 设备侧合并结果：Sim 事件变为 studio skipped
        XCTAssertEqual(server?.medicationEventStatus(itemId: vitaminDItem, localDate: today), "skipped",
                       "设备侧记录应被今日回改覆盖")
    }

    // MARK: - 6. 不支持设备：显示不支持横幅，仍可编辑本机计划

    func testUnsupportedDeviceAllowsLocalEditing() throws {
        let today = localDateString()
        let engine = makeEngine(plan: nil, supported: false, currentDate: today)
        try startServerOrSkip(engine: engine)
        try launchApp()
        openMedicationPage()

        XCTAssertTrue(waitForExistence("medication.banner.unsupported", timeout: 60), "不支持设备横幅出现")
        XCTAssertTrue(waitForElementText("medication.banner.unsupported", contains: "当前设备不支持用药提醒", timeout: 5),
                      "横幅文案包含不支持说明")
        XCTAssertTrue(waitForElementText("medication.banner.unsupported", contains: "2.16", timeout: 5))
        XCTAssertTrue(waitForElementText("medication.connectionStatus", contains: "已连接", timeout: 5))
        XCTAssertFalse(element("medication.history.card").exists, "不支持设备不创建用药条目，无历史卡")
        XCTAssertTrue(waitForExistence("medication.plan.emptyState", timeout: 10), "空计划卡仍可编辑")
        XCTAssertTrue(waitForElementTextEqual("medication.plan.subtitle", "本机尚无用药计划", timeout: 5),
                      "计划副标题显示本机尚无用药计划")

        // 本机编辑路径仍可用：打开编辑器、空内容校验失败不写库
        element("medication.plan.newPlan").click()
        XCTAssertTrue(waitForExistence("medication.editor.card", timeout: 10), "不支持设备仍可打开编辑器")
        XCTAssertTrue(waitForElementTextEqual("medication.editor.slotLabelCount", "0 / 24", timeout: 5))
        XCTAssertTrue(waitForElementTextEqual("medication.editor.itemNameCount.0", "0 / 32", timeout: 5))
        element("medication.editor.save").click()
        XCTAssertTrue(waitForExistence("medication.banner.validation", timeout: 5), "空内容保存应被校验拦截")
        XCTAssertTrue(waitForElementText("medication.banner.validation", contains: "有内容不符合要求，未保存", timeout: 5))
        XCTAssertTrue(element("medication.editor.card").exists, "校验失败停留在编辑器")
        XCTAssertNil(readStoreJSON(), "校验失败不得写入本机存储")
        element("medication.editor.cancel").click()
        XCTAssertTrue(waitForNonExistence("medication.editor.card", timeout: 5))
        XCTAssertTrue(waitForExistence("medication.plan.emptyState", timeout: 5))
        XCTAssertTrue(poll(timeout: 5) {
            guard let json = self.readStoreJSON() else { return true }
            return (json["devices"] as? [String: Any])?[self.deviceID] == nil && json["draft"] == nil
        }, "不支持设备不创建用药设备条目或草稿")
    }

    // MARK: - 7. 计划版本冲突：两个显式动作 + 确认弹窗

    func testConflictShowsActionsAndAdoptFlow() throws {
        let today = localDateString()
        let devicePlan = makeDevicePlanV2()
        let engine = makeEngine(plan: devicePlan, events: [], currentDate: today)
        try startServerOrSkip(engine: engine)
        let localPlan = makeLocalPlanV1()
        let seedState = makeSeedDeviceState(plan: localPlan, historyDaysAgo: 2)
        try launchApp(seed: SeedStoreFile(devices: [deviceID: seedState]))
        openMedicationPage()

        XCTAssertTrue(waitForExistence("medication.conflict.card", timeout: 60), "计划版本冲突时显示版本对账卡")
        XCTAssertTrue(waitForExistence("medication.banner.conflict", timeout: 5), "冲突横幅出现")
        XCTAssertTrue(waitForElementText("medication.banner.conflict", contains: "计划版本冲突", timeout: 5))
        XCTAssertTrue(waitForElementText("medication.conflict.localSummary.version", contains: "v1", timeout: 5))
        XCTAssertTrue(waitForElementText("medication.conflict.deviceSummary.version", contains: "v2", timeout: 5))
        XCTAssertTrue(waitForStaticText(containing: "睡前", timeout: 5), "设备计划摘要列出设备时段")
        XCTAssertTrue(waitForElementText("medication.conflict.adopt", contains: "采用设备计划（v2）", timeout: 5))
        XCTAssertTrue(waitForElementText("medication.conflict.overwrite", contains: "以本机计划覆盖设备（v3）", timeout: 5))

        // 覆盖动作 → 确认弹窗（取消不改动）
        element("medication.conflict.overwrite").click()
        XCTAssertTrue(waitForExistence("medication.conflict.dialog", timeout: 5), "覆盖确认弹窗出现")
        XCTAssertTrue(waitForElementTextEqual("medication.conflict.dialogTitle", "以本机计划覆盖设备？", timeout: 5))
        XCTAssertTrue(waitForElementText("medication.conflict.dialogCopy", contains: "将被丢弃", timeout: 5))
        element("medication.conflict.cancel").click()
        XCTAssertTrue(waitForNonExistence("medication.conflict.dialog", timeout: 5), "取消后弹窗关闭")
        XCTAssertTrue(element("medication.conflict.card").exists, "取消后冲突仍待处理")

        // 本机数据未被自动改动
        let beforeJSON = readStoreJSON().flatMap { deviceStateJSON($0) }
        XCTAssertEqual((beforeJSON?["plan"] as? [String: Any])?["planVersion"] as? Int, 1,
                       "未确认前本机计划不变")

        // 采用设备计划 → 确认 → 冲突消除，本机计划替换为设备 v2
        element("medication.conflict.adopt").click()
        XCTAssertTrue(waitForExistence("medication.conflict.dialog", timeout: 5), "采用确认弹窗出现")
        XCTAssertTrue(waitForElementTextEqual("medication.conflict.dialogTitle", "采用设备计划 v2？", timeout: 5))
        XCTAssertTrue(waitForElementText("medication.conflict.dialogCopy", contains: "替换本机 v1", timeout: 5))
        element("medication.conflict.confirm").click()
        XCTAssertTrue(waitForNonExistence("medication.conflict.card", timeout: 15), "确认采用后冲突消除")
        XCTAssertTrue(waitForElementTextEqual("medication.plan.subtitle", "设备版本 v2 · 已同步", timeout: 30),
                      "采用设备计划后同步完成")
        XCTAssertTrue(waitForStaticText(containing: "睡前", timeout: 5), "计划卡展示采用的设备时段")
        XCTAssertTrue(waitForElementText("medication.banner.flash", contains: "已采用设备计划 v2", timeout: 5))
        XCTAssertTrue(pollDeviceState { state in
            guard let plan = state["plan"] as? [String: Any],
                  let slots = plan["slots"] as? [[String: Any]],
                  let history = state["planHistory"] as? [[String: Any]] else { return false }
            return plan["planVersion"] as? Int == 2
                && slots.contains { $0["label"] as? String == "睡前" }
                && history.count >= 2
        }, "采用设备计划后本机计划与版本历史更新")
    }

    // MARK: - 8. 控制台脱敏与导出排除 MED 帧

    func testConsoleRedactionAndExportExcludeMedicationFrames() throws {
        let today = localDateString()
        let plan = makePlanV3()
        let engine = makeEngine(plan: plan, events: makeTodayEvents(date: today), currentDate: today)
        try startServerOrSkip(engine: engine)
        let root = FileManager.default.temporaryDirectory
        let export = root.appendingPathComponent("med-uitest-export-\(UUID().uuidString).json")
        exportURL = export
        defer { try? FileManager.default.removeItem(at: export) }
        try launchApp(additionalArguments: ["-consoleExportPath", export.path])

        // 开发者模式 → 控制台
        openSettingsViaMenu()
        XCTAssertTrue(waitForExistence("settings.developerModeToggle", timeout: 10), "设置窗口打开")
        let devToggle = element("settings.developerModeToggle")
        clickDeveloperModeToggleUntilOn(devToggle)
        let valueBeforeClose = String(describing: devToggle.value)
        closeSettingsWindow()
        let consoleShown = waitForExistence("sidebar.navItem.console", timeout: 10)
        let winsDesc = app.windows.allElementsBoundByIndex.map {
            "\($0.title)|id=\($0.identifier)|\($0.frame)"
        }.joined(separator: "; ")
        let sideDesc = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH %@", "sidebar.navItem."))
            .allElementsBoundByIndex.map(\.identifier).joined(separator: ",")
        print("MED_DEVMODE_DIAG consoleShown=\(consoleShown) beforeCloseValue=\(valueBeforeClose) wins=[\(winsDesc)] sidebar=[\(sideDesc)]")
        XCTAssertTrue(consoleShown, "开发者模式后控制台入口出现；关窗前开关值=\(valueBeforeClose)；窗口=[\(winsDesc)]；侧栏=[\(sideDesc)]")
        element("sidebar.navItem.console").click()
        XCTAssertTrue(waitForExistence("console.logTable", timeout: 10), "控制台页出现")

        // 等待用药帧入日志且默认脱敏
        XCTAssertTrue(waitForRowContaining("MED_STATE_REQ", timeout: 60), "同步应产生 MED_STATE_REQ 帧")
        XCTAssertTrue(waitForRowContaining("med payload redacted", timeout: 10), "MED 帧默认脱敏显示")

        // 导出：文件存在且不含任何 MED_* 帧
        element("console.exportButton").click()
        XCTAssertTrue(poll(timeout: 10) { FileManager.default.fileExists(atPath: export.path) }, "导出文件应写入注入路径")
        let vector1 = try JSONDecoder().decode(BuzzLinkTestVector.self, from: Data(contentsOf: export))
        XCTAssertGreaterThanOrEqual(vector1.entries.count, 2, "导出应含普通会话帧")
        XCTAssertFalse(vector1.entries.contains { (0x60...0x6B).contains($0.type) },
                       "默认导出必须排除 MED_* 帧")

        // 显式勾选“显示用药帧原文”后，导出仍排除 MED_* 帧
        let toggle = element("console.showMedicationPayload")
        XCTAssertTrue(toggle.waitForExistence(timeout: 5), "显示用药帧原文开关存在")
        toggle.click()
        try? FileManager.default.removeItem(at: export)
        element("console.exportButton").click()
        XCTAssertTrue(poll(timeout: 10) { FileManager.default.fileExists(atPath: export.path) }, "再次导出文件写入")
        let vector2 = try JSONDecoder().decode(BuzzLinkTestVector.self, from: Data(contentsOf: export))
        XCTAssertGreaterThanOrEqual(vector2.entries.count, 2, "再次导出仍含普通会话帧")
        XCTAssertFalse(vector2.entries.contains { (0x60...0x6B).contains($0.type) },
                       "勾选显示原文后导出仍必须排除 MED_* 帧")
    }

    private func waitForRowContaining(_ text: String, timeout: TimeInterval = 15) -> Bool {
        poll(timeout: timeout, interval: 0.2) {
            let rows = self.app.descendants(matching: .any)
                .matching(NSPredicate(format: "identifier BEGINSWITH %@", "console.logTable.row."))
            for index in 0..<min(rows.count, 80) {
                if rows.element(boundBy: index).label.contains(text) { return true }
            }
            return false
        }
    }
}

private extension UITestSimServer {
    /// 读取 Sim 设备侧某条记录的状态（今日回改覆盖断言用）。
    func medicationEventStatus(itemId: String, localDate: String) -> String? {
        withEngine { engine in
            engine.medication.events.first { entry in
                entry.itemId == itemId && entry.localDate == localDate
            }?.status.rawValue
        }
    }
}
