/*
 * Copyright (c) 2024-2026 turnarond.
 * All rights reserved.
 *
 * File: FtpDeployWidget.h
 * Date: 2026-07-25
 * Author: turnarond
 *
 * Description: FTP 部署 Tool 前端（双面板宿主重构） — 组装两个 FileBrowserPanel：
 *              左侧本地（LocalFileSource），右侧远程（RemoteFileSource），
 *              工具栏保留工具级批量部署配置（协议/设备/FTPS/端口/清空/重启），
 *              文件浏览/操作能力全部下沉到 FileBrowserPanel（Task 2/3）。
 *              v2.15 任务9：部署/保存为模板两腿在入口展开目录（deployentry::build
 *              装配纯头，评审修复轮薄调用方化），含目录时经每条目远端路径平行向量
 *              贯通 Backend/Job/Runner；纯文件扁平口径与 v2.14 逐字不变。
 */

#pragma once
#include "framework/ToolWidget.h"
#include "framework/DeviceInfo.h"
#include "deploy/FolderExpand.h"
#include "ui/DirCompare.h"
#include "task/TaskTemplateTypes.h"
#include <memory>
#include <atomic>
#include <functional>
#include <vector>
#include <string>
#include <QString>
#include <QList>
#include <QComboBox>
#include <QPushButton>
#include <QCheckBox>
#include <QLineEdit>
#include <QSpinBox>
#include <QSplitter>
#include <QLabel>
#include <QVBoxLayout>
#include <QHash>
#include <QMutex>
#include <QUuid>

class FtpDeployBackend;
class DeviceBusWidget;
class DeviceRegistry;
class MultiProgressWidget;
class FileBrowserPanel;
class RemoteFileSource;
class QTimer;
class TransferScheduler;
struct TransferEvent;
struct TransferItemRequest;
struct TransferItemResult;
struct TransferTask;

class FtpDeployWidget : public ToolWidget {
    Q_OBJECT

public:
    explicit FtpDeployWidget(QWidget* parent = nullptr);
    ~FtpDeployWidget() override;

    // --- ToolWidget 实现 ---
    QString toolId() const override { return "com.deviceforge.ftp.deploy"; }
    QString toolName() const override { return "文件部署"; }
    void onToolStart() override;
    void onToolStop() override;

    void setBackend(FtpDeployBackend* backend);
    void setDeviceBusWidget(DeviceBusWidget* deviceBus);

    // v2.14 #49-2 第三腿：部署页「保存为模板」接线。registry 只读注入（编辑器
    // 目标设备列表=本机档案快照）；落库经注入的 std::function 缝（widget 不直连
    // TaskTemplateStore，与 #54 applyEditorResult 同风格）——channel 内部完成
    // saveUniqueByName 落库与同名冲突三分支弹窗，返回 false 时 reason 写中文原因；
    // 返回 true 且 savedName 非空时写入**实际落库名**（改名分支会把入站 name 改成
    // 「X (n)」落库，日志必须显示任务中心里真实存在的名字，终审 Fix1）；
    // channel 未注入时按钮流程止步日志提示（无宿主场景兜底）。
    void setRegistry(DeviceRegistry* registry);
    void setTemplateSaveChannel(
        std::function<bool(const TaskTemplate&, QString* reason, QString* savedName)> channel);

    // 菜单联动入口（主窗口「部署」菜单调用）
    void startDeployFromMenu();
    void cancelDeployFromMenu();

    // v2.16-B 任务6：「打开这台设备」编排落在部署页的一步——把设备下拉切到该 ip
    // 并走用户同一条 currentTextChanged 路径（右面板源同步 + onRefreshRemote，
    // 不 blockSignals：那是"打开即就绪"的语义，非"打开只换个字"）。
    // 命中→setCurrentIndex 返回 true；未命中/无 combo→返回 false 且不动当前选择。
    bool selectDeviceByIp(const QString& ip);

signals:
    // 状态栏方向指示（Task 5）：左右面板路径/选中变化时组合发射「左路径 → 右路径」
    void directionChanged(const QString& text);

private slots:
    void onDeployClicked();
    // v2.14 #49-2 第三腿：「保存为模板」按钮槽（采集单次配置 → 纯映射预填 →
    // TaskTemplateEditorDialog 模态编辑 → 经注入缝落库）
    void onSaveAsTemplateClicked();
    void onRefreshRemote();
    // v2.8 Task 5：部署报告导出（CSV/HTML 二选一）+ 失败设备一键重试
    void onExportReportClicked();
    void onRetryFailedClicked();
    // Task 3：面板源选择器联动（blockSignals 防循环；面板源=浏览配置，工具栏=部署目标）
    void onLeftSourceChanged(const QString& proto, const QString& device);
    void onRightSourceChanged(const QString& proto, const QString& device);

protected:
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;   // 首轮布局后设双栏 50:50

private:
    // 连接状态点状态（connStatusDot：灰=未连接/未配置，灰闪=连接中，青绿=连接成功，红=连接失败）
    enum class RemoteConnState { Unknown, Connecting, Connected, Failed };

