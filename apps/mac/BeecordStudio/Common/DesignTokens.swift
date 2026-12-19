import SwiftUI

/// 设计令牌子集（T4 骨架落地），值取自 DESIGN_SYSTEM.md §1。
/// Mac 端优先系统语义色（自动适配深浅色）；品牌令牌仅在规定的品牌点使用。
enum DesignTokens {

    /// 间距刻度（§1.3，4 的倍数）。
    enum Space {
        /// 紧凑控件半步间距 = 2（分段控件内边距、日志行等）
        static let s0_5: CGFloat = 2
        /// space.1 = 4
        static let s1: CGFloat = 4
        /// space.2 = 8
        static let s2: CGFloat = 8
        /// space.3 = 12
        static let s3: CGFloat = 12
        /// space.4 = 16
        static let s4: CGFloat = 16
        /// space.5 = 20
        static let s5: CGFloat = 20
        /// space.6 = 24
        static let s6: CGFloat = 24
        /// space.8 = 32
        static let s8: CGFloat = 32
    }

    /// 圆角刻度（§1.3）。
    enum Radius {
        /// radius.xs = 4（徽章／小容器）
        static let xs: CGFloat = 4
        /// radius.sm = 6（Mac 控件）
        static let sm: CGFloat = 6
        /// radius.control = 7（DS 按钮／输入框）
        static let control: CGFloat = 7
        /// radius.md = 10（Mac 卡片）
        static let md: CGFloat = 10
        /// radius.panel = 12（DS 面板）
        static let panel: CGFloat = 12
        /// radius.lg = 14
        static let lg: CGFloat = 14
        /// radius.xl = 20（浮层卡片）
        static let xl: CGFloat = 20
    }

    /// 主区页面内边距（§1.3：22×26）。
    enum Layout {
        static let mainPaddingHorizontal: CGFloat = 26
        static let mainPaddingVertical: CGFloat = 22
        /// 侧栏展开 216；收起为 72 图标栏。
        static let sidebarIdeal: CGFloat = 216
        static let sidebarCollapsed: CGFloat = 72
        /// 窗口默认 1280×800，最小 1140×680。
        static let windowMinWidth: CGFloat = 1140
        static let windowMinHeight: CGFloat = 680
        static let windowIdealWidth: CGFloat = 1280
        static let windowIdealHeight: CGFloat = 800
        /// 空态卡片最小高度（原型 v0.2 `.card.empty-state` min-height 400）。
        static let emptyCardMinHeight: CGFloat = 400
        /// DS 页面与组件几何。
        static let listWidth: CGFloat = 280
        static let settingsWidth: CGFloat = 680
        static let settingsHeight: CGFloat = 720
        static let transcriptMaxWidth: CGFloat = 920
        static let transcriptTimeWidth: CGFloat = 48
        static let waveformHeight: CGFloat = 96
        static let libraryTitleBarHeight: CGFloat = 52
        static let librarySubheaderHeight: CGFloat = 40
        static let sidebarBrandTopInset: CGFloat = 22
        static let sidebarBrandBottomInset: CGFloat = 2
        /// 确认框默认宽度 / 带汇总内容的宽确认框。
        static let confirmDialogWidth: CGFloat = 380
        static let modalWidth: CGFloat = 420
        /// 详情 Tab 状态容器最小高度。
        static let detailStateMinHeight: CGFloat = 96
        /// 控制台日志卡高度区间。
        static let consoleLogMinHeight: CGFloat = 320
        static let consoleLogIdealHeight: CGFloat = 420
        static let consoleDirectionControlWidth: CGFloat = 200
        static let consoleTypeFilterMaxWidth: CGFloat = 220
        static let consoleDirectionColumnWidth: CGFloat = 14
        static let consoleTypeGridColumnWidth: CGFloat = 150
        /// 用药页表单字段与历史区域宽度。
        static let medicationTimeFieldWidth: CGFloat = 132
        static let medicationDaysFieldWidth: CGFloat = 252
        static let medicationDoseFieldWidth: CGFloat = 150
        static let medicationHistoryDateWidth: CGFloat = 122
        static let medicationHistoryEmptyMinHeight: CGFloat = 160
    }

