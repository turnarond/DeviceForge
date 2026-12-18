#include "DeviceForge.h"
#include "ui/ThemeTokens.h"
#include "app/WindowPlacement.h"   // v2.14 双屏初始放置决策纯函数
#include <QMessageBox>
#include <QSystemTrayIcon>
#include <QMenu>
#include <QToolBar>
#include <QProcess>
#include <QCloseEvent>
#include <QGuiApplication>   // v2.14 双屏放置：枚举 screens()
#include <QScreen>           // v2.14 双屏放置：availableGeometry()
#include <QString>
#include <QStyleFactory>
#include <QVBoxLayout>
#include <QLabel>
#include <QStatusBar>   // Task 5: 状态栏版本标签
#include <QDebug>       // v2.16-B 任务6：openDeviceAt 脱敏日志
#include <QMenuBar>     // Task 5: 帮助菜单(检查更新)
#include <QTimer>
#include <QAction>      // Task 5: 菜单项
#include <QKeySequence>
#include <QSplitter>    // v2.11.1 日志面板比例
#include <QShowEvent>   // v2.11.1 首显应用面板尺寸
#include "src/config/ConfigStore.h" // v2.11.1 日志面板状态持久化

#include <QPushButton>

#include "src/tools/WebSocketTool/WebSocketWidget.h"
#include "src/tools/WebSocketTool/WebSocketBackend.h"
#include "src/tools/FtpDeployTool/FtpDeployWidget.h"
#include "src/tools/FtpDeployTool/FtpDeployBackend.h"
#include "src/tools/ModbusTool/ModbusWidget.h"
#include "src/tools/ModbusTool/ModbusBackend.h"
#include "src/tools/OpcUaClientTool/OpcUaClientWidget.h"
#include "src/tools/OpcUaClientTool/OpcUaClientBackend.h"

#include "src/framework/ToolHost.h"
#include "src/ui/DeviceBusWidget.h"
#include "src/ui/DeviceOpenRouter.h"   // v2.16-B 任务6：profile→目标页唯一判定纯头
#include "src/tools/TelnetTool/TelnetWidget.h"
#include "src/tools/TelnetTool/TelnetBackend.h"
#include "src/tools/NetRelayTool/NetRelayWidget.h"
#include "src/tools/NetRelayTool/NetRelayBackend.h"

// v2.11 设备任务中心（Task 6）
#include "src/device/DeviceRegistry.h"
#include "src/task/TaskCenterWidget.h"
#include "src/task/TaskRunStore.h"
#include "src/task/TaskTemplateStore.h"

#include "src/updater/UpdateChecker.h"  // Task 5: 在线更新服务
#include "src/updater/UpdateDialog.h"   // Task 5: 在线更新对话框
#include "config/SettingsDialog.h"      // 配置管理面板

