import BuzzLink
import BuzzLinkCore
import BuzzLinkSync
import Foundation

struct FirmwareUpdateConfiguration {
    static let primaryManifest = URL(string: "https://github.com/scottli139/beecord/releases/latest/download/firmware-manifest.json")!
    static let primarySignature = URL(string: "https://github.com/scottli139/beecord/releases/latest/download/firmware-manifest.json.sig")!
    static let mirrorManifest = URL(string: "https://www.modelscope.cn/models/zhongmou/beecord-releases/resolve/master/channels/stable.json")!
    static let mirrorSignature = URL(string: "https://www.modelscope.cn/models/zhongmou/beecord-releases/resolve/master/channels/stable.json.sig")!

    static var isConfigured: Bool {
        #if DEBUG
        if LaunchOptions.firmwareDemo { return true }
        #endif
        return publicKey != nil
    }

    static func engine(client: BuzzLinkClient) -> FirmwareUpdateEngine? {
        #if DEBUG
        if LaunchOptions.firmwareDemo {
            return DemoFirmwareCatalog.engine(client: client)
        }
        #endif
        guard let publicKey else { return nil }
        let loader = FirmwareManifestLoader(
            primaryManifest: primaryManifest, primarySignature: primarySignature,
            mirrorManifest: mirrorManifest, mirrorSignature: mirrorSignature,
            publicKey: publicKey, fetcher: URLSessionFirmwareFetcher()
        )
        let directory = FileManager.default.urls(for: .cachesDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("Beecord/Firmware", isDirectory: true)
        let build = Int(Bundle.main.object(forInfoDictionaryKey: "CFBundleVersion") as? String ?? "0") ?? 0
        return FirmwareUpdateEngine(
            client: client, loader: loader,
            downloader: FirmwarePackageDownloader(
                fetcher: URLSessionFirmwareFetcher(), cacheDirectory: directory
            ), appBuild: build
        )
    }

    private static var publicKey: Data? {
        guard let text = Bundle.main.object(forInfoDictionaryKey: "BeecordFirmwareManifestPublicKey") as? String,
              !text.isEmpty else { return nil }
        return Data(base64Encoded: text)
    }
}
