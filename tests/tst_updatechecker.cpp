/*
 * Copyright (c) 2024-2026 turnarond.
 * All rights reserved.
 *
 * File: tst_updatechecker.cpp
 * Date: 2026-07-15
 * Author: turnarond
 * Description: 在线更新模块单元测试 — 版本解析 + 比较 + ReleaseInfo 默认值
 */
#include <QtTest/QtTest>
#include "updater/UpdateTypes.h"
#include "updater/UpdateAssetLookup.h"
#include "updater/UpdaterJson.h"
#include "updater/UpdateSafety.h"

class TstUpdateChecker : public QObject {
    Q_OBJECT
private slots:
    void sanity() { QVERIFY(true); }

    // 版本解析
    void parseVersion_vPrefix() {
        Version v = parseVersion("v2.1.0");
        QCOMPARE(v.major, 2);
        QCOMPARE(v.minor, 1);
        QCOMPARE(v.patch, 0);
    }

    void parseVersion_noPrefix() {
        Version v = parseVersion("3.14.5");
        QCOMPARE(v.major, 3);
        QCOMPARE(v.minor, 14);
        QCOMPARE(v.patch, 5);
    }

    void parseVersion_badFormat() {
        Version v = parseVersion("not-a-version");
        QCOMPARE(v.major, 0);
        QCOMPARE(v.minor, 0);
        QCOMPARE(v.patch, 0);
    }

    void parseVersion_uppercaseV_excluded() {
        // spec: 仅小写 v 前缀，大写 V 应保留原样 → atoi("V2.1.0") = 0
        Version v = parseVersion("V2.1.0");
        QCOMPARE(v.major, 0);
        QCOMPARE(v.minor, 0);
        QCOMPARE(v.patch, 0);
    }

    // 版本比较
    void compareVersion_newer() {
        Version a = parseVersion("v2.2.0");
        Version b = parseVersion("v2.1.0");
        QVERIFY(compareVersion(a, b) > 0);
    }

    void compareVersion_older() {
        Version a = parseVersion("v2.0.0");
        Version b = parseVersion("v2.1.0");
        QVERIFY(compareVersion(a, b) < 0);
    }

    void compareVersion_equal() {
        Version a = parseVersion("v2.1.0");
        Version b = parseVersion("v2.1.0");
        QCOMPARE(compareVersion(a, b), 0);
    }

    void compareVersion_patchBump() {
        Version a = parseVersion("v2.1.1");
        Version b = parseVersion("v2.1.0");
        QVERIFY(compareVersion(a, b) > 0);
    }

    void compareVersion_majorBump() {
        Version a = parseVersion("v3.0.0");
        Version b = parseVersion("v2.9.9");
        QVERIFY(compareVersion(a, b) > 0);
    }

    // toString
    void versionToString() {
        Version v;
        v.major = 2;
        v.minor = 1;
        v.patch = 0;
        QCOMPARE(v.toString(), std::string("2.1.0"));
    }

    // ReleaseInfo 默认值
    void releaseInfo_defaults() {
        ReleaseInfo info;
        QVERIFY(info.tagName.empty());
        QVERIFY(info.downloadUrl.empty());
        QCOMPARE(info.assetSize, (int64_t)0);
        QVERIFY(!info.isNewer);  // 默认 false
        QVERIFY(info.sha256SumsUrl.empty());
        QVERIFY(info.sha256.empty());
    }

