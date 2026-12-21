/*
 * Copyright (c) 2024-2026 turnarond.
 * All rights reserved.
 *
 * File: FileSearchDialog.h
 * Date: 2026-12-21
 * Author: turnarond
 *
 * Description: 文件搜索对话框声明 — 模式/选项/结果表/进度与停止，
 *              关闭即取消在途搜索（引擎析构时等待线程退出）。
 */

#pragma once
#include <QDialog>

#include "ui/FileSearchEngine.h"

class QCheckBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QTableWidget;

// 本地面板递归搜索对话框：模式 + 选项 + 结果表 + 进度/停止。
// 关闭对话框即取消在途搜索（引擎在析构时等待线程退出）。
class FileSearchDialog : public QDialog {
    Q_OBJECT
public:
    explicit FileSearchDialog(const QString& rootPath, QWidget* parent = nullptr);
    ~FileSearchDialog() override;

signals:
    // 双击结果：请求宿主定位到该文件（主面板导航父目录并选中）
    void locatorRequested(const QString& filePath);

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void startSearch();
    void stopSearch();
    void applyResults(const QList<FileSearchEngine::Item>& items, bool truncated,
                      const QStringList& errors);
    void locateCurrentRow();

    QString m_root;
    // 代际令牌：finished 由工作线程发出，cancel 后已排队的信号无法撤回，
    // 每次停止/重新搜索递增，旧信号在槽内校验后丢弃。
    quint64 m_searchGeneration = 0;
    FileSearchEngine* m_engine = nullptr;
    QLineEdit* m_patternEdit = nullptr;
    QCheckBox* m_recursiveCheck = nullptr;
    QCheckBox* m_includeDirsCheck = nullptr;
    QPushButton* m_searchBtn = nullptr;
    QPushButton* m_stopBtn = nullptr;
    QLabel* m_status = nullptr;
    QProgressBar* m_progress = nullptr;
    QTableWidget* m_table = nullptr;
};
