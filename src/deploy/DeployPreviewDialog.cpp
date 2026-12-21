/*
 * Copyright (c) 2024-2026 turnarond.
 * All rights reserved.
 *
 * File: DeployPreviewDialog.cpp
 * Date: 2026-12-21
 * Author: turnarond
 *
 * Description: 部署前确认对话框实现 — 汇总四类计数、按状态分组列清单，
 *              「仅显示差异」默认勾选（相同项折叠）。
 */

#include "deploy/DeployPreviewDialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

QString statusText(DeployPreviewStatus status)
{
    switch (status) {
    case DeployPreviewStatus::Added: return QStringLiteral("新增");
    case DeployPreviewStatus::Overwritten: return QStringLiteral("覆盖");
    case DeployPreviewStatus::Same: return QStringLiteral("相同");
    case DeployPreviewStatus::OnlyRemote: return QStringLiteral("仅远端");
    }
    return QString();
}

} // namespace

DeployPreviewDialog::DeployPreviewDialog(const DeployPreview& preview,
                                         const QString& deviceLabel,
                                         int uncheckedDevices,
                                         const QStringList& warnings,
                                         bool clearBefore,
                                         QWidget* parent)
    : QDialog(parent), m_preview(preview)
{
    setWindowTitle(QStringLiteral("部署前预检"));
    resize(720, 480);

    auto* summary = new QLabel(
        QStringLiteral("目标设备：%1\n新增 %2 · 覆盖 %3 · 相同 %4 · 仅远端 %5")
            .arg(deviceLabel.isEmpty() ? QStringLiteral("（右栏未连接）") : deviceLabel)
            .arg(preview.summary.added)
            .arg(preview.summary.overwritten)
            .arg(preview.summary.same)
            .arg(preview.summary.onlyRemote),
        this);

    QString note;
    if (uncheckedDevices > 0)
        note = QStringLiteral("仅预检右栏设备，其余 %1 台选中设备未预检。").arg(uncheckedDevices);
    if (clearBefore) {
        // 已勾选「部署前清空远程」：DeployJob 会先清空目标目录，两类文件都不保。
        note += QStringLiteral("已勾选部署前清空远程：远端独有的文件与「相同」文件"
                               "都会被删除后重传。");
    } else {
        note += QStringLiteral("「相同」文件仍会按原清单上传；「仅远端」只作提示，不会被删除。");
    }

    m_diffOnlyCheck = new QCheckBox(QStringLiteral("仅显示差异"), this);
    m_diffOnlyCheck->setChecked(true);

    m_tree = new QTreeWidget(this);
    m_tree->setColumnCount(3);
    m_tree->setHeaderLabels({QStringLiteral("状态"), QStringLiteral("远端路径"),
                             QStringLiteral("大小（本地 / 远端）")});
    m_tree->header()->setSectionResizeMode(1, QHeaderView::Stretch);

    auto* buttons = new QDialogButtonBox(this);
    QPushButton* cancelBtn = buttons->addButton(QStringLiteral("取消"), QDialogButtonBox::RejectRole);
    QPushButton* deployBtn = buttons->addButton(QStringLiteral("开始部署"), QDialogButtonBox::AcceptRole);
    cancelBtn->setDefault(true);        // 回车=取消（默认安全）
    deployBtn->setAutoDefault(false);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(summary);
    if (!note.isEmpty())
        layout->addWidget(new QLabel(note, this));
    if (!warnings.isEmpty()) {
        // 无法比对的目录：成功目录的清单仍在下方，只有这些目录没有分类结果。
        auto* warningLabel = new QLabel(
            QStringLiteral("%1 个目录无法比对（可能是远端尚不存在的新目录）：\n%2")
                .arg(warnings.size())
                .arg(warnings.join(QLatin1Char('\n'))),
            this);
        warningLabel->setObjectName(QStringLiteral("deployPreviewWarnings"));
        warningLabel->setWordWrap(true);
        warningLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(warningLabel);
    }
    layout->addWidget(m_diffOnlyCheck);
    layout->addWidget(m_tree, 1);
    layout->addWidget(buttons);

    connect(m_diffOnlyCheck, &QCheckBox::toggled, this, &DeployPreviewDialog::rebuildTree);
    rebuildTree(true);
}

void DeployPreviewDialog::rebuildTree(bool diffOnly)
{
    m_tree->clear();
    for (DeployPreviewStatus status : {DeployPreviewStatus::Added,
                                       DeployPreviewStatus::Overwritten,
                                       DeployPreviewStatus::Same,
                                       DeployPreviewStatus::OnlyRemote}) {
        const bool isDiff = status != DeployPreviewStatus::Same;
        if (diffOnly && !isDiff)
            continue;
        auto* group = new QTreeWidgetItem(m_tree);
        group->setText(0, statusText(status));
        for (const DeployPreviewItem& item : m_preview.items) {
            if (item.status != status)
                continue;
            auto* row = new QTreeWidgetItem(group);
            row->setText(0, statusText(status));
            row->setText(1, item.remotePath);
            row->setText(2, QStringLiteral("%1 / %2").arg(item.localSize).arg(item.remoteSize));
        }
        group->setText(1, QStringLiteral("（%1 项）").arg(group->childCount()));
        group->setExpanded(isDiff);
    }
}
