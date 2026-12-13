#if DEBUG
import BuzzLink
import BuzzLinkCore
import BuzzLinkSync
import Foundation

private struct DemoFetchError: Error {}

private struct DemoFirmwareFetcher: FirmwareArtifactFetching {
    func data(from url: URL, maxBytes: Int) async throws -> Data {
        let value: Data?
        switch url.absoluteString {
        case DemoFirmwareCatalog.manifestURL.absoluteString, DemoFirmwareCatalog.mirrorURL.absoluteString:
            value = DemoFirmwareCatalog.manifest
        case DemoFirmwareCatalog.signatureURL.absoluteString, DemoFirmwareCatalog.mirrorSignatureURL.absoluteString:
            value = DemoFirmwareCatalog.signature
        case DemoFirmwareCatalog.imageURL.absoluteString:
            value = DemoFirmwareCatalog.image
        default:
            value = nil
        }
        guard let value, value.count <= maxBytes else {
            throw DemoFetchError()
        }
        return value
    }
}

struct DemoFirmwareCatalog {
    static let manifestURL = URL(string: "https://demo.test/firmware-manifest.json")!
    static let signatureURL = URL(string: "https://demo.test/firmware-manifest.json.sig")!
    static let mirrorURL = URL(string: "https://demo.test/stable.json")!
    static let mirrorSignatureURL = URL(string: "https://demo.test/stable.json.sig")!
    static let imageURL = URL(string: "https://demo.test/beecord-2.06.bin")!

    static let publicKey = Data(base64Encoded: "8ti/YXBtX1RRQOL4ow9PQO6uot9BtVcU2dVadwvHjQY=")!
    static let manifest = Data(base64Encoded: "eyJjaGFubmVsIjoic3RhYmxlIiwiaW1hZ2VzIjpbeyJib2FyZElkIjoiZXNwMzJfczNfdG91Y2hfYW1vbGVkXzJfMDYiLCJidWlsZCI6NjAxLCJtaW5pbXVtQXBwQnVpbGQiOjQsInBhcnRpdGlvblNjaGVtYSI6ImFiLXYxIiwicmVsZWFzZU5vdGVzIjoi562+5ZCN5ryU56S66YCa6YGT77yM5LuF55So5LqOIFVJIOS4juWNj+iuruWbnuW9ku+8m+S4jeWMheWQq+WPr+WQr+WKqOWbuuS7tuOAgiIsInNoYTI1NiI6IjU5ZTg5MTUwYmUyN2U1ZDJmN2U4MzRiNmZkYjE4YThlY2Y1NjY2MjkxN2FkMWYzMjIxYWQ1NDFjNjgzMmY5M2QiLCJzaXplIjoyODgsInVybHMiOlsiaHR0cHM6XC9cL2RlbW8udGVzdFwvYmVlY29yZC0yLjA2LmJpbiJdLCJ2ZXJzaW9uIjoiMC42LjAtbTYifV0sInNjaGVtYSI6ImJlZWNvcmQtZmlybXdhcmVcLzEifQ==")!
    static let signature = Data(base64Encoded: "6y8yd99S7d2Ci8tNN9kxQUAK6XUrhHDcG6xrXXzeZYm+6lumBxG04pPXc2EvIrmV02pFwvcUNXQCEPqmK6F/Cw==")!
    static let image = Data(base64Encoded: "6QAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAyVM2rAAAAAAAAAAAAAAAAMC42LjAtbTYAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAABiZWVjb3JkLWFtb2xlZC0yLjA2AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA")!

    static func engine(client: BuzzLinkClient) -> FirmwareUpdateEngine {
        let loader = FirmwareManifestLoader(
            primaryManifest: manifestURL, primarySignature: signatureURL,
            mirrorManifest: mirrorURL, mirrorSignature: mirrorSignatureURL,
            publicKey: publicKey, fetcher: DemoFirmwareFetcher()
        )
        let directory = FileManager.default.temporaryDirectory
            .appendingPathComponent("BeecordDemoFirmware", isDirectory: true)
        let build = Int(Bundle.main.object(forInfoDictionaryKey: "CFBundleVersion") as? String ?? "0") ?? 0
        return FirmwareUpdateEngine(
            client: client, loader: loader,
            downloader: FirmwarePackageDownloader(fetcher: DemoFirmwareFetcher(), cacheDirectory: directory),
            appBuild: build
        )
    }
}
#endif