DeviceForge::DeviceForge(QWidget* parent)
    : QMainWindow(parent)
{
    ui.setupUi(this);

    // 1. 创建导航栏
    m_navBar = new NavBar(this);
    m_navBar->addItem("📁", "文件\n部署", "ftp.deploy");
    m_navBar->addItem("📝", "批量\n命令", "telnet.command");
    m_navBar->addItem("🔌", "Web\nSocket", "websocket.comm");
    m_navBar->addItem("📊", "MOD\nBUS", "modbus.test");
    m_navBar->addItem("🌐", "网络\n调试", "netrelay.proxy");
    m_navBar->addItem("🔧", "OPC\nUA", "opcua.client");
    m_taskCenterIndex = m_navBar->count();   // v2.11：任务中心（懒创建，见 itemClicked）
    m_navBar->addItem("🎯", "任务\n中心", "task.center");
    m_navBar->addItem("⚙", "设置", "settings");

    // 2. 获取 m_toolStack 指针
    m_toolStack = ui.toolStack;

    // 3. 用 QHBoxLayout 组织：导航栏 + 内容区
    if (ui.centralwidget) {
        auto* centralLayout = qobject_cast<QVBoxLayout*>(ui.centralwidget->layout());
        if (centralLayout) {
            centralLayout->removeWidget(ui.splitter_log);
            delete centralLayout;
        }

        auto* mainHBox = new QHBoxLayout(ui.centralwidget);
        mainHBox->setContentsMargins(0, 0, 0, 0);
        mainHBox->setSpacing(0);
        mainHBox->addWidget(m_navBar);

        // 右侧：设备栏 + 工具区 + 日志（垂直布局）
        auto* rightVBox = new QVBoxLayout();
        rightVBox->setContentsMargins(8, 4, 8, 8);
        rightVBox->setSpacing(4);
        // 设备栏（Task 3 重写，这里先保留原 DeviceBusWidget 作为占位）
        m_deviceBusWidget = new DeviceBusWidget(this);
        // v2.11：主窗口持有档案注册表（load 合并 device.profile + 旧 device.list 回退），
        // 注入设备栏后胶囊按档案视图展示（名称优先、端点悬浮、双击编辑）
        m_deviceRegistry = std::make_unique<DeviceRegistry>();
        m_deviceRegistry->load();
        m_deviceBusWidget->setRegistry(m_deviceRegistry.get());

        // v2.11 终审 Important 3：启动维护——先把上一进程崩溃遗留的 running
        // 执行记录按失败（中断）收口，再按保留天数清理过期终态历史
        //（ConfigStore task/retention.days 可覆盖，默认 90 天；见 TaskRunStore.h）
        if (!m_runStore)
            m_runStore = std::make_unique<TaskRunStore>();
        m_runStore->reconcileOrphanedRuns();
        m_runStore->prune(taskRunRetentionDays());

        rightVBox->addWidget(m_deviceBusWidget);
        // 工具区 + 日志
        rightVBox->addWidget(ui.splitter_log, 1);
        // v2.11.1：折叠条移出日志组框，作为 splitter 下方常驻兄弟节点
        //（旧版折叠条藏在组框内，一折叠即整体隐藏、无法再展开）
        m_logCollapseBar = new QWidget(this);
        m_logCollapseBar->setObjectName(QStringLiteral("logCollapseBar"));
        m_logCollapseBar->setAttribute(Qt::WA_StyledBackground, true);
        m_logCollapseBar->setProperty("flash", false); // 闪烁态由 QSS [flash="true"] 驱动
        m_logCollapseBar->setFixedHeight(20);
        m_logCollapseBar->setCursor(Qt::PointingHandCursor);
        {
            auto* barLayout = new QHBoxLayout(m_logCollapseBar);
            barLayout->setContentsMargins(8, 0, 8, 0);
            m_logCollapseLabel = new QLabel(m_logCollapseBar);
            m_logCollapseLabel->setObjectName(QStringLiteral("logCollapseBarLabel"));
            barLayout->addWidget(m_logCollapseLabel);
        }
        m_logCollapseBar->installEventFilter(this);
        rightVBox->addWidget(m_logCollapseBar);
        connect(ui.splitter_log, &QSplitter::splitterMoved, this,
                [this](int, int){ scheduleLogHeightPersist(); });
        mainHBox->addLayout(rightVBox, 1);
    }

    // 4. 连接导航栏
    connect(m_navBar, &NavBar::itemClicked, this, [this](int index) {
        // v2.11 任务中心页：首次导航时懒创建（此后按索引直接切换）
        if (index == m_taskCenterIndex && !m_taskCenterWidget) {
            setupTaskCenterTab();
        }
        if (index < m_toolStack->count()) {
            m_toolStack->setCurrentIndex(index);
        }
        // 部署页（index 0）激活时显示方向指示，其他 Tool 页隐藏（Task 5）
        // v2.16-B 修复轮1：规则抽入 updateDirectionLabelVisibility 单源（判据不变）
        updateDirectionLabelVisibility(index);
        // 特殊处理：最后一个导航项是设置
        if (index == m_navBar->count() - 1) {
            SettingsDialog dlg(this);
            dlg.exec();
            // 恢复上一活跃项
            m_navBar->setActiveItem(m_toolStack->currentIndex());
            // 对话框经导航关闭后按恢复页重算方向标签可见性（Task 5 Minor 1：
            // 设置页 index 非 0，打开对话框时方向标签被隐藏，关闭后需恢复）
            updateDirectionLabelVisibility(m_toolStack->currentIndex());
        }
    });

    // 创建 ToolHost 桥接层（管理 Backend ↔ Widget 配对和生命周期）
    m_toolHost = new ToolHost(this);

    // 5. 创建所有 Tool（按导航栏顺序）
    setupFtpDeployTab();       // index 0
    setupTelnetDeployTab();    // index 1
    setupWebSocketClientTab(); // index 2
    setupModbusClusterTab();   // index 3
    setupNetRelayTab();        // index 4
    setupOpcUaClientTab();     // index 5

    // 6. 设置初始活跃项
    m_navBar->setActiveItem(0);
    m_toolStack->setCurrentIndex(0);

    // v2.16-B 任务6：「打开这台设备」编排接线——各 Tab 已建成（页指针可用），
    // 设备栏双击/右键「打开这台设备」发射 openDeviceRequested → openDeviceAt 按
    // 端点协议跳页（规格 §2.2：只有部署页另有选中该 ip，其余页只切页）。
    connect(m_deviceBusWidget, &DeviceBusWidget::openDeviceRequested,
            this, &DeviceForge::openDeviceAt);

    // v2.14 双屏「看不全」修复：工具栏单行最小宽度可超单屏可用宽，OS 默认放置
    // 可能落在装不下它的屏上致右侧裁切；启动时按「能否完整容纳」选屏并居中
    //（决策纯函数见 app/WindowPlacement.h，此处仅收集屏几何并应用）。
    {
        QList<QRect> screenGeoms;
        const auto screens = QGuiApplication::screens();
        // WindowPlacement 契约「调用方按主屏优先传」：screens() 顺序不保证主屏在首，
        // 显式把 primaryScreen 置顶，其余按列表序补后（同一指针来源，不重复）
        QScreen* primary = QGuiApplication::primaryScreen();
        if (primary)
            screenGeoms << primary->availableGeometry();
        for (const QScreen* screen : screens) {
            if (screen == primary) continue;
            screenGeoms << screen->availableGeometry();
        }
        // 桌面应用常态：宽 > 高的宽屏比例。不能直接用内容 sizeHint（上部多行
        // 堆叠会算出竖长窗口，高 > 宽），改以宽屏偏好尺寸为准，最小尺寸同样宽屏化
        setMinimumSize(1100, 680);
        const QSize preferred(1440, 900);
        const QSize needed = preferred.expandedTo(minimumSizeHint());
        const QRect frame = winplace::initialFrameGeometry(needed, screenGeoms);
        resize(frame.size());
        move(frame.topLeft());
    }

    // 7. 日志面板状态（v2.11.1）：从 ConfigStore 恢复折叠态与展开高度，
    //    初始比例由 splitSizes 钳制（不再硬编码 600:250）
    setupLogPanel();
    setupTray();   // v2.18：关闭窗口 → 系统托盘常驻（避免反复冷启动）
    rebuildQuickLaunchBar();   // v2.18：用户自定义快速启动栏

    QApplication::setStyle(QStyleFactory::create("Fusion"));

    // 清除日志按钮
    auto* clearLogBtn = new QPushButton(tr("清除日志"), this);
    clearLogBtn->setMinimumSize(100, 30);
    ui.groupBox_log->layout()->addWidget(clearLogBtn);
    connect(clearLogBtn, &QPushButton::clicked, this, &DeviceForge::onClearLogClicked);

    // 配置管理：文件菜单「设置...」Ctrl+,
    {
        auto* settingsAct = new QAction(QStringLiteral("设置..."), this);
        settingsAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+,")));
        connect(settingsAct, &QAction::triggered, this, [this]() {
            SettingsDialog dlg(this);
            dlg.exec();
        });
        if (ui.menu_file)
            ui.menu_file->addAction(settingsAct);
        else
            menuBar()->addAction(settingsAct);
    }

    // 文件 → 退出
    connect(ui.action_exit, &QAction::triggered, this, &QWidget::close);

    // 部署 → 开始/取消（FtpDeployTool 存在时可用）
    ui.action_deploy_start->setEnabled(m_ftpDeployTab != nullptr);
    ui.action_deploy_cancel->setEnabled(m_ftpDeployTab != nullptr);
    connect(ui.action_deploy_start, &QAction::triggered, this, [this]() {
        if (m_ftpDeployTab) m_ftpDeployTab->startDeployFromMenu();
    });
    connect(ui.action_deploy_cancel, &QAction::triggered, this, [this]() {
        if (m_ftpDeployTab) m_ftpDeployTab->cancelDeployFromMenu();
    });

    // 状态栏 TC 化（Task 5）：左侧常驻快捷键提示 + 中央部署方向指示
    // 左侧：快捷键提示条（TC 风格常驻；基色/内边距走双主题 QSS #shortcutHint，不用内联暗色）
    auto* shortcutHint = new QLabel(
        QStringLiteral("F2 重命名 · F3 查看 · F4 编辑 · F5 复制 → · F6 移动 → · F7 新建 · F8 删除 · Tab 切栏 · Ctrl+M 对比"), this);
    shortcutHint->setObjectName("shortcutHint");
    statusBar()->addWidget(shortcutHint);

    // 中央：部署方向指示（左面板路径 → 右面板路径，FtpDeployWidget::directionChanged 驱动）
    // 仅部署工具存在时显示；其余 Tool 页由导航切换隐藏（见 NavBar::itemClicked 连接）
    m_directionLabel = new QLabel(QStringLiteral("本地 → 远程"), this);
    m_directionLabel->setObjectName("directionLabel");
    m_directionLabel->setAlignment(Qt::AlignCenter);
    m_directionLabel->setVisible(m_ftpDeployTab != nullptr);
    statusBar()->addWidget(m_directionLabel, 1); // stretch=1 占据中央弹性区
    if (m_ftpDeployTab) {
        connect(m_ftpDeployTab, &FtpDeployWidget::directionChanged, this,
                [this](const QString& text) { m_directionLabel->setText(text); });
    }

    // 在线更新集成（Task 5）：菜单"帮助-检查更新" + 状态栏版本标签 + 5 秒后自动检查
    setupUpdateChecker();
}

