import Foundation

public struct WaveformPyramid: Sendable, Equatable {
    public struct Level: Sendable, Equatable {
        public let bucketFrames: Int
        public let columns: [WaveformExtractor.Column]
    }

    public static let cacheFileName = "waveform-pyramid-v1.bin"
    public static let cacheVersion: UInt32 = 1
    public static let detailColumnDuration: Double = 0.02
    public static let maximumOverviewColumns = 512
    public static let maximumCacheBytes = 64 * 1_024 * 1_024

    private static let magic = Array("BWAVE001".utf8)

    public let sampleRate: Int
    public let framesPerBucket: Int
    public let frameCount: Int
    public let duration: Double
    public let levels: [Level]

    let sourceSize: Int
    let sourceModifiedAt: TimeInterval

    init(
        sampleRate: Int,
        framesPerBucket: Int,
        frameCount: Int,
        duration: Double,
        levels: [Level],
        sourceSize: Int,
        sourceModifiedAt: TimeInterval
    ) {
        self.sampleRate = sampleRate
        self.framesPerBucket = framesPerBucket
        self.frameCount = frameCount
        self.duration = duration
        self.levels = levels
        self.sourceSize = sourceSize
        self.sourceModifiedAt = sourceModifiedAt
    }

    public var baseColumns: [WaveformExtractor.Column] {
        levels.first?.columns ?? []
    }

    public var cacheKey: String {
        "\(sourceSize)-\(sourceModifiedAt)-\(frameCount)-\(duration)"
    }

    public func fixedTimeColumns(stepDuration: Double = detailColumnDuration) -> [WaveformExtractor.Column] {
        let source = baseColumns
        guard duration > 0, sampleRate > 0, framesPerBucket > 0,
              stepDuration.isFinite, stepDuration > 0, !source.isEmpty else { return [] }
        let requestedCount = ceil(duration / stepDuration)
        guard requestedCount.isFinite, requestedCount > 0, requestedCount <= Double(Int.max) else { return [] }
        let sourceBucketDuration = Double(framesPerBucket) / Double(sampleRate)
        let resultCount = Int(requestedCount)
        var result: [WaveformExtractor.Column] = []
        result.reserveCapacity(resultCount)
        for index in 0..<resultCount {
            let startTime = Double(index) * stepDuration
            let endTime = min(startTime + stepDuration, duration)
            var start = Int(floor(startTime / sourceBucketDuration))
            var end = Int(ceil(endTime / sourceBucketDuration))
            start = min(max(start, 0), source.count - 1)
            end = min(max(end, start + 1), source.count)
            var lo = Float.greatestFiniteMagnitude
            var hi = -Float.greatestFiniteMagnitude
            for cursor in start..<end {
                lo = min(lo, source[cursor].min)
                hi = max(hi, source[cursor].max)
            }
            result.append(.init(min: lo, max: hi))
        }
        return result
    }

    public func columns(timeRange: ClosedRange<Double>, targetCount: Int) -> [WaveformExtractor.Column] {
        guard targetCount > 0, !levels.isEmpty,
              timeRange.lowerBound.isFinite, timeRange.upperBound.isFinite else { return [] }
        let lower = min(max(min(timeRange.lowerBound, timeRange.upperBound), 0), duration)
        let upper = min(max(max(timeRange.lowerBound, timeRange.upperBound), lower), duration)
        guard upper > lower else {
            return Array(repeating: .init(min: 0, max: 0), count: targetCount)
        }

        let bucketSpan = (upper - lower) / Double(targetCount)
        let level = levels.last { Double($0.bucketFrames) / Double(sampleRate) <= bucketSpan } ?? levels[0]
        let bucketDuration = Double(level.bucketFrames) / Double(sampleRate)
        let columns = level.columns
        var result: [WaveformExtractor.Column] = []
        result.reserveCapacity(targetCount)

        for index in 0..<targetCount {
            let startTime = lower + bucketSpan * Double(index)
            let endTime = index == targetCount - 1 ? upper : lower + bucketSpan * Double(index + 1)
            var start = Int(floor(startTime / bucketDuration))
            var end = Int(ceil(endTime / bucketDuration))
            start = min(max(start, 0), columns.count - 1)
            end = min(max(end, start + 1), columns.count)
            var lo = Float.greatestFiniteMagnitude
            var hi = -Float.greatestFiniteMagnitude
            for cursor in start..<end {
                lo = min(lo, columns[cursor].min)
                hi = max(hi, columns[cursor].max)
            }
            result.append(.init(min: lo, max: hi))
        }
        return result
    }

