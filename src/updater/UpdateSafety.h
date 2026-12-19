#pragma once
#include <QList>
#include <QString>
#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

struct ArchiveEntry {
    QString name;
    qint64 size = 0;
    bool isDir = false;
};

inline bool isUnsafeArchiveName(const QString& name)
{
    if (name.isEmpty()) return true;
    QString n = name;
    n.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (n.startsWith(QLatin1Char('/'))) return true;                 // 绝对/UNC
    if (n.size() >= 2 && n[1] == QLatin1Char(':')) return true;      // C:\ 或 C:rel
    static const QStringList kReserved{
        "CON","PRN","AUX","NUL","COM1","COM2","COM3","COM4","COM5","COM6","COM7","COM8","COM9",
        "LPT1","LPT2","LPT3","LPT4","LPT5","LPT6","LPT7","LPT8","LPT9"};
    const QStringList segments = n.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString& raw : segments) {
        if (raw == QLatin1String("..")) return true;
        if (raw.endsWith(QLatin1Char('.')) || raw.endsWith(QLatin1Char(' '))) return true;
        if (raw.contains(QLatin1Char(':'))) return true;             // NTFS ADS
        const int dot = raw.indexOf(QLatin1Char('.'));
        const QString stem = (dot < 0 ? raw : raw.left(dot)).toUpper();
        if (kReserved.contains(stem)) return true;
    }
    return false;
}

inline bool validateArchiveEntries(const QList<ArchiveEntry>& entries,
                                   int maxFiles, qint64 maxTotalBytes,
                                   qint64 maxSingleBytes, QString& errorOut)
{
    int fileCount = 0;
    qint64 total = 0;
    for (const ArchiveEntry& e : entries) {
        if (isUnsafeArchiveName(e.name)) {
            errorOut = QStringLiteral("解压内容含不安全路径: %1").arg(e.name);
            return false;
        }
        if (e.isDir) continue;
        if (e.size < 0 || e.size > maxSingleBytes) {
            errorOut = QStringLiteral("解压内容单文件超过上限: %1").arg(e.name);
            return false;
        }
        if (++fileCount > maxFiles) {
            errorOut = QStringLiteral("解压内容条目数超过 %1，疑似 zip 炸弹").arg(maxFiles);
            return false;
        }
        if (total > maxTotalBytes - e.size) {
            errorOut = QStringLiteral("解压内容总大小超过 %1 字节").arg(maxTotalBytes);
            return false;
        }
        total += e.size;
    }
    return true;
}

inline bool parseSha256Sums(const std::string& text, const std::string& assetName,
                            std::string& hexOut, std::string& errorOut)
{
    std::vector<std::string> found;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t end = text.find('\n', pos);
        std::string line = text.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
        pos = (end == std::string::npos) ? text.size() + 1 : end + 1;

        const std::size_t first = line.find_first_not_of(" \t\r");
        if (first == std::string::npos || line[first] == '#') continue;
        line = line.substr(first);
        const std::size_t last = line.find_last_not_of(" \t\r");   // 裁行尾空白（含 CRLF 的 '\r'）
        line = line.substr(0, last + 1);
        const std::size_t sep = line.find_first_of(" \t");
        if (sep == std::string::npos) { errorOut = "SHA256SUMS 行格式错误: " + line; return false; }
        std::string hex = line.substr(0, sep);
        const std::size_t rest = line.find_first_not_of(" \t", sep);
        if (rest == std::string::npos) { errorOut = "SHA256SUMS 行格式错误: " + line; return false; }
        std::string name = line.substr(rest);
        if (name.size() > 1 && name[0] == '*') name = name.substr(1);
        if (hex.size() != 64 ||
            hex.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) {
            errorOut = "SHA256SUMS 哈希格式错误: " + hex;
            return false;
        }
        std::transform(hex.begin(), hex.end(), hex.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (name == assetName) found.push_back(hex);
    }
    if (found.empty()) { errorOut = "SHA256SUMS 中没有 " + assetName; return false; }
    for (const auto& h : found) {
        if (h != found.front()) { errorOut = "SHA256SUMS 中 " + assetName + " 有冲突条目"; return false; }
    }
    hexOut = found.front();
    return true;
}
