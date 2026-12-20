// src/updater/UpdaterMain.cpp
// Updater.exe — DeviceForge 在线更新文件替换工具
// 无 Qt 依赖，纯 Win32 API + CRT，~100KB 静态链接
//
// OTA 可信链起：路径一律 std::wstring + W 版 API（安装目录可能含中文等非 ANSI 码页路径），
// manifest JSON 字段先反转义再一次性转宽；替换失败走 restoreDirectory 真还原并保留备份供手动恢复。

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <cwchar>
#include <string>
#include "UpdaterFileOps.h"    // 文件操作原语（copyDirectory/removeDirectory/restoreDirectory，可测共享层）
#include "UpdaterJson.h"       // unescapeJsonString（manifest 路径往返一致）
#include "UpdaterLog.h"        // initUtf8Log（日志流 UTF-8，中文路径不丢字）
#include "RollbackDecision.h"  // decideRollback/rollbackMessage（回滚结果判定，可测纯函数）

namespace {

// 简易 JSON 解析（不引入第三方库）
std::string jsonString(const std::string& json, const std::string& key) {
    std::string search = "\"" + key + "\": \"";
    size_t pos = json.find(search);
    if (pos != std::string::npos) {
        pos += search.size();
        size_t end = json.find('"', pos);
        if (end != std::string::npos) return json.substr(pos, end - pos);
    }
    // 尝试无引号值
    std::string search2 = "\"" + key + "\": ";
    pos = json.find(search2);
    if (pos != std::string::npos) {
        pos += search2.size();
        size_t end = json.find_first_of(",\n}", pos);
        if (end != std::string::npos) {
            std::string val = json.substr(pos, end - pos);
            while (!val.empty() && (val.back() == '\r' || val.back() == '\n')) val.pop_back();
            return val;
        }
    }
    return {};
}

// manifest 为 UTF-8 字节；路径最终一律宽字符。
std::wstring widenUtf8(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                                       nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), len);
    return out;
}

struct Manifest {
    std::wstring tempDir;
    std::wstring installDir;
    std::wstring exeName;
    std::wstring backupDir;
};

bool readManifest(const std::wstring& path, Manifest& m, std::wstring& err) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                          OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        err = L"无法打开 manifest: " + path;
        return false;
    }
    std::string json;
    char buf[4096];
    DWORD read = 0;
    while (ReadFile(h, buf, sizeof(buf), &read, nullptr) && read > 0) {
        json.append(buf, read);
    }
    CloseHandle(h);

    m.tempDir    = widenUtf8(unescapeJsonString(jsonString(json, "tempDir")));
    m.installDir = widenUtf8(unescapeJsonString(jsonString(json, "installDir")));
    m.exeName    = widenUtf8(unescapeJsonString(jsonString(json, "exeName")));
    m.backupDir  = widenUtf8(unescapeJsonString(jsonString(json, "backupDir")));

    if (m.tempDir.empty() || m.installDir.empty() || m.exeName.empty()) {
        err = L"manifest 字段不完整";
        return false;
    }
    return true;
}

FILE* g_logFile = nullptr;

void log(const wchar_t* fmt, ...) {
    if (!g_logFile) return;
    va_list args;
    va_start(args, fmt);
    vfwprintf(g_logFile, fmt, args);
    fflush(g_logFile);
    va_end(args);
}

// 等待进程退出
bool waitForProcessExit(const std::wstring& exeName, DWORD timeoutMs) {
    log(L"等待 %ls 退出...\n", exeName.c_str());

    DWORD elapsed = 0;
    const DWORD interval = 500;
    while (elapsed < timeoutMs) {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE) break;

        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        bool found = false;
        if (Process32FirstW(snapshot, &pe)) {
            do {
                if (_wcsicmp(pe.szExeFile, exeName.c_str()) == 0) {
                    found = true;
                    break;
                }
            } while (Process32NextW(snapshot, &pe));
        }
        CloseHandle(snapshot);

        if (!found) {
            log(L"%ls 已退出\n", exeName.c_str());
            return true;
        }
        Sleep(interval);
        elapsed += interval;
    }

    log(L"等待 %ls 退出超时 (%lu ms)\n", exeName.c_str(), timeoutMs);
    return false;
}