    /// DS 组件几何（Harness DSN 同源密度）。
    enum Metrics {
        static let buttonHeight: CGFloat = 28
        static let smallButtonHeight: CGFloat = 24
        static let formHeight: CGFloat = 32
        static let fieldHeight: CGFloat = 32
        static let iconSize: CGFloat = 16
        static let iconSmall: CGFloat = 13
        static let iconButton: CGFloat = 14
        static let iconSidebar: CGFloat = 20
        static let iconSidebarToggle: CGFloat = 22
        static let iconLarge: CGFloat = 20
        static let emptyIcon: CGFloat = 40
        static let navigationHeight: CGFloat = 32
        static let statusDotSize: CGFloat = 8
        static let rowHeight: CGFloat = 60
        static let tabsHeight: CGFloat = 32
        static let transportHeight: CGFloat = 44
        static let playButton: CGFloat = 44
        static let fieldLabelWidth: CGFloat = 92
        static let fieldControlWidth: CGFloat = 360
        static let inlineProgressHeight: CGFloat = 4
        static let badgeRadius: CGFloat = 5
        static let badgePaddingHorizontal: CGFloat = 7
        static let badgePaddingVertical: CGFloat = 2
        static let disabledAlpha: CGFloat = 0.45
        /// 全局描边、分隔线与阴影几何。
        static let hairlineWidth: CGFloat = 0.5
        static let borderWidth: CGFloat = 1
        static let focusedBorderWidth: CGFloat = 2
        static let focusRingWidth: CGFloat = 3
        static let shadowOffsetY: CGFloat = 1
        static let tabItemWidth: CGFloat = 104
        static let checkboxSize: CGFloat = 20
        static let rowVerticalPadding: CGFloat = 10
        /// 进度条与文件表列宽。
        static let progressBarWidth: CGFloat = 160
        static let durationColumnWidth: CGFloat = 56
        static let sizeColumnWidth: CGFloat = 72
        static let statusColumnWidth: CGFloat = 112
        static let bannerProgressHeight: CGFloat = 6
        static let tabShadowRadius: CGFloat = 1
        static let tabShadowOffsetY: CGFloat = 0.5
        /// 控件基准字号（AppKit 桥接控件与 FontToken 共用）。
        static let controlFontSize: CGFloat = 12
        static let captionFontSize: CGFloat = 11
    }

    enum Opacity {
        static let hover: Double = 0.05
        static let selection: Double = 0.08
        static let selected: Double = 0.12
        static let navigationSelected: Double = 0.15
        static let badgeTint: Double = 0.12
        static let borderMuted: Double = 0.4
        /// 主操作 hover / pressed 与终端日志高亮。
        static let accentHover: Double = 0.92
        static let accentPressed: Double = 0.82
        static let dangerHoverTint: Double = 0.06
        static let consoleHighlight: Double = 0.28
    }

