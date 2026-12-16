import BuzzLinkCore
import Foundation

/// 客户端状态机（studio-tech-design §4.2：断连收敛到 `disconnected`，重连策略由上层决定）。
public enum BuzzLinkClientState: Sendable, Equatable {
    case idle
    case scanning
    case connecting
    case ready
    case downloading(fileID: String)
    case verifying(fileID: String)
    case disconnected
}

public enum BuzzLinkTimeQuality: String, Codable, Sendable, Equatable {
    case synced
    case unsynced
    case unknown
}

/// 设备信息（INFO，BUZZLINK.md §8.1）。
public struct BuzzLinkDeviceInfo: Sendable, Equatable {
    public var model: String
    public var fwVersion: String
    /// 协议版本号（对应 frame version）
    public var protocolVersion: Int
    public var deviceName: String
    /// 完整设备 ID；旧固件为 nil
    public var deviceID: String?
    /// 电量百分比（0–100）
    public var battery: Int
    public var isCharging: Bool
    /// 存储总容量（字节）
    public var storageTotal: UInt64
    /// 存储剩余（字节）
    public var storageFree: UInt64
    public var boardId: String?
    public var fwBuild: UInt32?
    public var partitionSchema: String?
    public var ota: BuzzLinkOTACapability?
    /// 用药提醒能力（v0.6 可选；缺失 = 不支持）
    public var med: BuzzLinkMedCapability?

    public init(
        model: String,
        fwVersion: String,
        protocolVersion: Int,
        deviceName: String,
        battery: Int,
        isCharging: Bool,
        storageTotal: UInt64,
        storageFree: UInt64,
        deviceID: String? = nil,
        boardId: String? = nil,
        fwBuild: UInt32? = nil,
        partitionSchema: String? = nil,
        ota: BuzzLinkOTACapability? = nil,
        med: BuzzLinkMedCapability? = nil
    ) {
        self.model = model
        self.fwVersion = fwVersion
        self.protocolVersion = protocolVersion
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
        self.med = med
    }

    /// 设备是否宣告支持用药提醒（`INFO.med.supported == true`）
    public var supportsMedication: Bool {
        med?.supported == true
    }
}

/// 文件列表页条目（LIST_RESP，BUZZLINK.md §8.2）。
public struct BuzzLinkFileEntry: Sendable, Equatable, Identifiable {
    public var id: String
    public var durationMs: UInt32
    public var size: Int
    public var recordingID: String?
    public var startedAtEpochMs: Int64?
    public var startedAtUtcOffsetMin: Int?
    public var timeQuality: BuzzLinkTimeQuality?

    public init(
        id: String,
        durationMs: UInt32,
        size: Int,
        recordingID: String? = nil,
        startedAtEpochMs: Int64? = nil,
        startedAtUtcOffsetMin: Int? = nil,
        timeQuality: BuzzLinkTimeQuality? = nil
    ) {
        self.id = id
        self.durationMs = durationMs
        self.size = size
        self.recordingID = recordingID
        self.startedAtEpochMs = startedAtEpochMs
        self.startedAtUtcOffsetMin = startedAtUtcOffsetMin
        self.timeQuality = timeQuality
    }

    public var startedAt: Date? {
        guard timeQuality == .synced, let startedAtEpochMs,
              let startedAtUtcOffsetMin, (-720...840).contains(startedAtUtcOffsetMin) else {
            return nil
        }
        return Date(timeIntervalSince1970: Double(startedAtEpochMs) / 1_000)
    }
}

/// 文件列表页（LIST_RESP，BUZZLINK.md §8.2）。
public struct BuzzLinkFileListPage: Sendable, Equatable {
    /// 设备文件总数（翻页依据）
    public var total: Int
    public var offset: Int
    public var files: [BuzzLinkFileEntry]

    public init(total: Int, offset: Int, files: [BuzzLinkFileEntry]) {
        self.total = total
        self.offset = offset
        self.files = files
    }
}

/// 文件元数据（FILE_INFO_RESP，BUZZLINK.md §8.3）。
public struct BuzzLinkFileInfo: Sendable, Equatable {
    public var id: String
    public var size: Int
    /// 整文件 CRC-16（十进制 0–65535）
    public var crc16: UInt16
    public var durationMs: UInt32
    public var format: String
    public var sampleRate: Int
    public var channels: Int
    public var recordingID: String?
    public var startedAtEpochMs: Int64?
    public var startedAtUtcOffsetMin: Int?
    public var timeQuality: BuzzLinkTimeQuality?

    public init(
        id: String,
        size: Int,
        crc16: UInt16,
        durationMs: UInt32,
        format: String,
        sampleRate: Int,
        channels: Int,
        recordingID: String? = nil,
        startedAtEpochMs: Int64? = nil,
        startedAtUtcOffsetMin: Int? = nil,
        timeQuality: BuzzLinkTimeQuality? = nil
    ) {
        self.id = id
        self.size = size
        self.crc16 = crc16
        self.durationMs = durationMs
        self.format = format
        self.sampleRate = sampleRate
        self.channels = channels
        self.recordingID = recordingID
        self.startedAtEpochMs = startedAtEpochMs
        self.startedAtUtcOffsetMin = startedAtUtcOffsetMin
        self.timeQuality = timeQuality
    }

