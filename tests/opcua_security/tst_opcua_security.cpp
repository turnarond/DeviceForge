#include <QtTest>
#include <QTemporaryDir>
#include "adapter/OpcUaSecurityConfig.h"
#include "adapter/OpcUaTrustStore.h"
#include "adapter/OpcUaTofuDecision.h"
#include "adapter/OpcUaPrivateKeyContext.h"
#include "tools/OpcUaClientTool/OpcUaTrustPrompt.h"

namespace {
// 构造一个 DER SEQUENCE（TLV），长度用短/长格式编码；用于模拟单证书与证书链。
QByteArray derSequence(const QByteArray& content)
{
    QByteArray out;
    out.append(static_cast<char>(0x30));
    const int len = content.size();
    if (len < 0x80) {
        out.append(static_cast<char>(len));
    } else if (len <= 0xFF) {
        out.append(static_cast<char>(0x81));
        out.append(static_cast<char>(len));
    } else {
        out.append(static_cast<char>(0x82));
        out.append(static_cast<char>((len >> 8) & 0xFF));
        out.append(static_cast<char>(len & 0xFF));
    }
    out.append(content);
    return out;
}
} // namespace

class TstOpcUaSecurity : public QObject {
    Q_OBJECT
private slots:
    void config_noneOnlyAnonymous() {
        OpcUaSecurityConfig c; c.security = OpcUaSecurityMode::None; c.auth = OpcUaAuthMode::Username;
        std::string err; QVERIFY(!validateSecurityConfig(c, true, err)); QVERIFY(!err.empty());
    }
    void config_secureRequiresCertAndKey() {
        OpcUaSecurityConfig c; c.security = OpcUaSecurityMode::Basic256Sha256_SignAndEncrypt;
        c.auth = OpcUaAuthMode::Anonymous; std::string err;
        QVERIFY(!validateSecurityConfig(c, false, err));
        c.clientCertPath = "c.pem"; c.clientKeyPath = "k.pem";
        QVERIFY(validateSecurityConfig(c, false, err));
    }
    void config_usernameRequiresUsername() {
        OpcUaSecurityConfig c; c.security = OpcUaSecurityMode::Basic256Sha256_SignAndEncrypt;
        c.auth = OpcUaAuthMode::Username; c.clientCertPath = "c.pem"; c.clientKeyPath = "k.pem";
        std::string err; QVERIFY(!validateSecurityConfig(c, false, err));
        QVERIFY(validateSecurityConfig(c, true, err));
    }
    void fingerprint_isSha256OfDer() {
        QCOMPARE(certificateFingerprintHex(QByteArray("abc")),
                 QByteArray("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    }
    void trustStore_writesHashedFileName() {
        QTemporaryDir dir; QVERIFY(dir.isValid());
        OpcUaTrustStore store(dir.path());
        const QByteArray der("abc"), pem("-----BEGIN CERTIFICATE-----\nabc\n-----END CERTIFICATE-----\n");
        QString err; QVERIFY(store.add(der, pem, err));
        QVERIFY(store.contains(der));
        QVERIFY(QFileInfo::exists(store.pathFor(der)));
        QCOMPARE(QFileInfo(store.pathFor(der)).fileName(),
                 QString::fromLatin1(certificateFingerprintHex(der)) + QStringLiteral(".pem"));
    }
    void tofu_expiredBeatsTrusted() {
        QCOMPARE(decideTofu(true, true), TofuDecision::RejectExpired);
    }
    void tofu_unknownRejected() {
        QCOMPARE(decideTofu(false, false), TofuDecision::RejectUnknown);
    }
    void tofu_trustedAccepted() {
        QCOMPARE(decideTofu(true, false), TofuDecision::Accept);
    }
    void privateKeyCallbackFillsPasswordFromContext() {
        OpcUaPrivateKeyContext ctx; ctx.passphrase = "secret";
        QByteArray out;
        QVERIFY(privateKeyPasswordFromContext(ctx, out));
        QCOMPARE(out, QByteArray("secret"));
    }
    void privateKeyMissingPassphraseReturnsError() {
        OpcUaPrivateKeyContext ctx; QByteArray out;
        QVERIFY(!privateKeyPasswordFromContext(ctx, out));
    }

    // --- Task 4：信任确认状态机（纯逻辑）---
    void trustState_pendingMovesToAwaiting() {
        TrustPromptState s = TrustPromptState::Idle;
        s = nextTrustState(s, TrustEvent::ConnectFailedWithPending);
        QCOMPARE(s, TrustPromptState::AwaitingTrust);
    }
    void trustState_acceptReturnsIdle() {
        QCOMPARE(nextTrustState(TrustPromptState::AwaitingTrust, TrustEvent::Accepted),
                 TrustPromptState::Idle);
    }
    void trustState_rejectReturnsIdle() {
        QCOMPARE(nextTrustState(TrustPromptState::AwaitingTrust, TrustEvent::Rejected),
                 TrustPromptState::Idle);
    }
    void trustState_connectSucceededStaysIdle() {
        QCOMPARE(nextTrustState(TrustPromptState::Idle, TrustEvent::ConnectSucceeded),
                 TrustPromptState::Idle);
    }
    void trustState_pendingWhileAwaitingStaysAwaiting() {
        QCOMPARE(nextTrustState(TrustPromptState::AwaitingTrust,
                                TrustEvent::ConnectFailedWithPending),
                 TrustPromptState::AwaitingTrust);
    }
    void fingerprint_formattedUppercaseColonSeparated() {
        QCOMPARE(QString::fromStdString(formatFingerprint("ab12cdef")),
                 QStringLiteral("AB:12:CD:EF"));
        QCOMPARE(QString::fromStdString(formatFingerprint("")), QString());
    }

    // --- Task 4 携带项：PEM 往返与信任文件内容校验（纯 Qt，无需 mbedTLS）---
    void pemFromDer_roundTripsThroughDerFromPem() {
        // 任意字节（本函数只做 base64 包装，不校验证书结构）
        QByteArray der;
        for (int i = 0; i < 130; ++i)
            der.append(static_cast<char>(i));
        const QByteArray pem = pemFromDer(der);
        QVERIFY(pem.startsWith("-----BEGIN CERTIFICATE-----\n"));
        QVERIFY(pem.endsWith("-----END CERTIFICATE-----\n"));
        QCOMPARE(derFromPemFirstCertificate(pem), der);
    }
    void pemFromDer_wrapsAt64Columns() {
        QByteArray der(100, 'x');
        const QByteArray pem = pemFromDer(der);
        const QList<QByteArray> lines = pem.split('\n');
        QVERIFY(lines.size() > 3);
        QCOMPARE(lines.first(), QByteArray("-----BEGIN CERTIFICATE-----"));
        QCOMPARE(lines.at(lines.size() - 2), QByteArray("-----END CERTIFICATE-----"));
        for (int i = 1; i < lines.size() - 2; ++i)
            QVERIFY2(lines.at(i).size() <= 64, "每行不得超过 64 列");
    }
    void trustFileMatches_acceptsMatchingContent() {
        QTemporaryDir dir; QVERIFY(dir.isValid());
        OpcUaTrustStore store(dir.path());
        const QByteArray der("matching-der");
        QString err; QVERIFY(store.add(der, pemFromDer(der), err));
        QVERIFY(trustFileMatches(store, der));
    }
    void trustFileMatches_rejectsReplacedContent() {
        QTemporaryDir dir; QVERIFY(dir.isValid());
        OpcUaTrustStore store(dir.path());
        const QByteArray der("expected-der");
        QString err; QVERIFY(store.add(der, pemFromDer(der), err));
        // 文件名仍是 expected 的指纹，但内容被替换成另一张证书 → 拒绝
        QFile f(store.pathFor(der));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(pemFromDer(QByteArray("other-der")));
        f.close();
        QVERIFY(!trustFileMatches(store, der));
    }
    void trustFileMatches_missingFileIsFalse() {
        QTemporaryDir dir; QVERIFY(dir.isValid());
        OpcUaTrustStore store(dir.path());
        QVERIFY(!trustFileMatches(store, QByteArray("not-there")));
    }

    // --- TOFU 叶子证书归一化：服务端可能下发证书链，只取第一张 ---
    void firstCertificateDer_emptyInput() {
        QVERIFY(firstCertificateDer({}).isEmpty());
    }
    void firstCertificateDer_singlePem() {
        const QByteArray der("single-cert-der-bytes");
        QCOMPARE(firstCertificateDer(pemFromDer(der)), der);
    }
    void firstCertificateDer_multiBlockPemTakesFirst() {
        const QByteArray leaf("leaf-der"), issuer("issuer-der");
        QCOMPARE(firstCertificateDer(pemFromDer(leaf) + pemFromDer(issuer)), leaf);
    }
    void firstCertificateDer_singleDer() {
        const QByteArray cert = derSequence(QByteArray(300, 'x')); // 触发 0x82 长格式
        QCOMPARE(firstCertificateDer(cert), cert);
    }
    void firstCertificateDer_derChainTakesFirst() {
        const QByteArray leaf = derSequence(QByteArray(300, 'l'));
        const QByteArray issuer = derSequence(QByteArray(200, 'i'));
        QCOMPARE(firstCertificateDer(leaf + issuer), leaf);
    }
    void firstCertificateDer_malformedDerReturnedUnchanged() {
        QByteArray bad;
        bad.append(static_cast<char>(0x30));
        bad.append(static_cast<char>(0x82));
        bad.append(static_cast<char>(0xFF));
        bad.append(static_cast<char>(0xFF));
        bad.append("short");
        QCOMPARE(firstCertificateDer(bad), bad);
    }
};
QTEST_MAIN(TstOpcUaSecurity)
#include "tst_opcua_security.moc"
