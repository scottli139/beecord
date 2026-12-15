import CryptoKit
import Foundation

let encodedSeed = readLine(strippingNewline: true) ?? ""
guard let seed = Data(base64Encoded: encodedSeed), seed.count == 32 else {
    FileHandle.standardError.write(Data("Sparkle 私钥必须为 32 字节 Ed25519 seed 的 Base64\n".utf8))
    exit(1)
}

do {
    let key = try Curve25519.Signing.PrivateKey(rawRepresentation: seed)
    print(key.publicKey.rawRepresentation.base64EncodedString())
} catch {
    FileHandle.standardError.write(Data("Sparkle 私钥无效\n".utf8))
    exit(1)
}
