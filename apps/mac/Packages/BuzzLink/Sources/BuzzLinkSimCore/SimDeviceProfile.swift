import BuzzLinkCore
import Foundation

/// 虚拟设备档案（BUZZLINK.md §8.1 INFO 字段来源）。
public struct SimDeviceProfile: Equatable, Sendable {
    /// 设备型号
    public var model: String
    /// 固件版本
    public var fwVersion: String
    /// 广播名（`BCD-XXXX`，§2.2）
    public var deviceName: String
    public var deviceID: String
    /// 电量百分比（0–100）
    public var battery: Int
    /// 是否充电中
    public var isCharging: Bool
    /// 存储总容量（字节）
    public var storageTotal: UInt64
    /// 存储剩余（字节）
    public var storageFree: UInt64
    public var boardId: String?
    public var fwBuild: UInt32?
    public var partitionSchema: String?
    public var ota: BuzzLinkOTACapability?
    /// v0.6 用药提醒能力（INFO.med.supported）：true 时 INFO 携带 `"med":{"supported":true}`
    public var medicationSupported: Bool

    public init(
        model: String = "beecord-sim",
        fwVersion: String = "0.1.0",
        deviceName: String = "BCD-DEMO",
        battery: Int = 87,
        isCharging: Bool = false,
        storageTotal: UInt64 = 31_000_000,
        storageFree: UInt64 = 12_345_678,
        deviceID: String = "00000000BEEF",
        boardId: String? = nil,
        fwBuild: UInt32? = nil,
        partitionSchema: String? = nil,
        ota: BuzzLinkOTACapability? = nil,
        medicationSupported: Bool = false
    ) {
        self.model = model
        self.fwVersion = fwVersion
        self.deviceName = deviceName
        self.battery = battery
        self.isCharging = isCharging
        self.storageTotal = storageTotal
        self.storageFree = storageFree
        self.deviceID = deviceID
        self.boardId = boardId
        self.fwBuild = fwBuild
        self.partitionSchema = partitionSchema
        self.ota = ota
        self.medicationSupported = medicationSupported
    }
}

extension SimDeviceProfile {
    public static func otaCapable() -> SimDeviceProfile {
        var profile = SimDeviceProfile()
        profile.boardId = "esp32_s3_touch_amoled_2_06"
        profile.fwBuild = 600
        profile.partitionSchema = "ab-v1"
        profile.ota = BuzzLinkOTACapability(supported: true, state: "idle", activeSlot: "factory")
        return profile
    }
}
