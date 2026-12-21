#pragma once
#include <string>

// TOFU（Trust On First Use）判定：过期优先于是否可信，避免把过期证书当接受。
enum class TofuDecision { Accept, RejectExpired, RejectUnknown };

inline TofuDecision decideTofu(bool trustFileMatches, bool expired)
{
    if (expired) return TofuDecision::RejectExpired;
    return trustFileMatches ? TofuDecision::Accept : TofuDecision::RejectUnknown;
}

// 待用户确认的服务端证书（首次连接时填充，供 UI 展示指纹/主题）。
struct PendingServerCert {
    std::string pem;
    std::string fingerprintHex;
    std::string subject;
};

// 一次 TOFU 交互的上下文：信任库目录 + 待确认证书。
struct TofuContext {
    std::string trustDir;
    PendingServerCert pending;
    bool hasPending = false;
};
