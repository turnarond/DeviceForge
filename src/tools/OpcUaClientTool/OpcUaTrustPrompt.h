/*
 * OpcUaTrustPrompt.h — 服务器证书信任确认状态机（header-only，纯逻辑）
 *
 * 状态与事件对应设计 §6.3 的状态机表：
 *   Idle + connect 返回失败且有 pending → AwaitingTrust（弹确认框，按钮保持禁用）
 *   AwaitingTrust + 接受/拒绝          → Idle
 *   Idle + connect 成功或无 pending    → Idle
 *
 * 本头不依赖 Qt，便于 tst_opcua_security 直接测试；UI 侧只负责把状态机
 * 结果映射到控件与对话框。
 */
#pragma once
#include <cctype>
#include <string>

enum class TrustPromptState { Idle, AwaitingTrust };

enum class TrustEvent {
    ConnectFailedWithPending, // connect 返回失败且取到了待确认证书
    ConnectSucceeded,         // connect 返回成功，或失败但没有 pending
    Accepted,                 // 用户接受并写入信任库
    Rejected                  // 用户拒绝
};

inline TrustPromptState nextTrustState(TrustPromptState state, TrustEvent event)
{
    switch (state) {
    case TrustPromptState::Idle:
        return event == TrustEvent::ConnectFailedWithPending
                   ? TrustPromptState::AwaitingTrust
                   : TrustPromptState::Idle;
    case TrustPromptState::AwaitingTrust:
        return (event == TrustEvent::Accepted || event == TrustEvent::Rejected)
                   ? TrustPromptState::Idle
                   : TrustPromptState::AwaitingTrust;
    }
    return TrustPromptState::Idle;
}

// 小写 hex 指纹 → 大写、冒号分隔（SHA-256 展示口径，如 AB:12:CD）。
inline std::string formatFingerprint(const std::string& hex)
{
    std::string out;
    out.reserve(hex.size() + hex.size() / 2);
    for (std::size_t i = 0; i < hex.size(); ++i) {
        if (i > 0 && i % 2 == 0)
            out += ':';
        out += static_cast<char>(std::toupper(static_cast<unsigned char>(hex[i])));
    }
    return out;
}