    /// 语义色（§1.1）。surface.card/card2 与 scrim 为双外观显式值，其余用系统语义色。
    enum ColorToken {
        /// surface.card：Light #FFFFFF / Dark #1C1C1E
        static let surfaceCard = Color(light: 0xFFFFFF, dark: 0x1C1C1E)
        /// 原生窗口与控件背景，随系统外观和 Accent 设置适配。
        static let surfaceWindow = Color(.windowBackgroundColor)
        static let controlBackground = Color(.controlBackgroundColor)
        /// surface.card2（次级填充 / 轨道）：Light #F5F5F7 / Dark #2C2C2E
        static let surfaceCard2 = Color(light: 0xF5F5F7, dark: 0x2C2C2E)
        /// scrim.overlay：Light rgba(0,0,0,.35) / Dark rgba(0,0,0,.45)
        static let scrim = Color(light: 0x000000, dark: 0x000000, lightOpacity: 0.35, darkOpacity: 0.45)
        /// fill.hover：自绘控件 hover 底（§1.1：labelColor 5%，深浅色自适应）
        static let fillHover = Color.primary.opacity(0.05)
        /// brand.primary #F5A623（仅品牌点；琥珀底上的文字用墨黑 #101014）
        static let brandPrimary = Color(.sRGB, red: 0xF5 / 255, green: 0xA6 / 255, blue: 0x23 / 255, opacity: 1)
        /// 墨黑：琥珀底上的文字专用
        static let brandInk = Color(.sRGB, red: 0x10 / 255, green: 0x10 / 255, blue: 0x14 / 255, opacity: 1)
        /// state.recording 录音态 / REC 指示
        static let stateRecording = Color(.systemRed)
        /// state.sync 连接 / 同步（systemBlue）
        static let stateSync = Color(.systemBlue)
        /// state.success 校验通过 / 完成
        static let stateSuccess = Color(.systemGreen)
        /// state.warning 低电 / 告警
        static let stateWarning = Color(.systemOrange)
        /// state.danger 删除 / 错误
        static let stateDanger = Color(.systemRed)
        /// text.primary
        static let textPrimary = Color(.labelColor)
        /// text.secondary
        static let textSecondary = Color(.secondaryLabelColor)
        /// text.tertiary
        static let textTertiary = Color(.tertiaryLabelColor)
        /// Mac 常规操作色（HIG；品牌琥珀仅用于品牌点）。
        static let accent = Color.accentColor
        static let accentText = Color.accentColor
        static let separator = Color(.separatorColor)
        static let controlBorder = Color(light: 0xC5C5CA, dark: 0x515259)
        static let disabled = Color(.disabledControlTextColor)
        static let inputBackground = surfaceCard
        static let inputBorder = controlBorder
        static let focusRing = Color.accentColor
        static let accentSoft = accent.opacity(Opacity.selected)
        /// 多选已勾选行底色（accent 8%）。
        static let selectionSoft = accent.opacity(Opacity.selection)
        static let successSoft = stateSuccess.opacity(Opacity.badgeTint)
        static let warningSoft = stateWarning.opacity(Opacity.badgeTint)
        static let dangerSoft = stateDanger.opacity(Opacity.badgeTint)
        static let neutralSoft = textSecondary.opacity(Opacity.badgeTint)
        /// 强调色实底上的文字/图标（按钮、选中行、侧栏、Toast）。
        static let onAccent = Color.white
        static let toastBackground = Color.black.opacity(0.8)
        /// 分段／页签选中项轻阴影。
        static let controlShadow = Color.black.opacity(0.1)
        /// 协议控制台固定深色终端色板（原型 v0.5；不随系统外观切换）。
        static let consoleBackground = Color(.sRGB, red: 0.118, green: 0.118, blue: 0.141, opacity: 1)
        static let consoleHexBackground = Color(.sRGB, red: 0.071, green: 0.071, blue: 0.086, opacity: 1)
        static let consoleTextMuted = Color(.sRGB, red: 0.388, green: 0.388, blue: 0.4, opacity: 1)
        static let consoleTextPrimary = Color(.sRGB, red: 0.616, green: 0.616, blue: 0.651, opacity: 1)
        static let consoleTextType = Color(.sRGB, red: 0.898, green: 0.753, blue: 0.482, opacity: 1)
        static let consoleHover = Color.white.opacity(0.06)
    }

