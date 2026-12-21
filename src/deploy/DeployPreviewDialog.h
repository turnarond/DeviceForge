/*
 * Copyright (c) 2024-2026 turnarond.
 * All rights reserved.
 *
 * File: DeployPreviewDialog.h
 * Date: 2026-12-21
 * Author: turnarond
 *
 * Description: 部署前确认对话框 — 四类计数 + 分组清单（默认只展开差异组）
 *              + 无法比对目录的警告行；「部署前清空远程」时改述删除语义。
 *              默认按钮是「取消」；exec()==Accepted 才表示用户确认部署。
 */

#pragma once
#include <QDialog>
#include <QStringList>

#include "deploy/DeployPreview.h"

class QCheckBox;
class QTreeWidget;

// 部署前确认：四类计数 + 分组清单（默认只展开差异组）。
// 默认按钮是「取消」；exec()==Accepted 才表示用户确认部署。
class DeployPreviewDialog : public QDialog {
    Q_OBJECT
public:
    // warnings：无法比对的目录（已成功的部分结果仍在 preview 里）；clearBefore：
    // 部署前是否清空远端目录（决定「仅远端/相同」的真实后果文案）。
    explicit DeployPreviewDialog(const DeployPreview& preview,
                                 const QString& deviceLabel,
                                 int uncheckedDevices,
                                 const QStringList& warnings,
                                 bool clearBefore,
                                 QWidget* parent = nullptr);

private:
    void rebuildTree(bool diffOnly);

    DeployPreview m_preview;
    QTreeWidget* m_tree = nullptr;
    QCheckBox* m_diffOnlyCheck = nullptr;
};
