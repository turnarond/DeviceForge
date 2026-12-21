/*
 * Copyright (c) 2024-2026 turnarond.
 * All rights reserved.
 *
 * File: FtpDeployWidget.cpp（双面板宿主重构 — Task 4）
 * Date: 2026-07-25
 * Author: turnarond
 *
 * Description: FTP 部署双面板宿主实现。文件浏览/导航/右键操作/拖拽全部下沉
 *              FileBrowserPanel（Task 2/3）；
 *              本类仅保留：工具级批量部署配置（协议/设备/FTPS/端口/清空/重启）+
 *              部署入口（校验 → collectLocalSelection → deployentry::build 装配
 *              纯头目录展开 → startUpload，评审修复轮：widget 为薄调用方）+
 *              远程源按协议/设备变化重建（RemoteFileSource 注入右侧面板）。
 */

#include "FtpDeployWidget.h"
#include "ui/ThemeTokens.h"
#include "FtpDeployBackend.h"
#include "MultiProgressWidget.h"
#include "DeployReport.h"
#include "ui/RemoteFileModel.h"
#include "framework/DeviceInfo.h"
#include "ui/DeviceBusWidget.h"
#include "ui/FileBrowserPanel.h"
#include "ui/IFileSource.h"
#include "ui/LocalFileSource.h"
#include "ui/RemoteFileSource.h"
#include "adapter/FtpAdapter.h"
#include "adapter/ProtocolRegistry.h"
#include "config/ConfigStore.h"
#include "command/RebootPreferences.h"
#include "deploy/DeployEntryBuilder.h"
#include "deploy/DeployPreview.h"
#include "deploy/DeployPreviewDialog.h"
#include "deploy/DeployPreviewRunner.h"
#include "device/DeviceRegistry.h"
#include "task/TaskTemplateEditorDialog.h"
#include "tools/FtpDeployTool/DeployTemplateMap.h"
#include "transfer/AdapterTransferChannel.h"
#include "transfer/LocalPanelTransfer.h"
#include "transfer/TransferExecutor.h"
#include "transfer/TransferScheduler.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QShortcut>
#include <QTableView>
#include <QFrame>
#include <QLabel>
#include <QTimer>
#include <QPointer>
#include <QDateTime>
#include <QStringList>
#include <QFileDialog>
#include <QStandardPaths>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QEventLoop>
#include <QMessageBox>
#include <QProgressDialog>
#include <QtConcurrent>
#include <algorithm>

namespace {

QString registryProtocol(const QString& protocol)
{
    return protocol == QStringLiteral("sftp") ? QStringLiteral("ssh") : protocol;
}

void configureTransferAdapter(const TransferTask& task,
                              const std::shared_ptr<IProtocolAdapter>& adapter)
{
    if (task.protocol == QStringLiteral("ftp")) {
        if (const auto ftp = std::dynamic_pointer_cast<FtpAdapter>(adapter))
            ftp->setUseFtps(task.useFtps);
    }
}

TransferItemResult transferFailure(TransferErrorCode code, const QString& message)
{
    return {TransferState::Failed, {code, message, message, false}, 0, false, 0};
}

TransferItemResult committedWithCleanupFailure(TransferItemResult result,
                                                 TransferErrorCode code,
                                                 const QString& message)
{
    result.state = TransferState::PartiallySucceeded;
    result.error = {code, message, message, false};
    return result;
}

TransferItemResult uncommittedMoveResult(TransferItemResult result,
                                         TransferErrorCode code,
                                         const QString& message)
{
    result.state = TransferState::PartiallySucceeded;
    result.error = {code, message, message, false};
    return result;
}

bool hasNonAtomicSuccess(const TransferTaskSnapshot& snapshot)
{
    return std::any_of(snapshot.itemResults.cbegin(), snapshot.itemResults.cend(),
                       [](const TransferItemResult& result) {
        return result.nonAtomic && hasDeliveredTarget(result);
    });
}

} // namespace

FtpDeployWidget::FtpDeployWidget(QWidget* parent)
    : ToolWidget(parent)
{
    setupUi();
}

FtpDeployWidget::~FtpDeployWidget()
{
    if (m_transferScheduler)
        m_transferScheduler->shutdown();

    QMutexLocker locker(&m_transferCredentialMutex);
    for (auto it = m_transferCredentialVault.begin();
         it != m_transferCredentialVault.end(); ++it) {
        it.value().clear();
    }
    m_transferCredentialVault.clear();
    m_transferCredentialKeys.clear();
}

void FtpDeployWidget::setupUi()
{
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(12, 12, 12, 12);
    mainLayout->setSpacing(6);

    setupToolbar(mainLayout);

    // === 双栏区域 (QSplitter)：FileBrowserPanel 组装 ===
    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setHandleWidth(2);

    m_leftPanel = new FileBrowserPanel(this);
    m_leftPanel->setObjectName("localPanel");
    m_leftPanel->setSource(std::make_shared<LocalFileSource>());

    m_rightPanel = new FileBrowserPanel(this);
    m_rightPanel->setObjectName("remotePanel");
    // 远程源延迟到协议/设备确定后 setSource（onRefreshRemote 首次调用时注入）

    // 面板互指（F5 复制/F6 移动/Tab 切换/拖拽方向语义依赖 peer）
    m_leftPanel->setPeerPanel(m_rightPanel);
    m_rightPanel->setPeerPanel(m_leftPanel);

    // 两个面板共用同一 Scheduler/Executor；面板不知道 worker 和协议对象。
    setupTransferScheduler();

    // 源选择器默认布局：左面板本地（设备下拉隐藏）；右面板=工具栏配置（FTP + 设备，
    // 设备列表在 setDeviceBusWidget 填充）——左面板可再切换远程浏览，右面板恒为部署目标浏览
    m_leftPanel->setSourceProto(QStringLiteral("local"));
    m_rightPanel->setSourceProto(QStringLiteral("ftp"));

    // Task 3：面板源选择器 → 重建对应面板源（blockSignals 防循环见各处理器）
    connect(m_leftPanel, &FileBrowserPanel::sourceChooserChanged, this,
            &FtpDeployWidget::onLeftSourceChanged);
    connect(m_rightPanel, &FileBrowserPanel::sourceChooserChanged, this,
            &FtpDeployWidget::onRightSourceChanged);

    // 方向指示（Task 5）：任一面板路径/选中变化 → 组合左右路径发射（状态栏中央指示）
    // FileBrowserPanel 的 currentPathChanged/selectionChanged 已由面板自身落实（setModel 后连接）
    auto emitDirection = [this]() {
        emit directionChanged(m_leftPanel->currentPath()
                              + QStringLiteral(" → ")
                              + m_rightPanel->currentPath());
    };
    connect(m_leftPanel, &FileBrowserPanel::currentPathChanged, this, emitDirection);
    connect(m_rightPanel, &FileBrowserPanel::currentPathChanged, this, emitDirection);
    connect(m_leftPanel, &FileBrowserPanel::selectionChanged, this, emitDirection);
    connect(m_rightPanel, &FileBrowserPanel::selectionChanged, this, emitDirection);

    // 对比态失效钩子：任一侧列表刷新（导航/重连重试/编辑回传/上传删除）→ 退出对比，
    // 避免拿旧快照着色误导（规格 §3.1）
    auto exitOnListChange = [this]() { if (m_compareActive) exitDirectoryCompare(); };
    connect(m_leftPanel, &FileBrowserPanel::filesChanged, this, exitOnListChange);
    connect(m_rightPanel, &FileBrowserPanel::filesChanged, this, exitOnListChange);

    // 编辑器保存成功 → 全局日志（脱敏：只报路径与字节数，不记内容）
    auto logEditSave = [this](const QString& path, quint64 bytes) {
        appendLog(QStringLiteral("[编辑] %1 已保存（%2 字节）").arg(path).arg(bytes));
    };
    connect(m_leftPanel, &FileBrowserPanel::fileSavedForLog, this, logEditSave);
    connect(m_rightPanel, &FileBrowserPanel::fileSavedForLog, this, logEditSave);

    // 跨双栏目录对比工具条（splitter 上方）与汇总条（splitter 下方）
    setupCompareBar(mainLayout);

    m_splitter->addWidget(m_leftPanel);
    m_splitter->addWidget(m_rightPanel);
    m_splitter->setStretchFactor(0, 1);
    m_splitter->setStretchFactor(1, 1);
    // 已知项（后续处理）：QSplitter 初始按面板 sizeHint 分配，实测左栏约 3/4；
    // setSizes（构造期/showEvent/resizeEvent/延迟）均被内容加载后的重新分配覆盖。
    // 双栏最小宽度已设 430 保证两栏可见。
    mainLayout->addWidget(m_splitter, 1);

    setupCompareSummary(mainLayout);

    setupBottomBar(mainLayout);
    connectBackendSignals();
}

// ============================================================
// 目录对比（v2.12 文件管理增强）
// ============================================================

void FtpDeployWidget::setupCompareBar(QVBoxLayout* mainLayout)
{
    auto* row = new QHBoxLayout();
    row->setSpacing(8);

    m_dirCompareBtn = new QPushButton(QStringLiteral("目录对比  F10"), this);
    m_dirCompareBtn->setObjectName(QStringLiteral("mbDirCompare"));
    m_dirCompareBtn->setCheckable(true);

    m_diffOnlyCheck = new QCheckBox(QStringLiteral("仅显示差异"), this);
    m_diffOnlyCheck->setObjectName(QStringLiteral("mbDiffOnly"));
    m_diffOnlyCheck->setEnabled(false);   // 仅对比态可用

    connect(m_dirCompareBtn, &QPushButton::toggled, this, [this](bool on) {
        if (on) updateDirectoryCompare();
        else exitDirectoryCompare();
    });
    connect(m_diffOnlyCheck, &QCheckBox::toggled, this, [this]() {
        if (m_compareActive) updateDirectoryCompare();   // 重算收缩
    });

    row->addWidget(m_dirCompareBtn);
    row->addWidget(m_diffOnlyCheck);

    m_previewCheck = new QCheckBox(QStringLiteral("部署前预检"), this);
    m_previewCheck->setObjectName(QStringLiteral("mbDeployPreview"));
    m_previewCheck->setToolTip(QStringLiteral("部署前比对右栏设备目录，确认后再上传"));
    m_previewCheck->setChecked(ConfigStore::instance()
        .load(QStringLiteral("ftp.deploy.prefs"), QStringLiteral("preview"))
        .value(QStringLiteral("enabled"), true).toBool());   // 默认开启
    connect(m_previewCheck, &QCheckBox::toggled, this, [](bool on) {
        QVariantMap value;
        value.insert(QStringLiteral("enabled"), on);
        ConfigStore::instance().save(QStringLiteral("ftp.deploy.prefs"),
                                     QStringLiteral("preview"), value);
    });
    row->addWidget(m_previewCheck);
    row->addStretch();
    // 收进「⚙ 部署选项」折叠面板（默认折叠，Ctrl+M 快捷键不受影响）——TC 式上部只留操作行
    if (m_optionsPanel && m_optionsPanel->layout())
        static_cast<QVBoxLayout*>(m_optionsPanel->layout())->addLayout(row);
    else
        mainLayout->addLayout(row);

    // TC 习惯：F10 = 左右栏目录对比（Ctrl+M 保留为兼容快捷键）
    auto* sc = new QShortcut(QKeySequence(Qt::Key_F10), this);
    connect(sc, &QShortcut::activated, this, [this]() { m_dirCompareBtn->toggle(); });
    auto* scLegacy = new QShortcut(QKeySequence(QStringLiteral("Ctrl+M")), this);
    connect(scLegacy, &QShortcut::activated, this, [this]() { m_dirCompareBtn->toggle(); });
}

