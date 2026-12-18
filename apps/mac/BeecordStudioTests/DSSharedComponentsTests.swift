import XCTest
@testable import BeecordStudio

final class DSSharedComponentsTests: XCTestCase {
    func testInlineProgressClampsFraction() {
        XCTAssertEqual(DSInlineProgress.clampedFraction(-0.2), 0)
        XCTAssertEqual(DSInlineProgress.clampedFraction(0), 0)
        XCTAssertEqual(DSInlineProgress.clampedFraction(0.42), 0.42)
        XCTAssertEqual(DSInlineProgress.clampedFraction(1), 1)
        XCTAssertEqual(DSInlineProgress.clampedFraction(1.5), 1)
        XCTAssertEqual(DSInlineProgress.clampedFraction(.nan), 0)
        XCTAssertEqual(DSInlineProgress.clampedFraction(.infinity), 1)
        XCTAssertEqual(DSInlineProgress.clampedFraction(-.infinity), 0)
    }
}
