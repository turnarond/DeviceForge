/*
 * Copyright (c) 2024-2026 turnarond.
 * All rights reserved.
 *
 * File: FileSearchEngine.cpp
 * Date: 2026-12-21
 * Author: turnarond
 *
 * Description: 本地目录树后台搜索引擎实现 — 递归扫描（不跟随符号链接）、
 *              有界错误汇总、进度回调与取消/代际过期静默收手。
 */

#include "ui/FileSearchEngine.h"
#include "ui/FileSearch.h"

#include <QDir>
#include <QFileInfo>
#include <QFileInfoList>
#include <QMetaType>
#include <QtConcurrent/QtConcurrentRun>

#include <functional>

namespace {

struct ScanState {
    FileSearchEngine::Options options;
    quint64 generation = 0;
    QList<FileSearchEngine::Item> items;
    QStringList errors;
    int scanned = 0;
    bool truncated = false;
    std::function<void(int, int)> onProgress;
};

// 取消或过期（有更新的 start）：本次扫描立即收手，不发任何信号
bool stopped(const ScanState& st, const std::atomic<bool>& cancelled,
             const std::atomic<quint64>& generation)
{
    return cancelled.load() || st.generation != generation.load();
}

void appendItem(ScanState& st, const QFileInfo& fi)
{
    FileSearchEngine::Item item;
    item.path = fi.absoluteFilePath();
    item.isDir = fi.isDir();
    item.size = item.isDir ? 0 : fi.size();
    item.modified = fi.lastModified();
    st.items.append(item);
    if (st.items.size() >= st.options.maxResults)
        st.truncated = true;
}

void scanDirectory(ScanState& st, const QString& dir,
                   const std::atomic<bool>& cancelled,
                   const std::atomic<quint64>& generation)
{
    if (stopped(st, cancelled, generation) || st.truncated)
        return;
    QDir d(dir);
    if (!d.isReadable()) {
        if (st.errors.size() < 20)   // 错误汇总有界，避免大树上无界增长
            st.errors.append(QStringLiteral("无权读取：%1").arg(QDir::toNativeSeparators(dir)));
        return;
    }
    const QFileInfoList entries = d.entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name);
    for (const QFileInfo& fi : entries) {
        if (stopped(st, cancelled, generation) || st.truncated)
            return;
        ++st.scanned;
        if (fi.isDir()) {
            if (st.options.includeDirs && filesearch::matchesMask(fi.fileName(), st.options.pattern))
                appendItem(st, fi);
            if (!st.truncated && st.options.recursive)
                scanDirectory(st, fi.absoluteFilePath(), cancelled, generation);
        } else if (filesearch::matchesMask(fi.fileName(), st.options.pattern)) {
            appendItem(st, fi);
        }
    }
    if (st.onProgress)
        st.onProgress(st.scanned, st.items.size());
}

} // namespace

FileSearchEngine::FileSearchEngine(QObject* parent) : QObject(parent)
{
    // 跨线程排队信号需要注册自定义类型
    qRegisterMetaType<QList<FileSearchEngine::Item>>("QList<FileSearchEngine::Item>");
}

FileSearchEngine::~FileSearchEngine()
{
    cancel();
    waitForFinished();
}

void FileSearchEngine::start(const Options& options)
{
    cancel();                 // 作废在途扫描
    waitForFinished();        // 等它退出，避免两线程共用 m_cancelled 语义
    m_cancelled = false;
    m_running = true;
    const quint64 generation = ++m_generation;   // 旧扫描即过期
    m_future = QtConcurrent::run(
        [this, options, generation]() { scan(options, generation); });
}

void FileSearchEngine::cancel()
{
    m_cancelled = true;
    m_running = false;
}

void FileSearchEngine::waitForFinished()
{
    if (m_future.isRunning())
        m_future.waitForFinished();
}

void FileSearchEngine::scan(const Options options, quint64 generation)
{
    ScanState st;
    st.options = options;
    st.generation = generation;
    st.onProgress = [this, generation](int scanned, int found) {
        if (generation == m_generation.load())
            emit progressed(scanned, found);
    };

    const QString root = QDir::cleanPath(options.root);
    if (!QDir(root).exists()) {
        st.errors.append(QStringLiteral("路径不存在：%1").arg(QDir::toNativeSeparators(root)));
    } else {
        scanDirectory(st, root, m_cancelled, m_generation);
    }

    // 取消或有更新的扫描：静默收手，不发结果
    if (m_cancelled.load() || generation != m_generation.load())
        return;
    m_running = false;
    emit finished(st.items, st.truncated, st.errors);
}