    /// 请求列数超过 10ms 基线可分桶数时，不足部分补零；默认 600 列保持历史行为。
    public func legacyColumns(columnCount: Int) -> [WaveformExtractor.Column] {
        guard columnCount > 0 else { return [] }
        let count = min(columnCount, baseColumns.count)
        guard count > 0 else { return Array(repeating: .init(min: 0, max: 0), count: columnCount) }
        let columns = baseColumns.count > count
            ? columns(timeRange: 0...duration, targetCount: count)
            : Array(baseColumns.prefix(count))
        return columns + Array(repeating: .init(min: 0, max: 0), count: columnCount - count)
    }

    func matches(sourceSize: Int, sourceModifiedAt: TimeInterval) -> Bool {
        self.sourceSize == sourceSize && self.sourceModifiedAt == sourceModifiedAt
    }

    static func makeLevels(base: [WaveformExtractor.Column], framesPerBucket: Int) -> [Level] {
        let columns = base.isEmpty ? [.init(min: 0, max: 0)] : base
        var levels = [Level(bucketFrames: framesPerBucket, columns: columns)]
        while let last = levels.last, last.columns.count > maximumOverviewColumns {
            var next: [WaveformExtractor.Column] = []
            next.reserveCapacity((last.columns.count + 1) / 2)
            var index = 0
            while index < last.columns.count {
                let first = last.columns[index]
                if index + 1 < last.columns.count {
                    let second = last.columns[index + 1]
                    next.append(.init(min: min(first.min, second.min), max: max(first.max, second.max)))
                } else {
                    next.append(first)
                }
                index += 2
            }
            levels.append(Level(bucketFrames: last.bucketFrames * 2, columns: next))
        }
        return levels
    }

    func encoded() -> Data {
        var writer = BinaryWriter()
        writer.append(Self.magic)
        writer.append(Self.cacheVersion)
        writer.append(UInt32(sampleRate))
        writer.append(UInt32(framesPerBucket))
        writer.append(UInt64(frameCount))
        writer.append(duration)
        writer.append(Int64(sourceSize))
        writer.append(sourceModifiedAt)
        writer.append(UInt32(levels.count))
        for level in levels {
            writer.append(UInt32(level.bucketFrames))
            writer.append(UInt32(level.columns.count))
            for column in level.columns {
                writer.append(column.min)
                writer.append(column.max)
            }
        }
        return Data(writer.bytes)
    }

