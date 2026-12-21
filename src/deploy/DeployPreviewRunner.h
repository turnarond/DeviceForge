/*
 * Copyright (c) 2024-2026 turnarond.
 * All rights reserved.
 *
 * File: DeployPreviewRunner.h
 * Date: 2026-12-21
 * Author: turnarond
 *
 * Description: 远端枚举后台执行器 — 按唯一父目录逐个列举（同一轮每目录一次），
 *              代际令牌 + 原子取消；list 失败作为错误字符串上报，不抛异常。
 *              不跨轮缓存：远端随时变化，旧结果会误导预检。
 */

#pragma once
#include <QFuture>
#include <QObject>

#include <atomic>
#include <functional>

#include "deploy/DeployPreview.h"

// 远端枚举后台执行器：按唯一父目录逐个列举（同一轮每目录一次），
// 代际令牌 + 原子取消；list 失败作为错误字符串上报，不抛异常。
// 不跨轮缓存：远端随时变化，旧结果会误导预检。
class DeployPreviewRunner : public QObject {
    Q_OBJECT
public:
    struct ListOutcome {
        bool ok = false;
        std::vector<FtpFileInfo> entries;
        QString error;
    };
    using RemoteLister = std::function<ListOutcome(const QString& dir)>;

    explicit DeployPreviewRunner(QObject* parent = nullptr);
    ~DeployPreviewRunner() override;

    void setRemoteLister(RemoteLister lister) { m_lister = std::move(lister); }
    void start(const QList<PlannedEntry>& planned);
    void cancel();
    void waitForFinished();

signals:
    void progressed(int done, int total);
    void finished(const DeployPreview& preview, const QStringList& errors);

private:
    void run(const QList<PlannedEntry>& planned, quint64 generation);

    RemoteLister m_lister;
    std::atomic<bool> m_cancelled{false};
    std::atomic<quint64> m_generation{0};
    QFuture<void> m_future;
};
