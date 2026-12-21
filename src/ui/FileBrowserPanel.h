#pragma once
#include <QWidget>
#include <QHash>
#include <QPointer>
#include <QStringList>
#include <QUuid>
#include <functional>
#include <memory>
#include <optional>
#include <vector>
#include "transfer/TransferEvents.h"
#include "common/FtpFileInfo.h"
#include "ui/DirCompare.h"
#include "ui/FileEditorDialog.h"
#include "ui/FileEncoding.h"

class QTableView;
class QLineEdit;
class QLabel;
class QComboBox;
class QProgressBar;
class QPushButton;
class QPoint;
class QUrl;
class QDragEnterEvent;
class QDragMoveEvent;
class QDropEvent;
class IFileSource;
class FileEditorDialog;

class QHBoxLayout;
class QCompleter;
class QTabBar;

class FileBrowserPanel : public QWidget {
    Q_OBJECT
public:

    enum class DropRoute { PanelTransfer, SystemUpload, Rejected };
    using TransferSubmitter = std::function<QUuid(TransferTask)>;
    using TransferCanceller = std::function<void(const QUuid&)>;
    using OverwritePolicyChooser =
        std::function<std::optional<OverwritePolicy>(int conflictCount)>;

    explicit FileBrowserPanel(QWidget* parent = nullptr);

    void setSource(std::shared_ptr<IFileSource> source);
    std::shared_ptr<IFileSource> source() const { return m_source; }
    QString currentPath() const { return m_currentPath; }
    QTableView* fileTable() const { return m_table; }
    std::vector<FtpFileInfo> selectedFiles() const;
    std::vector<FtpFileInfo> fileList() const;   // 当前目录完整列表（模型 base，对比态不变源）

    // 目录对比（v2.12）：宿主计算对齐行后注入/清除；行色由模型 BackgroundRole 承担
    void applyCompareRows(const QVector<AlignedRow>& rows, const QString& gapCaption);
    void clearCompareView();

    // F4 预览/编辑（v2.12）：异步读→探测→对话框；保存经冲突检查后异步回传
    void openEditorForSelectedFile();
    // 测试缝：编辑器打开计数与对话框访问（冒烟/单测断言路由，不进产品逻辑）
    int editorOpenCount() const { return m_editorOpenCount; }
    FileEditorDialog* editorForTest() const { return m_editor.data(); }

    // --- Task 3：面板源选择器 ---
    void setSourceChooserVisible(bool visible);
    void buildDriveBar();   // 本地源：重建驱动器按钮（TC 风格与源下拉同级）          // 源选择器整行显示/隐藏
    void setSourceProto(const QString& proto);           // "local"/"ftp"/"sftp"，程序化设置（blockSignals 防循环）
    void setSourceDevice(const QString& device);         // 面板级设备下拉（blockSignals）
    void setSourceDevices(const QStringList& devices);   // 设备列表重填（保留当前选择，blockSignals）
    void setPeerPanel(FileBrowserPanel* peer) { m_peerPanel = peer; }
    void setTransferSubmitter(TransferSubmitter submitter);
    void setTransferCanceller(TransferCanceller canceller);
    void setOverwritePolicyChooser(OverwritePolicyChooser chooser);
    void renameSelected();
    void recordPathHistory(const QString& path);   // 记录路径历史（补全用）
    void addTab();                                  // Ctrl+T：新建标签（当前路径）
    void closeTab(int index);                       // Ctrl+W / 标签关闭按钮
    void updateCurrentTabPath(const QString& path); // 导航后同步标签文本
    void quickLocate(const QString& typed);        // TC 打字即定位（表格内快速搜索）
    void openSearchDialog();   // 🔍 / Alt+F7：仅本地源，打开递归搜索对话框
    // 目录递归复制（TC 拖拽文件夹）：本地→远程上传 / 远程→本地下载 / 本地→本地直接复制
    static void collectLocalDirItems(const QString& srcDir, const QString& dstDir,
                                     QVector<class TransferItemRequest>& out);
    void collectRemoteDirItems(const QString& srcDir, const QString& dstDir,
                               QVector<class TransferItemRequest>& out);
    static bool copyLocalDirectory(const QString& srcDir, const QString& dstDir);
    void openViewerForSelectedFile();   // F3：外部查看工具（未配置则内置预览）
    void newDirectoryHere();   // F7 / 右键「新建目录」
    void deleteSelected();     // F8 / 右键「删除」                        // F2：重命名
    void copySelectedTo(FileBrowserPanel* target); // F5：复制到目标面板（方向语义）
    void moveSelectedTo(FileBrowserPanel* target); // F6：移动到目标面板（方向语义）
    void showContextMenu(const QPoint& pos);      // 统一右键菜单（新建/重命名/删除/传输/复制路径/刷新）
    void cancelActiveTransfer();
    void resumeLastTransfer();
    // 可由 Scheduler 的任意发布线程调用；实现会把值快照排队到本面板 GUI 线程。
    void consumeTransferEvent(const TransferEvent& event);

public slots:
    void navigateTo(const QString& path);
    void refresh();

signals:
    void currentPathChanged(const QString& path);
    void selectionChanged();
    void directoryActivated(const FtpFileInfo& info);
    // 列表内容刷新落定（含重连重试成功路径）；宿主据此退出目录对比态
    void filesChanged();
    // 编辑器保存成功（脱敏：仅路径+字节数），宿主路由到全局日志
    void fileSavedForLog(const QString& path, quint64 bytes);
    // 源选择器变化（仅用户操作发射；程序化设置 blockSignals 不发射）：proto = local/ftp/sftp
    void sourceChooserChanged(const QString& proto, const QString& device);
    void transferSnapshotApplied();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;   // 拦截表格视口拖拽事件
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    // 把 Qt DnD 的来源识别与业务分支分离，便于覆盖三种拖拽路径。
    DropRoute handleDrop(FileBrowserPanel* sourcePanel, const QList<QUrl>& urls);
    // viewport 与面板非表格区域共用同一接受判定，避免 drag enter/move
    // 先展示可落地反馈、最终 drop 却拒绝。
    bool canAcceptDrag(const FileBrowserPanel* sourcePanel, bool hasUrls) const;

private:
    void setupUi();
    void loadDirectory(const QString& path);
    // --- 异步加载（代际令牌防竞态）---
    void applyFileList(const QString& path, const std::vector<FtpFileInfo>& files);
    void retryWithReconnect(quint64 gen, const QString& path,
                            std::shared_ptr<IFileSource> source);
    void showLoadError(quint64 gen, const QString& err);
    void onTableDoubleClicked(const QModelIndex& index);
    void onPathEnterPressed();
    void enterSelectedDirectory();
    void navigateToParent();
    QUuid submitSelectedTransfer(FileBrowserPanel* target, bool move);
    QUuid submitTransferTask(TransferTask task,
                             FileBrowserPanel* sourcePanel,
                             FileBrowserPanel* targetPanel);
    std::optional<OverwritePolicy> chooseOverwritePolicy(FileBrowserPanel* target,
                                                         const QVector<TransferItemRequest>& items) const;
    void applyTransferEvent(const TransferEvent& event);
    // 拖拽来源面板判定：来源必须是另一个 FileBrowserPanel（含其表格视口），否则返回 nullptr
    FileBrowserPanel* dragSourcePanel(const QDropEvent* event) const;
    // --- F4 编辑链路（v2.12）---
    void openEditorForRow(int row);
    void ensureEditor();
    void finishEditorOpen(const QByteArray& raw);
    void openReadonlyEditor(const QString& reason);
    void startEditorSave(bool skipConflictCheck);
    void redecodeEditor(const QString& newCodec);
    void reopenEditorForCurrentRow();

