import SwiftUI

/// 设备页（T5 阶段 C 全量）：扫描状态卡 / 信息卡 / 文件区 / 工具行 / 底部整体进度 / 蓝牙面罩 / 空态。
/// 回归约束：无设备源（idle 且非连接中）必须呈现 `device.emptyState`。
struct DeviceView: View {
    @Bindable var viewModel: DeviceViewModel
    let appModel: AppModel

    var body: some View {
        VStack(spacing: 0) {
            pageHeader
            Group {
                if let reason = viewModel.permissionOverlay {
                    bluetoothOverlay(reason)
                } else if viewModel.isConnected {
                    connectedArea
                } else if viewModel.snapshot.state == .connecting {
                    scanningCard
                } else {
                    disconnectedEmptyState
                }
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity)
        }
        .onAppear {
            viewModel.onAppear()
        }
        .overlay {
            if viewModel.pendingDeleteIDs != nil {
                deleteDialog
            }
        }
    }

    // MARK: - 头部

    private var pageHeader: some View {
        VStack(spacing: 0) {
            HStack(spacing: DesignTokens.Space.s3) {
                Text("设备")
                    .font(DesignTokens.FontToken.detailTitle)
                Spacer()
            }
            .padding(.horizontal, DesignTokens.Space.s5)
            .frame(height: DesignTokens.Layout.libraryTitleBarHeight)
            VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                Text("连接 Beecord 录音设备，同步机内录音")
                    .font(DesignTokens.FontToken.control)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                Text("当前连接方式：\(viewModel.activeTransportMode.displayName)")
                    .font(DesignTokens.FontToken.caption)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    .accessibilityIdentifier("device.transportMode.\(viewModel.activeTransportMode.rawValue)")
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(.horizontal, DesignTokens.Space.s5)
            .padding(.vertical, DesignTokens.Space.s3)
        }
    }

    // MARK: - 未连接：扫描中 / 空态 + 配对引导

