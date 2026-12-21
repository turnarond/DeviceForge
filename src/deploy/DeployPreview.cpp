/*
 * Copyright (c) 2024-2026 turnarond.
 * All rights reserved.
 *
 * File: DeployPreview.cpp
 * Date: 2026-12-21
 * Author: turnarond
 *
 * Description: 部署前预检纯逻辑实现 — 待部署条目装配、按远端父目录分组、
 *              单目录四态分类（复用 DirCompare 元数据口径）与多目录结果合并。
 */

#include "deploy/DeployPreview.h"

#include "deploy/FolderExpand.h"
#include "ui/DirCompare.h"

#include <QFileInfo>
#include <QVector>

namespace deploypreview {

QList<PlannedEntry> buildPlannedEntries(
    const std::vector<std::string>& files,
    const std::vector<std::string>& entryRemotePaths,
    const QString& remoteDir,
    const std::function<qint64(const QString&)>& localSizeOf)
{
    QList<PlannedEntry> planned;
    planned.reserve(static_cast<int>(files.size()));
    for (std::size_t i = 0; i < files.size(); ++i) {
        const QString localPath = QString::fromStdString(files[i]);
        PlannedEntry item;
        item.remotePath = entryRemotePaths.empty()
            ? folderexpand::composeRemotePath(remoteDir, QFileInfo(localPath).fileName())
            : QString::fromStdString(entryRemotePaths[i]);
        item.localSize = localSizeOf(localPath);
        planned.append(item);
    }
    return planned;
}

QMap<QString, std::vector<FtpFileInfo>> groupPlannedByDirectory(const QList<PlannedEntry>& planned)
{
    QMap<QString, std::vector<FtpFileInfo>> grouped;
    for (const PlannedEntry& entry : planned) {
        const QString dir = QFileInfo(entry.remotePath).path();
        FtpFileInfo info;
        info.name = QFileInfo(entry.remotePath).fileName().toStdString();
        info.size = static_cast<uint64_t>(entry.localSize);
        info.isDir = false;
        grouped[dir].push_back(info);
    }
    return grouped;
}

DeployPreview classifyDeployDirectory(const QString& remoteDir,
                                      const std::vector<FtpFileInfo>& planned,
                                      const std::vector<FtpFileInfo>& remote)
{
    QVector<CompareEntry> aligned;
    compareDirectories(planned, remote, &aligned);

    DeployPreview preview;
    for (const CompareEntry& entry : aligned) {
        if (entry.leftRow >= 0) {
            const FtpFileInfo& p = planned[entry.leftRow];
            DeployPreviewItem item;
            item.remotePath = folderexpand::composeRemotePath(
                remoteDir, QString::fromStdString(p.name));
            item.localSize = static_cast<qint64>(p.size);
            if (entry.rightRow >= 0)
                item.remoteSize = static_cast<qint64>(remote[entry.rightRow].size);
            switch (entry.cls) {
            case CompareClass::OnlyLeft:
                item.status = DeployPreviewStatus::Added;
                ++preview.summary.added;
                break;
            case CompareClass::Diff:
                item.status = DeployPreviewStatus::Overwritten;
                ++preview.summary.overwritten;
                break;
            case CompareClass::Same:
                item.status = DeployPreviewStatus::Same;
                ++preview.summary.same;
                break;
            case CompareClass::OnlyRight:
                continue;   // leftRow>=0 时不会出现
            }
            preview.items.append(item);
        } else if (entry.rightRow >= 0) {
            const FtpFileInfo& r = remote[entry.rightRow];
            DeployPreviewItem item;
            item.remotePath = folderexpand::composeRemotePath(
                remoteDir, QString::fromStdString(r.name));
            item.remoteSize = static_cast<qint64>(r.size);
            item.status = DeployPreviewStatus::OnlyRemote;
            ++preview.summary.onlyRemote;
            preview.items.append(item);
        }
    }
    return preview;
}

DeployPreview mergeDeployPreviews(const QList<DeployPreview>& parts)
{
    DeployPreview merged;
    for (const DeployPreview& part : parts) {
        merged.summary.added += part.summary.added;
        merged.summary.overwritten += part.summary.overwritten;
        merged.summary.same += part.summary.same;
        merged.summary.onlyRemote += part.summary.onlyRemote;
        merged.items.append(part.items);
    }
    return merged;
}

} // namespace deploypreview