    void setupUi();
    void setupToolbar(QVBoxLayout* mainLayout);
    void setupBottomBar(QVBoxLayout* mainLayout);
    // 目录对比（v2.12 文件管理增强）：跨双栏工具条 + 汇总条 + Ctrl+M 快捷键
    void setupCompareBar(QVBoxLayout* mainLayout);
    void setupCompareSummary(QVBoxLayout* mainLayout);
    void updateDirectoryCompare();
    void exitDirectoryCompare();
    void appendLog(const QString& msg);
    // v2.15 任务9：采集左面板本地选中条目为 folderexpand::Selection 清单
    // （isDir 取面板行快照口径，仅作输入信息——装配腿 deployentry::build 一律按
    // 点击时刻磁盘实况重分类，评审 I-1，注释详见 cpp）
    QList<folderexpand::Selection> collectLocalSelection() const;
    // 部署前预检：复用本次装配产物（files/entryRemotePaths），只对右栏设备比对。
    // 返回 false = 用户取消（不部署）；返回 true = 继续（含“跳过预检”）。
    bool runDeployPreviewGate(const QString& remotePath,
                              const std::vector<std::string>& files,
                              const std::vector<std::string>& entryRemotePaths,
                              const QString& deviceLabel,
                              int uncheckedDevices,
                              bool clearBefore);
    void connectBackendSignals();
    // 既有部署路径收口（v2.8 Task 5）：绑定凭证/设备 + 进度行初始化 + 日志 +
    // startUpload。onDeployClicked 与 onRetryFailedClicked 共用，logPrefix
    // 区分普通部署与重试（重试传「【重试】」）。
    // entryRemotePaths（v2.15 任务9）：与 files 同长的每条目远端全路径平行向量，
    // 空=扁平口径逐字不变；非空=入口展开后的显式条目模式（透传后端贯通三层）。
    void startDeployment(const std::vector<DeviceInfo>& devices,
                         const std::vector<std::string>& files,
                         const QString& remotePath,
                         bool clearBefore, bool rebootAfter,
                         const std::string& protocol, bool useFtps, int port,
                         const std::vector<std::string>& entryRemotePaths,
                         const QString& logPrefix);
    std::string currentProtocol() const;
    void setConnState(RemoteConnState state);
    void updateDeployBtnText();
    // 连接失败/重连失败/无设备统一 detach：面板置无源（清空列表+路径），远程源缓存一并失效
    void detachRemotePanel();
    // Task 3：左面板远程浏览源连接失败统一 detach（缓存一并失效）
    void detachLeftPanel();
    // Task 3：设备列表同步到两面板源选择器（blockSignals 防循环）
    void populatePanelDeviceCombos();
    void setupTransferScheduler();
    QUuid submitPanelTransfer(TransferTask task);
    TransferItemResult executePanelTransfer(const TransferTask& task,
                                            int itemIndex,
                                            const TransferItemRequest& item,
                                            std::atomic_bool& cancel,
                                            const std::function<void(int)>& progress);
    AuthInfo transferCredentials(const QString& key) const;
    void handleTransferEvent(const TransferEvent& event);
    void clearTransferCredential(const QUuid& taskId);

    FtpDeployBackend*  m_backend = nullptr;
    DeviceBusWidget*   m_deviceBus = nullptr;
    // v2.14 #49-2 第三腿：编辑器设备快照来源 + 模板落库缝（均为主窗口注入，只读/转发）
    DeviceRegistry* m_registry = nullptr;
    std::function<bool(const TaskTemplate&, QString* reason, QString* savedName)> m_saveChannel;

    // 工具栏（工具级批量部署配置）
    QComboBox*   m_protocolCombo = nullptr;
    QComboBox*   m_deviceCombo = nullptr;
    QSpinBox*    m_portSpin = nullptr;
    QCheckBox*   m_ftpsCheck = nullptr;
    QCheckBox*   m_clearCheck = nullptr;
    QCheckBox*   m_rebootCheck = nullptr;
    QComboBox*   m_rebootProtocolCombo = nullptr;
    QLineEdit*   m_rebootCommandEdit = nullptr;
    QSpinBox*    m_rebootTimeoutSpin = nullptr;
    QSpinBox*    m_rebootRetrySpin = nullptr;
    QLabel*      m_connStatusDot = nullptr;   // 连接状态点（灰/灰闪/青绿/红，底色代码动态设置）
    QTimer*      m_connFlashTimer = nullptr;  // Connecting 态灰闪定时器（亮灰 ↔ 灰，500ms）
    bool         m_connFlashOn = false;       // 灰闪当前相位（定时器 tick 取反）
    QWidget*     m_optionsPanel = nullptr;
    bool         m_splitterSized = false;   // 双栏初始 50:50 已应用  // 折叠的部署选项面板（默认隐藏）
    QPushButton* m_refreshBtn = nullptr;      // 「⟳ 刷新」按钮（重新连接 + 刷新远程列表）