    void assetLookup_exactMatch() {
        std::vector<ReleaseAsset> assets{
            {"SHA256SUMS.txt", "u1", 10, "text/plain"},
            {"SHA256SUMS", "u2", 20, "text/plain"},
        };
        ReleaseAsset out;
        QVERIFY(findAssetByNameExact(assets, "SHA256SUMS", out));
        QCOMPARE(out.url, std::string("u2"));
    }
    void assetLookup_noSubstringMatch() {
        std::vector<ReleaseAsset> assets{{"SHA256SUMS.txt", "u1", 10, "text/plain"}};
        ReleaseAsset out;
        QVERIFY(!findAssetByNameExact(assets, "SHA256SUMS", out));
    }
    void assetLookup_caseSensitive() {
        std::vector<ReleaseAsset> assets{{"SHA256SUMS", "u1", 10, "text/plain"}};
        ReleaseAsset out;
        QVERIFY(!findAssetByNameExact(assets, "sha256sums", out));
    }
    void assetLookup_emptyList() {
        std::vector<ReleaseAsset> assets;
        ReleaseAsset out;
        QVERIFY(!findAssetByNameExact(assets, "SHA256SUMS", out));
    }
    void jsonUnescape_backslashes() {
        QCOMPARE(unescapeJsonString("C:\\\\dir\\\\file.exe"),
                 std::string("C:\\dir\\file.exe"));
    }
    void jsonUnescape_quotesAndNewlines() {
        QCOMPARE(unescapeJsonString("a\\\"b\\nc"), std::string("a\"b\nc"));
    }
    void jsonUnescape_unknownEscapePreserved() {
        QCOMPARE(unescapeJsonString("a\\u1234b"), std::string("a\\u1234b"));
    }
    void archive_validEntries() {
        QList<ArchiveEntry> e{{"a.txt", 10, false}, {"dir/b.bin", 20, false}, {"dir", 0, true}};
        QString err;
        QVERIFY(validateArchiveEntries(e, 200, 200LL*1024*1024, 200LL*1024*1024, err));
    }
    void archive_tooManyFiles() {
        QList<ArchiveEntry> e;
        for (int i = 0; i < 201; ++i) e.append({QStringLiteral("f%1").arg(i), 1, false});
        QString err;
        QVERIFY(!validateArchiveEntries(e, 200, 200LL*1024*1024, 200LL*1024*1024, err));
        QVERIFY(err.contains(QStringLiteral("条目数")));
    }
    void archive_totalTooLarge() {
        QList<ArchiveEntry> e{{"a", 60, false}, {"b", 60, false}};
        QString err;
        QVERIFY(!validateArchiveEntries(e, 200, 100, 100, err));
        QVERIFY(err.contains(QStringLiteral("总大小")));
    }
    void archive_singleTooLarge() {
        QList<ArchiveEntry> e{{"a", 101, false}};
        QString err;
        QVERIFY(!validateArchiveEntries(e, 200, 1000, 100, err));
        QVERIFY(err.contains(QStringLiteral("单文件")));
    }
    void archive_rejectsMaliciousNames_data() {
        QTest::addColumn<QString>("name");
        QTest::newRow("absolute") << QStringLiteral("/evil");
        QTest::newRow("traversal") << QStringLiteral("../evil");
        QTest::newRow("driveRelative") << QStringLiteral("C:evil");
        QTest::newRow("unc") << QStringLiteral("\\\\host\\share\\evil");
        QTest::newRow("ads") << QStringLiteral("a.txt:stream");
        QTest::newRow("trailingDot") << QStringLiteral("evil.");
        QTest::newRow("device") << QStringLiteral("CON");
    }
    void archive_rejectsMaliciousNames() {
        QFETCH(QString, name);
        QList<ArchiveEntry> e{{name, 1, false}};
        QString err;
        QVERIFY(!validateArchiveEntries(e, 200, 1000, 1000, err));
    }
    void sums_parsesEntry() {
        const std::string text = std::string(64, 'a') + "  File.zip\n";
        std::string hex, err;
        QVERIFY(parseSha256Sums(text, "File.zip", hex, err));
        QCOMPARE(hex, std::string(64, 'a'));
    }
    void sums_missingEntryFails() {
        std::string hex, err;
        QVERIFY(!parseSha256Sums("", "File.zip", hex, err));
        QVERIFY(!err.empty());
    }
    void sums_duplicateFails() {
        const std::string text = std::string(64, 'a') + "  File.zip\n" + std::string(64, 'b') + "  File.zip\n";
        std::string hex, err;
        QVERIFY(!parseSha256Sums(text, "File.zip", hex, err));
    }
    void sums_uppercaseHexNormalized() {
        const std::string text = std::string(64, 'A') + "  File.zip\n";
        std::string hex, err;
        QVERIFY(parseSha256Sums(text, "File.zip", hex, err));
        QCOMPARE(hex, std::string(64, 'a'));
    }
    void sums_malformedLineWhitespaceAfterHash() {
        const std::string text = std::string(64, 'a') + "  \n";
        std::string hex, err;
        QVERIFY(!parseSha256Sums(text, "File.zip", hex, err));
        QVERIFY(!err.empty());
    }
    void sums_crlfParsesEntry() {
        const std::string text = std::string(64, 'b') + "  File.zip\r\n";
        std::string hex, err;
        QVERIFY(parseSha256Sums(text, "File.zip", hex, err));
        QCOMPARE(hex, std::string(64, 'b'));
    }
};

QTEST_MAIN(TstUpdateChecker)
#include "tst_updatechecker.moc"