// v2.18：系统托盘常驻。关闭窗口不退出而是缩到托盘；托盘双击/菜单恢复，
// 菜单「退出」才真正结束进程。解决"每次启动太慢"的反复冷启动问题。
// v2.18：快速启动栏。设置页 `app.quicklaunch.entries` 每行「名称 | 命令」，
// 名称即按钮文字；点击用 QProcess::startDetached 拉起（不阻塞主界面）。
void DeviceForge::rebuildQuickLaunchBar()
{
    if (!m_quickLaunchBar) {
        m_quickLaunchBar = addToolBar(QStringLiteral("快速启动"));
        m_quickLaunchBar->setObjectName(QStringLiteral("quickLaunchBar"));
        m_quickLaunchBar->setMovable(false);
        addToolBar(Qt::TopToolBarArea, m_quickLaunchBar);
    }
    m_quickLaunchBar->clear();
    const auto ql = ConfigStore::instance().load(
        QStringLiteral("app"), QStringLiteral("quicklaunch"));
    const QString text = ql.value(QStringLiteral("entries")).toString();
    for (const QString& raw : text.split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();
        if (line.isEmpty()) continue;
        const int sep = line.indexOf(QLatin1Char('|'));
        if (sep <= 0) continue;
        const QString name = line.left(sep).trimmed();
        const QString cmd = line.mid(sep + 1).trimmed();
        if (name.isEmpty() || cmd.isEmpty()) continue;
        auto* act = m_quickLaunchBar->addAction(name);
        connect(act, &QAction::triggered, this, [this, cmd, name]() {
            const QStringList parts = QProcess::splitCommand(cmd);
            if (parts.isEmpty() || !QProcess::startDetached(parts.first(), parts.mid(1))) {
                qWarning() << "快速启动失败:" << name;
            } else {
                qInfo() << "快速启动:" << name;
            }
        });
    }
}

