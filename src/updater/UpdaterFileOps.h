// src/updater/UpdaterFileOps.h
// Updater.exe 文件操作原语 — 从 UpdaterMain.cpp 原样搬移以支持单元测试
// （issue #22：备份守卫依赖 copyDirectory 的失败返回语义，需可测锁定）
//
// 纯 Win32 API + CRT，无 Qt 依赖；供 UpdaterMain 与 tst_updater_fileops 共享。
// 一律宽字符接口（W 版 API）：安装目录可能含中文等非 ANSI 码页路径。

#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// 递归复制目录（目录树整体拷贝）。任一文件/子目录复制失败时继续处理其余条目，
// 但最终返回 false——调用方（WinMain 备份步骤）必须检查返回值。
bool copyDirectory(const wchar_t* src, const wchar_t* dst);

// 递归删除目录树。路径不存在或末层 RemoveDirectoryW 失败时返回 false。
bool removeDirectory(const wchar_t* path);

// 把 backup 目录树还原到 install：先删 install 中 backup 不存在的文件
// （相对根、大小写不敏感比较），再自底向上删空目录，最后覆盖复制。
// 删除或复制任一步失败立即返回 false。
bool restoreDirectory(const wchar_t* backup, const wchar_t* install);