void FtpDeployWidget::setupCompareSummary(QVBoxLayout* mainLayout)
{
    m_compareSummary = new QLabel(this);
    m_compareSummary->setObjectName(QStringLiteral("mbCompareSummary"));
    m_compareSummary->setHidden(true);
    mainLayout->addWidget(m_compareSummary);
}

void FtpDeployWidget::updateDirectoryCompare()
{
    const auto left = m_leftPanel->fileList();
    const auto right = m_rightPanel->fileList();
    if (left.empty() || right.empty()) {
        // 未连接/空目录不进入对比态（旧快照误导防线）
        QSignalBlocker blocker(m_dirCompareBtn);
        m_dirCompareBtn->setChecked(false);
        m_compareSummary->setText(QStringLiteral("目录对比：需两侧均已加载非空目录"));
        m_compareSummary->setVisible(true);
        return;
    }

    m_compareEntries.clear();
    const auto s = compareDirectories(left, right, &m_compareEntries);
    const bool diffOnly = m_diffOnlyCheck && m_diffOnlyCheck->isChecked();

    m_leftPanel->applyCompareRows(buildSideRows(m_compareEntries, /*leftSide=*/true, diffOnly),
                                  QStringLiteral("远端独有"));
    m_rightPanel->applyCompareRows(buildSideRows(m_compareEntries, /*leftSide=*/false, diffOnly),
                                   QStringLiteral("本地独有"));

    // 行色板按主题切换（appearance.theme == "light"；对比态重进时刷新）
    const bool light = ConfigStore::instance()
        .load(QStringLiteral("appearance"), QStringLiteral("theme"))
        .value(QStringLiteral("theme")).toString() == QStringLiteral("light");
    for (auto* panel : { m_leftPanel, m_rightPanel }) {
        if (auto* model = qobject_cast<RemoteFileModel*>(panel->fileTable()->model()))
            model->setThemeLight(light);
    }

    m_compareActive = true;
    m_diffOnlyCheck->setEnabled(true);
    m_compareSummary->setText(QStringLiteral("对比结果：差异 %1 · 仅左 %2 · 仅右 %3 · 相同 %4")
                                  .arg(s.diff).arg(s.onlyLeft).arg(s.onlyRight).arg(s.same));
    m_compareSummary->setVisible(true);
}

void FtpDeployWidget::exitDirectoryCompare()
{
    m_compareActive = false;
    m_compareEntries.clear();
    if (m_leftPanel) m_leftPanel->clearCompareView();
    if (m_rightPanel) m_rightPanel->clearCompareView();
    if (m_diffOnlyCheck) {
        m_diffOnlyCheck->setEnabled(false);
        QSignalBlocker b(m_diffOnlyCheck);
        m_diffOnlyCheck->setChecked(false);
    }
    if (m_dirCompareBtn) {
        QSignalBlocker b(m_dirCompareBtn);
        m_dirCompareBtn->setChecked(false);
    }
    if (m_compareSummary) m_compareSummary->setHidden(true);
}

void FtpDeployWidget::setupTransferScheduler()
{
    bool concurrencyOk = false;
    int concurrency = ConfigStore::instance()
        .load(QStringLiteral("deploy"), QStringLiteral("concurrency"))
        .value(QStringLiteral("concurrency"), 1)
        .toInt(&concurrencyOk);
    if (!concurrencyOk)
        concurrency = 1;
    concurrency = std::clamp(concurrency, 1, 8);

    m_transferScheduler = std::make_unique<TransferScheduler>(
        concurrency,
        [this](const TransferTask& task,
               int itemIndex,
               const TransferItemRequest& item,
               std::atomic_bool& cancel,
               const TransferScheduler::ProgressSink& progress) {
            return executePanelTransfer(task, itemIndex, item, cancel, progress);
        });
    m_transferScheduler->setEventSink([this](const TransferEvent& event) {
        // Scheduler 会从 submit 线程或 worker 线程发布；统一排队后
        // 才访问 QWidget，同时确保同步冲突终态在 submit 建立 ID 映射之后消费。
        QMetaObject::invokeMethod(this, [this, event] { handleTransferEvent(event); },
                                  Qt::QueuedConnection);
    });

    const auto submitter = [this](TransferTask task) {
        return submitPanelTransfer(std::move(task));
    };
    const auto canceller = [this](const QUuid& taskId) {
        if (m_transferScheduler)
            m_transferScheduler->cancel(taskId);
    };
    m_leftPanel->setTransferSubmitter(submitter);
    m_rightPanel->setTransferSubmitter(submitter);
    m_leftPanel->setTransferCanceller(canceller);
    m_rightPanel->setTransferCanceller(canceller);
}

QUuid FtpDeployWidget::submitPanelTransfer(TransferTask task)
{
    if (!m_transferScheduler || task.items.isEmpty())
        return {};

    const QString protocol = registryProtocol(task.protocol.trimmed().toLower());
    if (protocol == QStringLiteral("local")) {
        task.protocol = QStringLiteral("local");
        task.device = {"localhost", 0, "local", "local", ""};
        task.userIdentity.clear();
        task.credentialKey.clear();
        return m_transferScheduler->submit(std::move(task));
    }
    if (!m_deviceBus
        || (protocol != QStringLiteral("ftp") && protocol != QStringLiteral("ssh")))
        return {};

    const QString deviceIp = !m_remoteSrcDevice.isEmpty()
        ? m_remoteSrcDevice : m_deviceCombo->currentText();
    if (deviceIp.isEmpty())
        return {};

    task.protocol = protocol == QStringLiteral("ssh")
        ? QStringLiteral("sftp") : protocol;
    task.device.ip = deviceIp.toStdString();
    task.device.port = m_remoteSrcPort > 0
        ? m_remoteSrcPort : (protocol == QStringLiteral("ssh") ? 22 : m_portSpin->value());
    task.device.protocol = protocol.toStdString();
    task.userIdentity = m_deviceBus->user();
    task.useFtps = protocol == QStringLiteral("ftp") && m_remoteSrcUseFtps;
    task.credentialKey = QUuid::createUuid().toString(QUuid::WithoutBraces);

    AuthInfo auth;
    auth.user = m_deviceBus->user().toStdString();
    auth.password = m_deviceBus->password().toStdString();
    {
        QMutexLocker locker(&m_transferCredentialMutex);
        m_transferCredentialVault.insert(task.credentialKey, auth);
    }
    auth.clear();

    const QString credentialKey = task.credentialKey;
    const QUuid taskId = m_transferScheduler->submit(std::move(task));
    if (taskId.isNull()) {
        QMutexLocker locker(&m_transferCredentialMutex);
        auto credential = m_transferCredentialVault.find(credentialKey);
        if (credential != m_transferCredentialVault.end()) {
            credential.value().clear();
            m_transferCredentialVault.erase(credential);
        }
        return {};
    }
    {
        QMutexLocker locker(&m_transferCredentialMutex);
        m_transferCredentialKeys.insert(taskId, credentialKey);
    }
    return taskId;
}

AuthInfo FtpDeployWidget::transferCredentials(const QString& key) const
{
    QMutexLocker locker(&m_transferCredentialMutex);
    return m_transferCredentialVault.value(key);
}

TransferItemResult FtpDeployWidget::executePanelTransfer(
    const TransferTask& task,
    int,
    const TransferItemRequest& item,
    std::atomic_bool& cancel,
    const std::function<void(int)>& progress)
{
    const QString adapterProtocol = registryProtocol(task.protocol);
    TransferItemResult result;
    if (adapterProtocol == QStringLiteral("local")) {
        result = executeLocalPanelTransfer(item, cancel, progress);
    } else {
        auto adapter = ProtocolRegistry::instance()->create(adapterProtocol.toStdString());
        if (!adapter) {
            return transferFailure(TransferErrorCode::Unsupported,
                                   tr("协议 %1 不可用").arg(task.protocol));
        }
        configureTransferAdapter(task, adapter);

        AuthInfo credentials = transferCredentials(task.credentialKey);
        AdapterTransferChannel channel(task.protocol, adapter);
        channel.setProgressCallback(progress);
        TransferExecutor executor(channel, task.device, credentials);
        result = executor.execute(item, cancel);
    }
    if (!task.removeSourceAfterCommit)
        return result;

    // 预检失败同样可能 attempts==0；必须原样保留 Failed/NeedsAttention，
    // 只有成功结果才进入“目标已交付、是否清理源”的移动语义。
    if (result.state != TransferState::Succeeded)
        return result;

    if (result.skipped) {
        return uncommittedMoveResult(
            std::move(result), TransferErrorCode::TargetChanged,
            tr("目标同名项已跳过，源文件未删除"));
    }
    if (result.nonAtomic) {
        return uncommittedMoveResult(
            std::move(result), TransferErrorCode::Unsupported,
            tr("目标以非原子方式交付，为避免丢失已保留源文件"));
    }
    if (!hasDeliveredTarget(result))
        return result;

    // Skip 与 nonAtomic 已在上面以明确状态收口；以下仅处理原子提交。
    if (cancel.load()) {
        return committedWithCleanupFailure(
            std::move(result), TransferErrorCode::Cancelled,
            tr("目标已提交，取消已阻止源文件清理"));
    }

    if (item.direction == TransferDirection::Upload
        || adapterProtocol == QStringLiteral("local")) {
        const QString sourcePath = adapterProtocol == QStringLiteral("local")
            ? item.remotePath : item.localPath;
        if (adapterProtocol == QStringLiteral("local")
            && localPathsEquivalent(sourcePath, item.localPath)) {
            return committedWithCleanupFailure(
                std::move(result), TransferErrorCode::TargetChanged,
                tr("源和目标指向同一个本地文件，已阻止源文件清理，请复核"));
        }
        const bool removed = !QFile::exists(sourcePath) || QFile::remove(sourcePath);
        if (removed) {
            result.sourceRemoved = true;
            if (cancel.load()) {
                return committedWithCleanupFailure(
                    std::move(result), TransferErrorCode::Cancelled,
                    tr("目标已提交，源文件已删除，但取消在清理期间到达，请复核"));
            }
            return result;
        }
        return committedWithCleanupFailure(
            std::move(result), TransferErrorCode::LocalIo,
            tr("目标已提交，但本地源文件删除失败"));
    }

    auto cleanupAdapter = ProtocolRegistry::instance()->create(adapterProtocol.toStdString());
    if (!cleanupAdapter) {
        return committedWithCleanupFailure(
            std::move(result), TransferErrorCode::Unsupported,
            tr("目标已提交，但无法创建源清理通道"));
    }
    configureTransferAdapter(task, cleanupAdapter);
    AuthInfo cleanupCredentials = transferCredentials(task.credentialKey);
    AdapterTransferChannel cleanupChannel(task.protocol, cleanupAdapter);
    cleanupChannel.setCancelFlag(&cancel);
    const auto clearCleanupCredentials = [&cleanupChannel, &cleanupCredentials] {
        cleanupChannel.clearCredentials();
        cleanupCredentials.clear();
    };
    if (cancel.load()) {
        clearCleanupCredentials();
        return committedWithCleanupFailure(
            std::move(result), TransferErrorCode::Cancelled,
            tr("目标已提交，取消已阻止远程源文件清理"));
    }
    const bool connected = cleanupChannel.connect(task.device, cleanupCredentials);
    if (cancel.load()) {
        clearCleanupCredentials();
        return committedWithCleanupFailure(
            std::move(result), TransferErrorCode::Cancelled,
            tr("目标已提交，取消已阻止远程源文件清理"));
    }
    const bool removed = connected && cleanupChannel.remove(item.remotePath);
    const bool cancelledDuringCleanup = cancel.load();
    TransferError cleanupError = cleanupChannel.lastError();
    clearCleanupCredentials();
    if (removed) {
        result.sourceRemoved = true;
        if (cancelledDuringCleanup) {
            return committedWithCleanupFailure(
                std::move(result), TransferErrorCode::Cancelled,
                tr("目标已提交，远程源文件已删除，但取消在清理期间到达，请复核"));
        }
        return result;
    }
    if (cancelledDuringCleanup) {
        return committedWithCleanupFailure(
            std::move(result), TransferErrorCode::Cancelled,
            tr("目标已提交，取消已阻止远程源文件清理"));
    }
    QString message = cleanupError.message.isEmpty()
        ? tr("目标已提交，但远程源文件删除失败")
        : tr("目标已提交，但源清理失败：%1").arg(cleanupError.message);
    if (!cleanupError.detail.isEmpty())
        message += tr("（详细信息：%1）").arg(cleanupError.detail);
    return committedWithCleanupFailure(std::move(result), TransferErrorCode::RemoteIo,
                                       message);
}

