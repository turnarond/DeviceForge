#pragma once
#include <QByteArray>
#include <string>

// open62541 privateKeyPasswordCallback 的上下文（挂在 UA_ClientConfig::clientContext）。
// 口令只存内存；回调的可测部分收敛为下面的纯函数，避免测试依赖 open62541。
struct OpcUaPrivateKeyContext {
    std::string passphrase;
};

// 把上下文中口令拷到 out；无口令返回 false（调用方不得回退到 stdin 读取）。
inline bool privateKeyPasswordFromContext(const OpcUaPrivateKeyContext& ctx, QByteArray& out)
{
    if (ctx.passphrase.empty()) return false;
    out = QByteArray::fromStdString(ctx.passphrase);
    return true;
}
