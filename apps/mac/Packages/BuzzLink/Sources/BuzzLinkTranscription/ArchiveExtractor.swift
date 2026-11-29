import CArchive
import Foundation

public enum ArchiveExtractor {
    public static func extract(archive: URL, to destination: URL) throws {
        try FileManager.default.createDirectory(at: destination, withIntermediateDirectories: true)
        var message = [CChar](repeating: 0, count: 1024)
        let result = archive.path.withCString { archivePath in
            destination.path.withCString { destinationPath in
                beecord_extract_tar_bz2(archivePath, destinationPath, &message, message.count)
            }
        }
        guard result == 0 else {
            let text = String(
                decoding: message.prefix { $0 != 0 }.map { UInt8($0) },
                as: UTF8.self
            )
            throw ModelStoreError.extractionFailed(text)
        }
    }
}