    static func decode(from data: Data) -> WaveformPyramid? {
        var reader = BinaryReader(data: data)
        guard let header = try? reader.readBytes(count: magic.count), header == magic,
              let version = try? reader.readUInt32(), version == cacheVersion,
              let sampleRate = try? reader.readUInt32(), sampleRate > 0,
              let framesPerBucket = try? reader.readUInt32(), framesPerBucket > 0,
              let frameCount = try? reader.readUInt64(), frameCount > 0, frameCount <= Int.max,
              let duration = try? reader.readDouble(), duration.isFinite, duration > 0,
              let sourceSize = try? reader.readInt64(), sourceSize >= 0,
              let sourceModifiedAt = try? reader.readDouble(), sourceModifiedAt.isFinite,
              let levelCount = try? reader.readUInt32(), levelCount > 0, levelCount <= 32 else {
            return nil
        }
        let frames = Int(frameCount)
        let bucketFrames = Int(framesPerBucket)
        let expectedBaseCount = frames / bucketFrames + (frames % bucketFrames == 0 ? 0 : 1)
        let expectedDuration = Double(frames) / Double(sampleRate)
        guard expectedBaseCount <= Int(UInt32.max),
              abs(duration - expectedDuration) <= Double(bucketFrames) / Double(sampleRate) else {
            return nil
        }

        var levels: [Level] = []
        levels.reserveCapacity(Int(levelCount))
        var expectedBucketFrames = bucketFrames
        var expectedColumnCount = expectedBaseCount
        for _ in 0..<Int(levelCount) {
            guard let bucketFrames = try? reader.readUInt32(), Int(bucketFrames) == expectedBucketFrames,
                  let columnCount = try? reader.readUInt32(), Int(columnCount) == expectedColumnCount,
                  Int(columnCount) <= reader.remainingCount / 8 else {
                return nil
            }
            var columns: [WaveformExtractor.Column] = []
            columns.reserveCapacity(Int(columnCount))
            for _ in 0..<Int(columnCount) {
                guard let min = try? reader.readFloat(), let max = try? reader.readFloat(),
                      min.isFinite, max.isFinite, min <= max else { return nil }
                columns.append(.init(min: min, max: max))
            }
            levels.append(Level(bucketFrames: Int(bucketFrames), columns: columns))
            expectedBucketFrames *= 2
            expectedColumnCount = (expectedColumnCount + 1) / 2
        }
        guard reader.isAtEnd else { return nil }
        return WaveformPyramid(
            sampleRate: Int(sampleRate),
            framesPerBucket: Int(framesPerBucket),
            frameCount: Int(frameCount),
            duration: duration,
            levels: levels,
            sourceSize: Int(sourceSize),
            sourceModifiedAt: sourceModifiedAt
        )
    }
}

fileprivate struct BinaryWriter {
    var bytes: [UInt8] = []

    mutating func append(_ value: UInt8) {
        bytes.append(value)
    }

    mutating func append(_ value: UInt32) {
        append(UInt8(truncatingIfNeeded: value))
        append(UInt8(truncatingIfNeeded: value >> 8))
        append(UInt8(truncatingIfNeeded: value >> 16))
        append(UInt8(truncatingIfNeeded: value >> 24))
    }

    mutating func append(_ value: UInt64) {
        for shift in stride(from: 0, to: 64, by: 8) {
            append(UInt8(truncatingIfNeeded: value >> shift))
        }
    }

    mutating func append(_ value: Float) {
        append(value.bitPattern)
    }

    mutating func append(_ value: Double) {
        append(value.bitPattern)
    }

    mutating func append(_ value: Int64) {
        append(UInt64(bitPattern: value))
    }

    mutating func append(_ value: [UInt8]) {
        bytes.append(contentsOf: value)
    }
}

fileprivate struct BinaryReader {
    let data: Data
    private var offset = 0

    init(data: Data) {
        self.data = data
    }

    var isAtEnd: Bool {
        offset == data.count
    }

    var remainingCount: Int {
        data.count - offset
    }

    mutating func readBytes(count: Int) throws -> [UInt8] {
        guard count >= 0, offset + count <= data.count else { throw BinaryReadError.invalid }
        let bytes = Array(data[offset..<(offset + count)])
        offset += count
        return bytes
    }

    mutating func readUInt32() throws -> UInt32 {
        let bytes = try readBytes(count: 4)
        return UInt32(bytes[0])
            | UInt32(bytes[1]) << 8
            | UInt32(bytes[2]) << 16
            | UInt32(bytes[3]) << 24
    }

    mutating func readUInt64() throws -> UInt64 {
        var value: UInt64 = 0
        for shift in stride(from: 0, to: 64, by: 8) {
            value |= UInt64(try readUInt8()) << shift
        }
        return value
    }

    mutating func readUInt8() throws -> UInt8 {
        try readBytes(count: 1)[0]
    }

    mutating func readFloat() throws -> Float {
        Float(bitPattern: try readUInt32())
    }

    mutating func readDouble() throws -> Double {
        Double(bitPattern: try readUInt64())
    }

    mutating func readInt64() throws -> Int64 {
        Int64(bitPattern: try readUInt64())
    }
}

private enum BinaryReadError: Error {
    case invalid
}
