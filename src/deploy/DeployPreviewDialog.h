/*
 * Copyright (c) 2024-2026 turnarond.
 * All rights reserved.
 *
 * File: DeployPreviewDialog.h
 * Date: 2026-12-21
 * Author: turnarond
 *
 * Description: 部署前确认对话框 — 四类计数 + 分组清单（默认只展开差异组）。
 *              默认按钮是「取消」；exec()==Accepted 才表示用户确认部署。
 */

#pragma once
#include <QDialog>

#include "deploy/DeployPreview.h"

class QCheckBox;
class QTreeWidget;

// 部署前确认：四类计数 + 分组清单（默认只展开差异组）。
// 默认按钮是「取消」；exec()==Accepted 才表示用户确认部署。
class DeployPreviewDialog : public QDialog {
    Q_OBJECT
public:
    explicit DeployPreviewDialog(const DeployPreview& preview,
                                 const QString& deviceLabel,
                                 int uncheckedDevices,
                                 QWidget* parent = nullptr);

private:
    void rebuildTree(bool diffOnly);

    DeployPreview m_preview;
    QTreeWidget* m_tree = nullptr;
    QCheckBox* m_diffOnlyCheck = nullptr;
};
