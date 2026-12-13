import BuzzLinkCore
import CryptoKit
import Foundation

struct SimFirmwareSession: Equatable, Sendable {
    var image: FirmwareImageManifest
    var data: Data
    var targetSlot: String
    var verified: Bool
    var previousVersion: String
    var previousBuild: UInt32
    var previousActiveSlot: String?
}

private struct SimFirmwareBeginRequest: Decodable {
    let boardId: String
    let version: String
    let build: UInt32
    let partitionSchema: String
    let size: UInt32
    let sha256: String
    let allowSameBuild: Bool?
}

extension SimEngine {
    private var boardId: String { profile.boardId ?? "beecord-sim" }
    private var build: UInt32 { profile.fwBuild ?? 100 }
    private var schema: String { profile.partitionSchema ?? "sim-v1" }

    mutating func firmwareStatus(_ frame: BuzzLinkFrame) -> [SimOutboundFrame] {
        let ota = profile.ota ?? BuzzLinkOTACapability(
            supported: false, state: "unsupported", activeSlot: "factory"
        )
        return emitJSON(BuzzLinkFirmwareStatus.self,
                        value: BuzzLinkFirmwareStatus(
                            status: "ok", boardId: boardId, fwVersion: profile.fwVersion,
                            fwBuild: build, partitionSchema: schema, ota: ota
                        ), type: .fwStatusResp, session: frame.session)
    }

    mutating func firmwareBegin(_ frame: BuzzLinkFrame) -> [SimOutboundFrame] {
        guard let request = try? JSONDecoder().decode(SimFirmwareBeginRequest.self, from: frame.payload) else {
            return firmwareError(.fwBeginResp, session: frame.session, code: 4000, message: "bad_request")
        }
        guard profile.ota?.supported == true else {
            return firmwareError(.fwBeginResp, session: frame.session, code: 4003, message: "unsupported")
        }
        guard request.boardId == boardId else {
            return firmwareError(.fwBeginResp, session: frame.session, code: 4401, message: "wrong_board")
        }
        guard request.partitionSchema == schema else {
            return firmwareError(.fwBeginResp, session: frame.session, code: 4402, message: "bad_layout")
        }
        guard activeStream == nil else {
            return firmwareError(.fwBeginResp, session: frame.session, code: 4009, message: "busy")
        }
        guard profile.isCharging || profile.battery >= 50 else {
            return firmwareError(.fwBeginResp, session: frame.session, code: 4404, message: "low_battery")
        }
        guard request.build > build || (request.build == build && request.allowSameBuild == true) else {
            return firmwareError(.fwBeginResp, session: frame.session, code: 4409, message: "version_rejected")
        }
        let image = FirmwareImageManifest(
            boardId: request.boardId, version: request.version, build: request.build,
            partitionSchema: request.partitionSchema, size: request.size, sha256: request.sha256,
            urls: [], minimumAppBuild: 0
        )
        guard image.hasValidSHA256, request.size > 0, request.size <= 4 * 1024 * 1024 else {
            return firmwareError(.fwBeginResp, session: frame.session, code: 4403, message: "invalid_image")
        }
        if let session = firmwareSession {
            guard session.image == image else {
                return firmwareError(.fwBeginResp, session: frame.session, code: 4009, message: "busy")
            }
            return emitJSON(BuzzLinkFirmwareResponse.self,
                            value: BuzzLinkFirmwareResponse(
                                status: "ok", state: session.verified ? "ready" : "receiving",
                                targetSlot: session.targetSlot, nextOffset: UInt32(session.data.count),
                                chunkSize: 224
                            ), type: .fwBeginResp, session: frame.session)
        }
        let target = profile.ota?.activeSlot == "ota_0" ? "ota_1" : "ota_0"
        firmwareSession = SimFirmwareSession(
            image: image, data: Data(), targetSlot: target, verified: false,
            previousVersion: profile.fwVersion, previousBuild: build,
            previousActiveSlot: profile.ota?.activeSlot
        )
        profile.ota?.state = "receiving"
        profile.ota?.targetSlot = target
        profile.ota?.nextOffset = 0
        profile.ota?.lastError = nil
        return emitJSON(BuzzLinkFirmwareResponse.self,
                        value: BuzzLinkFirmwareResponse(
                            status: "ok", state: "receiving", targetSlot: target,
                            nextOffset: 0, chunkSize: 224
                        ), type: .fwBeginResp, session: frame.session)
    }

    mutating func firmwareChunk(_ frame: BuzzLinkFrame) -> [SimOutboundFrame] {
        guard frame.payload.count >= 5, var session = firmwareSession, !session.verified else {
            return firmwareChunkResponse(session: frame.session, status: .badRequest,
                                         nextOffset: UInt32(firmwareSession?.data.count ?? 0))
        }
        let bytes = [UInt8](frame.payload)
        let offset = UInt32(bytes[0]) | UInt32(bytes[1]) << 8 | UInt32(bytes[2]) << 16 | UInt32(bytes[3]) << 24
        let chunk = frame.payload.dropFirst(4)
        let end = offset + UInt32(chunk.count)
        guard !chunk.isEmpty, chunk.count <= 224 else {
            return firmwareChunkResponse(session: frame.session, status: .badRequest,
                                         nextOffset: UInt32(session.data.count))
        }
        if end <= session.data.count {
            return firmwareChunkResponse(session: frame.session, status: .ok,
                                         nextOffset: UInt32(session.data.count))
        }
        guard offset == session.data.count, end <= session.image.size else {
            return firmwareChunkResponse(session: frame.session, status: .badRequest,
                                         nextOffset: UInt32(session.data.count))
        }
        session.data.append(chunk)
        firmwareSession = session
        profile.ota?.state = "receiving"
        profile.ota?.nextOffset = UInt32(session.data.count)
        return firmwareChunkResponse(session: frame.session, status: .ok,
                                     nextOffset: UInt32(session.data.count))
    }

