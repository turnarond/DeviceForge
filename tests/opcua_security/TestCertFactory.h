#pragma once
#include <QDateTime>
#include <QString>

// 生成自签名 RSA-2048 测试证书与私钥（PEM，写入 certPath/keyPath）。
//   commonName：证书 subject/issuer 的 CN；
//   sanUri    ：subjectAltName 的 uniformResourceIdentifier（OPC UA ApplicationUri）；
//   notBefore/notAfter：可选有效期（UTC）。默认相对当前时间（昨天 → 十年后），
//                       避免硬编码年份随时间过期；需要“尚未生效/已过期”用例时显式传入。
// 仅供测试使用：调用方必须把 certPath/keyPath 指向 QTemporaryDir 内的临时文件，
// 真实证书/私钥绝不入库。成功返回 true；失败返回 false 并在 errorOut 给出原因。
bool generateTestCertificate(const QString& commonName, const QString& sanUri,
                             const QString& certPath, const QString& keyPath,
                             QString& errorOut,
                             const QDateTime& notBefore = QDateTime(),
                             const QDateTime& notAfter = QDateTime());