void DeviceForge::setupTray()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable()) return;
    m_trayIcon = new QSystemTrayIcon(QIcon(QStringLiteral(":/icons/app.ico")), this);
    m_trayIcon->setToolTip(QStringLiteral("DeviceForge - 工业设备批量运维平台"));
    auto* menu = new QMenu(this);
    menu->addAction(QStringLiteral("显示主窗口"), this, [this]() {
        showNormal();
        activateWindow();
        raise();
    });
    menu->addSeparator();
    menu->addAction(QStringLiteral("退出程序"), this, [this]() {
        m_quitting = true;
        if (m_trayIcon) m_trayIcon->hide();
        qApp->quit();
    });
    m_trayIcon->setContextMenu(menu);
    connect(m_trayIcon, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
                if (reason == QSystemTrayIcon::DoubleClick
                    || reason == QSystemTrayIcon::Trigger) {
                    showNormal();
                    activateWindow();
                    raise();
                }
            });
    m_trayIcon->show();
}

void DeviceForge::closeEvent(QCloseEvent* event)
{
    // 托盘可用且非真退出：隐藏到托盘（首次给一次气泡提示）
    if (!m_quitting && m_trayIcon && m_trayIcon->isVisible()) {
        hide();
        static bool notified = false;
        if (!notified) {
            notified = true;
            m_trayIcon->showMessage(QStringLiteral("DeviceForge"),
                                    QStringLiteral("已最小化到系统托盘，双击图标可恢复窗口"),
                                    QSystemTrayIcon::Information, 2500);
        }
        event->ignore();
        return;
    }
    QMainWindow::closeEvent(event);
}

void DeviceForge::initToolTabs()
{
    // 所有 Tool 已在构造函数中创建（按导航栏顺序），此处无需操作
}

// v2.16-B 任务6：路由页名的日志用字符串（脱敏：只作 [device-open] 日志的 page= 字段，
// 与 route.page 分支同源，杜绝 brief 草稿里 page=FtpDeploy 写死的错日志）。
static const char* deviceOpenPageName(deviceopen::Page page)
{
    switch (page) {
    case deviceopen::Page::FtpDeploy:    return "FtpDeploy";
    case deviceopen::Page::BatchCommand: return "BatchCommand";
    case deviceopen::Page::Modbus:       return "Modbus";
    case deviceopen::Page::OpcUa:        return "OpcUa";
    case deviceopen::Page::None:         return "None";
    }
    return "Unknown";
}

// v2.16-B 修复轮1 Important 2：方向指示可见性单源。判据逐字沿用两处散点原式
// （itemClicked lambda 的 index==0、设置对话框恢复处的 currentIndex()==0，均且仅且
// 再与 m_ftpDeployTab 非空相与）——部署页恒为栈索引 0，故 activeIndex==0 即"在部署页"。
// 无参读栈索引的写法会在"点击设置导航项"处改变现状（栈索引不变仍为 0 → 标签不隐藏），
// 因此保持调用方传判据索引的形态。
void DeviceForge::updateDirectionLabelVisibility(int activeIndex)
{
    if (m_directionLabel)
        m_directionLabel->setVisible(activeIndex == 0 && m_ftpDeployTab != nullptr);
}

// v2.16-B 任务6：「打开这台设备」编排终点（规格 §2.2/§2.4/§3.9）。
// 页定位一律 indexOf(页指针)——工具页索引随任务中心懒建而漂，不写魔数。
void DeviceForge::openDeviceAt(const DeviceProfile& profile)
{
    const auto route = deviceopen::routeTo(profile);
    if (route.page == deviceopen::Page::None) {
        // 无可用端点：只提示，不切页（§2.2 表 + §3 第 9 条）
        statusBar()->showMessage(route.statusHint, 4000);
        return;
    }

    QWidget* page = nullptr;
    switch (route.page) {
    case deviceopen::Page::FtpDeploy:    page = m_ftpDeployTab;      break;
    case deviceopen::Page::BatchCommand: page = m_telnetDeployTab;   break;
    case deviceopen::Page::Modbus:       page = m_modbusWidget;      break;
    case deviceopen::Page::OpcUa:        page = m_opcUaClientWidget; break;
    default: break;
    }
    if (!page || m_toolStack->indexOf(page) < 0) {
        // 页指针空（该 Tool 启动失败未建）或尚未入栈：给中文提示，不切页
        statusBar()->showMessage(QStringLiteral("该设备对应的工具页尚未就绪"), 4000);
        return;
    }

    const int idx = m_toolStack->indexOf(page);
    m_toolStack->setCurrentIndex(idx);
    // 前提钉桩：栈序=导航序（deploy0…opcua5、任务中心 6 懒建在末尾、设置为纯导航项），
    // setActiveItem(栈索引) 才等于导航高亮；任务中心之后的页若改变这条恒等式需重查
    m_navBar->setActiveItem(idx);
    // v2.16-B 修复轮1 Important 2：setActiveItem 不发 itemClicked（NavBar.cpp:34-48），
    // 方向指示可见性不会随点击路径自动重算——双击落到/离开部署页时须在此补判
    updateDirectionLabelVisibility(idx);

    // 只有部署页有"选中这台"语义（§2.2 实测表）：Telnet/MODBUS/OPC UA 一律只切页，
    // 绝不为了"看起来选中了"去动它们的目标集（§2.4 allDevices() 硬线）。
    if (route.page == deviceopen::Page::FtpDeploy) {
        if (auto* deploy = qobject_cast<FtpDeployWidget*>(page)) {
            // 终审项5（2026-10-21）：selectDeviceByIp 返回 false 曾被吞掉=半成功静默。
            // 组合键实读为 allDevices() 前台端点纯 ip（FtpDeployWidget.cpp:1571-1573
            // addItem(d.ip)，d 来自 toDeviceInfo(profile, endpoints.front())），而
            // route.ip 是 routeTo **扫到的首个可用端点** ip——两者不同源时（首个端点
            // 协议不可识别/空 ip 被跳过）findText 落空：页已切过去、目标选择器却没
            // 落到这台。按 §2.2/§3 的提示口径给一条状态栏消息，不再无声半成功。
            if (!deploy->selectDeviceByIp(route.ip)) {
                statusBar()->showMessage(
                    QStringLiteral("已切到文件部署页，但设备下拉中没有该设备的条目（命中端点 %1），请手动选择目标")
                        .arg(route.ip), 4000);
            }
        }
    }

    // 日志脱敏（仓库硬线）：只记设备名 + 协议 + 页名，无凭据、无端点口令、无内容。
    qDebug().noquote() << QStringLiteral("[device-open] name=%1 protocol=%2 page=%3")
                              .arg(QString::fromStdString(profile.name), route.protocol,
                                   QString::fromLatin1(deviceOpenPageName(route.page)));
}