void FtpDeployWidget::handleTransferEvent(const TransferEvent& event)
{
    // 此方法始终在 GUI 线程；面板只消费值快照。
    if (m_leftPanel)
        m_leftPanel->consumeTransferEvent(event);
    if (m_rightPanel)
        m_rightPanel->consumeTransferEvent(event);

    if (event.type == TransferEventType::TaskFinished) {
        clearTransferCredential(event.snapshot.id);
        const QString detail = event.snapshot.error.message.isEmpty()
            ? QString() : QStringLiteral("：") + event.snapshot.error.message;
        appendLog(tr("双栏传输终态 %1%2")
                      .arg(static_cast<int>(event.snapshot.state))
                      .arg(detail));
        if (hasNonAtomicSuccess(event.snapshot)) {
            appendLog(tr("提示：已完成但使用非原子替换，源文件未自动删除，请复核目标文件"));
        }
    }
}

void FtpDeployWidget::clearTransferCredential(const QUuid& taskId)
{
    QMutexLocker locker(&m_transferCredentialMutex);
    const QString key = m_transferCredentialKeys.take(taskId);
    auto credential = m_transferCredentialVault.find(key);
    if (credential == m_transferCredentialVault.end())
        return;
    credential.value().clear();
    m_transferCredentialVault.erase(credential);
}

void FtpDeployWidget::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
}

void FtpDeployWidget::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    // 双栏 50:50 在构造期用 QTimer 延迟设置（见 setupUi 末尾）
}

void FtpDeployWidget::setupToolbar(QVBoxLayout* mainLayout)
{
    // 工具栏容器：两行布局（v2.15 波3 任务13 方案 C，窄屏不再右侧裁切）
    //   第 1 行 = 连接组（协议/设备/端口/FTPS/状态点）│ 分隔条 │ 主操作（刷新/部署/保存为模板）
    //   第 2 行 = 部署选项（清空/重启及重启四参）│ 分隔条 │ 结果操作（导出报告/重试失败设备）
    auto* toolbarWidget = new QWidget(this);
    toolbarWidget->setObjectName("deployToolbar");
    auto* toolbar = new QVBoxLayout(toolbarWidget);
    toolbar->setContentsMargins(0, 0, 0, 0);
    toolbar->setSpacing(4);   // 两行行间距

    auto* row1 = new QHBoxLayout();   // 连接与执行
    row1->setSpacing(6);              // 组间间距
    auto* row2 = new QHBoxLayout();   // 选项与结果
    row2->setSpacing(6);              // 组间间距

    // === 连接组：协议 | 设备 | 端口 | FTPS 加密 | 连接状态点 ===
    auto* connGroup = new QHBoxLayout();
    connGroup->setSpacing(4);   // 标签紧贴控件（QLabel 后紧跟控件，2-4px）

    connGroup->addWidget(new QLabel("协议:", this));
    m_protocolCombo = new QComboBox(this);
    m_protocolCombo->addItem("FTP");
    m_protocolCombo->addItem("SFTP");
    m_protocolCombo->setFixedWidth(80);
    connect(m_protocolCombo, &QComboBox::currentTextChanged, this, [this](const QString& proto) {
        if (proto == "SFTP") {
            m_portSpin->setValue(22);
            m_ftpsCheck->setEnabled(false);
        } else {
            m_portSpin->setValue(21);
            m_ftpsCheck->setEnabled(true);
        }
        // 工具栏协议 → 右面板源选择器显示同步（blockSignals 防循环；重建走 onRefreshRemote）
        if (m_rightPanel)
            m_rightPanel->setSourceProto(proto == "SFTP" ? QStringLiteral("sftp")
                                                         : QStringLiteral("ftp"));
        // 协议变化 → 远程源重建 + 刷新（setSource 导航到根目录）
        onRefreshRemote();
    });
    connGroup->addWidget(m_protocolCombo);

    connGroup->addWidget(new QLabel("设备:", this));
    m_deviceCombo = new QComboBox(this);
    m_deviceCombo->setMinimumWidth(160);
    m_deviceCombo->setToolTip("选择目标设备（多选支持——从设备总线同步）");
    // 设备切换 → 远程源重建 + 刷新（程序化填充期间 blockSignals，见 setDeviceBusWidget）
    connect(m_deviceCombo, &QComboBox::currentTextChanged, this, [this](const QString& dev) {
        if (m_rightPanel) m_rightPanel->setSourceDevice(dev);   // 右面板显示同步（blockSignals）
        onRefreshRemote();
    });
    connGroup->addWidget(m_deviceCombo);

    connGroup->addWidget(new QLabel("端口:", this));
    m_portSpin = new QSpinBox(this);
    m_portSpin->setRange(1, 65535);
    m_portSpin->setValue(21);
    connGroup->addWidget(m_portSpin);

    m_ftpsCheck = new QCheckBox("FTPS 加密", this);
    connGroup->addWidget(m_ftpsCheck);

    // 连接状态点（圆形指示灯）：灰=未连接/未配置，灰闪=连接中，青绿=连接成功，红=连接失败
    // 底色由代码动态设置（固定暗色版，双主题下对比度足够——指示点非文字），圆角见双 QSS
    m_connStatusDot = new QLabel(this);
    m_connStatusDot->setObjectName("connStatusDot");
    m_connStatusDot->setFixedSize(10, 10);
    m_connStatusDot->setToolTip("远程连接状态：灰=未连接，灰闪=连接中，青绿=已连接，红=连接失败");
    // 灰闪定时器必须先于首次 setConnState 创建（setConnState 的静态态分支会停表）
    m_connFlashTimer = new QTimer(this);
    m_connFlashTimer->setInterval(500);
    connect(m_connFlashTimer, &QTimer::timeout, this, [this]() {
        if (!m_connStatusDot) return;
        m_connFlashOn = !m_connFlashOn;
        const bool darkTheme = ConfigStore::instance()
            .load(QStringLiteral("appearance"), QStringLiteral("theme"))
            .value(QStringLiteral("theme")).toString() != QStringLiteral("light");
        m_connStatusDot->setStyleSheet(
            QStringLiteral("background-color: %1;")
                .arg((m_connFlashOn ? tokens::color(tokens::Token::TextDim, darkTheme)
                                    : tokens::color(tokens::Token::TextMuted, darkTheme)).name()));
    });
    setConnState(RemoteConnState::Unknown);
    // 精简（TC 风格）：协议/设备/端口/FTPS 不再占主界面——协议与端口由右面板源
    // 选择器 / 设备档案驱动（部署链路仍读这些控件，故保留对象但整体隐藏）。
    auto* connHolder = new QWidget(this);
    connHolder->setObjectName(QStringLiteral("deployConnHolder"));
    connHolder->setLayout(connGroup);
    connHolder->setVisible(false);
    // 连接状态点保留可见（操作者需要看连接结果），移入操作行
    connGroup->removeWidget(m_connStatusDot);
    row1->addWidget(m_connStatusDot);

    // === 组间分隔条（QFrame VLine，石墨窄条） ===
    auto* separator = new QFrame(this);
    separator->setObjectName("toolbarSeparator");
    separator->setFrameShape(QFrame::VLine);
    separator->setFrameShadow(QFrame::Plain);
    separator->setFixedWidth(1);

    // 连接组已隐藏（connHolder），分隔条仅作组间视觉分组保留
    row1->addWidget(separator);

    // === 部署选项组（第 2 行）：清空 | 重启（+ 协议/命令/超时/重试四参） ===
    auto* deployGroup = new QHBoxLayout();
    deployGroup->setSpacing(4);

    m_clearCheck = new QCheckBox("部署前清空远程", this);
    deployGroup->addWidget(m_clearCheck);

    m_rebootCheck = new QCheckBox("部署后重启", this);
    deployGroup->addWidget(m_rebootCheck);
    deployGroup->addWidget(new QLabel(QStringLiteral("协议:"), this));
    m_rebootProtocolCombo = new QComboBox(this);
    m_rebootProtocolCombo->addItem("Telnet", "telnet");
    m_rebootProtocolCombo->addItem("SSH", "ssh");
    m_rebootProtocolCombo->setFixedWidth(70);
    deployGroup->addWidget(m_rebootProtocolCombo);
    deployGroup->addWidget(new QLabel(QStringLiteral("命令:"), this));
    m_rebootCommandEdit = new QLineEdit(QStringLiteral("reboot"), this);
    m_rebootCommandEdit->setFixedWidth(110);
    deployGroup->addWidget(m_rebootCommandEdit);
    deployGroup->addWidget(new QLabel(QStringLiteral("超时:"), this));
    m_rebootTimeoutSpin = new QSpinBox(this);
    m_rebootTimeoutSpin->setRange(1, 120);
    m_rebootTimeoutSpin->setValue(10);
    m_rebootTimeoutSpin->setSuffix(QStringLiteral("s"));
    m_rebootTimeoutSpin->setFixedWidth(55);
    deployGroup->addWidget(m_rebootTimeoutSpin);
    deployGroup->addWidget(new QLabel(QStringLiteral("重试:"), this));
    m_rebootRetrySpin = new QSpinBox(this);
    m_rebootRetrySpin->setRange(0, 3);
    m_rebootRetrySpin->setValue(1);
    m_rebootRetrySpin->setFixedWidth(45);
    deployGroup->addWidget(m_rebootRetrySpin);

    const RebootOptions rebootPrefs = rebootOptionsFromMap(
        ConfigStore::instance().load(QStringLiteral("ftp.deploy.prefs"), QStringLiteral("reboot")));
    m_rebootProtocolCombo->setCurrentIndex(rebootPrefs.protocol == "ssh" ? 1 : 0);
    m_rebootCommandEdit->setText(QString::fromStdString(rebootPrefs.command));
    m_rebootTimeoutSpin->setValue(rebootPrefs.timeoutSec);
    m_rebootRetrySpin->setValue(rebootPrefs.retryCount);
    const auto saveRebootPrefs = [this]() {
        RebootOptions options;
        options.protocol = m_rebootProtocolCombo->currentData().toString().toStdString();
        options.command = m_rebootCommandEdit->text().trimmed().toStdString();
        options.timeoutSec = m_rebootTimeoutSpin->value();
        options.retryCount = m_rebootRetrySpin->value();
        ConfigStore::instance().save(QStringLiteral("ftp.deploy.prefs"), QStringLiteral("reboot"),
                                     rebootOptionsToMap(options));
    };
    connect(m_rebootProtocolCombo, &QComboBox::currentIndexChanged, this, [saveRebootPrefs](int) { saveRebootPrefs(); });
    connect(m_rebootCommandEdit, &QLineEdit::editingFinished, this, [saveRebootPrefs]() { saveRebootPrefs(); });
    connect(m_rebootTimeoutSpin, &QSpinBox::valueChanged, this, [saveRebootPrefs](int) { saveRebootPrefs(); });
    connect(m_rebootRetrySpin, &QSpinBox::valueChanged, this, [saveRebootPrefs](int) { saveRebootPrefs(); });
    const auto updateRebootControls = [this](bool enabled) {
        m_rebootProtocolCombo->setEnabled(enabled);
        m_rebootCommandEdit->setEnabled(enabled);
        m_rebootTimeoutSpin->setEnabled(enabled);
        m_rebootRetrySpin->setEnabled(enabled);
    };
    connect(m_rebootCheck, &QCheckBox::toggled, this, updateRebootControls);
    updateRebootControls(m_rebootCheck->isChecked());

    // 部署选项收进可折叠面板（默认折叠；⚙ 部署选项 切换）
    m_optionsPanel = new QWidget(this);
    m_optionsPanel->setObjectName("deployOptionsPanel");
    auto* optLayout = new QVBoxLayout(m_optionsPanel);
    optLayout->setContentsMargins(0, 0, 0, 0);
    optLayout->setSpacing(4);
    optLayout->addLayout(deployGroup);
    m_optionsPanel->setVisible(false);

    // 「⟳ 刷新」按钮（2026-08-12 修复波回归：onRefreshRemote 的 UI 入口）
    m_refreshBtn = new QPushButton("⟳ 刷新", this);
    m_refreshBtn->setObjectName("refreshBtn");
    m_refreshBtn->setToolTip("重新连接远程并刷新文件列表");
    connect(m_refreshBtn, &QPushButton::clicked, this, &FtpDeployWidget::onRefreshRemote);
    row1->addWidget(m_refreshBtn);

    m_deployBtn = new QPushButton(this);
    m_deployBtn->setObjectName("btnPrimary");
    m_deployBtn->setMinimumHeight(30);
    connect(m_deployBtn, &QPushButton::clicked, this, &FtpDeployWidget::onDeployClicked);
    // 初始文本「▶ 部署」：设备总线同步前不显示台数；
    // 同步后由 setDeviceBusWidget → updateDeployBtnText() 更新为
    // 「▶ 部署到 N 台设备」（N=已选中数）或「▶ 部署（未选择设备）」（v2.16-B 任务4b）
    m_deployBtn->setText(QStringLiteral("▶ 部署"));
    row1->addWidget(m_deployBtn);

    // v2.14 #49-2 第三腿：「保存为模板」——把当前单次部署配置固化为任务模板
    m_saveTemplateBtn = new QPushButton(QStringLiteral("模板"), this);
    m_saveTemplateBtn->setObjectName(QStringLiteral("deploySaveTemplateBtn"));
    m_saveTemplateBtn->setToolTip(QStringLiteral(
        "把当前文件清单、目标目录与勾选设备固化为可复用的任务模板（部署前清空/FTPS/端口等连接配置不进模板）"));
    connect(m_saveTemplateBtn, &QPushButton::clicked, this, &FtpDeployWidget::onSaveAsTemplateClicked);
    row1->addWidget(m_saveTemplateBtn);
    row1->addStretch();

    // === 结果操作组（v2.8 Task 5）：导出报告 | 重试失败设备（部署结束后点亮） ===
    auto* resultSeparator = new QFrame(this);
    resultSeparator->setObjectName("toolbarSeparator");
    resultSeparator->setFrameShape(QFrame::VLine);
    resultSeparator->setFrameShadow(QFrame::Plain);
    resultSeparator->setFixedWidth(1);

    auto* resultGroup = new QHBoxLayout();
    resultGroup->setSpacing(4);

    m_exportReportBtn = new QPushButton(QStringLiteral("⬇ 报告"), this);
    m_exportReportBtn->setToolTip(
        QStringLiteral("导出最近一轮部署报告（CSV 归档 / HTML 打印）"));
    m_exportReportBtn->setEnabled(false);   // 首轮部署结束（finished 回调）后点亮
    connect(m_exportReportBtn, &QPushButton::clicked,
            this, &FtpDeployWidget::onExportReportClicked);
    resultGroup->addWidget(m_exportReportBtn);

    m_retryBtn = new QPushButton(QStringLiteral("↻ 重试"), this);
    m_retryBtn->setToolTip(
        QStringLiteral("把上一轮失败的设备单独重新部署（沿用上次文件/目录/选项；取消的设备不在重试范围）"));
    m_retryBtn->setEnabled(false);          // 存在失败台次时才点亮
    connect(m_retryBtn, &QPushButton::clicked,
            this, &FtpDeployWidget::onRetryFailedClicked);
    resultGroup->addWidget(m_retryBtn);

    // 结果分隔条 + 结果操作组移入操作行（stretch 之后右对齐）
    row1->addWidget(resultSeparator);
    row1->addLayout(resultGroup);

    // ⚙ 部署选项（清空远程/重启四参；默认折叠保持上部干净）
    auto* optionsBtn = new QPushButton(QStringLiteral("⚙"), this);
    optionsBtn->setObjectName("deployOptionsBtn");
    optionsBtn->setToolTip(QStringLiteral("部署选项：部署前清空远程 / 部署后重启（协议/命令/超时/重试）"));
    optionsBtn->setFixedWidth(34);
    optionsBtn->setCheckable(true);
    connect(optionsBtn, &QPushButton::toggled, this, [this](bool on) {
        if (m_optionsPanel) m_optionsPanel->setVisible(on);
    });
    row1->addWidget(optionsBtn);

    toolbar->addLayout(row1);
    toolbar->addWidget(m_optionsPanel);
    // 焦点序：操作行（状态点/刷新/部署/保存模板/导出/重试/⚙选项）→ 折叠的部署选项面板。
    // 连接参数行已隐藏，Tab 序不再经过它。

    mainLayout->addWidget(toolbarWidget);
}