    public var startedAt: Date? {
        guard timeQuality == .synced, let startedAtEpochMs,
              let startedAtUtcOffsetMin, (-720...840).contains(startedAtUtcOffsetMin) else {
            return nil
        }
        return Date(timeIntervalSince1970: Double(startedAtEpochMs) / 1_000)
    }
}

/// 下载进度（单趟尝试内，receivedBytes 单调递增；重试时 attempt 递增并重新计数）。
public struct BuzzLinkDownloadProgress: Sendable, Equatable {
    public var fileID: String
    /// 当前第几趟尝试（从 1 开始）
    public var attempt: Int
    public var receivedBytes: Int
    public var totalBytes: Int

    public init(fileID: String, attempt: Int, receivedBytes: Int, totalBytes: Int) {
        self.fileID = fileID
        self.attempt = attempt
        self.receivedBytes = receivedBytes
        self.totalBytes = totalBytes
    }
}

/// 下载验收结果（§6.3：三处 CRC 全等后的完整文件）。
public struct BuzzLinkDownloadResult: Sendable, Equatable {
    public var fileID: String
    public var data: Data
    public var size: Int
    /// 本地计算的整文件 CRC-16（与 BEGIN/END 携带值全等）
    public var crc16: UInt16

    public init(fileID: String, data: Data, size: Int, crc16: UInt16) {
        self.fileID = fileID
        self.data = data
        self.size = size
        self.crc16 = crc16
    }
}

// MARK: - 用药提醒协议模型（BUZZLINK.md §8.8，v0.6）

/// MED_STATE_RESP（0x61）状态快照
public struct BuzzLinkMedicationState: Equatable, Sendable {
    public var storeEpoch: UInt32
    public var planVersion: UInt32
    public var planDigest: String
    public var timeValid: Bool
    public var timeSuspect: Bool
    public var localDate: String
    public var localTime: String
    public var slotCount: UInt32
    public var bufferedCount: UInt32
    public var todayCount: UInt32
    public var unsavedCount: UInt32
    public var maxSeq: UInt32
    public var ackedSeq: UInt32
    public var oldestSeq: UInt32
    public var dropped: UInt32

    public init(
        storeEpoch: UInt32,
        planVersion: UInt32,
        planDigest: String,
        timeValid: Bool,
        timeSuspect: Bool,
        localDate: String,
        localTime: String,
        slotCount: UInt32,
        bufferedCount: UInt32,
        todayCount: UInt32,
        unsavedCount: UInt32,
        maxSeq: UInt32,
        ackedSeq: UInt32,
        oldestSeq: UInt32,
        dropped: UInt32
    ) {
        self.storeEpoch = storeEpoch
        self.planVersion = planVersion
        self.planDigest = planDigest
        self.timeValid = timeValid
        self.timeSuspect = timeSuspect
        self.localDate = localDate
        self.localTime = localTime
        self.slotCount = slotCount
        self.bufferedCount = bufferedCount
        self.todayCount = todayCount
        self.unsavedCount = unsavedCount
        self.maxSeq = maxSeq
        self.ackedSeq = ackedSeq
        self.oldestSeq = oldestSeq
        self.dropped = dropped
    }
}

/// MED_PLAN_SET_RESP（0x63）成功结果
public struct BuzzLinkMedicationPlanSetResult: Equatable, Sendable {
    public var planVersion: UInt32
    public var planDigest: String

    public init(planVersion: UInt32, planDigest: String) {
        self.planVersion = planVersion
        self.planDigest = planDigest
    }
}

/// MED_PLAN_GET_RESP（0x6B）设备当前计划
public struct BuzzLinkMedicationPlanSnapshot: Equatable, Sendable {
    public var planVersion: UInt32
    public var planDigest: String
    public var slots: [BuzzLinkMedicationSlot]

    public init(planVersion: UInt32, planDigest: String, slots: [BuzzLinkMedicationSlot]) {
        self.planVersion = planVersion
        self.planDigest = planDigest
        self.slots = slots
    }
}

/// MED_EVENTS_RESP（0x65）事件页
public struct BuzzLinkMedicationEventsPage: Equatable, Sendable {
    public var storeEpoch: UInt32
    public var maxSeq: UInt32
    public var oldestSeq: UInt32
    public var nextSinceSeq: UInt32
    public var dropped: UInt32
    public var events: [BuzzLinkMedicationEvent]

    public init(
        storeEpoch: UInt32,
        maxSeq: UInt32,
        oldestSeq: UInt32,
        nextSinceSeq: UInt32,
        dropped: UInt32,
        events: [BuzzLinkMedicationEvent]
    ) {
        self.storeEpoch = storeEpoch
        self.maxSeq = maxSeq
        self.oldestSeq = oldestSeq
        self.nextSinceSeq = nextSinceSeq
        self.dropped = dropped
        self.events = events
    }
}

/// MED_EVENT_PUT_RESP（0x69）成功结果（胜者记录与请求顺序一一对应）
public struct BuzzLinkMedicationPutResult: Equatable, Sendable {
    public var events: [BuzzLinkMedicationEvent]
    public var maxSeq: UInt32
    public var storeEpoch: UInt32

    public init(events: [BuzzLinkMedicationEvent], maxSeq: UInt32, storeEpoch: UInt32) {
        self.events = events
        self.maxSeq = maxSeq
        self.storeEpoch = storeEpoch
    }
}