// 在初始化函数中（如 setupUi 后）
void DeviceForge::setupFtpDeployTab()
{
    auto backend = std::make_shared<FtpDeployBackend>();
    auto* widget = new FtpDeployWidget(this);

    int rc = backend->OnStart(0, nullptr);
    if (rc != 0) {
        appendGlobalLog("❌ FTP 部署 Tool Backend 启动失败 (rc=" + QString::number(rc) + ")");
        delete widget;
        return;
    }

    widget->setBackend(backend.get());
    widget->setDeviceBusWidget(m_deviceBusWidget);
    // v2.14 #49-2 第三腿：部署页「保存为模板」接线——registry 构造早于各 Tab（见
    // setupModbusClusterTab 同注释）；落库缝在此组装（widget 不直连 store），冲突
    // 三分支弹窗默认=改名，与 v2.13 导入冲突语义同口径。
    if (!m_templateStore)
        m_templateStore = std::make_unique<TaskTemplateStore>();   // 与 setupTaskCenterTab 的懒建共享同一实例（该函数已有 !m_templateStore 守卫）
    widget->setRegistry(m_deviceRegistry.get());
    widget->setTemplateSaveChannel([this](const TaskTemplate& tmpl, QString* reason,
                                          QString* savedName) {
        std::string outId;   // 实际落库 ID：改名分支生成新 ID，用它反查真名回传
        const bool ok = m_templateStore->saveUniqueByName(tmpl,
            [this](const QString& name) {
                QMessageBox box(this);
                box.setWindowTitle(QStringLiteral("保存为模板"));
                box.setText(QStringLiteral("已存在同名模板「%1」。\n选择处理方式。").arg(name));
                auto* overwrite = box.addButton(QStringLiteral("覆盖"), QMessageBox::AcceptRole);
                auto* rename = box.addButton(QStringLiteral("改名保存"), QMessageBox::DestructiveRole);
                box.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
                box.setDefaultButton(rename);                       // 与 v2.13 导入冲突默认=改名同口径
                box.exec();
                QAbstractButton* clicked = box.clickedButton();
                if (clicked == overwrite) return NameConflictChoice::Overwrite;
                if (clicked == rename)    return NameConflictChoice::Rename;
                return NameConflictChoice::Cancel;
            }, &outId, reason);
        if (ok && savedName) {
            // 终审 Fix1：改名/覆盖/无冲突三形态都回传**实际落库名**（部署页日志若用
            // 入站改名前名字，任务中心查无此模板）；load 失败兜底写入站名，不回归。
            const auto stored = m_templateStore->load(outId);
            *savedName = stored ? QString::fromStdString(stored->name)
                                : QString::fromStdString(tmpl.name);
        }
        return ok;
    });
    widget->setGlobalLogCallback([this](const QString& msg) { appendGlobalLog(msg); });
    widget->onToolStart();
    m_ftpBackend = backend;
    m_ftpDeployTab = widget;
    m_toolStack->addWidget(m_ftpDeployTab);
}

void DeviceForge::setupTelnetDeployTab()
{
    // 直接创建 TelnetBackend + TelnetWidget，不通过 ToolHost（ToolHost 只支持单个活跃 Tool）
    auto backend = std::make_shared<TelnetBackend>();
    auto* widget = new TelnetWidget(this);

    int rc = backend->OnStart(0, nullptr);
    if (rc != 0) {
        appendGlobalLog("❌ TelnetTool Backend 启动失败 (rc=" + QString::number(rc) + ")");
        delete widget;
        return;
    }

    widget->setBackend(backend.get());
    widget->setDeviceBusWidget(m_deviceBusWidget);
    widget->setGlobalLogCallback([this](const QString& msg) { appendGlobalLog(msg); });
    widget->onToolStart();
    m_telnetBackend = backend;
    m_telnetDeployTab = widget;
    m_toolStack->addWidget(m_telnetDeployTab);
}

void DeviceForge::setupModbusClusterTab()
{
    auto backend = std::make_shared<ModbusBackend>();
    auto* widget = new ModbusWidget(this);

    int rc = backend->OnStart(0, nullptr);
    if (rc != 0) {
        appendGlobalLog("❌ ModbusTool Backend 启动失败 (rc=" + QString::number(rc) + ")");
        delete widget;
        return;
    }

    widget->setBackend(backend.get());
    widget->setGlobalLogCallback([this](const QString& msg) { appendGlobalLog(msg); });
    // v2.12 MODBUS 重构（任务 4）：注入设备档案注册表——名称优先/端点唯一真源/端口写回；
    // m_deviceRegistry 已在构造函数早于本 Tab 建立（见 setupUi 后的初始化段）
    widget->setRegistry(m_deviceRegistry.get());
    widget->onToolStart();
    m_modbusBackend = backend;
    m_modbusWidget = widget;
    m_toolStack->addWidget(m_modbusWidget);
}

