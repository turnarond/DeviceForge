#pragma once
#include <string>

// 回滚结果判定（纯函数，可测）：restoreDirectory 成功则清备份，失败则保留备份供手动恢复。
enum class RollbackAction { Restored, Failed };
struct RollbackOutcome { RollbackAction action; bool keepBackup; };

inline RollbackOutcome decideRollback(bool restoreOk)
{
    return restoreOk ? RollbackOutcome{RollbackAction::Restored, false}
                     : RollbackOutcome{RollbackAction::Failed, true};
}

inline std::wstring rollbackMessage(RollbackOutcome outcome, const std::wstring& backupDir)
{
    if (outcome.action == RollbackAction::Restored)
        return L"更新失败，旧版本已恢复，请稍后重试。";
    return L"更新失败，且自动回滚未完成。备份位于 " + backupDir + L"，请手动恢复后重试。";
}
