import Foundation

public struct BuzzLinkOTACapability: Codable, Sendable, Equatable {
    public var supported: Bool
    public var state: String
    public var activeSlot: String?
    public var targetSlot: String?
    public var nextOffset: UInt32
    public var lastError: String?

    public init(supported: Bool, state: String, activeSlot: String? = nil,
                targetSlot: String? = nil, nextOffset: UInt32 = 0, lastError: String? = nil) {
        self.supported = supported
        self.state = state
        self.activeSlot = activeSlot
        self.targetSlot = targetSlot
        self.nextOffset = nextOffset
        self.lastError = lastError
    }
}