    QPointer<FileEditorDialog> m_editor;
    int m_editorOpenCount = 0;
    quint64 m_editGeneration = 0;      // 编辑器在途读/写代际令牌（导航/刷新/换源推进）
    FtpFileInfo m_editInfo;
    QString m_editPath;
    QString m_editCodec;
    QByteArray m_editRaw;
    ConflictSnapshot m_editSnap;

    std::shared_ptr<IFileSource> m_source;
    FileBrowserPanel* m_peerPanel = nullptr;   // 对面面板（宿主注入）
    QComboBox*  m_sourceCombo = nullptr;       // 源类型（本地/FTP/SFTP，data role 存 local/ftp/sftp）
    QComboBox*  m_deviceCombo = nullptr;       // 面板级设备（远程源时显示，宿主填充设备列表）
    QWidget*    m_driveBar = nullptr;          // 驱动器按钮条（本地源可见，TC 风格与源下拉同级）
    QHBoxLayout* m_driveLayout = nullptr;
    QHash<QString, QPushButton*> m_driveButtons;   // 盘符 → 按钮（当前盘高亮）
    void updateDriveHighlight();
    QLineEdit*  m_pathEdit = nullptr;          // 面板顶部路径栏
    QPushButton* m_searchButton = nullptr;   // 路径栏旁的搜索入口（远程源禁用）
    QCompleter* m_pathCompleter = nullptr;     // 路径历史补全（TC 常用目录）
    QStringList m_pathHistory;
    QTabBar*    m_tabBar = nullptr;            // TC 多标签（每栏多个路径标签）
    QStringList m_tabPaths;                   // 标签对应路径
    int         m_currentTab = 0;
    QString     m_quickSearch;                 // TC 打字即定位缓冲（表格内快速搜索）
    QTimer*     m_quickSearchTimer = nullptr;
    QTableView* m_table = nullptr;             // 统一表格视图
    QLabel*     m_breadcrumb = nullptr;        // 底部面包屑（路径文本，含 / 分隔可点击——首版文本展示）
    QLabel*     m_transferStatus = nullptr;    // Scheduler 快照状态（仅 GUI 线程更新）
    QProgressBar* m_transferProgress = nullptr;
    QPushButton* m_transferCancelButton = nullptr;
    QPushButton* m_transferRetryButton = nullptr;
    QString     m_currentPath;
    QString     m_restoreSelectionName;
    quint64     m_restoreSelectionGeneration = 0;
    std::vector<FtpFileInfo> m_files;
    quint64 m_loadGeneration = 0;      // 代际令牌：每次导航/刷新/源切换 ++
    quint64 m_transferGeneration = 0;

    struct PendingTransfer {
        TransferTask task;
        QPointer<FileBrowserPanel> sourcePanel;
        QPointer<FileBrowserPanel> targetPanel;
        quint64 sourceLoadGeneration = 0;
        quint64 targetLoadGeneration = 0;
    };
    QHash<QUuid, PendingTransfer> m_pendingTransfers;
    QUuid m_activeTransferId;
    std::optional<PendingTransfer> m_lastTransfer;
    TransferTaskSnapshot m_lastTransferSnapshot;
    TransferSubmitter m_transferSubmitter;
    TransferCanceller m_transferCanceller;
    OverwritePolicyChooser m_overwritePolicyChooser;
};
