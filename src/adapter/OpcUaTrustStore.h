#pragma once
#include <QByteArray>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QString>
#include <utility>

// 证书指纹：DER 的 SHA-256，小写十六进制（信任库文件名与 TOFU 展示同源）。
inline QByteArray certificateFingerprintHex(const QByteArray& der)
{
    return QCryptographicHash::hash(der, QCryptographicHash::Sha256).toHex();
}

// DER → PEM（64 列 base64，头尾标记）。信任库写入与 TOFU pending 展示共用。
inline QByteArray pemFromDer(const QByteArray& der)
{
    const QByteArray b64 = der.toBase64();
    QByteArray body;
    body.reserve(b64.size() + b64.size() / 64 + 2);
    for (int i = 0; i < b64.size(); i += 64) {
        body += b64.mid(i, 64);
        body += '\n';
    }
    return QByteArray("-----BEGIN CERTIFICATE-----\n") + body
           + "-----END CERTIFICATE-----\n";
}

// PEM → 首个证书的 DER（只解 base64，不做 X.509 校验）。
// 信任库文件由本仓 pemFromDer 写入（单证书、规范 PEM），故无需 mbedTLS 解析；
// 无完整 BEGIN/END 块时返回空。链式多证书时与 mbedTLS 一致只取首个块。
inline QByteArray derFromPemFirstCertificate(const QByteArray& pem)
{
    const QByteArray begin = "-----BEGIN CERTIFICATE-----";
    const QByteArray end   = "-----END CERTIFICATE-----";
    int b = pem.indexOf(begin);
    if (b < 0)
        return {};
    b += begin.size();
    const int e = pem.indexOf(end, b);
    if (e < 0)
        return {};
    QByteArray b64 = pem.mid(b, e - b).simplified();
    b64.replace(' ', QByteArray());
    return QByteArray::fromBase64(b64);
}

// 与 ConfigStore 的 AppDataLocation 同源的信任目录：adapter 判定与 UI 写入
// 共用此函数，避免两处路径字面量漂移。
inline QString opcUaTrustDirectory()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
           + QStringLiteral("/opcua/trusted");
}

// 目录式信任库：一个证书一个文件，文件名为指纹，避免重名与非法字符。
class OpcUaTrustStore {
public:
    explicit OpcUaTrustStore(QString dir) : m_dir(std::move(dir)) {}

    QString pathFor(const QByteArray& der) const
    {
        return m_dir + QStringLiteral("/")
               + QString::fromLatin1(certificateFingerprintHex(der)) + QStringLiteral(".pem");
    }

    bool contains(const QByteArray& der) const { return QFileInfo::exists(pathFor(der)); }

    // 先写 .tmp 再替换，避免半写文件被当作可信证书。
    bool add(const QByteArray& der, const QByteArray& pem, QString& errorOut)
    {
        errorOut.clear();
        const QString finalPath = pathFor(der);
        if (!QDir().mkpath(m_dir)) {
            errorOut = QStringLiteral("无法创建信任库目录：%1").arg(m_dir);
            return false;
        }
        const QString tmpPath = finalPath + QStringLiteral(".tmp");
        QFile tmp(tmpPath);
        if (!tmp.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            errorOut = QStringLiteral("无法写入信任库临时文件：%1（%2）")
                           .arg(tmpPath, tmp.errorString());
            return false;
        }
        const qint64 written = tmp.write(pem);
        tmp.close();
        if (written != pem.size()) {
            QFile::remove(tmpPath);
            errorOut = QStringLiteral("信任库写入不完整：%1").arg(tmpPath);
            return false;
        }
        QFile::remove(finalPath);
        if (!QFile::rename(tmpPath, finalPath)) {
            QFile::remove(tmpPath);
            errorOut = QStringLiteral("无法提交信任库文件：%1").arg(finalPath);
            return false;
        }
        return true;
    }

private:
    QString m_dir;
};

// 信任库文件存在且内容指纹与呈现证书一致（防陈旧/被替换文件）。
// 只解 PEM 的 base64 取 DER，再比 SHA-256：坏内容/半写文件都会因指纹不符被拒绝。
inline bool trustFileMatches(const OpcUaTrustStore& store, const QByteArray& der)
{
    QFile f(store.pathFor(der));
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QByteArray pem = f.readAll();
    if (pem.isEmpty())
        return false;
    const QByteArray fileDer = derFromPemFirstCertificate(pem);
    if (fileDer.isEmpty())
        return false;
    return certificateFingerprintHex(fileDer) == certificateFingerprintHex(der);
}
