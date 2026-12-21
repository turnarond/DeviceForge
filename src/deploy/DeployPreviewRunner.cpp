/*
 * Copyright (c) 2024-2026 turnarond.
 * All rights reserved.
 *
 * File: DeployPreviewRunner.cpp
 * Date: 2026-12-21
 * Author: turnarond
 *
 * Description: 远端枚举后台执行器实现 — QtConcurrent 工作线程内按目录列举，
 *              原子取消/代际令牌保证旧轮自行退出且不发 finished。
 */

#include "deploy/DeployPreviewRunner.h"

#include <QMetaType>
#include <QtConcurrent/QtConcurrentRun>

DeployPreviewRunner::DeployPreviewRunner(QObject* parent) : QObject(parent)
{
    qRegisterMetaType<DeployPreview>("DeployPreview");
}

DeployPreviewRunner::~DeployPreviewRunner()
{
    cancel();
    waitForFinished();
}

void DeployPreviewRunner::start(const QList<PlannedEntry>& planned)
{
    cancel();
    waitForFinished();
    m_cancelled = false;
    const quint64 generation = ++m_generation;
    m_future = QtConcurrent::run([this, planned, generation]() { run(planned, generation); });
}

void DeployPreviewRunner::cancel()
{
    m_cancelled = true;
}

void DeployPreviewRunner::waitForFinished()
{
    if (m_future.isRunning())
        m_future.waitForFinished();
}

void DeployPreviewRunner::run(const QList<PlannedEntry>& planned, quint64 generation)
{
    const auto grouped = deploypreview::groupPlannedByDirectory(planned);
    const QStringList dirs = grouped.keys();   // QMap：目录序稳定
    QList<DeployPreview> parts;
    QStringList errors;
    int done = 0;

    for (const QString& dir : dirs) {
        if (m_cancelled.load() || generation != m_generation.load())
            return;   // 取消/过期：不发 finished（调用方已放弃本轮）
        ListOutcome outcome;
        if (m_lister)
            outcome = m_lister(dir);
        if (!outcome.ok) {
            errors.append(QStringLiteral("%1: %2").arg(dir, outcome.error));
        } else {
            parts.append(deploypreview::classifyDeployDirectory(dir, grouped.value(dir),
                                                                outcome.entries));
        }
        ++done;
        emit progressed(done, dirs.size());
    }

    if (m_cancelled.load() || generation != m_generation.load())
        return;
    emit finished(deploypreview::mergeDeployPreviews(parts), errors);
}
