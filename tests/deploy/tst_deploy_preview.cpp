// tst_deploy_preview.cpp — 部署前预检纯逻辑（DeployPreview）+ 远端枚举后台执行器
// （DeployPreviewRunner）守卫测试。
//
// 覆盖意图：
// ① 待部署条目装配（扁平口径 / 目录展开口径逐字使用远端路径）；
// ② 按远端父目录分组（同一目录只列一次的数据前提）；
// ③ 单目录四态分类（新增 / 覆盖 / 相同 / 仅远端）复用 compareDirectories 元数据口径；
// ④ 多目录结果合并（计数累加、条目按输入序拼接）；
// ⑤ runner：同一轮每唯一目录只列举一次、取消即停且不发 finished、列举失败转错误串
//    上报且不丢已成功目录的分类结果（部分结果随 finished 一并返回）。
//
// 夹具溯源：远端列举经 RemoteLister 注入缝脱盘；本地大小经 localSizeOf 注入缝
// （文件名末段编码字节数），全程无网络、无真实文件系统依赖。
#include <QtTest>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QMap>
#include <QTimer>

#include "deploy/DeployPreview.h"
#include "deploy/DeployPreviewRunner.h"

namespace {

FtpFileInfo entry(const QString& name, quint64 size, bool isDir = false)
{
    FtpFileInfo info;
    info.name = name.toStdString();
    info.size = size;
    info.isDir = isDir;
    return info;
}

qint64 fakeSize(const QString& path)
{
    // 本地大小注入：文件名末段 = 字节数（如 "/x/a_7.bin" → 7）
    const QString base = QFileInfo(path).completeBaseName();
    const int underscore = base.lastIndexOf(u'_');
    return underscore < 0 ? 0 : base.mid(underscore + 1).toLongLong();
}

} // namespace

class TestDeployPreview : public QObject {
    Q_OBJECT
private slots:
    void buildPlannedEntriesFlat();
    void buildPlannedEntriesMirrorsEntryRemotePaths();
    void groupByDirectoryUsesRemoteParent();
    void classifyMapsFourStates();
    void mergeSumsAndAppends();
    void runnerListsEachDirectoryOnce();
    void runnerCancelStopsListing();
    void runnerReportsErrors();
    void runnerKeepsPartialResultsOnError();
};

void TestDeployPreview::buildPlannedEntriesFlat()
{
    const std::vector<std::string> files{"D:/pkg/a_5.bin", "D:/pkg/b_7.cfg"};
    const std::vector<std::string> entryRemotePaths;   // 扁平口径：空
    const auto planned = deploypreview::buildPlannedEntries(
        files, entryRemotePaths, QStringLiteral("/opt/app"), fakeSize);
    QCOMPARE(planned.size(), 2);
    QCOMPARE(planned[0].remotePath, QStringLiteral("/opt/app/a_5.bin"));
    QCOMPARE(planned[0].localSize, qint64(5));
    QCOMPARE(planned[1].remotePath, QStringLiteral("/opt/app/b_7.cfg"));
    QCOMPARE(planned[1].localSize, qint64(7));
}

void TestDeployPreview::buildPlannedEntriesMirrorsEntryRemotePaths()
{
    const std::vector<std::string> files{"D:/pkg/a_5.bin", "D:/pkg/sub/c_9.bin"};
    const std::vector<std::string> entryRemotePaths{"/opt/app/a_5.bin", "/opt/app/sub/c_9.bin"};
    const auto planned = deploypreview::buildPlannedEntries(
        files, entryRemotePaths, QStringLiteral("/ignored"), fakeSize);
    QCOMPARE(planned[0].remotePath, QStringLiteral("/opt/app/a_5.bin"));
    QCOMPARE(planned[1].remotePath, QStringLiteral("/opt/app/sub/c_9.bin"));
    QCOMPARE(planned[1].localSize, qint64(9));
}

