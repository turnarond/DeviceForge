/*
 * Copyright (c) 2024-2026 turnarond.
 * All rights reserved.
 *
 * File: FileSearchEngine.h
 * Date: 2026-12-21
 * Author: turnarond
 *
 * Description: 本地目录树后台搜索引擎（v2.17 文件搜索与部署预检）—
 *              QtConcurrent 工作线程扫描，代际令牌 + 原子取消 + 结果上限，
 *              结果经值拷贝信号回投 GUI 线程。
 */

#pragma once
#include <QDateTime>
#include <QFuture>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <atomic>

// 本地目录树后台搜索：工作线程扫描 + 代际令牌 + 原子取消 + 结果上限。
// 每条线程信号都携带整份结果（值拷贝），不共享可变状态。
class FileSearchEngine : public QObject {
    Q_OBJECT
public:
    struct Options {
        QString root;
        QString pattern = QStringLiteral("*");
        bool recursive = true;
        bool includeDirs = false;
        int maxResults = 5000;
    };
    struct Item {
        QString path;
        qint64 size = 0;
        QDateTime modified;
        bool isDir = false;
    };

    explicit FileSearchEngine(QObject* parent = nullptr);
    ~FileSearchEngine() override;

    void start(const Options& options);
    void cancel();
    bool isRunning() const { return m_running.load(); }
    // 等待工作线程结束（析构与测试用；GUI 线程正常流程不调用）
    void waitForFinished();

signals:
    void progressed(int scanned, int found);
    void finished(const QList<FileSearchEngine::Item>& items, bool truncated,
                  const QStringList& errors);

private:
    void scan(const Options options, quint64 generation);

    std::atomic<bool> m_cancelled{false};
    std::atomic<bool> m_running{false};
    std::atomic<quint64> m_generation{0};
    QFuture<void> m_future;
};
