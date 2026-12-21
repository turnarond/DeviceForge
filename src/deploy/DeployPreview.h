/*
 * Copyright (c) 2024-2026 turnarond.
 * All rights reserved.
 *
 * File: DeployPreview.h
 * Date: 2026-12-21
 * Author: turnarond
 *
 * Description: 部署前预检纯逻辑（元数据口径）— 把「本次待部署清单」与
 *              「右栏当前设备远端目录」比对，分成 新增 / 覆盖 / 相同 / 仅远端 四类。
 *              无网络、无 Widget 依赖，可独立单测（tests/deploy/tst_deploy_preview）。
 */

#pragma once
#include <QFileInfo>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

#include <functional>
#include <vector>

#include "common/FtpFileInfo.h"

// 部署前预检（元数据口径）：把「本次待部署清单」与「右栏当前设备远端目录」比对，
// 分成 新增 / 覆盖 / 相同 / 仅远端 四类。纯逻辑，无网络、无 Widget，可独立单测。
enum class DeployPreviewStatus { Added, Overwritten, Same, OnlyRemote };

struct DeployPreviewItem {
    QString remotePath;
    DeployPreviewStatus status = DeployPreviewStatus::Added;
    qint64 localSize = 0;
    qint64 remoteSize = 0;
};

struct DeployPreviewSummary {
    int added = 0;
    int overwritten = 0;
    int same = 0;
    int onlyRemote = 0;
};

struct DeployPreview {
    DeployPreviewSummary summary;
    QList<DeployPreviewItem> items;
};

// 单个待部署条目：远端全路径 + 本地字节数（远端条目由目录列举补齐）
struct PlannedEntry {
    QString remotePath;
    qint64 localSize = 0;
};

namespace deploypreview {

// 待部署条目装配：entryRemotePaths 非空（含目录展开）时与 files 一一对应逐字使用；
// 否则（v2.14 扁平口径）由 remoteDir + 本地文件名合成。
// localSizeOf 为本地大小查询缝（生产传 QFileInfo::size 包装，测试注入固定值）。
QList<PlannedEntry> buildPlannedEntries(
    const std::vector<std::string>& files,
    const std::vector<std::string>& entryRemotePaths,
    const QString& remoteDir,
    const std::function<qint64(const QString&)>& localSizeOf =
        [](const QString& path) { return static_cast<qint64>(QFileInfo(path).size()); });

// 按远端父目录分组：目录 -> 该目录下待部署条目（name=文件名、size=本地字节数、
// dateTime 留空 => 分类只比 size，避免本地/服务器时区造成假“覆盖”）。
QMap<QString, std::vector<FtpFileInfo>> groupPlannedByDirectory(const QList<PlannedEntry>& planned);

// 单目录分类：复用 compareDirectories 的元数据口径
// （OnlyLeft→Added、Diff→Overwritten、Same→Same、OnlyRight→OnlyRemote）。
DeployPreview classifyDeployDirectory(const QString& remoteDir,
                                      const std::vector<FtpFileInfo>& planned,
                                      const std::vector<FtpFileInfo>& remote);

// 多目录结果合并：计数累加、条目按输入序拼接。
DeployPreview mergeDeployPreviews(const QList<DeployPreview>& parts);

} // namespace deploypreview
