/*
 * Copyright (c) 2024-2026 turnarond.
 * All rights reserved.
 *
 * File: FileSearch.cpp
 * Date: 2026-12-21
 * Author: turnarond
 *
 * Description: 通配符匹配纯逻辑实现（QRegularExpression 通配符转义）。
 */

#include "ui/FileSearch.h"

#include <QRegularExpression>

namespace filesearch {

bool matchesMask(const QString& name, const QString& pattern)
{
    if (pattern.isEmpty())
        return true;
    // NonPathWildcardConversion：'*' 也匹配 '/'（文件名不含分隔符，语义更宽松但对结果无影响）
    const QString expr = QRegularExpression::wildcardToRegularExpression(
        pattern, QRegularExpression::NonPathWildcardConversion);
    const QRegularExpression re(expr, QRegularExpression::CaseInsensitiveOption);
    if (!re.isValid())
        return false;
    return re.match(name).hasMatch();   // wildcardToRegularExpression 产出 \A...\z 全匹配
}

} // namespace filesearch
