#pragma once
#include <QByteArray>
#include <QCryptographicHash>
#include <QFile>
#include <cstddef>
#include <limits>

// 下载写回调：写文件 + 累加 SHA256 + 强制字节上限。
class UpdateDownloadSink {
public:
    UpdateDownloadSink(QFile& file, qint64 maxBytes)
        : m_file(file),
          m_max(maxBytes < 0 ? (std::numeric_limits<qint64>::max)() : maxBytes),
          m_hash(QCryptographicHash::Sha256) {}

    std::size_t write(const char* data, std::size_t len)
    {
        if (m_limitExceeded) return 0;
        if (len > static_cast<std::size_t>(m_max - m_written)) {
            m_limitExceeded = true;
            return 0;
        }
        const qint64 written = m_file.write(data, static_cast<qint64>(len));
        if (written != static_cast<qint64>(len)) return 0;
        m_hash.addData(data, static_cast<int>(len));
        m_written += written;
        return len;
    }

    QByteArray sha256Hex() const { return m_hash.result().toHex(); }
    bool limitExceeded() const { return m_limitExceeded; }
    qint64 bytesWritten() const { return m_written; }

private:
    QFile& m_file;
    qint64 m_max;
    qint64 m_written = 0;
    bool m_limitExceeded = false;
    QCryptographicHash m_hash;
};
