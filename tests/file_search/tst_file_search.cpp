#include <QtTest>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTimer>

#include "ui/FileSearch.h"
#include "ui/FileSearchEngine.h"

namespace {

QString makeFile(const QString& root, const QString& rel, const QByteArray& content)
{
    const QString path = QDir(root).filePath(rel);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return QString();
    f.write(content);
    f.close();
    return QFileInfo(path).absoluteFilePath();
}

// 等 finished 或超时；返回收集到的结果
struct ScanOutcome {
    QList<FileSearchEngine::Item> items;
    bool truncated = false;
    QStringList errors;
    bool gotFinished = false;
};

ScanOutcome runScan(FileSearchEngine& engine, const FileSearchEngine::Options& options,
                    int timeoutMs = 5000)
{
    ScanOutcome outcome;
    QEventLoop loop;
    QObject::connect(&engine, &FileSearchEngine::finished, &loop,
                     [&](const QList<FileSearchEngine::Item>& items, bool truncated,
                         const QStringList& errors) {
                         outcome.items = items;
                         outcome.truncated = truncated;
                         outcome.errors = errors;
                         outcome.gotFinished = true;
                         loop.quit();
                     });
    QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
    engine.start(options);
    loop.exec();
    engine.waitForFinished();
    return outcome;
}

} // namespace

class TestFileSearch : public QObject {
    Q_OBJECT
private slots:
    void maskMatchesWildcards_data();
    void maskMatchesWildcards();
    void maskEmptyMatchesEverything();
    void maskInvalidPatternReturnsFalse();

    void engineFindsRecursively();
    void engineNonRecursiveOnlyRoot();
    void engineIncludeDirs();
    void engineTruncatesAtLimit();
    void engineCancelEmitsNoFinished();
    void engineMissingRootReportsError();
};

void TestFileSearch::maskMatchesWildcards_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("pattern");
    QTest::addColumn<bool>("expected");

    QTest::newRow("bin-hit") << "app.bin" << "*.bin" << true;
    QTest::newRow("bin-miss") << "app.txt" << "*.bin" << false;
    QTest::newRow("question-mark") << "abc" << "a?c" << true;
    QTest::newRow("question-mark-longer") << "abbc" << "a?c" << false;
    QTest::newRow("case-insensitive") << "APP.BIN" << "*.bin" << true;
    QTest::newRow("exact") << "config.json" << "config.json" << true;
    QTest::newRow("star-middle") << "libfoo.so" << "lib*.so" << true;
}

void TestFileSearch::maskMatchesWildcards()
{
    QFETCH(QString, name);
    QFETCH(QString, pattern);
    QFETCH(bool, expected);
    QCOMPARE(filesearch::matchesMask(name, pattern), expected);
}

void TestFileSearch::maskEmptyMatchesEverything()
{
    QVERIFY(filesearch::matchesMask(QStringLiteral("anything"), QString()));
}

void TestFileSearch::maskInvalidPatternReturnsFalse()
{
    // 未闭合字符组：非法正则 → 不匹配且不崩溃
    QVERIFY(!filesearch::matchesMask(QStringLiteral("x"), QStringLiteral("[a-")));
}

void TestFileSearch::engineFindsRecursively()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    makeFile(tmp.path(), QStringLiteral("a.bin"), "123");
    makeFile(tmp.path(), QStringLiteral("sub/b.bin"), "12345");
    makeFile(tmp.path(), QStringLiteral("sub/deep/c.txt"), "1234567");

    FileSearchEngine engine;
    FileSearchEngine::Options opt;
    opt.root = tmp.path();
    opt.pattern = QStringLiteral("*.bin");
    const ScanOutcome out = runScan(engine, opt);

    QVERIFY(out.gotFinished);
    QCOMPARE(out.items.size(), 2);
    QVERIFY(out.errors.isEmpty());
    for (const auto& item : out.items)
        QVERIFY(!item.isDir);
}

void TestFileSearch::engineNonRecursiveOnlyRoot()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    makeFile(tmp.path(), QStringLiteral("top.bin"), "1");
    makeFile(tmp.path(), QStringLiteral("sub/nested.bin"), "1");

    FileSearchEngine engine;
    FileSearchEngine::Options opt;
    opt.root = tmp.path();
    opt.pattern = QStringLiteral("*.bin");
    opt.recursive = false;
    const ScanOutcome out = runScan(engine, opt);

    QVERIFY(out.gotFinished);
    QCOMPARE(out.items.size(), 1);
    QVERIFY(out.items.first().path.endsWith(QStringLiteral("top.bin")));
}

void TestFileSearch::engineIncludeDirs()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    QDir().mkpath(QDir(tmp.path()).filePath(QStringLiteral("logs")));
    makeFile(tmp.path(), QStringLiteral("logs/a.log"), "1");

    FileSearchEngine engine;
    FileSearchEngine::Options opt;
    opt.root = tmp.path();
    opt.pattern = QStringLiteral("logs");
    opt.includeDirs = true;
    const ScanOutcome out = runScan(engine, opt);

    QVERIFY(out.gotFinished);
    QCOMPARE(out.items.size(), 1);
    QVERIFY(out.items.first().isDir);
}

void TestFileSearch::engineTruncatesAtLimit()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    for (int i = 0; i < 8; ++i)
        makeFile(tmp.path(), QStringLiteral("f%1.dat").arg(i), "x");

    FileSearchEngine engine;
    FileSearchEngine::Options opt;
    opt.root = tmp.path();
    opt.pattern = QStringLiteral("*.dat");
    opt.maxResults = 3;
    const ScanOutcome out = runScan(engine, opt);

    QVERIFY(out.gotFinished);
    QCOMPARE(out.items.size(), 3);
    QVERIFY(out.truncated);
}

void TestFileSearch::engineCancelEmitsNoFinished()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    for (int d = 0; d < 4; ++d) {
        for (int i = 0; i < 5; ++i)
            makeFile(tmp.path(), QStringLiteral("d%1/f%2.dat").arg(d).arg(i), "x");
    }

    FileSearchEngine engine;
    int finishedCount = 0;
    connect(&engine, &FileSearchEngine::finished, &engine,
            [&finishedCount](const QList<FileSearchEngine::Item>&, bool, const QStringList&) {
                ++finishedCount;
            });
    // 进度信号在扫描线程发射；DirectConnection 让取消在同一线程立即生效（测试确定性）
    connect(&engine, &FileSearchEngine::progressed, &engine,
            [&engine](int, int) { engine.cancel(); }, Qt::DirectConnection);

    FileSearchEngine::Options opt;
    opt.root = tmp.path();
    opt.pattern = QStringLiteral("*");
    engine.start(opt);
    engine.waitForFinished();           // 工作线程确定性结束，不靠 sleep
    QCoreApplication::processEvents();   // 若真有排队信号，给投递机会
    QCOMPARE(finishedCount, 0);
}

void TestFileSearch::engineMissingRootReportsError()
{
    FileSearchEngine engine;
    FileSearchEngine::Options opt;
    opt.root = QDir::temp().filePath(QStringLiteral("df_no_such_dir_9f3a"));
    const ScanOutcome out = runScan(engine, opt);

    QVERIFY(out.gotFinished);
    QVERIFY(out.items.isEmpty());
    QCOMPARE(out.errors.size(), 1);
}

QTEST_MAIN(TestFileSearch)
#include "tst_file_search.moc"