// 网络中继调试 Tool（TCP/UDP 透明代理 + 双向流量捕获）
void DeviceForge::setupNetRelayTab()
{
    auto backend = std::make_shared<NetRelayBackend>();
    auto* widget = new NetRelayWidget(this);

    int rc = backend->OnStart(0, nullptr);
    if (rc != 0) {
        appendGlobalLog("❌ NetRelayTool Backend 启动失败 (rc=" + QString::number(rc) + ")");
        delete widget;
        return;
    }

    widget->setBackend(backend.get());
    widget->setGlobalLogCallback([this](const QString& msg) { appendGlobalLog(msg); });
    widget->onToolStart();
    m_netRelayBackend = backend;
    m_netRelayWidget = widget;
    m_toolStack->addWidget(m_netRelayWidget);
}

// OPC UA 客户端 Tool（open62541 真实实现，替代旧演示 Tab）
void DeviceForge::setupOpcUaClientTab()
{
    auto backend = std::make_shared<OpcUaClientBackend>();
    auto* widget = new OpcUaClientWidget(this);

    int rc = backend->OnStart(0, nullptr);
    if (rc != 0) {
        appendGlobalLog("❌ OPC UA Client Backend 启动失败 (rc=" + QString::number(rc) + ")");
        delete widget;
        return;
    }

    widget->setBackend(backend.get());
    widget->setGlobalLogCallback([this](const QString& msg) { appendGlobalLog(msg); });
    widget->onToolStart();
    m_opcUaClientBackend = backend;
    m_opcUaClientWidget = widget;
    m_toolStack->addWidget(m_opcUaClientWidget);
}

// WebSocket 通信 Tab（直接创建 Backend + Widget，不通过 ToolHost）
void DeviceForge::setupWebSocketClientTab()
{
    auto backend = std::make_shared<WebSocketBackend>();
    auto* widget = new WebSocketWidget(this);

    int rc = backend->OnStart(0, nullptr);
    if (rc != 0) {
        appendGlobalLog("❌ WebSocketTool Backend 启动失败 (rc=" + QString::number(rc) + ")");
        delete widget;
        return;
    }

    widget->setBackend(backend.get());
    widget->setGlobalLogCallback([this](const QString& msg) { appendGlobalLog(msg); });
    widget->onToolStart();
    m_webSocketBackend = backend;
    m_webSocketWidget = widget;
    m_toolStack->addWidget(m_webSocketWidget);
}

void DeviceForge::onClearLogClicked()
{
    ui.txt_globalLog->clear();
}

// v2.11 设备任务中心 Tab（Task 6）：非 Tool 框架页，直接挂三栏 Widget；
// 注册表/存储由主窗口持有（懒建），引擎与执行编排全部在 TaskCenterWidget 内部
// 经由既有内核（TransferScheduler/BatchCommandRunner），UI 不触碰协议库。
void DeviceForge::setupTaskCenterTab()
{
    if (m_taskCenterWidget)
        return;
    if (!m_templateStore)
        m_templateStore = std::make_unique<TaskTemplateStore>();
    if (!m_runStore)
        m_runStore = std::make_unique<TaskRunStore>();

    auto* widget = new TaskCenterWidget(this);
    widget->setRegistry(m_deviceRegistry.get());
    widget->setStores(m_templateStore.get(), m_runStore.get());
    connect(widget, &TaskCenterWidget::logMessage,
            this, &DeviceForge::appendGlobalLog);
    m_taskCenterWidget = widget;
    m_toolStack->addWidget(widget);
    appendGlobalLog(QStringLiteral("任务中心已就绪：选择模板 → 执行任务（执行前展示摘要与风险提示）"));
}

void DeviceForge::appendGlobalLog(const QString& log)
{
    ui.txt_globalLog->append(log);
    // 折叠态时 accent 闪烁提示（Task 4）— flash 动态属性驱动 QSS 状态色，双主题一致
    if (!m_logExpanded && m_logCollapseBar) {
        m_logCollapseBar->setProperty("flash", true);
        m_logCollapseBar->style()->unpolish(m_logCollapseBar);
        m_logCollapseBar->style()->polish(m_logCollapseBar);
        QTimer::singleShot(600, this, [this]() {
            if (m_logCollapseBar) {
                m_logCollapseBar->setProperty("flash", false);
                m_logCollapseBar->style()->unpolish(m_logCollapseBar);
                m_logCollapseBar->style()->polish(m_logCollapseBar);
            }
        });
    }
}

QStringList DeviceForge::getTargetIPList() const
{
    QStringList ips;
    if (m_deviceBusWidget) {
        for (const auto& dev : m_deviceBusWidget->allDevices()) {
            ips << QString::fromStdString(dev.ip);
        }
    }
    return ips;
}

QString DeviceForge::getFtpUser() const
{
    return m_deviceBusWidget ? m_deviceBusWidget->user() : QString();
}

QString DeviceForge::getFtpPass() const
{
    return m_deviceBusWidget ? m_deviceBusWidget->password() : QString();
}

DeviceForge::~DeviceForge()
{
}



// ============================================================
// Task 5: 在线更新 UI 集成（菜单 + 状态栏版本标签）
// ============================================================

// 当前版本字串（用于状态栏显示），从 CMake 宏组装
static QString currentVersionString() {
    return QString("v%1.%2.%3")
        .arg(DEVICEFORGE_VERSION_MAJOR)
        .arg(DEVICEFORGE_VERSION_MINOR)
        .arg(DEVICEFORGE_VERSION_PATCH);
}

