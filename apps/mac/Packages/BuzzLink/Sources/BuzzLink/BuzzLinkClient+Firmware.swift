import BuzzLinkCore
import Foundation

private struct FirmwareBeginJSON: Encodable {
    let boardId: String
    let version: String
    let build: UInt32
    let partitionSchema: String
    let size: UInt32
    let sha256: String
    let allowSameBuild: Bool
}

private struct FirmwareErrorJSON: Decodable {
    let code: Int
    let message: String
}

extension BuzzLinkClient {
    public func getFirmwareStatus() async throws -> BuzzLinkFirmwareStatus {
        let response = try await firmwareCommand(timeout: commandTimeout) { session in
            BuzzLinkFrame(type: BuzzLinkFrameType.fwStatusReq.rawValue,
                          session: session, channel: BuzzLinkChannel.control.rawValue)
        }
        try requireFirmwareResponse(response, type: .fwStatusResp)
        let payload: BuzzLinkFirmwareStatus = try decodeFirmwareJSON(BuzzLinkFirmwareStatus.self, from: response.payload, context: "FW_STATUS")
        if payload.status == "error" {
            throw BuzzLinkError.mapErrorCode(payload.code ?? 4_999, message: payload.message ?? "unknown")
        }
        guard payload.status == "ok" else {
            throw BuzzLinkError.protocolViolation("FW_STATUS status=\(payload.status)")
        }
        return payload
    }

    public func beginFirmwareUpdate(_ image: FirmwareImageManifest,
                                    allowSameBuild: Bool = false) async throws -> BuzzLinkFirmwareResponse {
        guard image.hasValidSHA256, !image.boardId.isEmpty, image.size > 0 else {
            throw BuzzLinkError.invalidParameters
        }
        let request = FirmwareBeginJSON(boardId: image.boardId, version: image.version,
                                        build: image.build, partitionSchema: image.partitionSchema,
                                        size: image.size, sha256: image.sha256,
                                        allowSameBuild: allowSameBuild)
        let response = try await firmwareCommand(timeout: 15) { session in
            BuzzLinkFrame(type: BuzzLinkFrameType.fwBeginReq.rawValue, session: session,
                          channel: BuzzLinkChannel.control.rawValue,
                          payload: try JSONEncoder().encode(request))
        }
        try requireFirmwareResponse(response, type: .fwBeginResp)
        let payload: BuzzLinkFirmwareResponse = try decodeFirmwareJSON(BuzzLinkFirmwareResponse.self, from: response.payload, context: "FW_BEGIN")
        try requireFirmwareOK(payload, context: "FW_BEGIN")
        guard let next = payload.nextOffset, next <= image.size,
              let chunkSize = payload.chunkSize, (1...224).contains(chunkSize) else {
            throw BuzzLinkError.protocolViolation("FW_BEGIN 返回了非法续传位置或块长")
        }
        return payload
    }

    public func writeFirmwareChunk(offset: UInt32, data: Data) async throws -> UInt32 {
        guard (1...224).contains(data.count) else {
            throw BuzzLinkError.invalidParameters
        }
        var payload = Data(capacity: data.count + 4)
        payload.append(UInt8(offset & 0xFF))
        payload.append(UInt8((offset >> 8) & 0xFF))
        payload.append(UInt8((offset >> 16) & 0xFF))
        payload.append(UInt8((offset >> 24) & 0xFF))
        payload.append(data)
        let response = try await firmwareCommand(timeout: 10) { session in
            BuzzLinkFrame(type: BuzzLinkFrameType.fwChunkReq.rawValue, session: session,
                          channel: BuzzLinkChannel.firmware.rawValue, payload: payload)
        }
        try requireFirmwareResponse(response, type: .fwChunkResp)
        guard response.payload.count == 5 else {
            throw BuzzLinkError.protocolViolation("FW_CHUNK_RESP 应为 5B，实际 \(response.payload.count)")
        }
        let bytes = [UInt8](response.payload)
        guard bytes[0] == BuzzLinkStatus.ok.rawValue else {
            throw BuzzLinkError.mapStatus(BuzzLinkStatus(rawValue: bytes[0]) ?? .internalError)
        }
        return UInt32(bytes[1]) | UInt32(bytes[2]) << 8 | UInt32(bytes[3]) << 16 | UInt32(bytes[4]) << 24
    }