    /// 字体（§1.2：一律系统样式，不写死字体名；等宽为 Menlo）。
    enum FontToken {
        /// 页面标题 22/700
        static let pageTitle = Font.title2.bold()
        /// 详情标题 17/600
        static let detailTitle = Font.system(size: 17, weight: .semibold)
        /// 区块标题 14/600
        static let sectionTitle = Font.system(size: 14, weight: .semibold)
        /// 分组标题 13/600
        static let groupTitle = Font.headline
        /// 控件文字 12/400
        static let control = Font.system(size: DesignTokens.Metrics.controlFontSize)
        /// 指标 20/600
        static let metric = Font.system(size: 20, weight: .semibold)
        /// 正文 13/400
        static let body = Font.body
        /// 辅助 12/400
        static let callout = Font.callout
        /// 弱提示 11/400
        static let caption = Font.caption
        /// 等宽（Menlo 12）：控制台 hex、帧日志
        static let mono = Font.system(size: 12, design: .monospaced)
        /// 紧凑等宽（11）：控制台展开的 hex dump
        static let monoDense = Font.system(size: 11, design: .monospaced)
        /// 徽标文字 10/500
        static let badge = Font.system(size: 10, weight: .medium)
        /// 下拉箭头 8/600
        static let chevron = Font.system(size: 8, weight: .semibold)
        /// 播放钮图标 16/600
        static let playButtonIcon = Font.system(size: 16, weight: .semibold)
        /// 数字等宽：计时、进度、数值（禁跳动变宽）
        static let digit = Font.body.monospacedDigit()
        /// 空态标题 15/600（DESIGN_SYSTEM §2 空态规格）
        static let emptyStateTitle = Font.system(size: 15, weight: .semibold)
        /// 工具行文字 12/400（DESIGN_SYSTEM §2"工具行控件"：过滤行/操作行/发送行统一）
        static let toolRow = Font.caption
        /// 工具行强调文字 12/600（多选摘要、紧凑结果条标题）
        static let toolRowStrong = Font.system(size: 12, weight: .semibold)
        /// 工具行等宽输入 12/等宽（hex 输入、过滤框等）
        static let toolRowMono = Font.system(.caption, design: .monospaced)
    }

    /// 波形画布几何与绘制比例（录音详情局部视窗）。
    enum Waveform {
        static let rulerHeight: CGFloat = 18
        static let amplitudeRatio: CGFloat = 0.85
        static let barWidthRatio: CGFloat = 0.3
        static let minBarHeight: CGFloat = 0.6
        static let labelAnchorMargin: CGFloat = 36
        static let labelBottomOffset: CGFloat = 8
        static let playheadInset: CGFloat = 3.5
        static let unplayedOpacity: Double = 0.88
        static let dragThreshold: CGFloat = 2
    }

    /// 动效时长（§1.4，秒）。
    enum Motion {
        /// motion.micro = 100ms（按压反馈、开关）
        static let micro: TimeInterval = 0.1
        /// motion.fast = 150ms（toast 进出、hover）
        static let fast: TimeInterval = 0.15
        /// motion.normal = 250ms（页面切换、浮层）
        static let normal: TimeInterval = 0.25
    }
}

extension Color {
    /// 双外观显式色值（仅用于 surface/scrim 等系统无对应语义色的令牌）。
    fileprivate init(light lightHex: UInt32, dark darkHex: UInt32, lightOpacity: Double = 1, darkOpacity: Double = 1) {
        self.init(nsColor: NSColor(name: nil) { appearance in
            let isDark = appearance.bestMatch(from: [.aqua, .darkAqua]) == .darkAqua
            let hex = isDark ? darkHex : lightHex
            let opacity = isDark ? darkOpacity : lightOpacity
            return NSColor(
                srgbRed: CGFloat((hex >> 16) & 0xFF) / 255,
                green: CGFloat((hex >> 8) & 0xFF) / 255,
                blue: CGFloat(hex & 0xFF) / 255,
                alpha: opacity
            )
        })
    }
}

extension View {
    /// 设计系统卡片容器（DESIGN_SYSTEM §2：r10、1px 边框、surface.card 底色、padding 16）。
    /// 扩张/最小高度由调用点自行声明（组件不贪婪填充）。
    func cardStyle() -> some View {
        padding(DesignTokens.Space.s4)
            .background(DesignTokens.ColorToken.surfaceCard, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.md))
            .overlay(
                RoundedRectangle(cornerRadius: DesignTokens.Radius.md)
                    .strokeBorder(.separator, lineWidth: 1)
            )
    }
}
