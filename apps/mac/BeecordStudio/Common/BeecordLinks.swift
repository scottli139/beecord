import AppKit

enum BeecordLinks {
    static let website = URL(string: "https://beecord.beeuc.com")!

    /// 系统关于弹窗的附加信息：可点击的官网链接。
    static var aboutPanelOptions: [NSApplication.AboutPanelOptionKey: Any] {
        let credits = NSMutableAttributedString(
            string: "官网：",
            attributes: [
                .font: NSFont.systemFont(ofSize: 11),
                .foregroundColor: NSColor.secondaryLabelColor,
            ]
        )
        credits.append(NSAttributedString(
            string: website.absoluteString,
            attributes: [
                .font: NSFont.systemFont(ofSize: 11),
                .link: website,
            ]
        ))
        return [.credits: credits]
    }
}