// 递归复制目录 / 递归删除目录：已搬移至 UpdaterFileOps.{h,cpp}（issue #22 可测性拆分），
// 备份步骤的失败返回值检查见下方 Step 2。

} // namespace

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    // 解析命令行
    int argc;
    LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring manifestPath, logPath;
    for (int i = 1; i < argc; ++i) {
        if (wcscmp(wargv[i], L"--manifest") == 0 && i + 1 < argc) {
            manifestPath = wargv[i + 1];
            ++i;
        } else if (wcscmp(wargv[i], L"--log") == 0 && i + 1 < argc) {
            logPath = wargv[i + 1];
            ++i;
        }
    }
    LocalFree(wargv);

    if (!logPath.empty()) {
        g_logFile = _wfopen(logPath.c_str(), L"a");
        initUtf8Log(g_logFile);
    }
    log(L"=== Updater 启动 ===\n");
    log(L"manifest: %ls\n", manifestPath.c_str());

    Manifest m;
    std::wstring err;
    if (!readManifest(manifestPath, m, err)) {
        log(L"FATAL: %ls\n", err.c_str());
        if (g_logFile) fclose(g_logFile);
        MessageBoxW(nullptr, (L"更新失败: " + err).c_str(),
                    L"DeviceForge Updater", MB_ICONERROR);
        return 1;
    }

    // Step 1: 等待 DF 退出
    if (!waitForProcessExit(m.exeName, 30000)) {
        int ret = MessageBoxW(nullptr,
            L"DeviceForge 未能在 30 秒内退出。\n请手动关闭 DeviceForge 后点击 [重试],或 [取消] 中止更新。",
            L"DeviceForge Updater", MB_RETRYCANCEL | MB_ICONWARNING);
        if (ret == IDRETRY) {
            if (!waitForProcessExit(m.exeName, 60000)) {
                MessageBoxW(nullptr, L"更新失败:DeviceForge 仍未退出。",
                    L"DeviceForge Updater", MB_ICONERROR);
                if (g_logFile) fclose(g_logFile);
                return 1;
            }
        } else {
            log(L"用户取消更新\n");
            if (g_logFile) fclose(g_logFile);
            return 0;
        }
    }

    // Step 2: 备份（issue #22：备份失败必须中止更新。否则替换失败时的"回滚"
    // 会把残缺备份覆盖到安装目录，毁掉原本可运行的旧版且无二次恢复手段）
    log(L"创建备份: %ls -> %ls\n", m.installDir.c_str(), m.backupDir.c_str());
    if (!copyDirectory(m.installDir.c_str(), m.backupDir.c_str())) {
        log(L"ERROR: 创建备份失败,中止更新(未执行任何替换)\n");
        MessageBoxW(nullptr,
            L"更新失败:创建备份出错。\n原版本未被修改,请检查磁盘空间或文件占用后重试。",
            L"DeviceForge Updater", MB_ICONERROR);
        if (g_logFile) fclose(g_logFile);
        return 1;
    }

    // Step 3: 替换
    log(L"替换文件: %ls -> %ls\n", m.tempDir.c_str(), m.installDir.c_str());
    if (!copyDirectory(m.tempDir.c_str(), m.installDir.c_str())) {
        log(L"ERROR: 文件替换失败,开始回滚\n");
        const bool restored = restoreDirectory(m.backupDir.c_str(), m.installDir.c_str());
        const RollbackOutcome outcome = decideRollback(restored);
        if (outcome.keepBackup == false) removeDirectory(m.backupDir.c_str());
        MessageBoxW(nullptr, rollbackMessage(outcome, m.backupDir).c_str(),
                    L"DeviceForge Updater", MB_ICONERROR);
        if (g_logFile) fclose(g_logFile);
        return 1;
    }

    // Step 4: 清理
    log(L"清理临时文件\n");
    removeDirectory(m.backupDir.c_str());
    removeDirectory(m.tempDir.c_str());
    DeleteFileW(manifestPath.c_str());

    // Step 5: 启动新版
    const std::wstring exePath = m.installDir + L"\\" + m.exeName;
    log(L"启动新版: %ls\n", exePath.c_str());

    STARTUPINFOW si{};
    si.cb = sizeof(STARTUPINFOW);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exePath.c_str(), nullptr, nullptr, nullptr, FALSE,
                        0, nullptr, m.installDir.c_str(), &si, &pi)) {
        log(L"ERROR: 启动新版失败 (err=%lu)\n", GetLastError());
        MessageBoxW(nullptr,
            L"更新完成但启动新版失败。\n请手动运行 DeviceForge.exe。",
            L"DeviceForge Updater", MB_ICONWARNING);
        if (g_logFile) fclose(g_logFile);
        return 1;
    }
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    log(L"=== Updater 完成 ===\n");
    if (g_logFile) fclose(g_logFile);
    return 0;
}