void FtpDeployWidget::setupBottomBar(QVBoxLayout* mainLayout)
{
    // 多设备进度（部署按钮已移至工具栏部署组，2026-08-12 布局修复波）
    m_multiProgress = new MultiProgressWidget(this);
    connect(m_multiProgress, &MultiProgressWidget::cancelRequested, [this]() {
        if (m_backend) m_backend->cancelUpload();
    });
    mainLayout->addWidget(m_multiProgress);
}

void FtpDeployWidget::connectBackendSignals()
{
    if (!m_backend) return;
    m_backend->setProgressCallback([this](int pct) {
        QMetaObject::invokeMethod(this, [this, pct]() {
            m_multiProgress->setOverallProgress(pct);
        }, Qt::QueuedConnection);
    });
    // per-device 进度管道（v2.8 Task 4）：后端已完成 kOverallKey 分流，
    // 此处收到的 key 恒为 "ip:port"，直接派发到对应行。回调从 Runner 池线程
    // 触发 → 统一 QueuedConnection 编组到 GUI 线程（既有模式）
    m_backend->setDeviceProgressCallback([this](const std::string& key, int pct) {
        const QString devKey = QString::fromStdString(key);
        QMetaObject::invokeMethod(this, [this, devKey, pct]() {
            m_multiProgress->setDeviceProgress(devKey, pct);
        }, Qt::QueuedConnection);
    });
    m_backend->setLogCallback([this](const std::string& msg) {
        QMetaObject::invokeMethod(this, [this, msg]() {
            appendLog(QString::fromStdString(msg));
        }, Qt::QueuedConnection);
    });
    m_backend->setFinishedCallback(
        [this](bool ok, const std::vector<std::string>& successes,
               const std::vector<std::string>& failures) {
            QMetaObject::invokeMethod(this, [this, ok, successes, failures]() {
                m_deployBtn->setEnabled(true);
                m_saveTemplateBtn->setEnabled(true);   // v2.14 #49-2：与部署按钮同节奏复明
                // 更新每个设备的状态
                for (const auto& key : successes)
                    m_multiProgress->setDeviceStatusByKey(
                        QString::fromStdString(key), true);
                for (const auto& key : failures)
                    m_multiProgress->setDeviceStatusByKey(
                        QString::fromStdString(key), false);
                // G2 补全：Backend 结果映射把 Cancelled 排除在两列之外（串行
                // 等价裁定，m_finishedCb 签名不可改），取消集由 Widget 侧做
                // 差集还原：本轮注册键 − 成功 − 失败 ＝ 取消。键公式与行注册/
                // 重试匹配严格同源（d.ip + ":" + m_lastPort）；重试轮行表只含
                // 子集，差集中未注册键由 setDeviceCancelled 静默忽略
                for (const auto& d : m_lastDevices) {
                    const std::string key = d.ip + ":" + std::to_string(m_lastPort);
                    const bool settled =
                        std::find(successes.begin(), successes.end(), key)
                            != successes.end()
                        || std::find(failures.begin(), failures.end(), key)
                               != failures.end();
                    if (!settled) {
                        m_multiProgress->setDeviceCancelled(
                            QString::fromStdString(key));
                    }
                }
                int total = static_cast<int>(successes.size() + failures.size());
                int done = static_cast<int>(successes.size());
                // 总条语义＝批量生命周期进度：全部台次已出结果即置满，成败比例
                // 由收尾文案与行级着色承载——失败收场归零会与 summary 并存矛盾
                m_multiProgress->setOverallProgress(100);
                m_multiProgress->setFinishedSummary(done, total);
                // v2.8 Task 5：缓存失败清单并按结果点亮结果操作按钮。
                // failures 仅含 Failed 台次（Backend 结果映射把 Cancelled 排除在
                // 两列之外）——重试口径只含 Failed，与设计语义边界一致
                m_lastFailures = failures;
                m_retryBtn->setEnabled(!failures.empty());
                m_exportReportBtn->setEnabled(true);   // 本轮报告已由 Backend 缓存
                if (ok && !successes.empty()) {
                    appendLog(QString("✅ 部署完成 — 成功: %1, 失败: %2")
                        .arg(successes.size()).arg(failures.size()));
                    // 自动刷新远程面板
                    onRefreshRemote();
                } else {
                    appendLog("❌ 部署失败");
                }
            }, Qt::QueuedConnection);
        });
}