    private var scanningCard: some View {
        VStack(spacing: DesignTokens.Space.s3) {
            ProgressView()
                .controlSize(.regular)
            Text("正在连接设备…")
                .font(DesignTokens.FontToken.emptyStateTitle)
            Text("请在手表同步页开启蓝牙，并保持在 Mac 附近。")
                .font(DesignTokens.FontToken.body)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }

    /// 未连接空态（原型 `device-empty`：卡片容器 + 内容聚簇居中，主按钮【重新扫描】；卡片顶对齐贴页头，下方留白）。
    private var disconnectedEmptyState: some View {
        DSPanel {
            VStack(spacing: DesignTokens.Space.s3) {
                EmptyStateView(
                    systemImage: "applewatch",
                    title: "未发现 Beecord 设备",
                    message: "确认手表已开机并位于 Mac 附近；按需模式下，请先在手表同步页开启蓝牙。",
                    accessibilityID: "device.emptyState",
                    contentPadding: 0
                )
                DSButton(title: "重新扫描", style: .primary, accessibilityID: "device.scanButton") {
                    viewModel.connectTapped()
                }
                .fixedSize()
            }
            .frame(maxWidth: .infinity, minHeight: DesignTokens.Layout.emptyCardMinHeight)
        }
        .padding(.horizontal, DesignTokens.Space.s5)
    }

    // MARK: - 已连接

    private var connectedArea: some View {
        VStack(spacing: DesignTokens.Space.s3) {
            if let info = viewModel.snapshot.deviceInfo {
                DeviceInfoCard(
                    info: info,
                    isStorageNearlyFull: viewModel.snapshot.isStorageNearlyFull,
                    onDisconnect: viewModel.disconnectTapped
                )
                .padding(.horizontal, DesignTokens.Space.s5)
                FirmwareUpdateCard(info: info, controller: viewModel.firmwareController,
                                   isFileOperationBusy: viewModel.isOperationBusy)
                    .padding(.horizontal, DesignTokens.Space.s5)
            }
            toolbar
                .padding(.horizontal, DesignTokens.Space.s5)
            if viewModel.snapshot.rows.isEmpty {
                EmptyStateView(
                    systemImage: "waveform",
                    title: "设备上没有录音文件",
                    message: "在设备上完成录音后，回到这里同步。",
                    accessibilityID: "device.fileTable.emptyState"
                )
                .frame(maxWidth: .infinity, maxHeight: .infinity)
            } else {
                FileTableView(
                    rows: viewModel.snapshot.rows,
                    selectedIDs: viewModel.selectedIDs,
                    selectionEnabled: viewModel.canEditSelection,
                    onToggle: viewModel.toggleSelection,
                    onRetry: viewModel.retryTapped
                )
                .padding(.horizontal, DesignTokens.Space.s5)
            }
            deleteResultBanner
            stateBanner
            if let progress = viewModel.snapshot.deleteProgress {
                DeviceDeleteProgressBar(progress: progress)
                    .padding(.horizontal, DesignTokens.Space.s5)
                    .padding(.bottom, DesignTokens.Space.s4)
            }
            if let progress = viewModel.snapshot.progress {
                SyncProgressBar(
                    progress: progress,
                    isCancelling: viewModel.snapshot.state == .cancelling,
                    onCancel: viewModel.cancelTapped
                )
                .padding(.horizontal, DesignTokens.Space.s5)
                .padding(.bottom, DesignTokens.Space.s4)
            }
        }
    }

    private var toolbar: some View {
        VStack(spacing: DesignTokens.Space.s2) {
            HStack(spacing: DesignTokens.Space.s3) {
                Toggle("全选", isOn: Binding(
                    get: { viewModel.isSelectAll },
                    set: { _ in viewModel.toggleSelectAll() }
                ))
                .toggleStyle(.checkbox)
                .controlSize(.small)
                .frame(height: DesignTokens.Metrics.smallButtonHeight)
                .accessibilityIdentifier("device.selectAllCheckbox")
                .disabled(!viewModel.canEditSelection)
                DSButton(title: "选择已校验", style: .secondary, size: .small,
                         isEnabled: viewModel.canEditSelection,
                         accessibilityID: "device.selectVerifiedButton") {
                    viewModel.selectVerifiedTapped()
                }
                .fixedSize()
                Text("\(viewModel.snapshot.rows.count) 个文件")
                    .font(DesignTokens.FontToken.toolRow)
                    .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                Spacer()
                Toggle("自动同步", isOn: Binding(
                    get: { viewModel.settings.autoSyncEnabled },
                    set: { viewModel.setAutoSync($0) }
                ))
                .toggleStyle(.checkbox)
                .controlSize(.small)
                .frame(height: DesignTokens.Metrics.smallButtonHeight)
                .accessibilityIdentifier("device.autoSyncToggle")
                .disabled(!viewModel.canEditSelection)
                DSIconButton(systemImage: "arrow.clockwise", accessibilityLabel: "刷新文件列表",
                             size: .small,
                             accessibilityID: "device.refreshButton") {
                    viewModel.refreshTapped()
                }
                .disabled(!viewModel.canRefresh)
            }
            HStack(spacing: DesignTokens.Space.s3) {
                Text(viewModel.selectionSummaryText)
                    .font(DesignTokens.FontToken.control)
                    .foregroundStyle(viewModel.isOperationBusy
                                     ? DesignTokens.ColorToken.stateWarning
                                     : DesignTokens.ColorToken.textSecondary)
                    .lineLimit(1)
                    .accessibilityIdentifier("device.selectionSummary")
                Spacer(minLength: DesignTokens.Space.s2)
                DSButton(title: viewModel.downloadButtonTitle, style: .primary,
                         isEnabled: viewModel.canEditSelection && !viewModel.downloadableIDs.isEmpty,
                         accessibilityID: "device.downloadButton") {
                    viewModel.downloadSelectedTapped()
                }
                .fixedSize()
                DSButton(title: viewModel.deleteButtonTitle, style: .destructive,
                         isEnabled: viewModel.canEditSelection && !viewModel.deletableIDs.isEmpty,
                         accessibilityID: "device.deleteButton") {
                    viewModel.deleteTapped()
                }
                .fixedSize()
            }
        }
    }

    @ViewBuilder
    private var deleteResultBanner: some View {
        if let result = viewModel.snapshot.deleteResult,
           let title = viewModel.deleteResultTitle,
           let detail = viewModel.deleteResultDetail {
            HStack(alignment: .center, spacing: DesignTokens.Space.s3) {
                VStack(alignment: .leading, spacing: DesignTokens.Space.s1) {
                    Text(title)
                        .font(DesignTokens.FontToken.body.weight(.semibold))
                        .accessibilityIdentifier("device.deleteResult.title")
                    Text(detail)
                        .font(DesignTokens.FontToken.control)
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                        .fixedSize(horizontal: false, vertical: true)
                        .accessibilityIdentifier("device.deleteResult.copy")
                }
                .frame(maxWidth: .infinity, alignment: .leading)
                if result.isReconciled && !result.remainingIDs.isEmpty {
                    DSButton(title: "选择剩余文件", style: .secondary, size: .small,
                             accessibilityID: "device.deleteRetryButton") {
                        viewModel.selectRemainingDeleteFilesTapped()
                    }
                    .fixedSize()
                }
            }
            .padding(DesignTokens.Space.s3)
            .background(
                result.isReconciled && result.remainingIDs.isEmpty && result.failures.isEmpty
                    ? DesignTokens.ColorToken.successSoft
                    : DesignTokens.ColorToken.warningSoft,
                in: RoundedRectangle(cornerRadius: DesignTokens.Radius.sm)
            )
            .padding(.horizontal, DesignTokens.Space.s5)
            .accessibilityElement(children: .contain)
            .accessibilityIdentifier("device.deleteResult")
        }
    }

    private var deleteDialog: some View {
        ZStack {
            DesignTokens.ColorToken.scrim
                .ignoresSafeArea()
                .onTapGesture { viewModel.cancelDeleteTapped() }
            DSPanel(padding: DesignTokens.Space.s5) {
                VStack(alignment: .leading, spacing: DesignTokens.Space.s3) {
                    Text("从手表删除 \(viewModel.pendingDeleteRows.count) 条录音？")
                        .font(DesignTokens.FontToken.sectionTitle)
                    Text("仅删除手表中的文件，不会删除 Mac 录音库。")
                        .font(DesignTokens.FontToken.control)
                        .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                    HStack(spacing: DesignTokens.Space.s2) {
                        deleteStat("\(viewModel.pendingDeleteVerifiedCount)", label: "Mac 副本已校验")
                        deleteStat("\(viewModel.pendingDeleteUnsafeCount)", label: "未下载或未校验")
                        deleteStat(DeviceViewModel.sizeText(viewModel.pendingDeleteByteCount), label: "预计释放")
                    }
                    Text(viewModel.pendingDeleteUnsafeCount > 0
                         ? "其中 \(viewModel.pendingDeleteUnsafeCount) 条未下载或未校验，删除后无法恢复。"
                         : "所有选中录音均已在 Mac 录音库中校验，Mac 副本会保留。")
                        .font(DesignTokens.FontToken.control)
                        .foregroundStyle(viewModel.pendingDeleteUnsafeCount > 0
                                         ? DesignTokens.ColorToken.stateWarning
                                         : DesignTokens.ColorToken.textSecondary)
                        .fixedSize(horizontal: false, vertical: true)
                    HStack(spacing: DesignTokens.Space.s2) {
                        Spacer()
                        DSButton(title: "删除手表文件", style: .destructive,
                                 isEnabled: viewModel.canEditSelection && !viewModel.pendingDeleteRows.isEmpty,
                                 accessibilityID: "device.deleteConfirmButton") {
                            viewModel.confirmDeleteTapped()
                        }
                        .fixedSize()
                        DSButton(title: "取消", style: .primary,
                                 accessibilityID: "device.deleteCancelButton") {
                            viewModel.cancelDeleteTapped()
                        }
                        .fixedSize()
                        .keyboardShortcut(.defaultAction)
                    }
                }
                .accessibilityElement(children: .contain)
                .accessibilityIdentifier("device.deleteDialog")
            }
            .frame(width: 420)
        }
    }

    private func deleteStat(_ value: String, label: String) -> some View {
        VStack(spacing: DesignTokens.Space.s1) {
            Text(value)
                .font(DesignTokens.FontToken.body.weight(.semibold))
            Text(label)
                .font(DesignTokens.FontToken.caption)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
        }
        .frame(maxWidth: .infinity)
        .padding(.vertical, DesignTokens.Space.s2)
        .background(DesignTokens.ColorToken.surfaceCard2, in: RoundedRectangle(cornerRadius: DesignTokens.Radius.sm))
    }

    /// 连接态提示条：卡片级失败 / 自动重连中。
    @ViewBuilder
    private var stateBanner: some View {
        switch viewModel.snapshot.state {
        case .failed(let message):
            HStack(spacing: DesignTokens.Space.s2) {
                Image(systemName: "exclamationmark.circle.fill")
                Text(message)
            }
            .font(DesignTokens.FontToken.callout)
            .foregroundStyle(DesignTokens.ColorToken.stateDanger)
            .padding(.horizontal, DesignTokens.Space.s5)
        case .reconnecting:
            HStack(spacing: DesignTokens.Space.s2) {
                ProgressView()
                    .controlSize(.mini)
                Text("连接已断开，正在自动重连…")
            }
            .font(DesignTokens.FontToken.callout)
            .foregroundStyle(DesignTokens.ColorToken.textSecondary)
            .padding(.horizontal, DesignTokens.Space.s5)
        default:
            EmptyView()
        }
    }

    // MARK: - 蓝牙权限面罩

    private func bluetoothOverlay(_ reason: DeviceViewModel.PermissionReason) -> some View {
        VStack(spacing: DesignTokens.Space.s3) {
            Image(systemName: "bluetooth")
                .font(.system(size: DesignTokens.Metrics.emptyIcon))
                .foregroundStyle(DesignTokens.ColorToken.textTertiary)
            Text(reason.title)
                .font(DesignTokens.FontToken.emptyStateTitle)
            Text(reason.message)
                .font(DesignTokens.FontToken.body)
                .foregroundStyle(DesignTokens.ColorToken.textSecondary)
                .multilineTextAlignment(.center)
            HStack(spacing: DesignTokens.Space.s3) {
                DSButton(title: "打开系统设置", style: .primary, accessibilityID: "device.settingsButton") {
                    viewModel.openBluetoothSettings()
                }
                .fixedSize()
                DSButton(title: "重试", style: .secondary, accessibilityID: "device.retryButton") {
                    viewModel.connectTapped()
                }
                .fixedSize()
            }
            .padding(.top, DesignTokens.Space.s1)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .padding(DesignTokens.Space.s8)
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("device.bluetoothOverlay")
    }
}

#Preview("浅色 · 未连接") {
    let appModel = AppModel()
    return DeviceView(viewModel: DeviceViewModel(appModel: appModel, settings: SettingsModel()), appModel: appModel)
}

#Preview("深色 · 未连接") {
    let appModel = AppModel()
    return DeviceView(viewModel: DeviceViewModel(appModel: appModel, settings: SettingsModel()), appModel: appModel)
        .preferredColorScheme(.dark)
}
