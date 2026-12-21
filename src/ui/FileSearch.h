/*
 * Copyright (c) 2024-2026 turnarond.
 * All rights reserved.
 *
 * File: FileSearch.h
 * Date: 2026-12-21
 * Author: turnarond
 *
 * Description: 本地文件搜索的通配符匹配纯逻辑（v2.17 文件搜索与部署预检）—
 *              无 Widgets / 网络依赖，可独立单测（tests/file_search）。
 */

#pragma once
#include <QString>

// 通配符匹配（本地文件搜索的纯逻辑，可独立单测）：
// '*' 任意串、'?' 单字符，大小写不敏感；空模式匹配全部；非法模式返回 false（不抛异常）。
namespace filesearch {

bool matchesMask(const QString& name, const QString& pattern);

} // namespace filesearch