void FtpDeployWidget::onDeployClicked()
{
    if (!m_deviceBus) { appendLog("设备总线未关联"); return; }

    // v2.16-B 任务4b（规格 §3 第 5 条、§6①）：未选择设备＝没有目标——废除
    // 「空选中隐式展开为全部设备」兜底（现场"开程序直接点部署=全量刷"自此被拒）。
    // 检查排在 m_backend 判空**之前**：没有目标时「后端未就绪」还不是操作员的问题；
    // 也与任务模板执行链同口径（空目标即拒绝早已是模板链四处的一致语义），
    // 本条消除的正是"单发/模板两套语义并存"。两条分支各自可达由
    // tst_deploy_toolbar_layout 实验组+对照组钉桩。
    auto devices = m_deviceBus->selectedDevices();
    if (devices.empty()) {
        appendLog("未选择目标设备，请在设备栏选择至少一台");
        return;
    }
    if (!m_backend) { appendLog("Backend 未就绪"); return; }
    // 左侧面板可切远程浏览源（Task 3）：部署语义=从左侧本地收集文件，远程源时拒绝——
    // 后端按本地路径上传，远程路径会误传（批量部署目标始终按工具栏配置执行）
    if (m_leftPanel->source() && m_leftPanel->source()->sourceId() != "local") {
        appendLog("左侧面板当前为远程浏览源，请切换为「本地」后再部署");
        return;
    }
    const auto selections = collectLocalSelection();
    if (selections.empty()) { appendLog("请先在左侧本地面板中选中要部署的文件"); return; }

    // 部署目标目录 = 右侧远程面板当前目录（远程路径栏已在面板内置）；
    // 空路径回退根目录（远程源延迟注入时 currentPath() 为空——SFTP 空路径会
    // 上传到登录 cwd 而非根目录，必须显式回退 "/"）
    QString remotePath = m_rightPanel ? m_rightPanel->currentPath() : QStringLiteral("/");
    if (remotePath.isEmpty()) remotePath = QStringLiteral("/");

    // v2.15 任务9 评审修复轮 I-1/I-2：目录在**入口**按点击时刻实况分类展开
    // （deployentry::build 装配纯头，三入口同口径）——无目录=扁平清单逐字不变；
    // 含目录=每条目本地+远端全路径（顶层文件扁平项+目录镜像项）。
    // 拒绝（超上限/根退化/空目录）走中文日志闸，不静默放行。
    std::vector<std::string> files;
    std::vector<std::string> entryRemotePaths;
    QList<folderexpand::ExpandedFile> expandedItems;   // 单发腿不消费（保存为模板专用）
    QString rejectReason;
    if (!deployentry::build(selections, remotePath, files, entryRemotePaths,
                            expandedItems, rejectReason)) {
        appendLog(rejectReason);
        return;
    }
    if (!entryRemotePaths.empty())
        appendLog(QStringLiteral("目录展开：%1 个目录/文件条目已展开为 %2 个文件条目（远端结构镜像）")
                      .arg(selections.size()).arg(entryRemotePaths.size()));

    // 部署前预检（v2.20）：同一份装配产物用于比对与真正部署，不重新展开。
    if (m_previewCheck && m_previewCheck->isChecked()) {
        const QString deviceLabel = (m_rightPanel && m_rightPanel->source())
            ? m_rightPanel->source()->displayName() : QString();
        const int uncheckedDevices = static_cast<int>(devices.size()) - 1;
        if (!runDeployPreviewGate(remotePath, files, entryRemotePaths,
                                  deviceLabel, uncheckedDevices))
            return;   // 用户取消
    }

    const bool clearBefore = m_clearCheck->isChecked();
    const bool rebootAfter = m_rebootCheck->isChecked();
    const std::string protocol = currentProtocol();
    const bool useFtps = m_ftpsCheck->isChecked();
    const int port = m_portSpin->value();

    // 缓存本次部署请求（v2.8 Task 5 失败重试依据）：放在全部校验通过之后，
    // 校验失败的点击不会覆盖上一轮有效请求。v2.15 任务9 缓存**展开产物**
    // （files+entryRemotePaths）：重试与首轮同清单、requestKey 逐字一致才续传
    m_lastDevices = devices;
    m_lastFiles = files;
    m_lastEntryRemotePaths = entryRemotePaths;
    m_lastRemotePath = remotePath.toStdString();
    m_lastClearBefore = clearBefore;
    m_lastRebootAfter = rebootAfter;
    m_lastProtocol = protocol;
    m_lastUseFtps = useFtps;
    m_lastPort = port;

    startDeployment(devices, files, remotePath, clearBefore, rebootAfter,
                    protocol, useFtps, port, entryRemotePaths, QString());
}

// v2.14 #49-2 第三腿：「保存为模板」按钮槽——采集与部署入口同源（左面板远程浏览源
// /空文件清单两拒绝分支文案同部署口径；v2.15 任务9 起含目录选择经装配纯头
// deployentry::build 同口径展开，拒绝文案=纯头中文逐字），映射交 DeployTemplateMap.h 纯函数，
// 编辑走 #54 同一模态对话框，落库经主窗口注入的 std::function 缝（widget 不直连 store）。
void FtpDeployWidget::onSaveAsTemplateClicked()
{
    if (!m_deviceBus) { appendLog("设备总线未关联"); return; }
    // 与部署入口同源的拒绝分支（远程浏览源/空文件清单）
    if (m_leftPanel->source() && m_leftPanel->source()->sourceId() != "local") {
        appendLog("左侧面板当前为远程浏览源，请切换为「本地」后再保存模板");
        return;
    }
    const auto selections = collectLocalSelection();
    if (selections.empty()) { appendLog("请先在左侧本地面板中选中要部署的文件"); return; }

    QString remoteDir = m_rightPanel ? m_rightPanel->currentPath() : QStringLiteral("/");
    if (remoteDir.isEmpty()) remoteDir = QStringLiteral("/");   // 与映射层就地回退双保险（幂等）

    // v2.15 任务9 评审修复轮：与部署入口同走装配纯头 deployentry::build——含目录时
    // 映射层走 items 全量承载（expandedItems 非空→只产 items 数组、不写 files 键），
    // 纯文件选择维持 v2.14 简写组装（files+remoteDirectory 逐字不变）。
    std::vector<std::string> files;
    std::vector<std::string> entryRemotePaths;   // 本入口不消费（单发腿专用）
    QList<folderexpand::ExpandedFile> expandedItems;
    QString rejectReason;
    if (!deployentry::build(selections, remoteDir, files, entryRemotePaths,
                            expandedItems, rejectReason)) {
        appendLog(rejectReason);
        return;
    }
    if (!expandedItems.isEmpty())
        appendLog(QStringLiteral("目录展开：%1 个目录/文件条目已展开为 %2 个文件条目（远端结构镜像）")
                      .arg(selections.size()).arg(expandedItems.size()));

    deploymap::OnceConfig cfg;
    cfg.protocol = QString::fromStdString(currentProtocol());
    // entry 模式下 localFiles 为展开后本地路径（映射层非空 expandedItems 时忽略
    // files 键，parseDeployItems 契约；填入仅为字段自洽）；扁平模式=原始选择
    for (const auto& f : files) cfg.localFiles << QString::fromStdString(f);
    cfg.expandedItems = expandedItems;
    cfg.remoteDirectory = remoteDir;
    for (const auto& profile : m_deviceBus->selectedDeviceProfiles()) {
        // 过滤遗留 pill 的空 deviceId；过滤后为空＝未绑定（同部署语义），
        // 刻意不展开成"全部设备"——模板执行期按绑定档案解析
        if (!profile.deviceId.empty())
            cfg.deviceIds.push_back(profile.deviceId);
    }
    cfg.rebootAfter = m_rebootCheck->isChecked();
    cfg.rebootCommand = m_rebootCommandEdit->text();
    cfg.rebootProtocol = m_rebootProtocolCombo->currentData().toString();
    cfg.rebootTimeoutSec = m_rebootTimeoutSpin->value();
    cfg.rebootRetryCount = m_rebootRetrySpin->value();

    TaskTemplate initial = deploymap::buildTemplateFromOnceConfig(cfg);
    const std::vector<DeviceProfile> known = m_registry ? m_registry->list() : std::vector<DeviceProfile>{};
    TaskTemplateEditorDialog dlg(initial, known, this);
    if (dlg.exec() != QDialog::Accepted) return;
    TaskTemplate result;
    if (!dlg.collect(&result)) return;              // 校验失败：对话框内已弹警告并停留

    if (!m_saveChannel) { appendLog("模板保存通道未接线"); return; }
    QString reason;
    QString savedName;   // channel 成功时回传实际落库名（改名分支≠入站 result.name）
    if (m_saveChannel(result, &reason, &savedName)) {
        appendLog(QStringLiteral("已保存为模板「%1」，可在设备任务中心查看")
                      .arg(savedName.isEmpty() ? QString::fromStdString(result.name) : savedName));
    } else {
        appendLog(QStringLiteral("模板未保存：%1").arg(reason.isEmpty()
            ? QStringLiteral("存储拒绝") : reason));
    }
}

