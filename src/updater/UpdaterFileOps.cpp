// src/updater/UpdaterFileOps.cpp
// 实现原样搬移自 UpdaterMain.cpp（匿名命名空间 → 具名翻译单元），零行为变更；
// OTA 可信链起改为宽字符接口（W 版 API），并新增 restoreDirectory 还原语义。

#include "updater/UpdaterFileOps.h"

#include <algorithm>
#include <cstring>
#include <set>
#include <string>
#include <vector>

namespace {

// 路径比较：Windows 下大小写不敏感。
struct WideCaselessLess {
    bool operator()(const std::wstring& a, const std::wstring& b) const
    {
        return _wcsicmp(a.c_str(), b.c_str()) < 0;
    }
};

using PathSet = std::set<std::wstring, WideCaselessLess>;

// 收集相对路径（相对 root），用于 backup/install 两棵树的对齐比较。
bool collectRelative(const std::wstring& root, PathSet& files, PathSet& dirs)
{
    const std::wstring searchPath = root + L"\\*";
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(searchPath.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return false;

    bool ok = true;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        const std::wstring rel = fd.cFileName;
        const std::wstring full = root + L"\\" + rel;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            dirs.insert(rel);
            PathSet subFiles, subDirs;
            if (!collectRelative(full, subFiles, subDirs)) {
                ok = false;
                continue;
            }
            for (const std::wstring& f : subFiles) files.insert(rel + L"\\" + f);
            for (const std::wstring& d : subDirs) dirs.insert(rel + L"\\" + d);
        } else {
            files.insert(rel);
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
    return ok;
}

bool isDirectoryEmpty(const std::wstring& path)
{
    const std::wstring searchPath = path + L"\\*";
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(searchPath.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
        return GetLastError() == ERROR_FILE_NOT_FOUND;
    }
    bool empty = true;
    do {
        if (wcscmp(fd.cFileName, L".") != 0 && wcscmp(fd.cFileName, L"..") != 0) {
            empty = false;
            break;
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
    return empty;
}

bool copyDirectoryImpl(const std::wstring& src, const std::wstring& dst)
{
    CreateDirectoryW(dst.c_str(), nullptr);

    const std::wstring searchPath = src + L"\\*";
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(searchPath.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return false;

    bool ok = true;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        const std::wstring srcPath = src + L"\\" + fd.cFileName;
        const std::wstring dstPath = dst + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!copyDirectoryImpl(srcPath, dstPath)) ok = false;
        } else {
            if (!CopyFileW(srcPath.c_str(), dstPath.c_str(), FALSE)) {
                ok = false;
            }
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
    return ok;
}

bool removeDirectoryImpl(const std::wstring& path)
{
    const std::wstring searchPath = path + L"\\*";
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(searchPath.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return false;

    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        const std::wstring full = path + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            removeDirectoryImpl(full);
        } else {
            DeleteFileW(full.c_str());
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
    return RemoveDirectoryW(path.c_str()) != 0;
}

} // namespace

bool copyDirectory(const wchar_t* src, const wchar_t* dst)
{
    if (!src || !dst) return false;
    return copyDirectoryImpl(src, dst);
}

bool removeDirectory(const wchar_t* path)
{
    if (!path) return false;
    return removeDirectoryImpl(path);
}

bool restoreDirectory(const wchar_t* backup, const wchar_t* install)
{
    if (!backup || !install) return false;
    const std::wstring backupRoot(backup);
    const std::wstring installRoot(install);

    PathSet backupFiles, backupDirs;
    if (!collectRelative(backupRoot, backupFiles, backupDirs)) return false;

    PathSet installFiles, installDirs;
    if (!collectRelative(installRoot, installFiles, installDirs)) return false;

    // 1. 删除 install 中 backup 不存在的文件（相对根、大小写不敏感）。
    for (const std::wstring& rel : installFiles) {
        if (backupFiles.count(rel)) continue;
        if (!DeleteFileW((installRoot + L"\\" + rel).c_str())) return false;
    }

    // 2. 自底向上删除因此变空的目录（backup 中不存在的）。
    std::vector<std::wstring> dirs(installDirs.begin(), installDirs.end());
    std::sort(dirs.begin(), dirs.end(), [](const std::wstring& a, const std::wstring& b) {
        const auto depth = [](const std::wstring& p) {
            return std::count(p.begin(), p.end(), L'\\');
        };
        return depth(a) > depth(b);
    });
    for (const std::wstring& rel : dirs) {
        if (backupDirs.count(rel)) continue;
        const std::wstring full = installRoot + L"\\" + rel;
        if (!isDirectoryEmpty(full)) continue;
        if (!RemoveDirectoryW(full.c_str())) return false;
    }

    // 3. backup 覆盖复制到 install。
    return copyDirectory(backup, install);
}