// 初始化 UpdateChecker、状态栏版本标签、菜单栏"帮助-检查更新"
// 并在 5 秒后自动触发一次检查
void DeviceForge::setupUpdateChecker()
{
    m_updateChecker = std::make_shared<UpdateChecker>();
    // 使用 CMake 编译宏设置当前版本,避免硬编码漂移
    m_updateChecker->setCurrentVersion(
        std::to_string(DEVICEFORGE_VERSION_MAJOR) + "." +
        std::to_string(DEVICEFORGE_VERSION_MINOR) + "." +
        std::to_string(DEVICEFORGE_VERSION_PATCH));
    // UpdateChecker 内部业务用 QtConcurrent 异步执行,无需启动 ServiceTask 工作线程

    // 状态栏版本标签（右侧永久挂件）
    m_versionLabel = new QLabel(this);
    m_versionLabel->setObjectName("versionLabel"); // 基色/内边距走双主题 QSS（暗 #8B98A8 / 亮 #5B6B78），动态状态（accent 链接/检查失败）保持代码逻辑
    m_versionLabel->setText(currentVersionString() + " (检查中...)");
    m_versionLabel->setCursor(Qt::PointingHandCursor); // 鼠标手型,提示可点击
    // 版本标签可点击: 富文本(有新版本)时通过 linkActivated,纯文本时通过 eventFilter
    connect(m_versionLabel, &QLabel::linkActivated, this, &DeviceForge::onVersionLabelClicked);
    m_versionLabel->installEventFilter(this);
    statusBar()->addPermanentWidget(m_versionLabel);

    // 复用 .ui 已有的"帮助"菜单,添加"检查更新"项
    m_checkUpdateAction = ui.menu_help->addAction("检查更新...");
    connect(m_checkUpdateAction, &QAction::triggered,
            this, &DeviceForge::onCheckUpdateTriggered);

    // 连接 .ui 中已有的"关于"动作
    connect(ui.action_about, &QAction::triggered, this, [this]() {
        QMessageBox::about(this, "关于 DeviceForge",
            QString("DeviceForge v%1.%2.%3\n\n"
                    "工业级设备批量运维平台\n\n"
                    "© 2024-2026 turnarond\n"
                    "https://github.com/turnarond/DeviceForge")
                .arg(DEVICEFORGE_VERSION_MAJOR)
                .arg(DEVICEFORGE_VERSION_MINOR)
                .arg(DEVICEFORGE_VERSION_PATCH));
    });

    // 状态切换回调(UpdateChecker 在工作线程触发,通过 QueuedConnection 切回主线程)
    m_updateChecker->setStateChangedCallback([this](UpdateState state) {
        QMetaObject::invokeMethod(this, [this, state]() {
            onUpdateStateChanged(state);
        }, Qt::QueuedConnection);
    });

    // 下载进度回调
    m_updateChecker->setProgressCallback(
        [this](int pct, int64_t downloaded, int64_t total) {
            QMetaObject::invokeMethod(this, [this, pct, downloaded, total]() {
                if (m_updateDialog) {
                    m_updateDialog->setProgress(pct, downloaded, total);
                }
            }, Qt::QueuedConnection);
        });

    // 错误回调（setState(Error) 已通过状态回调处理标签更新）
    m_updateChecker->setErrorCallback([this](const std::string& msg) {
        QMetaObject::invokeMethod(this, [this, msg]() {
            if (m_updateDialog) {
                m_updateDialog->setState(UpdateState::Error);
            }
            // 日志记录实际错误原因
            appendGlobalLog(QString("检查更新失败: %1").arg(QString::fromStdString(msg)));
        }, Qt::QueuedConnection);
    });

    // 5 秒后自动触发一次后台检查,避免启动阻塞
    QTimer::singleShot(5000, this, [this]() { onCheckUpdateTriggered(true); });
}

// 用户点击菜单"检查更新"或 5 秒自动触发（isAuto: 自动检查静默失败）
void DeviceForge::onCheckUpdateTriggered(bool isAuto)
{
    if (!m_updateChecker) return;
    m_autoCheck = isAuto;
    m_checkUpdateAction->setEnabled(false);
    m_updateChecker->checkForUpdate();
}