bool FtpDeployWidget::runDeployPreviewGate(const QString& remotePath,
                                           const std::vector<std::string>& files,
                                           const std::vector<std::string>& entryRemotePaths,
                                           const QString& deviceLabel,
                                           int uncheckedDevices)
{
    if (!m_remoteSource || !m_remoteSource->isConnected()) {
        appendLog(QStringLiteral("预检：右侧远程面板未连接，无法比对"));
        return QMessageBox::question(
                   this, QStringLiteral("预检不可用"),
                   QStringLiteral("右侧远程面板未连接，无法预检。是否跳过预检继续部署？"),
                   QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
               == QMessageBox::Yes;
    }

    const QList<PlannedEntry> planned = deploypreview::buildPlannedEntries(
        files, entryRemotePaths, remotePath,
        [](const QString& path) { return static_cast<qint64>(QFileInfo(path).size()); });

    // 工作线程只持有本地拷贝：loop.exec() 嵌套事件循环期间右栏可能 detach/换源，
    // m_remoteSource 会被 reset（同 onRefreshRemote 的 shared_ptr 拷贝约定，worker
    // 持有期间源不被析构）；QPointer 守卫 widget 已销毁的情形。错误与条目在同一个
    // ListOutcome 里返回（list 与 lastError 仍是两次加锁，接口无原子组合原语）。
    const auto source = m_remoteSource;
    const QPointer<FtpDeployWidget> self(this);
    DeployPreviewRunner runner;
    runner.setRemoteLister([source, self](const QString& dir) {
        DeployPreviewRunner::ListOutcome outcome;
        if (!self) {
            outcome.error = QStringLiteral("部署页已关闭，预检中止");
            return outcome;
        }
        outcome.entries = source->list(dir);
        outcome.error = source->lastError();
        outcome.ok = outcome.error.isEmpty();
        return outcome;
    });

    QProgressDialog progress(QStringLiteral("正在比对远端目录…"), QStringLiteral("取消"),
                             0, 0, this);   // 不确定进度：总数已知但列举耗时未知
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);

    DeployPreview preview;
    QStringList errors;
    bool cancelled = false;
    QEventLoop loop;
    connect(&runner, &DeployPreviewRunner::finished, &loop,
            [&](const DeployPreview& result, const QStringList& errs) {
                preview = result;
                errors = errs;
                loop.quit();
            });
    connect(&runner, &DeployPreviewRunner::progressed, &progress,
            [&progress](int done, int total) {
                progress.setLabelText(
                    QStringLiteral("正在比对远端目录…（%1/%2）").arg(done).arg(total));
            });
    connect(&progress, &QProgressDialog::canceled, &loop, [&]() {
        cancelled = true;
        runner.cancel();
        loop.quit();
    });

    runner.start(planned);
    loop.exec();
    runner.waitForFinished();
    // QProgressDialog::closeEvent 会 emit canceled()（Qt 实现），若在判定前 close，
    // 正常完成也会被当成用户取消（cancelled=true → 永远 return false）。故先判取消
    // 并早退（此时对话框已由 cancel() 隐藏），成功路径先断开 canceled 连接再 close。
    if (cancelled)
        return false;
    disconnect(&progress, &QProgressDialog::canceled, &loop, nullptr);
    progress.close();

    if (!errors.isEmpty()) {
        const auto answer = QMessageBox::warning(
            this, QStringLiteral("预检失败"),
            QStringLiteral("以下目录无法比对：\n%1\n\n是否跳过预检继续部署？")
                .arg(errors.join(QLatin1Char('\n'))),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer != QMessageBox::Yes)
            return false;
        appendLog(QStringLiteral("用户选择跳过预检继续部署：%1").arg(errors.join(QStringLiteral("; "))));
        return true;
    }

    DeployPreviewDialog dialog(preview, deviceLabel, uncheckedDevices, this);
    return dialog.exec() == QDialog::Accepted;
}

void FtpDeployWidget::startDeployment(const std::vector<DeviceInfo>& devices,
                                      const std::vector<std::string>& files,
                                      const QString& remotePath,
                                      bool clearBefore, bool rebootAfter,
                                      const std::string& protocol, bool useFtps,
                                      int port,
                                      const std::vector<std::string>& entryRemotePaths,
                                      const QString& logPrefix)
{
    AuthInfo auth;
    auth.user = m_deviceBus->user().toStdString();
    auth.password = m_deviceBus->password().toStdString();
    m_backend->bindCredentials(auth);
    m_backend->bindDevices(devices);

    m_deployBtn->setEnabled(false);
    m_saveTemplateBtn->setEnabled(false);   // v2.14 #49-2：部署进行中禁用保存模板（同节奏）
    // 新一轮批量启动：结果操作按钮先熄灭（finished 回调按本轮结果重新点亮）
    m_exportReportBtn->setEnabled(false);
    m_retryBtn->setEnabled(false);

    // #29：行键 "ip:port" 去重后计数，避免重复设备被面板吞行而文案仍报 N 台
    QSet<QString> seenKeys;
    for (const auto& d : devices)
        seenKeys.insert(QString::fromStdString(d.ip) + ":" + QString::number(port));
    const int uniqueCount = static_cast<int>(seenKeys.size());
    m_multiProgress->setDeviceCount(uniqueCount);
    // 行键与 Runner 进度回调 / DeviceResult.deviceKey 严格同源："ip:port"。
    // 后端以工具栏端口覆盖全部设备端口（port 恒 >0），故此处行键端口
    // 直接取传入端口——否则 port=21 时行键缺端口段，终态回调将无法命中行
    for (const auto& d : devices) {
        const QString key =
            QString::fromStdString(d.ip) + ":" + QString::number(port);
        // v2.11：档案名称随设备栏下发（alias 为空或等同地址时保持仅地址展示）
        QString name = QString::fromStdString(d.alias);
        if (name.isEmpty() || name == key || name == QString::fromStdString(d.ip))
            name.clear();
        m_multiProgress->setDeviceInfo(key, name);
    }

    if (uniqueCount < static_cast<int>(devices.size()))
        appendLog(logPrefix + QString("检测到 %1 台同地址重复设备，已合并显示")
                      .arg(static_cast<int>(devices.size()) - uniqueCount));
    appendLog(logPrefix + QString("开始部署到 %1 台设备...").arg(uniqueCount));

    m_backend->startUpload(files,
        remotePath.toStdString(),
        clearBefore,
        rebootAfter,
        protocol,
        useFtps,
        port,
        RebootOptions{},
        entryRemotePaths
    );
}

void FtpDeployWidget::startDeployFromMenu()
{
    if (!m_deployBtn->isEnabled()) {          // 部署进行中（按钮已禁用）
        appendLog("部署正在进行中，请先取消或等待完成");
        return;
    }
    onDeployClicked();
}

void FtpDeployWidget::cancelDeployFromMenu()
{
    if (m_backend) m_backend->cancelUpload();
    appendLog("已从菜单取消部署");
}

void FtpDeployWidget::onRetryFailedClicked()
{
    if (!m_backend) { appendLog("Backend 未就绪"); return; }
    if (!m_deviceBus) { appendLog("设备总线未关联"); return; }
    if (m_lastFailures.empty()) { appendLog("没有可重试的失败设备"); return; }

    // 行键与 DeviceResult.deviceKey 严格同源："ip:port"，端口取上次部署的
    // 工具栏端口（后端以该端口覆盖全部设备端口）。只筛 Failed 台次——
    // Cancelled（用户取消/未启动）不入 m_lastFailures，天然排除在重试口径外
    std::vector<DeviceInfo> failedDevices;
    for (const auto& d : m_lastDevices) {
        const std::string key =
            d.ip + ":" + std::to_string(m_lastPort);
        if (std::find(m_lastFailures.begin(), m_lastFailures.end(), key)
                != m_lastFailures.end()) {
            failedDevices.push_back(d);
        }
    }
    if (failedDevices.empty()) {
        appendLog("未能在上次部署设备中匹配到失败设备，无法重试");
        return;
    }

    // 沿用上次请求缓存（文件/目录/选项/协议），凭证取设备总线当前值；
    // 走与普通部署完全相同的 startDeployment → startUpload 链路。
    // v2.15 任务9：缓存的是**展开产物**（files=上轮展开本地清单、
    // m_lastEntryRemotePaths=每条目远端全路径），重试清单与首轮逐字一致——
    // 日志明示「沿用上轮展开清单」，不谎称重解析目录。
    appendLog(QString("重试 %1 台失败设备...").arg(failedDevices.size()));
    if (!m_lastEntryRemotePaths.empty())
        appendLog(QStringLiteral("【重试】沿用上轮展开清单（%1 个文件条目，不重新展开目录）")
                      .arg(m_lastFiles.size()));
    m_backend->resumePreviousFailures();
    startDeployment(failedDevices, m_lastFiles,
                    QString::fromStdString(m_lastRemotePath),
                    m_lastClearBefore, m_lastRebootAfter,
                    m_lastProtocol, m_lastUseFtps, m_lastPort,
                    m_lastEntryRemotePaths,
                    QStringLiteral("【重试】"));
}

void FtpDeployWidget::onExportReportClicked()
{
    if (!m_backend) { appendLog("Backend 未就绪"); return; }
    const DeployReport report = m_backend->lastReport();
    if (report.results.empty()) { appendLog("暂无可导出的部署报告"); return; }

    QString selectedFilter;
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出部署报告"),
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
            + QStringLiteral("/deploy-report.csv"),
        QStringLiteral("CSV (*.csv);;HTML (*.html)"),
        &selectedFilter);
    if (path.isEmpty())
        return;

    // 按所选过滤器选择渲染格式；文件名缺扩展名时按格式补齐
    const bool asHtml = selectedFilter.contains(QStringLiteral("HTML"));
    QString filePath = path;
    if (asHtml) {
        if (!filePath.endsWith(QStringLiteral(".html"), Qt::CaseInsensitive)
            && !filePath.endsWith(QStringLiteral(".htm"), Qt::CaseInsensitive))
            filePath += QStringLiteral(".html");
    } else if (!filePath.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)) {
        filePath += QStringLiteral(".csv");
    }

    const std::string content = asHtml ? renderReportHtml(report)
                                       : renderReportCsv(report);
    QFile f(filePath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        appendLog(QString("导出报告失败：无法写入 %1").arg(filePath));
        return;
    }
    // #34：CSV 前置 UTF-8 BOM，Excel 双击打开不再中文乱码（渲染函数契约不动）
    qint64 headerLen = 0;
    if (!asHtml) {
        headerLen = f.write("\xEF\xBB\xBF", 3);
    }
    const qint64 written = f.write(content.data(), static_cast<qint64>(content.size()));
    const qint64 total = headerLen + written;
    const qint64 expect = static_cast<qint64>(content.size()) + (asHtml ? 0 : 3);
    const bool ok = total == expect && f.flush();
    f.close();
    // 写盘结果核验：磁盘满/权限问题导致写入不完整时不得谎报导出成功；
    // #37：失败路径删除半截文件，不留残留误导用户
    if (!ok) {
        QFile::remove(filePath);
        appendLog(QString("导出报告失败：%1 写入不完整（%2/%3 字节，已清理残留文件），请检查磁盘空间与写权限")
                      .arg(filePath).arg(total).arg(expect));
        return;
    }
    appendLog(QString("部署报告已导出：%1（%2 条记录）")
                  .arg(filePath).arg(static_cast<int>(report.results.size())));
}

QList<folderexpand::Selection> FtpDeployWidget::collectLocalSelection() const
{
    QList<folderexpand::Selection> selections;
    if (!m_leftPanel) return selections;
    // 面板 selectedFiles 返回 FtpFileInfo（name 需拼面板当前路径）；跳过 ".." 导航
    // 条目。isDir 取面板行快照口径（目录列表加载时刻的行属性），**仅作输入信息**：
    // 评审 I-1 修复后装配腿 deployentry::build 一律以点击时刻 QFileInfo::isDir()
    // 实况重分类——快照把目录记成文件（外部 file→dir 漂移）不再可能产扁平清单
    // 绕过 5000 上限走 Job legacy 遍历；快照把文件记成目录则该文件按实况扁平交付。
    const QString base = m_leftPanel->currentPath();
    for (const auto& f : m_leftPanel->selectedFiles()) {
        if (f.name == ".." || f.name.empty()) continue;
        QString full = base;
        if (!full.endsWith('/')) full += '/';
        full += QString::fromStdString(f.name);
        selections.append({full, f.isDir});
    }
    return selections;
}

