import CryptoKit
import Foundation

enum ManifestToolError: LocalizedError {
    case usage(String)
    case invalidInput(String)

    var errorDescription: String? {
        switch self {
        case .usage(let message), .invalidInput(let message): message
        }
    }
}

func requiredURL(_ value: String, child: String) throws -> String {
    guard value.hasPrefix("https://") else {
        throw ManifestToolError.invalidInput("下载地址必须使用 HTTPS：\(value)")
    }
    return value.trimmingCharacters(in: CharacterSet(charactersIn: "/")) + "/" + child
}

do {
    let arguments = CommandLine.arguments
    guard arguments.count >= 10 else {
        throw ManifestToolError.usage(
            "用法：swift tools/sign_firmware_manifest.swift <Ed25519私钥.raw> <输出目录> <版本> <build> " +
            "<最低AppBuild> <自有下载目录URL> <ModelScope下载目录URL> <GitHub下载目录URL> <boardId=镜像路径>…\n" +
            "下载目录 URL 使用 - 可省略；环境变量 BEECORD_RELEASE_NOTES 可设置发布说明。"
        )
    }
    let keyData = try Data(contentsOf: URL(fileURLWithPath: arguments[1]))
    guard keyData.count == 32 else {
        throw ManifestToolError.invalidInput("Ed25519 私钥必须为 32 字节原始数据")
    }
    let key = try Curve25519.Signing.PrivateKey(rawRepresentation: keyData)
    let output = URL(fileURLWithPath: arguments[2], isDirectory: true)
    guard let build = UInt32(arguments[4]), build > 0,
          let minimumAppBuild = Int(arguments[5]), minimumAppBuild >= 0 else {
        throw ManifestToolError.invalidInput("build 和最低 AppBuild 必须为非负整数，build 不能为零")
    }
    let notes = ProcessInfo.processInfo.environment["BEECORD_RELEASE_NOTES"]
    let fileManager = FileManager.default
    try fileManager.createDirectory(at: output, withIntermediateDirectories: true)
    var images: [[String: Any]] = []
    var copiedImages: [String] = []

    for pair in arguments[9...] {
        let fields = pair.split(separator: "=", maxSplits: 1, omittingEmptySubsequences: false)
        guard fields.count == 2, !fields[0].isEmpty, !fields[1].isEmpty else {
            throw ManifestToolError.invalidInput("镜像参数必须为 boardId=路径：\(pair)")
        }
        let boardId = String(fields[0])
        let source = URL(fileURLWithPath: String(fields[1]))
        let data = try Data(contentsOf: source)
        guard !data.isEmpty, data.count <= 4 * 1024 * 1024 else {
            throw ManifestToolError.invalidInput("镜像大小必须在 1 字节到 4MB 之间：\(source.path)")
        }
        let filename = source.lastPathComponent
        var urls = [try requiredURL(arguments[6], child: filename)]
        for index in 7...8 where arguments[index] != "-" {
            let mirror = try requiredURL(arguments[index], child: filename)
            if !urls.contains(mirror) { urls.append(mirror) }
        }
        let digest = SHA256.hash(data: data).map { String(format: "%02x", $0) }.joined()
        var image: [String: Any] = [
            "boardId": boardId,
            "version": arguments[3],
            "build": Int(build),
            "partitionSchema": "ab-v1",
            "size": data.count,
            "sha256": digest,
            "urls": urls,
            "minimumAppBuild": minimumAppBuild
        ]
        if let notes { image["releaseNotes"] = notes }
        images.append(image)
        try data.write(to: output.appendingPathComponent(filename), options: .atomic)
        copiedImages.append("\(boardId) \(filename) \(data.count) bytes sha256=\(digest)")
    }
    guard !images.isEmpty else {
        throw ManifestToolError.invalidInput("清单至少需要一个镜像")
    }
    let manifest: [String: Any] = [
        "schema": "beecord-firmware/1",
        "channel": "stable",
        "images": images
    ]
    let manifestData = try JSONSerialization.data(withJSONObject: manifest, options: [.sortedKeys])
    let signature = try key.signature(for: manifestData)
    try manifestData.write(to: output.appendingPathComponent("firmware-manifest.json"), options: .atomic)
    try signature.write(to: output.appendingPathComponent("firmware-manifest.json.sig"), options: .atomic)
    try key.publicKey.rawRepresentation.base64EncodedString().write(
        to: output.appendingPathComponent("manifest-public-key.txt"), atomically: true, encoding: .utf8
    )
    if copiedImages.count == 1 {
        let source = URL(fileURLWithPath: String(arguments[9].split(separator: "=", maxSplits: 1)[1]))
        try Data(contentsOf: source).write(to: output.appendingPathComponent("firmware.bin"), options: .atomic)
    }
    for image in copiedImages { print(image) }
    print("清单与签名已写入 \(output.path)")
} catch {
    FileHandle.standardError.write(Data("错误：\(error.localizedDescription)\n".utf8))
    exit(1)
}
