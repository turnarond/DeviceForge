// WebSocket 服务端 TLS 配置加载测试。
// 只覆盖失败路径（无真实证书夹具入库）；成功路径需用户用真实 PEM/DER 手动验证。
#include <QtTest>
#include <QTemporaryDir>
#include <QFile>
#include "tools/WebSocketTool/WebSocketSslConfig.h"

class TstWebSocketSsl : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { QVERIFY(m_dir.isValid()); }

    void emptyCertificatePath()
    {
        QList<QSslCertificate> certs;
        QString error;
        QVERIFY(!loadCertificateFile(QString(), certs, error));
        QVERIFY(certs.isEmpty());
        QVERIFY(error.contains(QStringLiteral("证书")));
    }

    void missingCertificateFile()
    {
        QList<QSslCertificate> certs;
        QString error;
        QVERIFY(!loadCertificateFile(m_dir.filePath(QStringLiteral("no-such-cert.pem")), certs, error));
        QVERIFY(error.contains(QStringLiteral("不存在")));
    }

    void garbageCertificateFile()
    {
        const QString path = writeFile(QStringLiteral("bad-cert.pem"), "this is not a certificate");
        QList<QSslCertificate> certs;
        QString error;
        QVERIFY(!loadCertificateFile(path, certs, error));
        QVERIFY(certs.isEmpty());
        QVERIFY(error.contains(QStringLiteral("解析失败")));
    }

    void emptyPrivateKeyPath()
    {
        QSslKey key;
        QString error;
        QVERIFY(!loadPrivateKeyFile(QString(), key, error));
        QVERIFY(key.isNull());
        QVERIFY(error.contains(QStringLiteral("私钥")));
    }

    void missingPrivateKeyFile()
    {
        QSslKey key;
        QString error;
        QVERIFY(!loadPrivateKeyFile(m_dir.filePath(QStringLiteral("no-such-key.pem")), key, error));
        QVERIFY(error.contains(QStringLiteral("不存在")));
    }

    void garbagePrivateKeyFile()
    {
        const QString path = writeFile(QStringLiteral("bad-key.pem"), "this is not a private key");
        QSslKey key;
        QString error;
        QVERIFY(!loadPrivateKeyFile(path, key, error));
        QVERIFY(key.isNull());
        QVERIFY(error.contains(QStringLiteral("解析失败")));
    }

    void emptyPairFailsWithActionableError()
    {
        const WebSocketSslLoadResult result = loadWebSocketServerSslConfig(QString(), QString());
        QVERIFY(!result.ok);
        QVERIFY(result.config.localCertificate().isNull());
        QVERIFY(result.error.contains(QStringLiteral("证书")));
    }

private:
    QString writeFile(const QString& name, const QByteArray& data)
    {
        const QString path = m_dir.filePath(name);
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly)) return QString();
        f.write(data);
        f.close();
        return path;
    }

    QTemporaryDir m_dir;
};

QTEST_MAIN(TstWebSocketSsl)
#include "tst_websocket_ssl.moc"