void FtpDeployWidget::onRefreshRemote()
{
    // 连接代际令牌（入口即 ++，含空设备/忙拒绝等早退分支）：任何一次刷新请求都使
    // 在途连接的陈旧回调失效——连接在途时切换设备/删除全部设备，回调到达后比对
    // 令牌丢弃，不挂载过期源（与面板 loadGeneration 同模式）
    const quint64 gen = ++m_connGeneration;

    if (!m_deviceBus || m_deviceBus->allDevices().empty()) {
        appendLog("错误：设备总线中没有目标设备");
        setConnState(RemoteConnState::Unknown);   // 无目标设备 = 未配置 → 灰
        // 删除全部设备后不残留旧设备目录（与连接失败 detach 同方案）
        detachRemotePanel();
        return;
    }
    if (!m_rightPanel) return;

    // 防止并发刷新（远程源适配器非线程安全，多次触发会同时操作同一连接）
    if (m_remoteBusy.load()) {
        appendLog("正在刷新中，请稍候...");
        return;
    }
    m_remoteBusy = true;

    // 从设备下拉框获取当前选中设备
    QString deviceIp = m_deviceCombo->currentText();
    if (deviceIp.isEmpty()) {
        deviceIp = QString::fromStdString(m_deviceBus->allDevices()[0].ip);
    }

    const int port = m_portSpin->value();
    const bool useFtps = m_ftpsCheck->isChecked();
    const QString proto = QString::fromStdString(currentProtocol());
    const QString protoDisplay = m_protocolCombo->currentText();   // 显示名（"FTP"/"SFTP"）

    // 协议/设备/端口/FTPS 变化时重建远程源（重建后 setSource 导航到根目录）
    const bool configChanged = !m_remoteSource
        || proto != m_remoteSrcProto
        || deviceIp != m_remoteSrcDevice
        || port != m_remoteSrcPort
        || useFtps != m_remoteSrcUseFtps;

    DeviceInfo dev;
    dev.ip = deviceIp.toStdString();
    dev.port = port;
    AuthInfo auth;
    auth.user = m_deviceBus->user().toStdString();
    auth.password = m_deviceBus->password().toStdString();

    // 连接异步化（Task 2）：connect 移入 QtConcurrent 工作线程，断网 connect 超时
    // （约 10s）不再冻结 UI；主线程回调负责状态点/缓存/面板挂载。RemoteFileSource
    // 内部已有 QMutex 串行化 adapter 操作（Task 1），worker 调用 connect 走其内部锁，
    // 无需重复加锁。lambda 按值捕获全部所需标量/结构（port 等）。
    // 注意：Connecting 态只在真正发起连接的两个分支里进入（纯刷新分支保持已连接态）
    if (configChanged) {
        // 全量重建：工作线程 create + connect，主线程回调成功则更新缓存并挂载面板。
        // guard 在捕获列表用主线程（调度时 this 必然存活）构造 QPointer，worker 回调前
        // 判空——应用退出等在途 connect ~10s 窗口内 widget 析构后不再回调，防悬垂 UAF
        setConnState(RemoteConnState::Connecting);   // 连接中 → 灰闪
        (void)QtConcurrent::run([this, guard = QPointer<FtpDeployWidget>(this), gen,
                           proto, protoDisplay, deviceIp, useFtps, port, dev, auth]() {
            auto source = std::make_shared<RemoteFileSource>(
                proto, deviceIp + " (" + protoDisplay + ")");
            source->setUseFtps(useFtps);
            const bool ok = source->connect(dev, auth);
            const QString err = source->lastError();
            if (!guard) return;   // widget 已析构 → 丢弃（invokeMethod 到悬垂接收者才防不了）
            QMetaObject::invokeMethod(this, [this, gen, source, ok, err,
                                             deviceIp, proto, useFtps, port]() {
                m_remoteBusy = false;
                if (gen != m_connGeneration) {
                    // 连接期间配置已变更（切换设备/删除全部设备等）：丢弃陈旧回调不挂载
                    // 过期源；状态点按当前缓存源恢复（面板未被本次回调触碰，仍显示旧源）
                    appendLog("远程连接已取消（刷新期间配置变更）");
                    setConnState(m_remoteSource && m_remoteSource->isConnected()
                                     ? RemoteConnState::Connected
                                     : RemoteConnState::Unknown);
                    return;
                }
                if (!ok) {
                    appendLog("远程连接失败: " + err);
                    setConnState(RemoteConnState::Failed);   // 连接失败 → 红
                    // 切换设备/协议后旧源已失效：detach 防止面板残留旧设备目录
                    // （部署目标 = 面板当前路径，残留目录会误导部署目标）；
                    // 缓存一并清空 → 下次刷新走全量重建分支，不会出现
                    // 「缓存匹配但面板无源」的死锁状态（I-1）
                    detachRemotePanel();
                    return;
                }
                setConnState(RemoteConnState::Connected);    // 连接成功 → 青绿
                m_remoteSource = source;
                m_remoteSrcDevice = deviceIp;
                m_remoteSrcProto = proto;
                m_remoteSrcPort = port;
                m_remoteSrcUseFtps = useFtps;
                m_rightPanel->setSource(source);   // setSource 内 navigateTo → 异步 list
            }, Qt::QueuedConnection);
        });
    } else if (!m_remoteSource->isConnected()) {
        // 连接失效原位重连（保留当前面板路径，复用旧连接缓存语义）：
        // 与全量重建分支同构——工作线程 connect（复用既有源对象），主线程回调状态点
        setConnState(RemoteConnState::Connecting);   // 连接中 → 灰闪
        auto source = m_remoteSource;   // shared_ptr 拷贝：worker 持有期间源不被析构
        (void)QtConcurrent::run([this, guard = QPointer<FtpDeployWidget>(this), gen,
                           source, dev, auth]() {
            const bool ok = source->connect(dev, auth);
            const QString err = source->lastError();
            if (!guard) return;   // widget 已析构 → 丢弃
            QMetaObject::invokeMethod(this, [this, gen, ok, err]() {
                m_remoteBusy = false;
                if (gen != m_connGeneration) {
                    // 连接期间配置已变更：丢弃陈旧回调（同全量重建分支）
                    appendLog("远程重连已取消（刷新期间配置变更）");
                    setConnState(m_remoteSource && m_remoteSource->isConnected()
                                     ? RemoteConnState::Connected
                                     : RemoteConnState::Unknown);
                    return;
                }
                if (!ok) {
                    appendLog("远程重连失败: " + err);
                    setConnState(RemoteConnState::Failed);
                    // 与连接失败分支统一 detach：不再调面板 refresh()——
                    // 否则无源/失败状态下面板内 loadDirectory 的自动重连链会二次触发；
                    // 面板置无源后仅提示「未连接远程，请选择设备并刷新」（M-2）
                    detachRemotePanel();
                    return;
                }
                setConnState(RemoteConnState::Connected);
                m_rightPanel->refresh();   // 异步 list（保留当前路径，Task 1）
            }, Qt::QueuedConnection);
        });
    } else {
        // 已连接：仅刷新列表（异步 list，Task 1）
        m_remoteBusy = false;
        m_rightPanel->refresh();
    }
}

// 连接状态点底色：按主题取 token（textDim=灰闪第一相、textMuted=未连接/已断开、
// success=已连接、danger=失败）。圆角 border-radius 由双 QSS 的 #connStatusDot 规则提供。
// Connecting 态启动灰闪定时器（500ms 灰闪 ↔ 灰），其余状态停表并设静态底色。
void FtpDeployWidget::setConnState(RemoteConnState state)
{
    if (!m_connStatusDot) return;
    const bool darkTheme = ConfigStore::instance()
        .load(QStringLiteral("appearance"), QStringLiteral("theme"))
        .value(QStringLiteral("theme")).toString() != QStringLiteral("light");
    if (state == RemoteConnState::Connecting) {
        m_connFlashOn = true;
        if (m_connFlashTimer) m_connFlashTimer->start();
        m_connStatusDot->setStyleSheet(
            QStringLiteral("background-color: %1;")
                .arg(tokens::color(tokens::Token::TextDim, darkTheme).name()));   // 灰闪第一相
        return;
    }
    if (m_connFlashTimer) m_connFlashTimer->stop();
    QColor color = tokens::color(tokens::Token::TextMuted, darkTheme);
    if (state == RemoteConnState::Connected)      color = tokens::color(tokens::Token::Success, darkTheme);
    else if (state == RemoteConnState::Failed)    color = tokens::color(tokens::Token::Danger, darkTheme);
    m_connStatusDot->setStyleSheet(
        QStringLiteral("background-color: %1;").arg(color.name()));
}

// 部署按钮文本：N = 已选中设备数；N=0 显示「▶ 部署（未选择设备）」——与执行路径
// 同口径（v2.16-B 任务4b：未选择设备＝没有目标，点部署会被拒；不再有"未选中时
// 取全部设备"的旧回退，allDevices() 只服务全集消费方如批量命令页）
void FtpDeployWidget::updateDeployBtnText()
{
    if (!m_deployBtn) return;
    int n = 0;
    if (m_deviceBus)
        n = static_cast<int>(m_deviceBus->selectedDevices().size());
    // 紧凑（TC 式）：按钮只留「▶ 部署」，台数/空选中提示走 tooltip；
    // 空选中仍拒绝部署（v2.16-B 任务4b 行为不变），文案在 tooltip 里说明。
    m_deployBtn->setText(QStringLiteral("▶ 部署"));
    m_deployBtn->setToolTip(n == 0
        ? QStringLiteral("未选择目标设备——点设备栏「设备 ▾」勾选后再部署")
        : QStringLiteral("部署到已选中的 %1 台设备").arg(n));
}

// 连接失败/重连失败/无设备统一 detach（I-1 / M-2 / M-3）：
// 面板置无源（清空表格 + 路径栏 + 面包屑 + 当前路径，setSource(nullptr) 支持清空），
// 远程源缓存一并失效——若只 detach 面板而保留缓存，下一次 onRefreshRemote 会走
// 「原位重连」分支（configChanged=false），而面板无源时 refresh() 只会提示
// 「未连接远程」永远不会重挂源，形成状态死锁；缓存清空后统一走全量重建分支
void FtpDeployWidget::detachRemotePanel()
{
    m_remoteSource.reset();
    m_remoteSrcDevice.clear();
    m_remoteSrcProto.clear();
    m_remoteSrcPort = 0;
    m_remoteSrcUseFtps = false;
    if (m_rightPanel) {
        m_rightPanel->setSource(nullptr);
        m_rightPanel->refresh();   // 无源 → loadDirectory 提示「未连接远程，请选择设备并刷新」
    }
}

// ============================================================
// Task 3：面板源选择器联动
// 语义分工：面板源=浏览配置；工具栏=批量部署目标（部署按钮仍按工具栏执行）。
// 双向联动全部经 blockSignals 防循环：程序化设置不发射 sourceChooserChanged，
// 仅用户操作面板下拉/工具栏下拉时单向驱动对侧显示，重建源走各自异步链路。
// ============================================================

