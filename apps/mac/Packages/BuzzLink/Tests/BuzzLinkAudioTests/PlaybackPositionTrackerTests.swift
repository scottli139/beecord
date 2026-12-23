import AVFoundation
@testable import BuzzLinkAudio
import XCTest

final class PlaybackPositionTrackerTests: XCTestCase {
    private let fileRate = 48_000.0

    private func playerTime(_ seconds: Double) -> AVAudioTime {
        AVAudioTime(sampleTime: AVAudioFramePosition(seconds * 44_100), atRate: 44_100)
    }

    func testPauseResumeDoesNotDoubleCountPlayedPosition() {
        var tracker = PlaybackPositionTracker()
        XCTAssertEqual(tracker.position(playerTime: playerTime(5), fallbackSampleRate: fileRate), 5)

        tracker.pause(at: 5)
        XCTAssertEqual(tracker.position(playerTime: nil, fallbackSampleRate: fileRate), 5)
        tracker.resume()
        XCTAssertEqual(tracker.position(playerTime: playerTime(7), fallbackSampleRate: fileRate), 7)
    }

    func testPauseResumeAfterSeekKeepsRebasedOffset() {
        var tracker = PlaybackPositionTracker()
        tracker.seek(to: 20, duration: 60)
        XCTAssertEqual(tracker.position(playerTime: playerTime(5), fallbackSampleRate: fileRate), 25)
        tracker.pause(at: 25)
        XCTAssertEqual(tracker.position(playerTime: nil, fallbackSampleRate: fileRate), 25)
        tracker.resume()
        XCTAssertEqual(tracker.position(playerTime: playerTime(7), fallbackSampleRate: fileRate), 27)
    }

    func testPlayerTimeUsesItsOwnSampleRateRatherThanFileRate() {
        let tracker = PlaybackPositionTracker()
        let playerTime = AVAudioTime(sampleTime: 48_000, atRate: 44_100)
        XCTAssertEqual(
            tracker.position(playerTime: playerTime, fallbackSampleRate: fileRate),
            48_000 / 44_100,
            accuracy: 0.000_001
        )
    }

    func testSeekClampsAndMissingRenderTimeReturnsOffset() {
        var tracker = PlaybackPositionTracker()
        tracker.seek(to: 99, duration: 30)
        XCTAssertEqual(tracker.position(playerTime: nil, fallbackSampleRate: fileRate), 30)
        tracker.seek(to: -2, duration: 30)
        XCTAssertEqual(tracker.position(playerTime: nil, fallbackSampleRate: fileRate), 0)
    }

    func testResetClearsOffset() {
        var tracker = PlaybackPositionTracker()
        tracker.seek(to: 20, duration: 60)
        tracker.reset()
        XCTAssertEqual(tracker.position(playerTime: nil, fallbackSampleRate: fileRate), 0)
    }

    func testPresentationLatencySubtractsFromLiveTimeAndNotFromPausedSnapshot() {
        var tracker = PlaybackPositionTracker()
        tracker.seek(to: 20, duration: 60)
        let live = tracker.position(
            playerTime: playerTime(5),
            fallbackSampleRate: fileRate,
            presentationLatency: 0.3
        )
        XCTAssertEqual(live, 24.7, accuracy: 0.000_001)

        tracker.pause(at: live)
        XCTAssertEqual(
            tracker.position(playerTime: playerTime(9), fallbackSampleRate: fileRate, presentationLatency: 0.3),
            24.7,
            accuracy: 0.000_001,
            "暂停快照已扣减过延迟，不得二次扣减"
        )

        tracker.resume()
        XCTAssertEqual(
            tracker.position(playerTime: playerTime(5.5), fallbackSampleRate: fileRate, presentationLatency: 0.3),
            25.2,
            accuracy: 0.000_001
        )
    }

    func testPresentationLatencyStartupClampsToZeroAndHandlesInvalidValues() {
        var tracker = PlaybackPositionTracker()
        XCTAssertEqual(
            tracker.position(playerTime: playerTime(0.1), fallbackSampleRate: fileRate, presentationLatency: 0.326),
            0,
            "起播管线尚未填充到发声端时位置不得为负"
        )
        XCTAssertEqual(
            tracker.position(playerTime: playerTime(0.5), fallbackSampleRate: fileRate, presentationLatency: -1),
            0.5,
            accuracy: 0.000_001
        )
        XCTAssertEqual(
            tracker.position(playerTime: playerTime(0.5), fallbackSampleRate: fileRate, presentationLatency: .nan),
            0.5,
            accuracy: 0.000_001
        )
        XCTAssertEqual(
            tracker.position(playerTime: nil, fallbackSampleRate: fileRate, presentationLatency: 0.326),
            0,
            "尚无渲染时间时回退 offset，不额外扣减"
        )
    }
}