void TestDeployPreview::groupByDirectoryUsesRemoteParent()
{
    const QList<PlannedEntry> planned{
        {QStringLiteral("/opt/app/a.bin"), 5},
        {QStringLiteral("/opt/app/sub/c.bin"), 9},
        {QStringLiteral("/opt/app/d.cfg"), 1},
    };
    const auto grouped = deploypreview::groupPlannedByDirectory(planned);
    QCOMPARE(grouped.size(), 2);
    QCOMPARE(grouped.value(QStringLiteral("/opt/app")).size(), std::size_t(2));
    QCOMPARE(grouped.value(QStringLiteral("/opt/app/sub")).size(), std::size_t(1));
    QCOMPARE(QString::fromStdString(grouped.value(QStringLiteral("/opt/app/sub")).front().name),
             QStringLiteral("c.bin"));
}

void TestDeployPreview::classifyMapsFourStates()
{
    const std::vector<FtpFileInfo> planned{
        entry("new.bin", 10), entry("changed.bin", 20), entry("same.bin", 30)};
    const std::vector<FtpFileInfo> remote{
        entry("changed.bin", 99), entry("same.bin", 30), entry("extra.bin", 1)};

    const DeployPreview preview =
        deploypreview::classifyDeployDirectory(QStringLiteral("/opt/app"), planned, remote);

    QCOMPARE(preview.summary.added, 1);
    QCOMPARE(preview.summary.overwritten, 1);
    QCOMPARE(preview.summary.same, 1);
    QCOMPARE(preview.summary.onlyRemote, 1);

    QMap<QString, DeployPreviewStatus> byPath;
    for (const auto& item : preview.items)
        byPath.insert(item.remotePath, item.status);
    QCOMPARE(int(byPath.value(QStringLiteral("/opt/app/new.bin"))),
             int(DeployPreviewStatus::Added));
    QCOMPARE(int(byPath.value(QStringLiteral("/opt/app/changed.bin"))),
             int(DeployPreviewStatus::Overwritten));
    QCOMPARE(int(byPath.value(QStringLiteral("/opt/app/same.bin"))),
             int(DeployPreviewStatus::Same));
    QCOMPARE(int(byPath.value(QStringLiteral("/opt/app/extra.bin"))),
             int(DeployPreviewStatus::OnlyRemote));
}

void TestDeployPreview::mergeSumsAndAppends()
{
    DeployPreview a;
    a.summary.added = 1;
    a.items.append({QStringLiteral("/a/x"), DeployPreviewStatus::Added, 1, 0});
    DeployPreview b;
    b.summary.overwritten = 2;
    b.items.append({QStringLiteral("/b/y"), DeployPreviewStatus::Overwritten, 2, 2});
    b.items.append({QStringLiteral("/b/z"), DeployPreviewStatus::Overwritten, 3, 1});

    const DeployPreview merged = deploypreview::mergeDeployPreviews({a, b});
    QCOMPARE(merged.summary.added, 1);
    QCOMPARE(merged.summary.overwritten, 2);
    QCOMPARE(merged.items.size(), 3);
    QCOMPARE(merged.items.last().remotePath, QStringLiteral("/b/z"));
}

void TestDeployPreview::runnerListsEachDirectoryOnce()
{
    DeployPreviewRunner runner;
    QStringList listed;
    runner.setRemoteLister([&listed](const QString& dir) {
        listed.append(dir);
        DeployPreviewRunner::ListOutcome out;
        out.ok = true;
        out.entries = {entry("a.bin", 1)};
        return out;
    });

    DeployPreview preview;
    QStringList errors;
    bool gotFinished = false;
    QEventLoop loop;
    connect(&runner, &DeployPreviewRunner::finished, &loop,
            [&](const DeployPreview& p, const QStringList& e) {
                preview = p; errors = e; gotFinished = true; loop.quit();
            });

    const QList<PlannedEntry> planned{
        {QStringLiteral("/opt/app/a.bin"), 1},
        {QStringLiteral("/opt/app/b.bin"), 1},
    };
    QTimer::singleShot(5000, &loop, &QEventLoop::quit);
    runner.start(planned);
    loop.exec();
    runner.waitForFinished();

    QVERIFY(gotFinished);
    QCOMPARE(listed.size(), 1);                       // 同一目录只列一次
    QCOMPARE(listed.first(), QStringLiteral("/opt/app"));
    QVERIFY(errors.isEmpty());
    QCOMPARE(preview.summary.same, 1);                // a.bin 大小一致
    QCOMPARE(preview.summary.added, 1);               // b.bin 远端没有
    QCOMPARE(preview.summary.onlyRemote, 0);
}

