#pragma once
#include <QByteArray>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <utility>

// 证书指纹：DER 的 SHA-256，小写十六进制（信任库文件名与 TOFU 展示同源）。
inline QByteArray certificateFingerprintHex(const QByteArray& der)
{
    return QCryptographicHash::hash(der, QCryptographicHash::Sha256).toHex();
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
