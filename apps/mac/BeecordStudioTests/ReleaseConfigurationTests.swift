import XCTest
@testable import BeecordStudio

final class ReleaseConfigurationTests: XCTestCase {
    func testProductionDownloadEndpoints() {
        XCTAssertEqual(
            Bundle.main.object(forInfoDictionaryKey: "SUFeedURL") as? String,
            "https://beecord.beeuc.com/dl/appcast.xml"
        )
        XCTAssertEqual(
            FirmwareUpdateConfiguration.primaryManifest.absoluteString,
            "https://beecord.beeuc.com/dl/firmware/stable.json"
        )
        XCTAssertEqual(
            FirmwareUpdateConfiguration.primarySignature.absoluteString,
            "https://beecord.beeuc.com/dl/firmware/stable.json.sig"
        )
        XCTAssertEqual(
            FirmwareUpdateConfiguration.mirrorManifest.absoluteString,
            "https://github.com/scottli139/beecord/releases/latest/download/firmware-manifest.json"
        )
        XCTAssertEqual(
            FirmwareUpdateConfiguration.mirrorSignature.absoluteString,
            "https://github.com/scottli139/beecord/releases/latest/download/firmware-manifest.json.sig"
        )
    }
}