// 状态机回调（主线程）— 切换状态栏标签 + 自动弹出 UpdateDialog
void DeviceForge::onUpdateStateChanged(UpdateState state)
{
    if (!m_checkUpdateAction) return;

    // 检查/下载中禁用菜单;其他状态可重新触发
    m_checkUpdateAction->setEnabled(state != UpdateState::Checking &&
                                     state != UpdateState::Downloading);

    const QString ver = currentVersionString();

    switch (state) {
    case UpdateState::Checking:
        m_versionLabel->setText(ver + " (检查中...)");
        m_checkUpdateAction->setText("检查更新...");
        break;

    case UpdateState::Ready: {
        // 有新版本:标签切 accent + 可点击;同时自动弹窗
        ReleaseInfo info = m_updateChecker->releaseInfo();
        QString tag = QString::fromStdString(info.tagName);
        // 「青色是动词」 — 仅信号态，用 accent 提示可点击
        const bool darkTheme = ConfigStore::instance()
            .load(QStringLiteral("appearance"), QStringLiteral("theme"))
            .value(QStringLiteral("theme")).toString() != QStringLiteral("light");
        m_versionLabel->setText(
            QString("<a href='#' style='color:%1;text-decoration:none;'>%2 可用 &#9662;</a>")
                .arg(tokens::color(tokens::Token::Accent, darkTheme).name(), tag));
        m_versionLabel->setTextFormat(Qt::RichText);
        m_checkUpdateAction->setText("下载 " + tag + "...");

        // 自动弹出对话框（首次创建）
        if (!m_updateDialog) {
            m_updateDialog = new UpdateDialog(m_updateChecker.get(), this);
        }
        m_updateDialog->setReleaseInfo(info);
        m_updateDialog->setState(state);
        m_updateDialog->show();
        m_updateDialog->raise();
        m_updateDialog->activateWindow();
        break;
    }

    case UpdateState::Idle:
        m_versionLabel->setText(ver + " (已是最新)");
        m_checkUpdateAction->setText("检查更新...");
        break;

    case UpdateState::Error:
        // 自动检查失败静默,手动检查失败显示 "检查失败"
        if (!m_autoCheck) {
            m_versionLabel->setText(ver + " (检查失败)");
        }
        m_checkUpdateAction->setText("检查更新...");
        if (m_updateDialog) m_updateDialog->setState(state);
        break;

    case UpdateState::Downloading:
        m_versionLabel->setText(ver + " (下载中...)");
        if (m_updateDialog) m_updateDialog->setState(state);
        break;

    case UpdateState::Installed:
        m_versionLabel->setText(ver + " (已下载,待安装)");
        if (m_updateDialog) m_updateDialog->setState(state);
        break;
    }
}

// 点击状态栏版本标签 — 在已有可下载/已下载状态下重新唤起对话框
void DeviceForge::onVersionLabelClicked()
{
    if (!m_updateChecker) return;
    auto state = m_updateChecker->state();
    if (state == UpdateState::Ready || state == UpdateState::Downloading ||
        state == UpdateState::Installed) {
        if (!m_updateDialog) {
            m_updateDialog = new UpdateDialog(m_updateChecker.get(), this);
        }
        if (state == UpdateState::Ready) {
            m_updateDialog->setReleaseInfo(m_updateChecker->releaseInfo());
        }
        m_updateDialog->setState(state);
        m_updateDialog->show();
        m_updateDialog->raise();
        m_updateDialog->activateWindow();
    }
}

 //eventFilter — 处理版本标签鼠标点击 + 日志折叠条点击（Task 4）
bool DeviceForge::eventFilter(QObject* watched, QEvent* event) {
    // 日志折叠条点击（v2.11.1：状态入 ConfigStore，尺寸由 splitSizes 钳制）
    if (watched == m_logCollapseBar && event->type() == QEvent::MouseButtonPress) {
        m_logPanelState.collapsed = !m_logPanelState.collapsed;
        m_logExpanded = !m_logPanelState.collapsed;
        persistLogPanelState();
        applyLogPanelSizes();
        updateLogCollapseBarText();
        return true;
    }
    if (watched == m_versionLabel && event->type() == QEvent::MouseButtonRelease) {
        // 仅在非 Ready 状态且当前为纯文本时（富文本的 a href 走 linkActivated）
        if (m_updateChecker && m_updateChecker->state() != UpdateState::Ready) {
            onVersionLabelClicked();
            return true;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

// ===== v2.11.1 综合日志折叠面板 =====

void DeviceForge::setupLogPanel()
{
    m_logPanelState = logpanel::fromRecord(ConfigStore::instance().load(
        QString::fromLatin1(logpanel::kRecordType),
        QString::fromLatin1(logpanel::kRecordKey)));
    m_logExpanded = !m_logPanelState.collapsed;
    updateLogCollapseBarText();
    applyLogPanelSizes();
}

void DeviceForge::applyLogPanelSizes()
{
    const int total = ui.splitter_log->height();
    if (total <= 0)
        return; // 首显前无有效高度，showEvent 再应用
    // 折叠时允许日志区收为 0（.ui 默认 minimumSize 高度 100 会挡住）
    ui.groupBox_log->setMinimumHeight(m_logPanelState.collapsed ? 0 : 100);
    const auto sizes = logpanel::splitSizes(m_logPanelState, total);
    ui.splitter_log->setSizes(QList<int>() << sizes.first << sizes.second);
}

void DeviceForge::persistLogPanelState()
{
    ConfigStore::instance().save(
        QString::fromLatin1(logpanel::kRecordType),
        QString::fromLatin1(logpanel::kRecordKey),
        logpanel::toRecord(m_logPanelState));
}

void DeviceForge::updateLogCollapseBarText()
{
    if (!m_logCollapseLabel)
        return;
    m_logCollapseLabel->setText(m_logPanelState.collapsed
        ? QStringLiteral("▸ 综合日志输出（点击展开）")
        : QStringLiteral("▾ 综合日志输出（点击折叠）"));
}

void DeviceForge::scheduleLogHeightPersist()
{
    if (!m_logHeightDebounce) {
        m_logHeightDebounce = new QTimer(this);
        m_logHeightDebounce->setSingleShot(true);
        m_logHeightDebounce->setInterval(600);
        connect(m_logHeightDebounce, &QTimer::timeout, this, [this]{
            if (m_logPanelState.collapsed)
                return;
            const int h = ui.groupBox_log->height();
            if (h >= logpanel::kMinLogHeight && h != m_logPanelState.expandedHeight) {
                m_logPanelState.expandedHeight = h;
                persistLogPanelState();
            }
        });
    }
    m_logHeightDebounce->start();
}

void DeviceForge::showEvent(QShowEvent* event)
{
    QMainWindow::showEvent(event);
    applyLogPanelSizes(); // 首显后 splitter 才有真实高度
}