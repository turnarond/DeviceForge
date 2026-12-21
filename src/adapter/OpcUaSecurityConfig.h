#pragma once
#include <algorithm>
#include <string>

// OPC UA 连接的安全策略与认证方式（纯值类型，无 open62541 依赖，便于单测）。
enum class OpcUaSecurityMode { None, Basic256Sha256_SignAndEncrypt };
enum class OpcUaAuthMode { Anonymous, Username, Certificate };

struct OpcUaSecurityConfig {
    OpcUaSecurityMode security = OpcUaSecurityMode::None;
    OpcUaAuthMode auth = OpcUaAuthMode::Anonymous;
    std::string clientCertPath;
    std::string clientKeyPath;
    std::string keyPassphrase;
    // 可选：覆盖服务器证书信任目录（空 = 默认 AppDataLocation/opcua/trusted）。
    // UI 不设置；测试用 QTemporaryDir 注入，保证不触碰真实用户信任库（设计 §6.6）。
    std::string trustDir;
    void clearPassphrase();
};

// 口令擦除：先覆写再释放，避免短期残留副本（同 AuthInfo::clear 口径）。
inline void OpcUaSecurityConfig::clearPassphrase()
{
    std::fill(keyPassphrase.begin(), keyPassphrase.end(), '\0');
    keyPassphrase.clear();
}

// 组合合法性；hasUsername 表示调用方已有非空用户名。
// 返回 false 时 errorOut 为面向用户的中文原因。
inline bool validateSecurityConfig(const OpcUaSecurityConfig& c, bool hasUsername,
                                   std::string& errorOut)
{
    errorOut.clear();
    if (c.security == OpcUaSecurityMode::None && c.auth != OpcUaAuthMode::Anonymous) {
        errorOut = "None 策略仅支持匿名";
        return false;
    }
    if (c.security == OpcUaSecurityMode::Basic256Sha256_SignAndEncrypt
        && (c.clientCertPath.empty() || c.clientKeyPath.empty())) {
        errorOut = "安全模式需要客户端证书与私钥";
        return false;
    }
    if (c.auth == OpcUaAuthMode::Username && !hasUsername) {
        errorOut = "用户名认证需要用户名";
        return false;
    }
    return true;
}
