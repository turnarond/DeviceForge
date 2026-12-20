#include <QtTest>
#include <QTemporaryDir>
#include "adapter/OpcUaSecurityConfig.h"
#include "adapter/OpcUaTrustStore.h"
#include "adapter/OpcUaTofuDecision.h"
#include "adapter/OpcUaPrivateKeyContext.h"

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
};
QTEST_MAIN(TstOpcUaSecurity)
#include "tst_opcua_security.moc"