void FtpDeployWidget::onLeftSourceChanged(const QString& proto, const QString& device)
{
    // 代际令牌（入口即 ++，含早退分支）：左面板源再切换作废在途连接的陈旧回调
    // （与 onRefreshRemote 同模式；回调首行清 busy，不会死锁）
    const quint64 gen = ++m_leftConnGeneration;

    if (proto == QStringLiteral("local")) {
        // 本地：直接挂本地源（浏览配置与部署收集一致）；缓存清空
        m_leftRemoteSource.reset();
        m_leftSrcDevice.clear();
        m_leftSrcProto.clear();
        m_leftSrcPort = 0;
        m_leftPanel->setSource(std::make_shared<LocalFileSource>());
        return;
    }
    if (!m_deviceBus || m_deviceBus->allDevices().empty()) {
        appendLog("错误：设备总线中没有目标设备，无法浏览远程");
        detachLeftPanel();
        return;
    }
    if (m_leftRemoteBusy.load()) {
        appendLog("正在连接中，请稍候...");
        return;
    }
    m_leftRemoteBusy = true;

    // 面板级设备（未选设备时回退首台）；端口取设备自身（无则按协议默认）——浏览配置
    const QString deviceIp = device.isEmpty()
        ? QString::fromStdString(m_deviceBus->allDevices().front().ip) : device;
    const QString protoKey = proto == QStringLiteral("sftp")
        ? QStringLiteral("ssh") : QStringLiteral("ftp");
    const QString display = proto == QStringLiteral("sftp") ? "SFTP" : "FTP";
    int port = 0;
    for (const auto& d : m_deviceBus->allDevices()) {
        if (QString::fromStdString(d.ip) == deviceIp) { port = d.port; break; }
    }
    if (port <= 0) port = (protoKey == QStringLiteral("ssh")) ? 22 : 21;

    DeviceInfo dev;
    dev.ip = deviceIp.toStdString();
    dev.port = port;
    AuthInfo auth;
    auth.user = m_deviceBus->user().toStdString();
    auth.password = m_deviceBus->password().toStdString();

    // 连接异步（与 onRefreshRemote 同构：QtConcurrent + QPointer 守卫 + 代际令牌）。
    // 左面板远程源仅影响浏览，不动工具栏部署目标
    (void)QtConcurrent::run([this, guard = QPointer<FtpDeployWidget>(this), gen,
                       protoKey, display, deviceIp, port, dev, auth]() {
        auto source = std::make_shared<RemoteFileSource>(protoKey,
                                                         deviceIp + " (" + display + ")");
        const bool ok = source->connect(dev, auth);
        const QString err = source->lastError();
        if (!guard) return;   // widget 已析构 → 丢弃
        QMetaObject::invokeMethod(this, [this, gen, source, ok, err, deviceIp, protoKey, port]() {
            m_leftRemoteBusy = false;
            if (gen != m_leftConnGeneration) {
                // 连接期间左面板源再切换（如连回本地）：丢弃陈旧回调不挂载
                appendLog("左侧浏览连接已取消（刷新期间配置变更）");
                return;
            }
            if (!ok) {
                appendLog("左侧远程浏览连接失败: " + err);
                detachLeftPanel();   // 面板置无源 + 缓存清空（与右面板失败统一方案）
                return;
            }
            m_leftRemoteSource = source;
            m_leftSrcDevice = deviceIp;
            m_leftSrcProto = protoKey;
            m_leftSrcPort = port;
            m_leftPanel->setSource(source);   // setSource 内 navigateTo → 异步 list
        }, Qt::QueuedConnection);
    });
}

void FtpDeployWidget::onRightSourceChanged(const QString& proto, const QString& device)
{
    // 右栏允许本地源（TC 风格双栏：左右都可浏览本地/远程）。切本地时挂本地源、
    // 作废在途远程连接；部署目标语义由 onDeployClicked 的右栏守卫处理。
    if (proto == QStringLiteral("local")) {
        ++m_connGeneration;          // 作废在途远程连接回调
        m_remoteSource.reset();
        m_remoteBusy = false;
        m_remoteSrcDevice.clear();
        m_remoteSrcProto.clear();
        m_remoteSrcPort = 0;
        detachRemotePanel();
        if (m_rightPanel)
            m_rightPanel->setSource(std::make_shared<LocalFileSource>());
        setConnState(RemoteConnState::Unknown);
        return;
    }
    // 右面板=工具栏的浏览视图：源变化回写工具栏（blockSignals 防循环）+ 按新配置
    // 重建远程源。
    m_protocolCombo->blockSignals(true);
    m_protocolCombo->setCurrentIndex(proto == QStringLiteral("sftp") ? 1 : 0);
    m_protocolCombo->blockSignals(false);
    if (!device.isEmpty()) {
        const int idx = m_deviceCombo->findText(device);
        if (idx >= 0) {
            m_deviceCombo->blockSignals(true);
            m_deviceCombo->setCurrentIndex(idx);
            m_deviceCombo->blockSignals(false);
        }
    }
    onRefreshRemote();   // 按新配置重建远程源（Task 2 异步链路就绪）
}

// v2.16-B 任务6：「打开这台设备」在部署页的选中步。仿 onRightSourceChanged 的
// findText 定位，但刻意**不 blockSignals**——setCurrentIndex 触发 currentTextChanged
// 走的就是用户手动切换设备的同一条路径（右面板 setSourceDevice + onRefreshRemote），
// 于是"打开这台设备"= 页到位 + 远程源真正重建就绪，而不只是下拉换个字。
// onRefreshRemote 全程不引用 m_backend（首道守卫即 !m_deviceBus 早退），故 UI-only
// 场景（本方法被主窗口在无后端装配的部署页调用）不会解引用空后端；其真正耗时的
// 连接走 QtConcurrent 异步工作线程、以 QPointer(this) 守卫回调，不阻塞调用栈。
bool FtpDeployWidget::selectDeviceByIp(const QString& ip)
{
    if (!m_deviceCombo) return false;
    const int idx = m_deviceCombo->findText(ip);
    // 已是当前项：返回 true 且不再触发同步——前提是所有 blockSignals 填充点
    // （onRightSourceChanged:1494-1496、setDeviceBusWidget 重填 lambda）在填充后
    // 都紧接自刷新（setSourceDevice/onRefreshRemote），故下拉与右面板源今日不可能失同步
    if (idx < 0 || m_deviceCombo->currentIndex() == idx) return idx >= 0;
    m_deviceCombo->setCurrentIndex(idx);   // 用户路径：右面板源同步 + onRefreshRemote
    return true;
}

// 左面板远程浏览源连接失败统一 detach：面板置无源 + 缓存清空（与右面板 I-1 同方案）
void FtpDeployWidget::detachLeftPanel()
{
    m_leftRemoteSource.reset();
    m_leftSrcDevice.clear();
    m_leftSrcProto.clear();
    m_leftSrcPort = 0;
    if (m_leftPanel) {
        m_leftPanel->setSource(nullptr);
        m_leftPanel->refresh();   // 无源提示「未连接远程，请选择设备并刷新」
    }
}

// 设备列表同步到两面板源选择器（blockSignals 防循环；面板级设备=浏览配置）
void FtpDeployWidget::populatePanelDeviceCombos()
{
    if (!m_deviceBus || !m_leftPanel || !m_rightPanel) return;
    QStringList ips;
    for (const auto& d : m_deviceBus->allDevices())
        ips << QString::fromStdString(d.ip);
    m_leftPanel->setSourceDevices(ips);
    m_rightPanel->setSourceDevices(ips);
}

void FtpDeployWidget::setBackend(FtpDeployBackend* backend)
{
    m_backend = backend;
    connectBackendSignals();
}

// v2.14 #49-2 第三腿：主窗口注入（只读档案快照 + 落库转发缝，见头文件注释）
void FtpDeployWidget::setRegistry(DeviceRegistry* registry)
{
    m_registry = registry;
}

void FtpDeployWidget::setTemplateSaveChannel(
    std::function<bool(const TaskTemplate&, QString* reason, QString* savedName)> channel)
{
    m_saveChannel = std::move(channel);
}

void FtpDeployWidget::setDeviceBusWidget(DeviceBusWidget* deviceBus)
{
    m_deviceBus = deviceBus;

    // 同步设备下拉框（填充期间 blockSignals，避免 currentTextChanged 触发远程连接）
    if (m_deviceBus) {
        m_deviceCombo->blockSignals(true);
        m_deviceCombo->clear();
        for (const auto& d : m_deviceBus->allDevices()) {
            m_deviceCombo->addItem(QString::fromStdString(d.ip));
        }
        m_deviceCombo->blockSignals(false);
        populatePanelDeviceCombos();   // 面板源选择器设备列表同步（Task 3）
        updateDeployBtnText();

        // 设备总线变更（添加/删除/选中切换）时同步下拉框，并在 blockSignals(false)
        // 之后主动调用 onRefreshRemote() —— 修复触发链断裂：程序化填充期间
        // currentTextChanged 被屏蔽，设备添加后远程源永不创建（面板 m_source 为
        // null 静默无列表）。lambda 捕获 this，connect 以 this 为 context 对象，
        // FtpDeployWidget 析构后连接自动断开，无悬垂捕获风险
        connect(m_deviceBus, &DeviceBusWidget::deviceSelectionChanged, this, [this]() {
            m_deviceCombo->blockSignals(true);
            // 重填前保存当前选中设备，重填后恢复——否则 clear() 后 currentIndex 回 0，
            // 用户选中的非首台设备被静默切回首台 → configChanged=true 触发断连重建。
            // 恢复操作同样在 blockSignals 内，不触发 currentTextChanged（I-2）
            const QString prev = m_deviceCombo->currentText();
            m_deviceCombo->clear();
            for (const auto& d : m_deviceBus->allDevices()) {
                m_deviceCombo->addItem(QString::fromStdString(d.ip));
            }
            const int idx = m_deviceCombo->findText(prev);
            if (idx >= 0) m_deviceCombo->setCurrentIndex(idx);
            m_deviceCombo->blockSignals(false);
            populatePanelDeviceCombos();   // 面板源选择器设备列表同步（Task 3）
            // 左面板远程浏览源的目标设备被删除：作废在途连接 + detach 清缓存
            // （对齐右面板 onRefreshRemote 兜底语义；面板选择器列表已由
            // populatePanelDeviceCombos 重填，失效源不再挂载）
            if (m_leftRemoteSource && !m_leftSrcDevice.isEmpty()) {
                bool stillExists = false;
                for (const auto& d : m_deviceBus->allDevices()) {
                    if (QString::fromStdString(d.ip) == m_leftSrcDevice) {
                        stillExists = true;
                        break;
                    }
                }
                if (!stillExists) {
                    ++m_leftConnGeneration;   // 防陈旧回调把已删设备源挂回面板
                    appendLog(QStringLiteral("左侧浏览目标设备 %1 已删除，已断开左侧远程浏览")
                                  .arg(m_leftSrcDevice));
                    detachLeftPanel();
                }
            }
            updateDeployBtnText();
            // 设备添加/删除后自动连接刷新（无设备时 onRefreshRemote 内部提示并置灰状态点；
            // 被删除的设备不在列表中 → 落到首台，onRefreshRemote 按当前文本刷新）
            onRefreshRemote();
        });
    }
}

void FtpDeployWidget::onToolStart()
{
    appendLog("文件部署工具已就绪 — 左侧选择本地文件，点击「部署」上传到右侧当前远程目录");
    emit toolStatusChanged("就绪");
}

void FtpDeployWidget::onToolStop()
{
    appendLog("文件部署工具已停止");
    emit toolStatusChanged("已停止");
}

void FtpDeployWidget::appendLog(const QString& msg)
{
    if (m_globalLogCb) {
        QString ts = QDateTime::currentDateTime().toString("hh:mm:ss");
        m_globalLogCb("[" + ts + "] " + msg);
    }
}

std::string FtpDeployWidget::currentProtocol() const
{
    return m_protocolCombo->currentText() == "SFTP" ? "ssh" : "ftp";
}
