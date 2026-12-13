import BuzzLink
import SwiftUI

struct FirmwareUpdateCard: View {
    let info: BuzzLinkDeviceInfo
    @Bindable var controller: FirmwareUpdateController
    var isFileOperationBusy = false
    @State private var showConfirmation = false

    var body: some View {
        DSPanel {
            VStack(alignment: .leading, spacing: DesignTokens.Space.s3) {
                HStack(alignment: .center) {
                    Text("固件更新")
                        .font(DesignTokens.FontToken.sectionTitle)
                    Spacer()
                    Text(info.fwVersion)
                        .font(DesignTokens.FontToken.caption)
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                        .accessibilityIdentifier("device.firmware.current")
                }
                content
            }
        }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("device.firmware.card")
        .alert("更新 \(info.boardId ?? info.model) 固件？", isPresented: $showConfirmation) {
            Button("下载并开始更新") { controller.begin() }
                .accessibilityIdentifier("device.firmware.confirmButton")
            Button("取消", role: .cancel) {}
                .accessibilityIdentifier("device.firmware.cancelConfirmButton")
        } message: {
            if let candidate = controller.candidate {
                Text("\(candidate.version) · build \(candidate.build)\n设备空闲且供电正常时才写入非活动槽。清单验签和摘要匹配后才传输，设备最终验证固件签名。首启失败会回滚，录音与设置不会被清除。")
            }
        }
    }

    @ViewBuilder
    private var content: some View {
        switch controller.state {
        case .idle:
            Text(controller.statusText)
                .font(DesignTokens.FontToken.control)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .accessibilityIdentifier("device.firmware.status")
            if controller.isConfigured {
                DSButton(title: "检查更新", style: .secondary, isEnabled: !isFileOperationBusy,
                         accessibilityID: "device.firmware.checkButton") {
                    controller.check()
                }
                .fixedSize()
            } else {
                Text("尚未配置正式发布公钥，暂不提供在线更新")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.stateWarning)
                    .accessibilityIdentifier("device.firmware.unavailable")
            }
        case .checking:
            Label(controller.statusText, systemImage: "arrow.triangle.2.circlepath")
                .font(DesignTokens.FontToken.control)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .accessibilityIdentifier("device.firmware.status")
        case .available:
            if let candidate = controller.candidate {
                Text("\(info.fwVersion) → \(candidate.version) · build \(candidate.build)")
                    .font(DesignTokens.FontToken.control)
                    .accessibilityIdentifier("device.firmware.candidate")
                Text(candidate.releaseNotes ?? "已验证更新清单签名，且与当前板型匹配")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .fixedSize(horizontal: false, vertical: true)
                DSButton(title: "查看更新", style: .primary, isEnabled: !isFileOperationBusy,
                         accessibilityID: "device.firmware.reviewButton") {
                    showConfirmation = true
                }
                .fixedSize()
            }
        case .downloading:
            statusLine(controller.statusText)
        case .transferring(let fraction):
            ProgressView(value: fraction)
                .accessibilityIdentifier("device.firmware.progress")
            Text("正在写入非活动槽 · \(Int((fraction * 100).rounded()))%")
                .font(DesignTokens.FontToken.control)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .accessibilityIdentifier("device.firmware.status")
            DSButton(title: "取消传输", style: .secondary, accessibilityID: "device.firmware.cancelButton") {
                controller.cancel()
            }
            .fixedSize()
        case .verifying:
            ProgressView()
                .controlSize(.small)
            Text("设备正在检查完整性、板型和发布签名，尚未切换启动槽")
                .font(DesignTokens.FontToken.control)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .fixedSize(horizontal: false, vertical: true)
                .accessibilityIdentifier("device.firmware.status")
        case .ready:
            Text(controller.statusText)
                .font(DesignTokens.FontToken.control)
                .foregroundStyle(DesignTokens.ColorToken.stateSuccess)
                .accessibilityIdentifier("device.firmware.status")
            HStack(spacing: DesignTokens.Space.s3) {
                DSButton(title: "重启并完成更新", style: .primary, accessibilityID: "device.firmware.applyButton") {
                    controller.apply()
                }
                .fixedSize()
                DSButton(title: "暂不重启", style: .secondary, accessibilityID: "device.firmware.cancelButton") {
                    controller.cancel()
                }
                .fixedSize()
            }
        case .applying, .pendingVerify:
            statusLine(controller.statusText)
        case .succeeded:
            Text(controller.statusText)
                .font(DesignTokens.FontToken.control)
                .foregroundStyle(DesignTokens.ColorToken.stateSuccess)
                .fixedSize(horizontal: false, vertical: true)
                .accessibilityIdentifier("device.firmware.status")
        case .failed(let message):
            Text(message)
                .font(DesignTokens.FontToken.control)
                .foregroundStyle(DesignTokens.ColorToken.stateDanger)
                .fixedSize(horizontal: false, vertical: true)
                .accessibilityIdentifier("device.firmware.error")
            DSButton(title: "重试", style: .secondary, accessibilityID: "device.firmware.retryButton") {
                controller.check()
            }
            .fixedSize()
        case .rolledBack:
            Text(controller.statusText)
                .font(DesignTokens.FontToken.control)
                .foregroundStyle(DesignTokens.ColorToken.stateDanger)
                .fixedSize(horizontal: false, vertical: true)
                .accessibilityIdentifier("device.firmware.error")
            Text("当前录音与设置未删除。请保留诊断信息并检查共享总线，不要立即重复更新。")
                .font(DesignTokens.FontToken.caption)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .fixedSize(horizontal: false, vertical: true)
        }
    }

    private func statusLine(_ text: String) -> some View {
        HStack(spacing: DesignTokens.Space.s2) {
            ProgressView()
                .controlSize(.small)
            Text(text)
                .font(DesignTokens.FontToken.control)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .fixedSize(horizontal: false, vertical: true)
                .accessibilityIdentifier("device.firmware.status")
        }
    }
}
