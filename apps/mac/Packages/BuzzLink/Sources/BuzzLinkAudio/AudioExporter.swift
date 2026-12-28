import AVFoundation
import Foundation

/// 音频导出（详情操作行；T6 Phase C）：m4a/ogg 直拷，wav 解码 m4a → LPCM 写 RIFF 头。
public enum AudioExporter {

    public enum ExportError: Error, LocalizedError, Sendable {
        case sourceUnreadable
        case decodeFailed(String)
        case writeFailed(String)

        public var errorDescription: String? {
            switch self {
            case .sourceUnreadable: "源文件不可读"
            case .decodeFailed(let message): "解码失败：\(message)"
            case .writeFailed(let message): "写入失败：\(message)"
            }
        }
    }

    /// 导出执行（覆盖 destination）。
    /// - Parameters:
    ///   - format: "m4a"（直拷）/ "ogg"（原件直拷）/ "wav"（解码重封装）
    public static func export(sourceDirectory: URL, format: String, destination: URL) async throws {
        switch format {
        case "m4a", "ogg":
            let source = sourceDirectory.appendingPathComponent("audio.\(format)")
            guard FileManager.default.fileExists(atPath: source.path) else { throw ExportError.sourceUnreadable }
            if FileManager.default.fileExists(atPath: destination.path) {
                try FileManager.default.removeItem(at: destination)
            }
            try FileManager.default.copyItem(at: source, to: destination)
        case "wav":
            let source = sourceDirectory.appendingPathComponent("audio.m4a")
            guard FileManager.default.fileExists(atPath: source.path) else { throw ExportError.sourceUnreadable }
            try await writeWAV(m4aURL: source, destination: destination)
        default:
            throw ExportError.writeFailed("不支持的格式：\(format)")
        }
    }

    // MARK: - 私有：m4a → WAV

    private static func writeWAV(m4aURL: URL, destination: URL) async throws {
        let asset = AVURLAsset(url: m4aURL)
        let tracks = try await asset.loadTracks(withMediaType: .audio)
        guard let track = tracks.first else { throw ExportError.sourceUnreadable }

        // 音频采样率/声道数必须取自 ASBD：AVAssetTrack.nominalFrameRate 对 AAC 是每秒帧数（如 46.875），
        // 误作采样率会把 AVSampleRateKey 传成 46 Hz 并让 AVAssetReaderTrackOutput 抛 NSInvalidArgumentException。
        let formatDescriptions = try await track.load(.formatDescriptions)
        guard let formatDescription = formatDescriptions.first,
              let asbd = CMAudioFormatDescriptionGetStreamBasicDescription(formatDescription)?.pointee else {
            throw ExportError.decodeFailed("缺少音频格式描述")
        }
        let outRate = Int(asbd.mSampleRate.rounded())
        let outChannels = Int(asbd.mChannelsPerFrame)
        // AVAssetReaderTrackOutput 要求采样率在 8000...192000 Hz，越界会在 init 抛 ObjC 异常而非 Swift Error
        guard asbd.mSampleRate.isFinite, outRate >= 8_000, outRate <= 192_000,
              outChannels >= 1, outChannels <= 32 else {
            throw ExportError.decodeFailed("音频参数超出 WAV 导出范围：\(asbd.mSampleRate) Hz, \(outChannels) 声道")
        }
        let bytesPerFrame = 2 * outChannels

        let reader = try AVAssetReader(asset: asset)
        let output = AVAssetReaderTrackOutput(track: track, outputSettings: [
            AVFormatIDKey: kAudioFormatLinearPCM,
            AVSampleRateKey: outRate,
            AVNumberOfChannelsKey: outChannels,
            AVLinearPCMBitDepthKey: 16,
            AVLinearPCMIsFloatKey: false,
            AVLinearPCMIsBigEndianKey: false
        ])
        reader.add(output)
        guard reader.startReading() else {
            throw ExportError.decodeFailed(reader.error?.localizedDescription ?? "startReading 失败")
        }

        func makeHeader(dataBytes: UInt32) -> Data {
            var header = Data()
            func appendLE32(_ value: UInt32) {
                header.append(UInt8(value & 0xFF)); header.append(UInt8((value >> 8) & 0xFF))
                header.append(UInt8((value >> 16) & 0xFF)); header.append(UInt8((value >> 24) & 0xFF))
            }
            func appendLE16(_ value: UInt16) {
                header.append(UInt8(value & 0xFF)); header.append(UInt8((value >> 8) & 0xFF))
            }
            header.append(contentsOf: "RIFF".utf8)
            appendLE32(36 + dataBytes)
            header.append(contentsOf: "WAVE".utf8)
            header.append(contentsOf: "fmt ".utf8)
            appendLE32(16)
            appendLE16(1)
            appendLE16(UInt16(outChannels))
            appendLE32(UInt32(outRate))
            appendLE32(UInt32(outRate * bytesPerFrame))
            appendLE16(UInt16(bytesPerFrame))
            appendLE16(16)
            header.append(contentsOf: "data".utf8)
            appendLE32(dataBytes)
            return header
        }

        // 先流式写同目录临时文件，成功后再替换 destination；失败不破坏已有导出文件，也不在大数组上反复拼接。
        let tempURL = destination.deletingLastPathComponent()
            .appendingPathComponent(".audio-export-\(UUID().uuidString).tmp")
        FileManager.default.createFile(atPath: tempURL.path, contents: nil)
        var tempHandle: FileHandle? = try FileHandle(forWritingTo: tempURL)
        var handleClosed = false
        defer {
            if !handleClosed { try? tempHandle?.close() }
            try? FileManager.default.removeItem(at: tempURL)
        }

        do {
            guard let handle = tempHandle else { throw ExportError.writeFailed("无法创建临时导出文件") }
            try handle.write(contentsOf: makeHeader(dataBytes: 0))
            var pcmBytes: UInt64 = 0
            while let sampleBuffer = autoreleasepool(invoking: { output.copyNextSampleBuffer() }) {
                guard let blockBuffer = CMSampleBufferGetDataBuffer(sampleBuffer) else { continue }
                let length = CMBlockBufferGetDataLength(blockBuffer)
                var chunk = Data(count: length)
                chunk.withUnsafeMutableBytes { raw in
                    if let base = raw.baseAddress {
                        CMBlockBufferCopyDataBytes(blockBuffer, atOffset: 0, dataLength: length, destination: base)
                    }
                }
                try handle.write(contentsOf: chunk)
                pcmBytes += UInt64(length)
            }
            if reader.status == .failed {
                throw ExportError.decodeFailed(reader.error?.localizedDescription ?? "读取中断")
            }
            guard pcmBytes <= UInt64(UInt32.max - 36) else {
                throw ExportError.writeFailed("音频时长超出 WAV 单块 4GB 上限")
            }
            try handle.seek(toOffset: 0)
            try handle.write(contentsOf: makeHeader(dataBytes: UInt32(pcmBytes)))
            try handle.close()
            handleClosed = true

            if FileManager.default.fileExists(atPath: destination.path) {
                try FileManager.default.removeItem(at: destination)
            }
            try FileManager.default.moveItem(at: tempURL, to: destination)
        } catch let error as ExportError {
            throw error
        } catch {
            throw ExportError.writeFailed(error.localizedDescription)
        }
    }
}