void TestDeployPreview::runnerCancelStopsListing()
{
    DeployPreviewRunner runner;
    int calls = 0;
    // 第一个目录列完后立刻取消；DirectConnection 保证在扫描线程内同步生效
    connect(&runner, &DeployPreviewRunner::progressed, &runner,
            [&runner](int, int) { runner.cancel(); }, Qt::DirectConnection);
    runner.setRemoteLister([&calls](const QString&) {
        ++calls;
        DeployPreviewRunner::ListOutcome out;
        out.ok = true;
        return out;
    });

    int finishedCount = 0;
    connect(&runner, &DeployPreviewRunner::finished, &runner,
            [&finishedCount](const DeployPreview&, const QStringList&) { ++finishedCount; });

    const QList<PlannedEntry> planned{
        {QStringLiteral("/a/x.bin"), 1},
        {QStringLiteral("/b/y.bin"), 1},
        {QStringLiteral("/c/z.bin"), 1},
    };
    runner.start(planned);
    runner.waitForFinished();           // 工作线程确定性结束
    QCoreApplication::processEvents();   // 若有排队 finished，此处投递

    QCOMPARE(calls, 1);
    QCOMPARE(finishedCount, 0);
}

void TestDeployPreview::runnerReportsErrors()
{
    DeployPreviewRunner runner;
    runner.setRemoteLister([](const QString& dir) {
        DeployPreviewRunner::ListOutcome out;
        out.ok = false;
        out.error = QStringLiteral("550 %1 不可访问").arg(dir);
        return out;
    });

    QStringList errors;
    bool gotFinished = false;
    QEventLoop loop;
    connect(&runner, &DeployPreviewRunner::finished, &loop,
            [&](const DeployPreview&, const QStringList& e) {
                errors = e; gotFinished = true; loop.quit();
            });
    QTimer::singleShot(5000, &loop, &QEventLoop::quit);
    runner.start({{QStringLiteral("/opt/app/a.bin"), 1}});
    loop.exec();
    runner.waitForFinished();

    QVERIFY(gotFinished);
    QCOMPARE(errors.size(), 1);
    QVERIFY(errors.first().contains(QStringLiteral("/opt/app")));
    QVERIFY(errors.first().contains(QStringLiteral("不可访问")));
}

// 一个目录列举成功、另一个失败：finished 必须同时带回成功目录的分类结果与 1 条错误。
// 回归点：旧实现由调用方弹「预检失败」并丢弃整份结果，用户永远看不到已比对的部分。
void TestDeployPreview::runnerKeepsPartialResultsOnError()
{
    DeployPreviewRunner runner;
    runner.setRemoteLister([](const QString& dir) {
        DeployPreviewRunner::ListOutcome out;
        if (dir == QStringLiteral("/opt/app/missing")) {
            out.ok = false;
            out.error = QStringLiteral("550 目录不存在");
            return out;
        }
        out.ok = true;
        out.entries = {entry("a.bin", 1)};
        return out;
    });

    DeployPreview preview;
    QStringList errors;
    bool gotFinished = false;
    QEventLoop loop;
    connect(&runner, &DeployPreviewRunner::finished, &loop,
            [&](const DeployPreview& p, const QStringList& e) {
                preview = p; errors = e; gotFinished = true; loop.quit();
            });
    QTimer::singleShot(5000, &loop, &QEventLoop::quit);
    runner.start({{QStringLiteral("/opt/app/a.bin"), 1},
                  {QStringLiteral("/opt/app/missing/b.bin"), 2}});
    loop.exec();
    runner.waitForFinished();

    QVERIFY(gotFinished);
    QCOMPARE(errors.size(), 1);                        // 失败目录只记错误
    QVERIFY(errors.first().contains(QStringLiteral("/opt/app/missing")));
    QCOMPARE(preview.summary.same, 1);                 // 成功目录仍被分类
    QCOMPARE(preview.items.size(), 1);
    QCOMPARE(preview.items.first().remotePath, QStringLiteral("/opt/app/a.bin"));
}

QTEST_GUILESS_MAIN(TestDeployPreview)
#include "tst_deploy_preview.moc"