    mutating func firmwareEnd(_ frame: BuzzLinkFrame) -> [SimOutboundFrame] {
        guard frame.payload.isEmpty, var session = firmwareSession else {
            return firmwareError(.fwEndResp, session: frame.session, code: 4405, message: "invalid_state")
        }
        guard UInt32(session.data.count) == session.image.size else {
            return firmwareError(.fwEndResp, session: frame.session, code: 4405, message: "invalid_state")
        }
        let digest = SHA256.hash(data: session.data).map { String(format: "%02x", $0) }.joined()
        guard digest == session.image.sha256 else {
            profile.ota?.state = "error"
            profile.ota?.lastError = "hash_mismatch"
            return firmwareError(.fwEndResp, session: frame.session, code: 4406, message: "hash_mismatch")
        }
        guard !faults.firmwareSignatureInvalid else {
            profile.ota?.state = "error"
            profile.ota?.lastError = "signature_invalid"
            return firmwareError(.fwEndResp, session: frame.session, code: 4407, message: "signature_invalid")
        }
        session.verified = true
        firmwareSession = session
        profile.ota?.state = "ready"
        return emitJSON(BuzzLinkFirmwareResponse.self,
                        value: BuzzLinkFirmwareResponse(
                            status: "ok", state: "ready", size: session.image.size,
                            sha256: session.image.sha256
                        ), type: .fwEndResp, session: frame.session)
    }

    mutating func firmwareApply(_ frame: BuzzLinkFrame) -> [SimOutboundFrame] {
        guard frame.payload.isEmpty, let session = firmwareSession, session.verified else {
            return firmwareError(.fwApplyResp, session: frame.session, code: 4408, message: "not_ready")
        }
        profile.fwVersion = session.image.version
        profile.fwBuild = session.image.build
        profile.ota?.state = "pendingVerify"
        profile.ota?.activeSlot = session.targetSlot
        profile.ota?.nextOffset = 0
        let response = BuzzLinkFirmwareResponse(
            status: "ok", state: "pendingVerify", bootSlot: session.targetSlot
        )
        if let outcome = faults.firmwareAutoHealthResult {
            completeFirmwareHealthCheck(passed: outcome)
        }
        return emitJSON(BuzzLinkFirmwareResponse.self, value: response,
                        type: .fwApplyResp, session: frame.session)
    }

    mutating func firmwareAbort(_ frame: BuzzLinkFrame) -> [SimOutboundFrame] {
        guard profile.ota?.state != "pendingVerify" else {
            return firmwareError(.fwAbortResp, session: frame.session, code: 4405, message: "invalid_state")
        }
        firmwareSession = nil
        profile.ota?.state = "idle"
        profile.ota?.targetSlot = nil
        profile.ota?.nextOffset = 0
        profile.ota?.lastError = nil
        return emitJSON(BuzzLinkFirmwareResponse.self,
                        value: BuzzLinkFirmwareResponse(status: "ok", state: "idle"),
                        type: .fwAbortResp, session: frame.session)
    }

    mutating func firmwarePause() {
        if firmwareSession?.verified == false, profile.ota?.state != "pendingVerify" {
            profile.ota?.state = "paused"
        }
    }

    public mutating func completeFirmwareHealthCheck(passed: Bool) {
        guard let session = firmwareSession, profile.ota?.state == "pendingVerify" else { return }
        if passed {
            profile.ota?.state = "idle"
            profile.ota?.targetSlot = nil
            profile.ota?.lastError = nil
        } else {
            profile.fwVersion = session.previousVersion
            profile.fwBuild = session.previousBuild
            profile.ota?.activeSlot = session.previousActiveSlot
            profile.ota?.state = "rolledBack"
            profile.ota?.targetSlot = nil
            profile.ota?.lastError = "self_test"
        }
        firmwareSession = nil
    }

    private mutating func firmwareError(_ type: BuzzLinkFrameType, session: UInt8,
                               code: Int, message: String) -> [SimOutboundFrame] {
        emitJSON(BuzzLinkFirmwareResponse.self,
                 value: BuzzLinkFirmwareResponse(
                    status: "error", state: profile.ota?.state ?? "unsupported",
                    nextOffset: UInt32(firmwareSession?.data.count ?? 0), code: code, message: message
                 ), type: type, session: session)
    }

    private mutating func firmwareChunkResponse(session: UInt8, status: BuzzLinkStatus,
                                       nextOffset: UInt32) -> [SimOutboundFrame] {
        var payload = Data([status.rawValue])
        payload.append(contentsOf: [UInt8(nextOffset & 0xFF), UInt8((nextOffset >> 8) & 0xFF),
                                    UInt8((nextOffset >> 16) & 0xFF), UInt8((nextOffset >> 24) & 0xFF)])
        return emit([SimOutboundFrame(frame: BuzzLinkFrame(
            type: BuzzLinkFrameType.fwChunkResp.rawValue, session: session,
            channel: BuzzLinkChannel.firmware.rawValue, payload: payload
        ))])
    }
}