    // 双栏面板（FileBrowserPanel 宿主）
    FileBrowserPanel* m_leftPanel  = nullptr;   // 本地（LocalFileSource，固定）
    FileBrowserPanel* m_rightPanel = nullptr;   // 远程（RemoteFileSource，协议/设备变化时重建）

    // 远程源缓存（协议/设备/端口/FTPS 变化时重建；断线时原位重连保留面板路径）
    std::shared_ptr<RemoteFileSource> m_remoteSource;
    QString    m_remoteSrcDevice;
    QString    m_remoteSrcProto;
    int        m_remoteSrcPort = 0;
    bool       m_remoteSrcUseFtps = false;
    // Task 3：左面板远程浏览源（独立于工具栏部署目标；源选择器=浏览配置，连接失败 detach）
    std::shared_ptr<RemoteFileSource> m_leftRemoteSource;
    QString    m_leftSrcDevice;
    QString    m_leftSrcProto;
    int        m_leftSrcPort = 0;
    std::atomic<bool> m_leftRemoteBusy{false}; // 防止并发刷新（同 m_remoteBusy 语义）
    quint64 m_leftConnGeneration = 0; // 左面板源连接代际令牌（同 m_connGeneration 模式）
    std::atomic<bool> m_remoteBusy{false}; // 防止并发刷新（远程源适配器非线程安全）
    quint64 m_connGeneration = 0; // 连接代际令牌：onRefreshRemote 入口 ++，worker 捕获、
                                  // 回调比对——连接在途时配置变更（切换设备/删除全部设备）
                                  // 作废在途连接的陈旧回调，防过期源挂载（与面板 loadGeneration 同模式）

    // 部署
    QPushButton*          m_deployBtn = nullptr;
    QPushButton*          m_saveTemplateBtn = nullptr;   // v2.14 #49-2「保存为模板」（与部署按钮同节奏禁用）
    MultiProgressWidget*  m_multiProgress = nullptr;

    // 结果操作（v2.8 Task 5）：部署结束后点亮——导出本轮报告 / 重试失败设备
    QPushButton*          m_exportReportBtn = nullptr;
    QPushButton*          m_retryBtn = nullptr;
    // 上次部署请求缓存（重试依据）：仅在实际启动一轮部署后更新
    std::vector<DeviceInfo> m_lastDevices;             // 上次绑定的完整设备集（含成功台）
    // 上次部署的本地文件清单。v2.15 任务9 缓存口径=**展开产物**（含目录时
    // files=展开后的普通文件清单、m_lastEntryRemotePaths=每条目远端全路径）：
    // 重试与首轮同清单、requestKey 逐字一致才能正确续传（缓存原始选择再展开
    // 会因目录内容漂移改变请求身份，把「续传」错成「全量重部署」）；
    // 重试日志明示「沿用上轮展开清单」，口径诚实。
    std::vector<std::string> m_lastFiles;
    std::vector<std::string> m_lastEntryRemotePaths;   // 空=扁平口径（v2.14 逐字）
    std::string            m_lastRemotePath;           // 上次部署目标目录
    bool                   m_lastClearBefore = false;
    bool                   m_lastRebootAfter = false;
    std::string            m_lastProtocol;
    bool                   m_lastUseFtps = false;
    int                    m_lastPort = 21;            // 行键/端口覆盖与上次一致
    std::vector<std::string> m_lastFailures;           // finished 回调给出的失败行键（"ip:port"，Cancelled 不在内）

    // 分割器
    QSplitter* m_splitter = nullptr;

    // 目录对比态（瞬态，不入库）：工具条控件 + 对齐条目缓存
    QPushButton* m_dirCompareBtn = nullptr;
    QCheckBox*   m_diffOnlyCheck = nullptr;
    QCheckBox*   m_previewCheck = nullptr;   // 「部署前预检」开关（ConfigStore 持久化）
    QLabel*      m_compareSummary = nullptr;
    QVector<CompareEntry> m_compareEntries;
    bool m_compareActive = false;

    // 双栏只持有提交/取消函数和事件快照；worker 及协议对象均归
    // Scheduler 所有。凭证以短期引用键与任务 ID 关联，终态立即擦除。
    std::unique_ptr<TransferScheduler> m_transferScheduler;
    mutable QMutex m_transferCredentialMutex;
    QHash<QString, AuthInfo> m_transferCredentialVault;
    QHash<QUuid, QString> m_transferCredentialKeys;
};
