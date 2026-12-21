#pragma once
#include <QString>

// 生成自签名 RSA-2048 测试证书与私钥（PEM，写入 certPath/keyPath）。
//   commonName：证书 subject/issuer 的 CN；
//   sanUri    ：subjectAltName 的 uniformResourceIdentifier（OPC UA ApplicationUri）。
// 仅供测试使用：调用方必须把 certPath/keyPath 指向 QTemporaryDir 内的临时文件，
// 真实证书/私钥绝不入库。成功返回 true；失败返回 false 并在 errorOut 给出原因。
bool generateTestCertificate(const QString& commonName, const QString& sanUri,
                             const QString& certPath, const QString& keyPath,
                             QString& errorOut);
