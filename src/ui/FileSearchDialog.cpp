/*
 * Copyright (c) 2024-2026 turnarond.
 * All rights reserved.
 *
 * File: FileSearchDialog.cpp
 * Date: 2026-12-21
 * Author: turnarond
 *
 * Description: 文件搜索对话框实现 — 结果表装配、代际令牌保护的结果回填、
 *              双击定位与右键「复制路径」。
 */

#include "ui/FileSearchDialog.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

FileSearchDialog::FileSearchDialog(const QString& rootPath, QWidget* parent)
    : QDialog(parent), m_root(rootPath), m_engine(new FileSearchEngine(this))
{
    setWindowTitle(QStringLiteral("文件搜索"));
    resize(760, 460);

    auto* formRow = new QHBoxLayout();
    formRow->addWidget(new QLabel(QStringLiteral("模式："), this));
    m_patternEdit = new QLineEdit(QStringLiteral("*"), this);
    m_patternEdit->setPlaceholderText(QStringLiteral("通配符，如 *.bin 或 a?c"));
    formRow->addWidget(m_patternEdit, 1);
    m_recursiveCheck = new QCheckBox(QStringLiteral("包含子目录"), this);
    m_recursiveCheck->setChecked(true);
    formRow->addWidget(m_recursiveCheck);
    m_includeDirsCheck = new QCheckBox(QStringLiteral("包含目录"), this);
    formRow->addWidget(m_includeDirsCheck);
    m_searchBtn = new QPushButton(QStringLiteral("搜索"), this);
    m_stopBtn = new QPushButton(QStringLiteral("停止"), this);
    m_stopBtn->setEnabled(false);
    formRow->addWidget(m_searchBtn);
    formRow->addWidget(m_stopBtn);

    m_status = new QLabel(QStringLiteral("根目录：%1").arg(QDir::toNativeSeparators(m_root)), this);
    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 0);          // 不确定进度：扫描总数未知
    m_progress->setVisible(false);

    m_table = new QTableWidget(0, 3, this);
    m_table->setHorizontalHeaderLabels(
        {QStringLiteral("路径"), QStringLiteral("大小"), QStringLiteral("修改时间")});
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSortingEnabled(false);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);

    auto* closeBtn = new QPushButton(QStringLiteral("关闭"), this);
    auto* buttonRow = new QHBoxLayout();
    buttonRow->addStretch();
    buttonRow->addWidget(closeBtn);

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(formRow);
    layout->addWidget(m_status);
    layout->addWidget(m_progress);
    layout->addWidget(m_table, 1);
    layout->addLayout(buttonRow);

    connect(m_searchBtn, &QPushButton::clicked, this, &FileSearchDialog::startSearch);
    connect(m_stopBtn, &QPushButton::clicked, this, &FileSearchDialog::stopSearch);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::close);
    connect(m_patternEdit, &QLineEdit::returnPressed, this, &FileSearchDialog::startSearch);
    connect(m_engine, &FileSearchEngine::progressed, this, [this](int scanned, int found) {
        m_status->setText(QStringLiteral("已扫描 %1 项，命中 %2 项…").arg(scanned).arg(found));
    });
    connect(m_table, &QTableWidget::cellDoubleClicked, this,
            [this](int, int) { locateCurrentRow(); });
    // 右键结果行「复制路径」：只对有效行弹菜单，复制表格里显示的路径文本。
    connect(m_table, &QTableWidget::customContextMenuRequested, this,
            [this](const QPoint& pos) {
                const int row = m_table->indexAt(pos).row();
                if (row < 0)
                    return;
                const QTableWidgetItem* item = m_table->item(row, 0);
                if (!item)
                    return;
                QMenu menu(this);
                QAction* copyAction = menu.addAction(QStringLiteral("复制路径"));
                if (menu.exec(m_table->viewport()->mapToGlobal(pos)) == copyAction)
                    QApplication::clipboard()->setText(item->text());
            });
}

FileSearchDialog::~FileSearchDialog() = default;   // 引擎随父对象析构：cancel + wait

void FileSearchDialog::closeEvent(QCloseEvent* event)
{
    stopSearch();
    QDialog::closeEvent(event);
}

void FileSearchDialog::startSearch()
{
    stopSearch();
    m_table->setRowCount(0);
    m_searchBtn->setEnabled(false);
    m_stopBtn->setEnabled(true);
    m_progress->setVisible(true);
    m_status->setText(QStringLiteral("搜索中…"));

    FileSearchEngine::Options options;
    options.root = m_root;
    options.pattern = m_patternEdit->text();
    options.recursive = m_recursiveCheck->isChecked();
    options.includeDirs = m_includeDirsCheck->isChecked();
    // 代际令牌：finished 由工作线程发出，cancel 之后已排队的信号撤不回；
    // 本轮捕获的 generation 在槽内与成员比对，过期即丢弃（不覆盖新一轮的进度态）。
    const quint64 generation = ++m_searchGeneration;
    connect(m_engine, &FileSearchEngine::finished, this,
            [this, generation](const QList<FileSearchEngine::Item>& items, bool truncated,
                               const QStringList& errors) {
                if (generation != m_searchGeneration)
                    return;   // 过期：已停止或已开始新一轮搜索
                applyResults(items, truncated, errors);
            });
    m_engine->start(options);
}

void FileSearchDialog::stopSearch()
{
    if (!m_engine)
        return;
    ++m_searchGeneration;   // 作废已排队但未投递的 finished（断开连接撤不回排队事件）
    disconnect(m_engine, &FileSearchEngine::finished, this, nullptr);
    m_engine->cancel();
    m_engine->waitForFinished();
    m_searchBtn->setEnabled(true);
    m_stopBtn->setEnabled(false);
    m_progress->setVisible(false);
}

void FileSearchDialog::applyResults(const QList<FileSearchEngine::Item>& items, bool truncated,
                                    const QStringList& errors)
{
    m_searchBtn->setEnabled(true);
    m_stopBtn->setEnabled(false);
    m_progress->setVisible(false);

    m_table->setRowCount(items.size());
    for (int row = 0; row < items.size(); ++row) {
        const auto& item = items[row];
        m_table->setItem(row, 0, new QTableWidgetItem(QDir::toNativeSeparators(item.path)));
        m_table->setItem(row, 1, new QTableWidgetItem(
            item.isDir ? QStringLiteral("<目录>")
                       : QStringLiteral("%1 字节").arg(item.size)));
        m_table->setItem(row, 2, new QTableWidgetItem(
            item.modified.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))));
    }

    QString status = QStringLiteral("完成：命中 %1 项").arg(items.size());
    if (truncated)
        status += QStringLiteral("（已达上限 %1，结果可能不完整）").arg(5000);
    if (!errors.isEmpty())
        status += QStringLiteral("；%1 个目录无法读取").arg(errors.size());
    m_status->setText(status);
}

void FileSearchDialog::locateCurrentRow()
{
    const int row = m_table->currentRow();
    if (row < 0)
        return;
    const QTableWidgetItem* item = m_table->item(row, 0);
    if (!item)
        return;
    emit locatorRequested(QDir::fromNativeSeparators(item->text()));
}
