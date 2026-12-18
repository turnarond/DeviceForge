#include "WebSocketSslConfig.h"

#include <QFile>
#include <QFileInfo>

namespace {

bool readFileBytes(const QString& path, const QString& kind, QByteArray& out, QString& error)
{
    const QString trimmed = path.trimmed();
    if (trimmed.isEmpty()) {
        error = QStringLiteral("%1路径为空：请选择%1文件（PEM/DER）").arg(kind);
        return false;
    }
    const QFileInfo info(trimmed);
    if (!info.exists()) {
        error = QStringLiteral("%1文件不存在：%2").arg(kind, trimmed);
        return false;
    }
    if (!info.isFile()) {
        error = QStringLiteral("%1路径不是文件：%2").arg(kind, trimmed);
        return false;
    }
    QFile file(trimmed);
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("%1文件无法读取：%2（%3）").arg(kind, trimmed, file.errorString());
        return false;
    }
    out = file.readAll();
    if (out.isEmpty()) {
        error = QStringLiteral("%1文件为空：%2").arg(kind, trimmed);
        return false;
    }
    return true;
}

} // namespace

bool loadCertificateFile(const QString& path, QList<QSslCertificate>& certs, QString& error)
{
    certs.clear();
    QByteArray data;
    if (!readFileBytes(path, QStringLiteral("证书"), data, error)) return false;

    certs = QSslCertificate::fromData(data, QSsl::Pem);
    if (certs.isEmpty()) certs = QSslCertificate::fromData(data, QSsl::Der);
    if (certs.isEmpty()) {
        error = QStringLiteral("证书解析失败：%1（需 PEM 或 DER 格式的 X.509 证书）").arg(path.trimmed());
        return false;
    }
    return true;
}

bool loadPrivateKeyFile(const QString& path, QSslKey& key, QString& error)
{
    key = QSslKey();
    QByteArray data;
    if (!readFileBytes(path, QStringLiteral("私钥"), data, error)) return false;

    key = QSslKey(data, QSsl::Rsa, QSsl::Pem, QSsl::PrivateKey);
    if (key.isNull()) key = QSslKey(data, QSsl::Ec, QSsl::Pem, QSsl::PrivateKey);
    if (key.isNull()) key = QSslKey(data, QSsl::Rsa, QSsl::Der, QSsl::PrivateKey);
    if (key.isNull()) key = QSslKey(data, QSsl::Ec, QSsl::Der, QSsl::PrivateKey);
    if (key.isNull()) {
        error = QStringLiteral("私钥解析失败：%1（需 PEM/DER 格式，RSA 或 EC 私钥，且不能有口令保护）")
                    .arg(path.trimmed());
        return false;
    }
    return true;
}

WebSocketSslLoadResult loadWebSocketServerSslConfig(const QString& certPath,
                                                    const QString& keyPath)
{
    WebSocketSslLoadResult result;

    QList<QSslCertificate> certs;
    if (!loadCertificateFile(certPath, certs, result.error)) return result;

    QSslKey key;
    if (!loadPrivateKeyFile(keyPath, key, result.error)) return result;

    if (certs.first().publicKey() != key) {
        result.error = QStringLiteral("证书与私钥不匹配：两者必须来自同一对密钥");
        return result;
    }

    result.config = QSslConfiguration::defaultConfiguration();
    result.config.setLocalCertificate(certs.first());
    if (certs.size() > 1) result.config.setLocalCertificateChain(certs);
    result.config.setPrivateKey(key);
    result.ok = true;
    return result;
}
