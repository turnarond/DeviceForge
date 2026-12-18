/*
 * Copyright (c) 2024-2026 turnarond.
 * All rights reserved.
 *
 * File: WebSocketSslConfig.h
 *
 * Description: WebSocket 服务端 TLS 配置加载 — 从用户提供的证书/私钥文件
 *              构建 QSslConfiguration，失败时返回可执行的中文错误。
 */

#pragma once
#include <QList>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QString>

struct WebSocketSslLoadResult
{
    bool ok = false;
    QSslConfiguration config;
    QString error;   // ok=false 时非空：说明是什么 + 最常见原因 + 处置建议
};

// 从 PEM/DER 文件加载证书链（第一个为服务端证书）。
bool loadCertificateFile(const QString& path, QList<QSslCertificate>& certs, QString& error);

// 从 PEM/DER 文件加载私钥（支持 RSA/EC）。
bool loadPrivateKeyFile(const QString& path, QSslKey& key, QString& error);

// 组合加载并校验证书与私钥匹配，产出服务端 TLS 配置。
WebSocketSslLoadResult loadWebSocketServerSslConfig(const QString& certPath,
                                                    const QString& keyPath);