    public func endFirmwareUpdate() async throws -> BuzzLinkFirmwareResponse {
        let response = try await firmwareCommand(timeout: 30) { session in
            BuzzLinkFrame(type: BuzzLinkFrameType.fwEndReq.rawValue,
                          session: session, channel: BuzzLinkChannel.control.rawValue)
        }
        try requireFirmwareResponse(response, type: .fwEndResp)
        let payload: BuzzLinkFirmwareResponse = try decodeFirmwareJSON(BuzzLinkFirmwareResponse.self, from: response.payload, context: "FW_END")
        try requireFirmwareOK(payload, context: "FW_END")
        guard payload.state == "ready" else {
            throw BuzzLinkError.protocolViolation("FW_END 未进入 ready")
        }
        return payload
    }

    public func applyFirmwareUpdate() async throws -> BuzzLinkFirmwareResponse {
        let response = try await firmwareCommand(timeout: commandTimeout) { session in
            BuzzLinkFrame(type: BuzzLinkFrameType.fwApplyReq.rawValue,
                          session: session, channel: BuzzLinkChannel.control.rawValue)
        }
        try requireFirmwareResponse(response, type: .fwApplyResp)
        let payload: BuzzLinkFirmwareResponse = try decodeFirmwareJSON(BuzzLinkFirmwareResponse.self, from: response.payload, context: "FW_APPLY")
        try requireFirmwareOK(payload, context: "FW_APPLY")
        guard payload.state == "pendingVerify", payload.bootSlot != nil else {
            throw BuzzLinkError.protocolViolation("FW_APPLY 未返回待验证启动槽")
        }
        return payload
    }

    public func abortFirmwareUpdate() async throws {
        let response = try await firmwareCommand(timeout: commandTimeout) { session in
            BuzzLinkFrame(type: BuzzLinkFrameType.fwAbort.rawValue,
                          session: session, channel: BuzzLinkChannel.control.rawValue)
        }
        try requireFirmwareResponse(response, type: .fwAbortResp)
        let payload: BuzzLinkFirmwareResponse = try decodeFirmwareJSON(BuzzLinkFirmwareResponse.self, from: response.payload, context: "FW_ABORT")
        try requireFirmwareOK(payload, context: "FW_ABORT")
    }

    private func requireFirmwareResponse(_ frame: BuzzLinkFrame,
                                         type: BuzzLinkFrameType) throws {
        if frame.type == BuzzLinkFrameType.error.rawValue {
            let error = try decodeFirmwareJSON(FirmwareErrorJSON.self, from: frame.payload, context: "ERROR")
            throw BuzzLinkError.mapErrorCode(error.code, message: error.message)
        }
        guard frame.type == type.rawValue else {
            throw BuzzLinkError.protocolViolation("期望 \(type)，实际 type=0x\(String(frame.type, radix: 16))")
        }
    }

    private func requireFirmwareOK(_ payload: BuzzLinkFirmwareResponse, context: String) throws {
        if payload.status == "error" {
            throw BuzzLinkError.mapErrorCode(payload.code ?? 4_999, message: payload.message ?? "unknown")
        }
        guard payload.status == "ok" else {
            throw BuzzLinkError.protocolViolation("\(context) status=\(payload.status)")
        }
    }

    private func decodeFirmwareJSON<T: Decodable>(_ type: T.Type, from data: Data,
                                                  context: String) throws -> T {
        do {
            return try JSONDecoder().decode(type, from: data)
        } catch {
            throw BuzzLinkError.protocolViolation("\(context) JSON 解析失败：\(error.localizedDescription)")
        }
    }
}
