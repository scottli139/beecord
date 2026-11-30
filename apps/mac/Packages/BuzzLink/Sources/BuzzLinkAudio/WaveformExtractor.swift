import Accelerate
import AVFoundation
import Foundation

/// 波形峰值提取：AVAssetReader 流式读取 m4a，构建 10ms min/max 基线与多级金字塔。
/// 旧 `peaks(m4aURL:columnCount:)` 接口保持 600 列语义，新调用方可直接读取 `pyramid`。
public enum WaveformExtractor {

    public struct Column: Codable, Sendable, Equatable {
        public var min: Float
        public var max: Float

        public init(min: Float, max: Float) {
            self.min = min
            self.max = max
        }
    }

    public enum ExtractionError: Error, LocalizedError, Sendable {
        case noAudioTrack
        case readerFailed(String)

        public var errorDescription: String? {
            switch self {
            case .noAudioTrack: "m4a 不含音频轨"
            case .readerFailed(let message): "波形读取失败：\(message)"
            }
        }
    }

    public static func peaks(m4aURL: URL, columnCount: Int = 600) async throws -> [Column] {
        try await pyramid(m4aURL: m4aURL).legacyColumns(columnCount: columnCount)
    }

    public static func pyramid(m4aURL: URL) async throws -> WaveformPyramid {
        try Task.checkCancellation()
        let attributes = try FileManager.default.attributesOfItem(atPath: m4aURL.path)
        let size = attributes[.size] as? Int ?? 0
        let modifiedAt = (attributes[.modificationDate] as? Date)?.timeIntervalSince1970 ?? 0
        let cacheURL = m4aURL.deletingLastPathComponent().appendingPathComponent(WaveformPyramid.cacheFileName)
        let cacheAttributes = try? FileManager.default.attributesOfItem(atPath: cacheURL.path)
        let cacheSize = cacheAttributes?[.size] as? Int ?? 0
        if cacheSize > 0, cacheSize <= WaveformPyramid.maximumCacheBytes,
           let data = try? Data(contentsOf: cacheURL),
           let cached = WaveformPyramid.decode(from: data),
           cached.matches(sourceSize: size, sourceModifiedAt: modifiedAt) {
            try Task.checkCancellation()
            return cached
        }
        let pyramid = try await extract(
            m4aURL: m4aURL,
            sourceSize: size,
            sourceModifiedAt: modifiedAt
        )
        try Task.checkCancellation()
        let data = pyramid.encoded()
        try? data.write(to: cacheURL, options: .atomic)
        return pyramid
    }

    public static func invalidate(m4aURL: URL) {
        let directory = m4aURL.deletingLastPathComponent()
        try? FileManager.default.removeItem(at: directory.appendingPathComponent(WaveformPyramid.cacheFileName))
        try? FileManager.default.removeItem(at: directory.appendingPathComponent("waveform.json"))
    }

    private static func extract(
        m4aURL: URL,
        sourceSize: Int,
        sourceModifiedAt: TimeInterval
    ) async throws -> WaveformPyramid {
        let asset = AVURLAsset(url: m4aURL)
        let duration = try await asset.load(.duration).seconds
        let tracks = try await asset.loadTracks(withMediaType: .audio)
        guard let track = tracks.first else { throw ExtractionError.noAudioTrack }
        let sampleRate = 16_000
        let framesPerBucket = 160
        let frameCount = max(1, Int((duration * Double(sampleRate)).rounded()))

        let reader = try AVAssetReader(asset: asset)
        let output = AVAssetReaderTrackOutput(track: track, outputSettings: [
            AVFormatIDKey: kAudioFormatLinearPCM,
            AVSampleRateKey: sampleRate,
            AVNumberOfChannelsKey: 1,
            AVLinearPCMBitDepthKey: 32,
            AVLinearPCMIsFloatKey: true
        ])
        reader.add(output)
        guard reader.startReading() else {
            throw ExtractionError.readerFailed(reader.error?.localizedDescription ?? "startReading 失败")
        }

        var columns: [Column] = []
        let estimatedColumns = frameCount / framesPerBucket + (frameCount % framesPerBucket == 0 ? 0 : 1)
        columns.reserveCapacity(max(1, estimatedColumns))
        var bucketMin = Float.greatestFiniteMagnitude
        var bucketMax = -Float.greatestFiniteMagnitude
        var bucketFrames = 0
        var decodedFrameCount = 0

        do {
            while let sampleBuffer = autoreleasepool(invoking: { output.copyNextSampleBuffer() }) {
                try Task.checkCancellation()
                guard let blockBuffer = CMSampleBufferGetDataBuffer(sampleBuffer) else { continue }
                let byteCount = CMBlockBufferGetDataLength(blockBuffer)
                let frameCount = byteCount / MemoryLayout<Float>.size
                guard frameCount > 0 else { continue }
                decodedFrameCount += frameCount
                var data = [Float](repeating: 0, count: frameCount)
                data.withUnsafeMutableBytes { raw in
                    if let base = raw.baseAddress {
                        CMBlockBufferCopyDataBytes(blockBuffer, atOffset: 0, dataLength: byteCount, destination: base)
                    }
                }
                var index = 0
                while index < frameCount {
                    let take = min(framesPerBucket - bucketFrames, frameCount - index)
                    let slice = data[index..<(index + take)]
                    var sliceMin: Float = 0
                    var sliceMax: Float = 0
                    slice.withUnsafeBufferPointer { buffer in
                        vDSP_minv(buffer.baseAddress!, 1, &sliceMin, vDSP_Length(take))
                        vDSP_maxv(buffer.baseAddress!, 1, &sliceMax, vDSP_Length(take))
                    }
                    bucketMin = min(bucketMin, sliceMin)
                    bucketMax = max(bucketMax, sliceMax)
                    bucketFrames += take
                    index += take
                    if bucketFrames == framesPerBucket {
                        columns.append(Column(min: bucketMin, max: bucketMax))
                        bucketMin = .greatestFiniteMagnitude
                        bucketMax = -.greatestFiniteMagnitude
                        bucketFrames = 0
                    }
                }
            }
        } catch {
            reader.cancelReading()
            throw error
        }

        if reader.status == .failed {
            throw ExtractionError.readerFailed(reader.error?.localizedDescription ?? "读取中断")
        }
        if bucketFrames > 0 {
            columns.append(Column(min: bucketMin, max: bucketMax))
        }
        if columns.isEmpty {
            columns.append(Column(min: 0, max: 0))
        }
        let actualFrameCount = max(1, decodedFrameCount)
        return WaveformPyramid(
            sampleRate: sampleRate,
            framesPerBucket: framesPerBucket,
            frameCount: actualFrameCount,
            duration: Double(actualFrameCount) / Double(sampleRate),
            levels: WaveformPyramid.makeLevels(base: columns, framesPerBucket: framesPerBucket),
            sourceSize: sourceSize,
            sourceModifiedAt: sourceModifiedAt
        )
    }
}
