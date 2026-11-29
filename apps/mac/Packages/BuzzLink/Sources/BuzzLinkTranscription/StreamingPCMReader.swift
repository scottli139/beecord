import AVFoundation
import Foundation

public struct PCMChunk: Sendable, Equatable {
    public var samples: [Float]
    public var startSample: Int64

    public init(samples: [Float], startSample: Int64) {
        self.samples = samples
        self.startSample = startSample
    }

    public var endSample: Int64 { startSample + Int64(samples.count) }
}

public protocol PCMReading: Sendable {
    func chunks(for request: TranscriptionRequest) -> AsyncThrowingStream<PCMChunk, Error>
}

public struct StreamingPCMReader: PCMReading {
    public var sampleRate: Double
    public var channels: UInt32
    public var inputBufferFrames: AVAudioFrameCount

    public init(
        sampleRate: Double = 16_000,
        channels: UInt32 = 1,
        inputBufferFrames: AVAudioFrameCount = 4_096
    ) {
        self.sampleRate = sampleRate
        self.channels = channels
        self.inputBufferFrames = inputBufferFrames
    }

    public func chunks(for request: TranscriptionRequest) -> AsyncThrowingStream<PCMChunk, Error> {
        AsyncThrowingStream { continuation in
            let cancelled = CancellationFlag()
            continuation.onTermination = { _ in cancelled.cancel() }
            DispatchQueue.global(qos: .userInitiated).async {
                do {
                    try read(for: request, cancelled: cancelled) { chunk in
                        if cancelled.isCancelled == false {
                            continuation.yield(chunk)
                        }
                    }
                    continuation.finish()
                } catch {
                    continuation.finish(throwing: error)
                }
            }
        }
    }

    private func read(
        for request: TranscriptionRequest,
        cancelled: CancellationFlag,
        emit: (PCMChunk) -> Void
    ) throws {
        guard cancelled.isCancelled == false else { throw CancellationError() }
        let file = try AVAudioFile(forReading: request.audioURL)
        let state = ResamplingState(sourceRate: file.processingFormat.sampleRate, targetRate: sampleRate)
        var outputSample: Int64 = 0
        while cancelled.isCancelled == false {
            let input = AVAudioPCMBuffer(
                pcmFormat: file.processingFormat,
                frameCapacity: inputBufferFrames
            )!
            try file.read(into: input)
            if input.frameLength == 0 {
                break
            }
            let samples = resample(input, state: state, final: false)
            if !samples.isEmpty {
                emit(PCMChunk(samples: samples, startSample: outputSample))
                outputSample += Int64(samples.count)
            }
            if input.frameLength < inputBufferFrames { break }
        }
        if cancelled.isCancelled { throw CancellationError() }
        let tail = resample(nil, state: state, final: true)
        if !tail.isEmpty {
            emit(PCMChunk(samples: tail, startSample: outputSample))
        }
    }

    private func resample(_ input: AVAudioPCMBuffer?, state: ResamplingState, final: Bool) -> [Float] {
        guard let format = input?.format ?? state.lastFormat else { return [] }
        state.lastFormat = format
        let frameCount = input.map { Int($0.frameLength) } ?? 0
        let start = state.inputFramesRead
        let end = start + Int64(frameCount)
        state.inputFramesRead = end
        guard end > start || final else { return [] }

        var output: [Float] = []
        let lastIndex = end - 1
        let maximumPosition = final ? Double(lastIndex) : Double(end - 2)
        while true {
            let position = Double(state.nextOutputSample) * state.sourceRate / state.targetRate
            if position > maximumPosition { break }
            let lowerIndex = floor(position)
            let upperIndex = min(lowerIndex + 1, Double(lastIndex))
            let lower = frameValue(input, format: format, start: start, end: end, index: lowerIndex, state: state)
            let upper = frameValue(input, format: format, start: start, end: end, index: upperIndex, state: state)
            let fraction = Float(position - lowerIndex)
            output.append(lower + (upper - lower) * fraction)
            state.nextOutputSample += 1
        }
        if frameCount > 0 {
            state.lastMono = frameValue(input, format: format, start: start, end: end, index: Double(lastIndex), state: state)
        }
        return output
    }

    private func frameValue(
        _ input: AVAudioPCMBuffer?,
        format: AVAudioFormat,
        start: Int64,
        end: Int64,
        index: Double,
        state: ResamplingState
    ) -> Float {
        guard index >= Double(start), index < Double(end), let input,
              let channelData = input.floatChannelData else {
            return state.lastMono
        }
        let localIndex = Int(index) - Int(start)
        var sum: Float = 0
        for channel in 0..<Int(format.channelCount) {
            sum += channelData[channel][localIndex]
        }
        return sum / Float(format.channelCount)
    }
}

private final class ResamplingState: @unchecked Sendable {
    let sourceRate: Double
    let targetRate: Double
    var inputFramesRead: Int64 = 0
    var nextOutputSample: Int64 = 0
    var lastMono: Float = 0
    var lastFormat: AVAudioFormat?

    init(sourceRate: Double, targetRate: Double) {
        self.sourceRate = sourceRate
        self.targetRate = targetRate
    }
}

private final class CancellationFlag: @unchecked Sendable {
    private let lock = NSLock()
    private var value = false

    var isCancelled: Bool {
        lock.withLock { value }
    }

    func cancel() {
        lock.withLock { value = true }
    }
}
