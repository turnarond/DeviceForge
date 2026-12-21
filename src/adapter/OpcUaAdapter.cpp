/*
 * OpcUaAdapter.cpp — OPC UA 协议适配器实现（open62541 v1.5.5）
 *
 * 说明：open62541 单文件分发版的功能开关由 open62541.h 顶部 #define 块直接控制，
 * 是唯一真源（两套构建均不传 -DUA_ENABLE_*，见 src/thirdparty/open62541/CMakeLists.txt）。
 * 下方仅保留正向开关(=1)的 #ifndef 兜底，用于头文件未定义时的保守启用；
 * 不要为任何开关兜底 "0"——open62541 用 #ifdef/defined() 判断，定义为 0 反而会激活
 * 对应代码路径（如 UA_ENABLE_METHODCALLS 定义为 0 会启用 Method 调用，与非目标相悖）。
 */

// --- open62541 正向开关兜底（仅当头文件未定义时保守启用；关闭类开关一律不兜底）---
#ifndef UA_ENABLE_CLIENT
#define UA_ENABLE_CLIENT 1
#endif
#ifndef UA_ENABLE_SUBSCRIPTIONS
#define UA_ENABLE_SUBSCRIPTIONS 1
#endif
#ifndef UA_ENABLE_NODELIST
#define UA_ENABLE_NODELIST 1
#endif

#include "OpcUaAdapter.h"
#include "OpcUaTrustStore.h"
#include <open62541.h>

#include <cstring>   // memset（config 清零）

#include <QDateTime>
#include <QByteArray>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>

#include <algorithm>
#include <mbedtls/x509.h>
#include <mbedtls/x509_crt.h>

// ============================================================
// 内部辅助：类型映射
// ============================================================
namespace {

// UA_String → QString（非 null 结尾，需按 length 截取）
QString uaStringToQString(const UA_String& s)
{
    if (!s.data || s.length == 0)
        return QString();
    return QString::fromUtf8(reinterpret_cast<const char*>(s.data),
                             static_cast<int>(s.length));
}

// UA_NodeId → 可读字符串（如 "ns=2;i=2255"）
QString uaNodeIdToQString(const UA_NodeId& id)
{
    UA_String out = UA_STRING_NULL;
    if (UA_NodeId_print(&id, &out) != UA_STATUSCODE_GOOD)
        return QString();
    QString result = uaStringToQString(out);
    UA_String_clear(&out);
    return result;
}

// UA_DateTime（自 1601 起的 100ns 计数）→ unix 毫秒
quint64 uaDateTimeToUnixMs(UA_DateTime dt)
{
    if (dt <= UA_DATETIME_UNIX_EPOCH)
        return 0;
    return static_cast<quint64>((dt - UA_DATETIME_UNIX_EPOCH) / UA_DATETIME_MSEC);
}

// UA_Variant（标量）→ QVariant，覆盖任务要求的常见类型
QVariant uaVariantToQtVariant(const UA_Variant& val)
{
    if (!val.type || !val.data)
        return QVariant();
    // 仅处理标量；数组暂不展开，返回无效值占位
    if (!UA_Variant_isScalar(&val))
        return QVariant();

    if (val.type == &UA_TYPES[UA_TYPES_BOOLEAN])
        return QVariant(static_cast<bool>(*static_cast<UA_Boolean*>(val.data)));
    if (val.type == &UA_TYPES[UA_TYPES_SBYTE])
        return QVariant(static_cast<int>(*static_cast<UA_SByte*>(val.data)));
    if (val.type == &UA_TYPES[UA_TYPES_BYTE])
        return QVariant(static_cast<uint>(*static_cast<UA_Byte*>(val.data)));
    if (val.type == &UA_TYPES[UA_TYPES_INT16])
        return QVariant(static_cast<int>(*static_cast<UA_Int16*>(val.data)));
    if (val.type == &UA_TYPES[UA_TYPES_UINT16])
        return QVariant(static_cast<uint>(*static_cast<UA_UInt16*>(val.data)));
    if (val.type == &UA_TYPES[UA_TYPES_INT32])
        return QVariant(static_cast<int>(*static_cast<UA_Int32*>(val.data)));
    if (val.type == &UA_TYPES[UA_TYPES_UINT32])
        return QVariant(static_cast<uint>(*static_cast<UA_UInt32*>(val.data)));
    if (val.type == &UA_TYPES[UA_TYPES_INT64])
        return QVariant(static_cast<qlonglong>(*static_cast<UA_Int64*>(val.data)));
    if (val.type == &UA_TYPES[UA_TYPES_UINT64])
        return QVariant(static_cast<qulonglong>(*static_cast<UA_UInt64*>(val.data)));
    if (val.type == &UA_TYPES[UA_TYPES_FLOAT])
        return QVariant(static_cast<double>(*static_cast<UA_Float*>(val.data)));
    if (val.type == &UA_TYPES[UA_TYPES_DOUBLE])
        return QVariant(*static_cast<UA_Double*>(val.data));
    if (val.type == &UA_TYPES[UA_TYPES_STRING])
        return QVariant(uaStringToQString(*static_cast<UA_String*>(val.data)));
    if (val.type == &UA_TYPES[UA_TYPES_DATETIME]) {
        UA_DateTime dt = *static_cast<UA_DateTime*>(val.data);
        qint64 unixSec = UA_DateTime_toUnixTime(dt);
        return QVariant(QDateTime::fromSecsSinceEpoch(unixSec));
    }
    if (val.type == &UA_TYPES[UA_TYPES_BYTESTRING]) {
        UA_ByteString bs = *static_cast<UA_ByteString*>(val.data);
        return QVariant(QByteArray(reinterpret_cast<const char*>(bs.data),
                                   static_cast<int>(bs.length)));
    }
    // 未映射类型：返回无效值
    return QVariant();
}

// QVariant → UA_Variant（标量，setScalarCopy 深拷贝，调用方负责 UA_Variant_clear）
// 返回 true 表示成功构造，false 表示类型不支持
bool qtVariantToUaVariant(const QVariant& v, UA_Variant& out)
{
    UA_Variant_init(&out);
    switch (v.typeId()) {
    case QMetaType::Bool: {
        UA_Boolean b = v.toBool();
        return UA_Variant_setScalarCopy(&out, &b, &UA_TYPES[UA_TYPES_BOOLEAN])
               == UA_STATUSCODE_GOOD;
    }
    case QMetaType::Int: {
        UA_Int32 i = v.toInt();
        return UA_Variant_setScalarCopy(&out, &i, &UA_TYPES[UA_TYPES_INT32])
               == UA_STATUSCODE_GOOD;
    }
    case QMetaType::UInt: {
        UA_UInt32 u = v.toUInt();
        return UA_Variant_setScalarCopy(&out, &u, &UA_TYPES[UA_TYPES_UINT32])
               == UA_STATUSCODE_GOOD;
    }
    case QMetaType::LongLong: {
        UA_Int64 i = v.toLongLong();
        return UA_Variant_setScalarCopy(&out, &i, &UA_TYPES[UA_TYPES_INT64])
               == UA_STATUSCODE_GOOD;
    }
    case QMetaType::ULongLong: {
        UA_UInt64 u = v.toULongLong();
        return UA_Variant_setScalarCopy(&out, &u, &UA_TYPES[UA_TYPES_UINT64])
               == UA_STATUSCODE_GOOD;
    }
    case QMetaType::Float:
    case QMetaType::Double: {
        UA_Double d = v.toDouble();
        return UA_Variant_setScalarCopy(&out, &d, &UA_TYPES[UA_TYPES_DOUBLE])
               == UA_STATUSCODE_GOOD;
    }
    default: {
        // 其余一律按字符串写入
        QByteArray utf8 = v.toString().toUtf8();
        UA_String s = UA_STRING_NULL;
        s.length = static_cast<size_t>(utf8.size());
        s.data = reinterpret_cast<UA_Byte*>(const_cast<char*>(utf8.constData()));
        return UA_Variant_setScalarCopy(&out, &s, &UA_TYPES[UA_TYPES_STRING])
               == UA_STATUSCODE_GOOD;
    }
    }
}

} // namespace

// 单个 MonitoredItem 的回调上下文：持有用户回调 + 该监控项对应的 nodeId 字符串。
// 由 subscribeDataChange 在堆上分配，作为 monContext 传入 open62541；
// unsubscribeAll/disconnect 负责 delete，无泄漏。
struct OpcUaMonContext {
    OpcUaAdapter::DataChangeCb cb;
    QString                    nodeId;
};

// ============================================================
// 安全接线辅助（Task 3）
// ============================================================
//
// 线程安全结论（mbedTLS 线程层携带项）：
//   - 本适配器的所有入口（connect/request/read/write/browse/订阅/runIterate）都由
//     m_clientMutex 串行化；
//   - open62541 对单个 UA_Client 另有 clientMutex：UA_Client_connect 全程持锁，
//     __Client_Service 与事件循环回调（含证书校验回调）同样在锁内执行
//     （open62541.c 的 lockClient/unlockClient）；
//   - 每个 UA_Client 拥有独立的 mbedTLS entropy/DRBG/pk 上下文（按 SecurityPolicy 实例）。
// PSACrypto 依据：mbedtls_config.h 默认启用了 MBEDTLS_PSA_CRYPTO_C，但 PSA 子系统只在
// 真正调用 PSA API 时才初始化并访问其进程级全局状态；本链路没有任何 PSA 调用路径——
// open62541.c 中 'psa_' 零命中、MBEDTLS_USE_PSA_CRYPTO 未定义、本仓代码也不调 PSA。
// 因此不存在对同一 mbedTLS/PSA 上下文的并发访问，无需启用 MBEDTLS_THREADING_C；
// 若将来把 UA_Client 共享给更多线程、绕开适配器直接调 mbedTLS，或引入 PSA 调用，需重新评估。
namespace {

// 安全擦除：复用 open62541 的 UA_ByteString_memZero（Windows 上即 SecureZeroMemory）。
void secureWipe(QByteArray& bytes)
{
    if (!bytes.isEmpty()) {
        UA_ByteString bs;
        bs.length = static_cast<size_t>(bytes.size());
        bs.data = reinterpret_cast<UA_Byte*>(bytes.data());
        UA_ByteString_memZero(&bs);
    }
    bytes.clear();
}

void secureWipe(std::string& s)
{
    if (!s.empty()) {
        UA_ByteString bs;
        bs.length = s.size();
        bs.data = reinterpret_cast<UA_Byte*>(s.data());
        UA_ByteString_memZero(&bs);
    }
    s.clear();
}

// 整文件读取（保留长度）；失败写中文 errorOut。
bool readFileBytes(const QString& path, QByteArray& out, QString& errorOut)
{
    out.clear();
    errorOut.clear();
    if (path.isEmpty()) {
        errorOut = QStringLiteral("证书/私钥路径为空");
        return false;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        errorOut = QStringLiteral("无法读取文件：%1（%2）").arg(path, f.errorString());
        return false;
    }
    out = f.readAll();
    if (out.isEmpty()) {
        errorOut = QStringLiteral("文件为空：%1").arg(path);
        return false;
    }
    return true;
}

// QByteArray → UA_ByteString（独立分配；调用方负责 clear）。
UA_StatusCode byteStringFromBytes(const QByteArray& bytes, UA_ByteString& out)
{
    out = UA_BYTESTRING_NULL;
    if (bytes.isEmpty())
        return UA_STATUSCODE_BADDECODINGERROR;
    out.data = static_cast<UA_Byte*>(UA_malloc(static_cast<size_t>(bytes.size())));
    if (!out.data)
        return UA_STATUSCODE_BADOUTOFMEMORY;
    out.length = static_cast<size_t>(bytes.size());
    memcpy(out.data, bytes.constData(), out.length);
    return UA_STATUSCODE_GOOD;
}

// 从 X.509 证书的 SAN URI 取 applicationUri（PEM 解析要求缓冲区含结尾 NUL），
// 同时输出叶子证书的 DER：mbedTLS 后端把安全策略的 localCertificate 存为叶子 DER，
// 证书用户令牌必须与之逐字节相等才能匹配端点策略。
bool applicationUriFromCertificate(const UA_ByteString& certificate,
                                   QString& uriOut, QByteArray& leafDerOut,
                                   QString& errorOut)
{
    uriOut.clear();
    leafDerOut.clear();
    errorOut.clear();

    mbedtls_x509_crt crt;
    mbedtls_x509_crt_init(&crt);

    QByteArray buf(reinterpret_cast<const char*>(certificate.data),
                   static_cast<int>(certificate.length));
    if (buf.contains("-----BEGIN") && !buf.endsWith('\0'))
        buf.append('\0');

    const int rc = mbedtls_x509_crt_parse(
        &crt, reinterpret_cast<const unsigned char*>(buf.constData()),
        static_cast<size_t>(buf.size()));
    if (rc != 0) {
        mbedtls_x509_crt_free(&crt);
        errorOut = QStringLiteral("客户端证书解析失败（mbedTLS 错误 -0x%1）")
                       .arg(-rc, 0, 16);
        return false;
    }

    for (mbedtls_x509_sequence* cur = &crt.subject_alt_names; cur; cur = cur->next) {
        mbedtls_x509_subject_alternative_name san;
        memset(&san, 0, sizeof(san));
        if (mbedtls_x509_parse_subject_alt_name(&cur->buf, &san) != 0)
            continue;
        if (san.type == MBEDTLS_X509_SAN_UNIFORM_RESOURCE_IDENTIFIER) {
            uriOut = QString::fromUtf8(
                reinterpret_cast<const char*>(san.san.unstructured_name.p),
                static_cast<int>(san.san.unstructured_name.len));
            mbedtls_x509_free_subject_alt_name(&san);
            break;
        }
        mbedtls_x509_free_subject_alt_name(&san);
    }
    // 链式证书时 crt.raw 只含第一张（叶子）证书。
    leafDerOut = QByteArray(reinterpret_cast<const char*>(crt.raw.p),
                            static_cast<int>(crt.raw.len));
    mbedtls_x509_crt_free(&crt);

    if (uriOut.isEmpty()) {
        errorOut = QStringLiteral(
            "客户端证书缺少 SAN URI（subjectAltName 的 uniformResourceIdentifier）");
        return false;
    }
    return true;
}

// 私钥口令回调：只从上下文取口令，绝不回退 stdin。
UA_StatusCode opcuaPrivateKeyPasswordCallback(UA_ClientConfig* cc, UA_ByteString* password)
{
    auto* ctx = static_cast<OpcUaPrivateKeyContext*>(cc->clientContext);
    QByteArray bytes;
    if (!ctx || !privateKeyPasswordFromContext(*ctx, bytes))
        return UA_STATUSCODE_BADDECODINGERROR;
    const UA_StatusCode rc =
        UA_ByteString_allocBuffer(password, static_cast<size_t>(bytes.size()));
    if (rc == UA_STATUSCODE_GOOD)
        memcpy(password->data, bytes.constData(), static_cast<size_t>(bytes.size()));
    secureWipe(bytes);
    return rc;
}

// TOFU 校验器：只在回调内记录 pending，不弹窗、不重连。
// 它在 UA_Client_connect / runIterate 内部执行，此时适配器 m_clientMutex 已由调用方持有；
// pending 的写入另由 pendingMutex 保护，与 takePendingServerCertificate 的读取互斥，
// 但不要求后者等待 m_clientMutex。
UA_StatusCode tofuVerify(UA_CertificateGroup* group, const UA_ByteString* certificate)
{
    if (!group || !certificate || !certificate->data)
        return UA_STATUSCODE_BADINTERNALERROR;
    auto* state = static_cast<OpcUaTofuState*>(group->context);
    if (!state)
        return UA_STATUSCODE_BADINTERNALERROR;
    TofuContext& ctx = state->tofu;

    // 归一化到叶子证书：服务器可能下发整段证书链，后续过期/指纹/信任判定
    // 都必须针对第一张证书（否则链的指纹永远不会命中信任库）。
    const QByteArray der = firstCertificateDer(
        QByteArray(reinterpret_cast<const char*>(certificate->data),
                   static_cast<int>(certificate->length)));
    if (der.isEmpty())
        return UA_STATUSCODE_BADCERTIFICATEINVALID;
    const QByteArray fingerprint = certificateFingerprintHex(der);

    // 时间窗检查先行（即使指纹已在信任库）：过期与“尚未生效”都拒绝。
    UA_ByteString certView;
    certView.length = static_cast<size_t>(der.size());
    certView.data = reinterpret_cast<UA_Byte*>(const_cast<char*>(der.constData()));
    UA_DateTime expiry = 0;
    bool expired = true;
    if (UA_CertificateUtils_getExpirationDate(&certView, &expiry) == UA_STATUSCODE_GOOD)
        expired = expiry < UA_DateTime_now();

    // UA_CertificateUtils 只给出到期时间，notBefore 另用 mbedTLS 解析判断。
    bool notYetValid = false;
    {
        mbedtls_x509_crt crt;
        mbedtls_x509_crt_init(&crt);
        if (mbedtls_x509_crt_parse(
                &crt, reinterpret_cast<const unsigned char*>(der.constData()),
                static_cast<size_t>(der.size())) == 0
            && mbedtls_x509_time_is_future(&crt.valid_from) == 1) {
            notYetValid = true;
        }
        mbedtls_x509_crt_free(&crt);
    }

    OpcUaTrustStore store(QString::fromStdString(ctx.trustDir));
    const bool trusted = trustFileMatches(store, der);

    switch (decideTofu(trusted, expired || notYetValid)) {
    case TofuDecision::Accept:
        return UA_STATUSCODE_GOOD;
    case TofuDecision::RejectExpired:
        return UA_STATUSCODE_BADCERTIFICATETIMEINVALID;
    case TofuDecision::RejectUnknown:
    default: {
        PendingServerCert pending;
        pending.pem = pemFromDer(der).toStdString();
        pending.fingerprintHex = fingerprint.toStdString();
        UA_String subject = UA_STRING_NULL;
        if (UA_CertificateUtils_getSubjectName(&certView, &subject) == UA_STATUSCODE_GOOD) {
            pending.subject = uaStringToQString(subject).toStdString();
            UA_String_clear(&subject);
        }
        // 锁序：connect/runIterate 已持 m_clientMutex → 这里取 pendingMutex；
        // takePendingServerCertificate 只取 pendingMutex，不会反序。
        {
            std::lock_guard<std::mutex> pendingLock(state->pendingMutex);
            ctx.pending = std::move(pending);
            ctx.hasPending = true;
        }
        return UA_STATUSCODE_BADCERTIFICATEUNTRUSTED;
    }
    }
}

// 包装后的 clear：先还原原 context/clear，再调用原 clear（避免与 Memorystore 的所有权冲突）。
void tofuVerifyClear(UA_CertificateGroup* group)
{
    if (!group)
        return;
    auto* state = static_cast<OpcUaTofuState*>(group->context);
    if (!state)
        return;
    void* originalContext = state->originalContext;
    void (*originalClear)(UA_CertificateGroup*) = state->originalClear;
    group->context = originalContext;
    group->clear = originalClear;
    state->originalContext = nullptr;
    state->originalClear = nullptr;
    if (originalClear)
        originalClear(group);
}

} // namespace

// ============================================================
// 构造 / 析构
// ============================================================

OpcUaAdapter::OpcUaAdapter() = default;

OpcUaAdapter::~OpcUaAdapter()
{
    disconnect();
    secureWipe(m_privateKeyCtx.passphrase);
    m_securityConfig.clearPassphrase();
}

// ============================================================
// IProtocolAdapter — 连接生命周期
// ============================================================

bool OpcUaAdapter::connect(const DeviceInfo& device, const AuthInfo& auth)
{
    // 串行化对 m_client 的访问；connect 内部调用 disconnect() 亦需锁（recursive）。
    std::lock_guard<std::recursive_mutex> lk(m_clientMutex);
    disconnect();

    // 新一次连接：上一次的待确认证书不再有效（设计 §6.3「重试前清空」）。
    // 锁序：m_clientMutex（已持）→ pendingMutex。
    {
        std::lock_guard<std::mutex> pendingLock(m_tofuState.pendingMutex);
        m_tofuState.tofu.pending = {};
        m_tofuState.tofu.hasPending = false;
    }

    // 组装 endpoint URL
    QString url;
    {
        QString ip = QString::fromStdString(device.ip);
        if (!ip.startsWith(QStringLiteral("opc.tcp://"), Qt::CaseInsensitive)) {
            int port = device.port > 0 ? device.port : 4840;
            url = QStringLiteral("opc.tcp://%1:%2").arg(ip).arg(port);
        } else {
            url = ip;
        }
    }

    UA_ClientConfig config;              // 值初始化整块清零
    memset(&config, 0, sizeof(config));
    config.timeout = 30000;

    if (m_securityConfig.security == OpcUaSecurityMode::Basic256Sha256_SignAndEncrypt) {
        // 安全分支：configureSecureClient 按设计 §6.2 的 a→f 顺序装配，
        // 内部由 setDefaultEncryption 调用 setDefault，故此处不再单独调用。
        if (!configureSecureClient(config, auth))
            return false;
    } else {
        // None 分支：保持既有行为（setDefault + 匿名）。
        UA_StatusCode st = UA_ClientConfig_setDefault(&config);
        if (st != UA_STATUSCODE_GOOD) {
            setError(QStringLiteral("ClientConfig 初始化失败: ") + uaStatusToString(st));
            return false;
        }
    }
    // setDefault 已填充 None 安全策略 + 匿名认证的所有字段：
    //   securityPolicies[0]=None, securityPoliciesSize=1
    //   securityMode=INVALID(0) → 端点选择时匹配 None 端点（更兼容）
    //   clientDescription.applicationUri / applicationType=CLIENT
    //   userIdentityToken=NOBODY → 匿名认证
    // 不要重复分配任何字段，浅拷贝会覆盖已分配指针导致泄漏。

    m_client = UA_Client_newWithConfig(&config);
    if (!m_client) {
        // 失败时 UA_Client_newWithConfig 不接管 config 的所有权（内部 error 路径
        // 只清空自己的副本），调用方必须释放已分配的字段。
        UA_ClientConfig_clear(&config);
        setError(QStringLiteral("OPC UA 客户端创建失败"));
        return false;
    }

    const UA_StatusCode ret = UA_Client_connect(m_client, url.toUtf8().constData());
    if (ret != UA_STATUSCODE_GOOD) {
        setError(uaStatusToString(ret));
        UA_Client_delete(m_client);
        m_client = nullptr;
        return false;
    }

    // 连接成功：清空 pending（失败时保留给 UI 取走确认）。
    {
        std::lock_guard<std::mutex> pendingLock(m_tofuState.pendingMutex);
        m_tofuState.tofu.pending = {};
        m_tofuState.tofu.hasPending = false;
    }

    m_connected = true;
    m_lastError.clear();
    return true;
}

void OpcUaAdapter::setSecurityConfig(const OpcUaSecurityConfig& cfg)
{
    std::lock_guard<std::recursive_mutex> lk(m_clientMutex);
    m_securityConfig = cfg;
    // 口令只保留一份：存在回调上下文里，配置副本立即擦除。
    m_securityConfig.clearPassphrase();
    secureWipe(m_privateKeyCtx.passphrase);
    m_privateKeyCtx.passphrase = cfg.keyPassphrase;
    // 信任目录与 ConfigStore 的 AppDataLocation 同源（设计 §6.4）；
    // UI 写信任库时使用同一函数，避免两处路径漂移。
    // 测试可经 cfg.trustDir 注入临时目录（设计 §6.6「测试用临时信任目录」）。
    m_tofuState.tofu.trustDir = cfg.trustDir.empty()
        ? opcUaTrustDirectory().toStdString()
        : cfg.trustDir;
}

bool OpcUaAdapter::takePendingServerCertificate(PendingServerCert& out)
{
    // 只取 pending 独立锁：即使另一线程正阻塞在 connect（m_clientMutex 最长约 30s），
    // UI 也能立即取走证书。调用时机仍约定为 connect() 返回之后（pending 只在连接尝试中产生）。
    std::lock_guard<std::mutex> pendingLock(m_tofuState.pendingMutex);
    if (!m_tofuState.tofu.hasPending)
        return false;
    out = m_tofuState.tofu.pending;
    m_tofuState.tofu.pending = {};
    m_tofuState.tofu.hasPending = false;
    return true;
}

bool OpcUaAdapter::configureSecureClient(UA_ClientConfig& config, const AuthInfo& auth)
{
    const OpcUaSecurityConfig& cfg = m_securityConfig;

    // --- 证书/私钥读取（保留长度，失败即错误返回）---
    QByteArray certBytes, keyBytes;
    QString readError;
    if (!readFileBytes(QString::fromStdString(cfg.clientCertPath), certBytes, readError)
        || !readFileBytes(QString::fromStdString(cfg.clientKeyPath), keyBytes, readError)) {
        setError(readError);
        return false;
    }

    UA_ByteString localCertificate = UA_BYTESTRING_NULL;
    UA_ByteString privateKey = UA_BYTESTRING_NULL;
    // 私钥是否带口令的判定在擦除内存副本之前完成。
    const bool keyLooksEncrypted = keyBytes.contains("ENCRYPTED PRIVATE KEY")
                                   || keyBytes.contains("Proc-Type: 4,ENCRYPTED");
    UA_StatusCode st = byteStringFromBytes(certBytes, localCertificate);
    if (st == UA_STATUSCODE_GOOD)
        st = byteStringFromBytes(keyBytes, privateKey);
    // 私钥文件内容已复制进 UA_ByteString：QByteArray 副本立即擦除。
    secureWipe(keyBytes);
    if (st != UA_STATUSCODE_GOOD) {
        UA_ByteString_clear(&localCertificate);
        UA_ByteString_memZero(&privateKey);
        UA_ByteString_clear(&privateKey);
        setError(QStringLiteral("证书/私钥内存分配失败: ") + uaStatusToString(st));
        return false;
    }

    // 私钥带口令但未提供口令：明确提示（绝不回退 stdin）。
    if (m_privateKeyCtx.passphrase.empty() && keyLooksEncrypted) {
        UA_ByteString_clear(&localCertificate);
        UA_ByteString_memZero(&privateKey);
        UA_ByteString_clear(&privateKey);
        setError(QStringLiteral("私钥已加密，但未提供私钥口令"));
        return false;
    }

    // 连接前校验证书与私钥配对（公开 API UA_CertificateUtils_checkKeyPair）：
    // 不匹配应当即给出明确错误，而不是等到 SecureChannel 握手被对端拒绝。
    // 带口令私钥先用同一口令上下文解密（绝不读 stdin）再做配对检查。
    {
        UA_ByteString checkKey = privateKey;
        UA_ByteString decryptedKey = UA_BYTESTRING_NULL;
        UA_StatusCode pairSt = UA_STATUSCODE_GOOD;
        if (keyLooksEncrypted) {
            UA_ByteString passphrase = UA_BYTESTRING_NULL;
            if (!m_privateKeyCtx.passphrase.empty()) {
                passphrase.length = m_privateKeyCtx.passphrase.size();
                passphrase.data =
                    reinterpret_cast<UA_Byte*>(m_privateKeyCtx.passphrase.data());
            }
            pairSt = UA_CertificateUtils_decryptPrivateKey(privateKey, passphrase,
                                                           &decryptedKey);
            if (pairSt == UA_STATUSCODE_GOOD)
                checkKey = decryptedKey;
        }
        if (pairSt == UA_STATUSCODE_GOOD)
            pairSt = UA_CertificateUtils_checkKeyPair(&localCertificate, &checkKey);
        if (decryptedKey.data) {
            UA_ByteString_memZero(&decryptedKey);
            UA_ByteString_clear(&decryptedKey);
        }
        if (pairSt != UA_STATUSCODE_GOOD) {
            UA_ByteString_clear(&localCertificate);
            UA_ByteString_memZero(&privateKey);
            UA_ByteString_clear(&privateKey);
            setError(QStringLiteral("客户端证书与私钥不匹配（或私钥无法解析）: ")
                     + uaStatusToString(pairSt));
            return false;
        }
    }

    // applicationUri 先解析（只读证书，不改 config）；赋值放在 setDefaultEncryption 之后。
    QString applicationUri;
    QByteArray leafCertDer;
    QString uriError;
    if (!applicationUriFromCertificate(localCertificate, applicationUri, leafCertDer,
                                       uriError)) {
        UA_ByteString_clear(&localCertificate);
        UA_ByteString_memZero(&privateKey);
        UA_ByteString_clear(&privateKey);
        setError(uriError);
        return false;
    }

    // --- a. 私钥口令上下文与回调必须在 setDefaultEncryption 之前 ---
    // 否则带口令私钥会走 open62541 的 fgets(stdin) 分支挂死进程。
    config.clientContext = &m_privateKeyCtx;
    config.privateKeyPasswordCallback = &opcuaPrivateKeyPasswordCallback;

    // --- b. setDefaultEncryption（内部调用 setDefault；此前不得再调 setDefault）---
    st = UA_ClientConfig_setDefaultEncryption(
        &config, localCertificate, privateKey, nullptr, 0, nullptr, 0);
    if (st != UA_STATUSCODE_GOOD) {
        UA_ByteString_clear(&localCertificate);
        UA_ByteString_memZero(&privateKey);
        UA_ByteString_clear(&privateKey);
        UA_ClientConfig_clear(&config);
        setError(QStringLiteral("安全配置初始化失败: ") + uaStatusToString(st));
        return false;
    }

    // --- c. applicationUri 写 clientDescription（不是 config.applicationUri 过滤器字段）---
    // 并校验它与证书 SAN URI 一致。
    UA_String_clear(&config.clientDescription.applicationUri);
    config.clientDescription.applicationUri =
        UA_STRING_ALLOC(applicationUri.toUtf8().constData());
    if (!config.clientDescription.applicationUri.data
        || UA_CertificateUtils_verifyApplicationUri(
               &localCertificate, &config.clientDescription.applicationUri)
               != UA_STATUSCODE_GOOD) {
        UA_ByteString_clear(&localCertificate);
        UA_ByteString_memZero(&privateKey);
        UA_ByteString_clear(&privateKey);
        UA_ClientConfig_clear(&config);
        setError(QStringLiteral("applicationUri 与客户端证书 SAN URI 不匹配"));
        return false;
    }

    // --- d. 安全模式 ---
    config.securityMode = UA_MESSAGESECURITYMODE_SIGNANDENCRYPT;

    // --- e. TOFU 校验器（必须在 b 之后：b 会重建 certificateVerification）---
    m_tofuState.originalContext = config.certificateVerification.context;
    m_tofuState.originalClear = config.certificateVerification.clear;
    config.certificateVerification.context = &m_tofuState;
    config.certificateVerification.verifyCertificate = &tofuVerify;
    config.certificateVerification.clear = &tofuVerifyClear;

    // --- f. 认证 ---
    switch (cfg.auth) {
    case OpcUaAuthMode::Anonymous:
        break;   // setDefault 已给匿名 token
    case OpcUaAuthMode::Username:
        st = UA_ClientConfig_setAuthenticationUsername(
            &config, auth.user.c_str(), auth.password.c_str());
        break;
    case OpcUaAuthMode::Certificate: {
        // 私钥可能带口令：自行解密（口令来自上下文，不读 stdin）。
        UA_ByteString passphrase = UA_BYTESTRING_NULL;
        if (!m_privateKeyCtx.passphrase.empty()) {
            passphrase.length = m_privateKeyCtx.passphrase.size();
            passphrase.data =
                reinterpret_cast<UA_Byte*>(m_privateKeyCtx.passphrase.data());
        }
        UA_ByteString decryptedKey = UA_BYTESTRING_NULL;
        st = UA_CertificateUtils_decryptPrivateKey(privateKey, passphrase, &decryptedKey);
        if (st == UA_STATUSCODE_GOOD) {
            // 必须传叶子 DER（不是 PEM）：mbedTLS 后端的安全策略把 localCertificate
            // 存为叶子 DER，令牌证书与之逐字节比较才能匹配。
            UA_ByteString authCertificate = UA_BYTESTRING_NULL;
            authCertificate.length = static_cast<size_t>(leafCertDer.size());
            authCertificate.data =
                reinterpret_cast<UA_Byte*>(leafCertDer.data());
            st = UA_ClientConfig_setAuthenticationCert(&config, authCertificate,
                                                       decryptedKey);
        }
        if (decryptedKey.data) {
            UA_ByteString_memZero(&decryptedKey);
            UA_ByteString_clear(&decryptedKey);
        }
        break;
    }
    }

    // 本地副本用完即擦除（安全策略内部已各自拷贝）。
    UA_ByteString_memZero(&privateKey);
    UA_ByteString_clear(&privateKey);
    UA_ByteString_clear(&localCertificate);

    if (st != UA_STATUSCODE_GOOD) {
        setError(QStringLiteral("认证配置失败: ") + uaStatusToString(st));
        UA_ClientConfig_clear(&config);
        return false;
    }
    return true;
}

void OpcUaAdapter::disconnect()
{
    std::lock_guard<std::recursive_mutex> lk(m_clientMutex);
    m_connected = false;

    // 释放订阅簿记：UA_Client_delete 会释放客户端侧订阅，我们仅需释放堆上回调上下文。
    m_subscriptionId = 0;
    for (auto* ctx : m_monContexts)
        delete ctx;
    m_monContexts.clear();

    if (m_client) {
        UA_Client_disconnect(m_client);
        UA_Client_delete(m_client);
        m_client = nullptr;
    }
}

bool OpcUaAdapter::isConnected() const
{
    return m_connected.load();
}

std::string OpcUaAdapter::lastError() const
{
    return m_lastError.toStdString();
}

// ============================================================
// IProtocolAdapter — 传输模式
// ============================================================

// request：读取 req.path 指定的单个节点，值以字符串返回
std::future<Response> OpcUaAdapter::request(const Request& req)
{
    return std::async(std::launch::async, [this, req]() -> Response {
        Response r;
        // 后台线程访问 m_client：在 lambda 体内加锁（而非包住 async 派发），
        // 锁需覆盖对 m_client 的判空读取。
        std::lock_guard<std::recursive_mutex> lk(m_clientMutex);
        if (!m_client || !m_connected) {
            r.success = false;
            r.errorMessage = "OPC UA 未连接";
            return r;
        }

        UA_NodeId nodeId;
        UA_NodeId_init(&nodeId);
        UA_String nidStr = UA_STRING(const_cast<char*>(req.path.c_str()));
        UA_StatusCode ret = UA_NodeId_parse(&nodeId, nidStr);
        if (ret != UA_STATUSCODE_GOOD) {
            r.success = false;
            r.errorMessage = "无效 NodeId: " + req.path;
            UA_NodeId_clear(&nodeId);
            return r;
        }

        UA_Variant val;
        UA_Variant_init(&val);
        ret = UA_Client_readValueAttribute(m_client, nodeId, &val);
        if (ret == UA_STATUSCODE_GOOD) {
            r.success = true;
            r.data = uaVariantToQtVariant(val).toString().toStdString();
        } else {
            r.success = false;
            r.errorMessage = uaStatusToString(ret).toStdString();
        }
        r.statusCode = static_cast<int>(ret);
        UA_Variant_clear(&val);
        UA_NodeId_clear(&nodeId);
        return r;
    });
}

// subscribe：OPC UA 数据变更订阅。open62541 以 UA_MULTITHREADING=100 编译，
// 需与 read/write 串行调度并由外部循环驱动 UA_Client_run_iterate，暂未纳入首期骨架。
void OpcUaAdapter::subscribe(const Request& /*req*/, StreamCallback onData)
{
    m_streamCb = onData;
    setError(QStringLiteral("OPC UA subscribe 模式暂未实现（首期骨架）"));
}

void OpcUaAdapter::unsubscribe()
{
    m_streamCb = nullptr;
}

// ============================================================
// DataChange 订阅（Task 6）
// ============================================================

// open62541 DataChange C 回调（文件内静态）。在 runIterate 期间同线程触发，此时
// m_clientMutex 已被 runIterate 持有——本回调不调用适配器任何加锁方法，仅执行用户
// std::function，该 std::function 转发到 Backend::m_dataCb（Widget 侧再经 QueuedConnection
// 编组到 GUI 线程）。定义在 .cpp 内以便使用完整的 UA_DataValue 定义。
static void opcuaDataChangeCallback(UA_Client* /*client*/, UA_UInt32 /*subId*/,
                                    void* /*subContext*/, UA_UInt32 /*monId*/,
                                    void* monContext, UA_DataValue* value)
{
    auto* ctx = static_cast<OpcUaMonContext*>(monContext);
    if (!ctx || !ctx->cb || !value)
        return;

    QVariant qv;
    if (value->hasValue)
        qv = uaVariantToQtVariant(value->value);

    quint64 ts;
    if (value->hasSourceTimestamp)
        ts = uaDateTimeToUnixMs(value->sourceTimestamp);
    else if (value->hasServerTimestamp)
        ts = uaDateTimeToUnixMs(value->serverTimestamp);
    else
        ts = static_cast<quint64>(QDateTime::currentMSecsSinceEpoch());

    const bool good = !value->hasStatus || value->status == UA_STATUSCODE_GOOD;
    ctx->cb(ctx->nodeId, qv, ts, good ? QStringLiteral("Good") : QStringLiteral("Bad"));
}

quint32 OpcUaAdapter::subscribeDataChange(const QStringList& nodeIds, DataChangeCb cb)
{
    std::lock_guard<std::recursive_mutex> lk(m_clientMutex);
    if (!m_client || !m_connected) {
        setError(QStringLiteral("OPC UA 未连接"));
        return 0;
    }

    // 复用单一 Subscription：若已存在则先清理，保证 subscribe 幂等。
    if (m_subscriptionId != 0) {
        UA_Client_Subscriptions_deleteSingle(m_client, m_subscriptionId);
        m_subscriptionId = 0;
        for (auto* c : m_monContexts)
            delete c;
        m_monContexts.clear();
    }

    UA_CreateSubscriptionRequest subReq = UA_CreateSubscriptionRequest_default();
    // 设置有限超时：_default() 中 timeoutHint=0 在 __Client_Service 内被视为
    // "无限等待"（UA_UINT32_MAX），若服务器不支持订阅或不响应，调用线程将永久阻塞。
    subReq.requestHeader.timeoutHint = 5000;
    UA_CreateSubscriptionResponse subResp =
        UA_Client_Subscriptions_create(m_client, subReq, nullptr, nullptr, nullptr);
    if (subResp.responseHeader.serviceResult != UA_STATUSCODE_GOOD) {
        setError(uaStatusToString(subResp.responseHeader.serviceResult));
        return 0;
    }
    m_subscriptionId = subResp.subscriptionId;

    for (const QString& nid : nodeIds) {
        UA_NodeId nodeId;
        UA_NodeId_init(&nodeId);
        QByteArray nidUtf8 = nid.toUtf8();  // 持有生命周期，避免 UA_String 悬垂
        UA_String nidStr = UA_STRING(const_cast<char*>(nidUtf8.constData()));
        if (UA_NodeId_parse(&nodeId, nidStr) != UA_STATUSCODE_GOOD) {
            UA_NodeId_clear(&nodeId);
            continue;
        }

        // _default 中 itemToMonitor.nodeId 浅引用 nodeId；createDataChange 同步发送并内部拷贝，
        // 返回后统一 UA_NodeId_clear(&nodeId) 释放一次。
        UA_MonitoredItemCreateRequest monReq = UA_MonitoredItemCreateRequest_default(nodeId);
        auto* ctx = new OpcUaMonContext{cb, nid};
        UA_MonitoredItemCreateResult monRes =
            UA_Client_MonitoredItems_createDataChange(
                m_client, m_subscriptionId, UA_TIMESTAMPSTORETURN_BOTH,
                monReq, ctx, &opcuaDataChangeCallback, nullptr);
        if (monRes.statusCode == UA_STATUSCODE_GOOD) {
            m_monContexts.push_back(ctx);
        } else {
            delete ctx;   // 创建失败：立即回收上下文，避免泄漏
        }
        UA_MonitoredItemCreateResult_clear(&monRes);
        UA_NodeId_clear(&nodeId);
    }

    m_lastError.clear();
    return m_subscriptionId;
}

void OpcUaAdapter::unsubscribeAll()
{
    std::lock_guard<std::recursive_mutex> lk(m_clientMutex);
    if (m_client && m_subscriptionId != 0)
        UA_Client_Subscriptions_deleteSingle(m_client, m_subscriptionId);
    m_subscriptionId = 0;
    for (auto* ctx : m_monContexts)
        delete ctx;
    m_monContexts.clear();
}

void OpcUaAdapter::runIterate(int timeoutMs)
{
    std::lock_guard<std::recursive_mutex> lk(m_clientMutex);
    if (!m_client || !m_connected)
        return;
    // 单次最长阻塞 timeoutMs（建议 100ms），返回及时，故持锁期间不会长时间独占。
    UA_Client_run_iterate(m_client, static_cast<UA_UInt32>(timeoutMs < 0 ? 0 : timeoutMs));
}

ProtocolCapability OpcUaAdapter::capability() const
{
    ProtocolCapability c;
    c.requestResponse  = true;
    c.streaming        = true;   // DataChange 订阅（Task 6）已实现
    c.broadcast        = false;
    c.publishSubscribe = true;   // UA_ENABLE_SUBSCRIPTIONS 已接入
    c.maxConnections   = 1;
    return c;
}

// ============================================================
// OPC UA 扩展接口
// ============================================================

QVariantMap OpcUaAdapter::readNodes(const QStringList& nodeIds)
{
    QVariantMap results;
    std::lock_guard<std::recursive_mutex> lk(m_clientMutex);
    if (!m_client || !m_connected) {
        setError(QStringLiteral("OPC UA 未连接"));
        return results;
    }

    for (const QString& nid : nodeIds) {
        UA_NodeId nodeId;
        UA_NodeId_init(&nodeId);
        QByteArray nidUtf8 = nid.toUtf8();  // 持有生命周期，避免 UA_String 悬垂
        UA_String nidStr = UA_STRING(const_cast<char*>(nidUtf8.constData()));
        if (UA_NodeId_parse(&nodeId, nidStr) != UA_STATUSCODE_GOOD) {
            results[nid] = QVariant();
            UA_NodeId_clear(&nodeId);
            continue;
        }

        UA_Variant val;
        UA_Variant_init(&val);
        UA_StatusCode ret = UA_Client_readValueAttribute(m_client, nodeId, &val);
        if (ret == UA_STATUSCODE_GOOD) {
            results[nid] = uaVariantToQtVariant(val);
        } else {
            results[nid] = QVariant();  // 读失败返回无效值
        }
        UA_Variant_clear(&val);
        UA_NodeId_clear(&nodeId);
    }
    return results;
}

QMap<QString, QString> OpcUaAdapter::writeNodes(const QStringList& nodeIds,
                                                const QVariantList& values)
{
    QMap<QString, QString> results;
    std::lock_guard<std::recursive_mutex> lk(m_clientMutex);
    if (!m_client || !m_connected) {
        setError(QStringLiteral("OPC UA 未连接"));
        return results;
    }
    if (nodeIds.size() != values.size()) {
        setError(QStringLiteral("writeNodes: nodeIds 与 values 数量不一致"));
        return results;
    }

    for (int i = 0; i < nodeIds.size(); ++i) {
        const QString& nid = nodeIds.at(i);

        UA_NodeId nodeId;
        UA_NodeId_init(&nodeId);
        QByteArray nidUtf8 = nid.toUtf8();  // 持有生命周期，避免 UA_String 悬垂
        UA_String nidStr = UA_STRING(const_cast<char*>(nidUtf8.constData()));
        if (UA_NodeId_parse(&nodeId, nidStr) != UA_STATUSCODE_GOOD) {
            results[nid] = QStringLiteral("无效 NodeId");
            UA_NodeId_clear(&nodeId);
            continue;
        }

        UA_Variant val;
        if (!qtVariantToUaVariant(values.at(i), val)) {
            results[nid] = QStringLiteral("值类型不支持");
            UA_NodeId_clear(&nodeId);
            continue;
        }

        UA_StatusCode ret = UA_Client_writeValueAttribute(m_client, nodeId, &val);
        results[nid] = uaStatusToString(ret);

        UA_Variant_clear(&val);
        UA_NodeId_clear(&nodeId);
    }
    return results;
}

// 常见 OPC UA 内置 DataType 节点 → 友好名映射
static QString dataTypeIdToName(const QString& nodeId)
{
    if (nodeId.startsWith("ns=0;i=")) {
        bool ok = false;
        const int id = nodeId.mid(6).toInt(&ok);
        if (!ok) return nodeId;
        switch (id) {
        case 1:  return "Boolean";
        case 2:  return "SByte";
        case 3:  return "Byte";
        case 4:  return "Int16";
        case 5:  return "UInt16";
        case 6:  return "Int32";
        case 7:  return "UInt32";
        case 8:  return "Int64";
        case 9:  return "UInt64";
        case 10: return "Float";
        case 11: return "Double";
        case 12: return "String";
        case 13: return "DateTime";
        case 15: return "ByteString";
        default:  break;
        }
    }
    return nodeId;
}

QString OpcUaAdapter::browseRoot()
{
    std::lock_guard<std::recursive_mutex> lk(m_clientMutex);
    if (!m_client || !m_connected) {
        setError(QStringLiteral("OPC UA 未连接"));
        return QStringLiteral("[]");
    }

    // 浏览 Objects Folder (ns=0;i=85) 的正向子节点
    UA_BrowseRequest bReq;
    UA_BrowseRequest_init(&bReq);
    bReq.requestedMaxReferencesPerNode = 0;
    bReq.nodesToBrowse = UA_BrowseDescription_new();
    bReq.nodesToBrowseSize = 1;
    bReq.nodesToBrowse[0].nodeId = UA_NODEID_NUMERIC(0, UA_NS0ID_OBJECTSFOLDER);
    bReq.nodesToBrowse[0].browseDirection = UA_BROWSEDIRECTION_FORWARD;
    bReq.nodesToBrowse[0].resultMask = UA_BROWSERESULTMASK_ALL;
    bReq.nodesToBrowse[0].includeSubtypes = true;

    UA_BrowseResponse bResp = UA_Client_Service_browse(m_client, bReq);
    UA_BrowseRequest_clear(&bReq);

    // 第一遍：构建 JSON 数组，同时收集 Variable 节点用于批量读 DataType
    QJsonArray arr;
    QVector<UA_NodeId> varNodeIds;
    QVector<int> varIndices;

    if (bResp.responseHeader.serviceResult == UA_STATUSCODE_GOOD) {
        for (size_t i = 0; i < bResp.resultsSize; ++i) {
            const UA_BrowseResult& br = bResp.results[i];
            for (size_t j = 0; j < br.referencesSize; ++j) {
                const UA_ReferenceDescription& ref = br.references[j];
                QJsonObject node;
                node["nodeId"] = uaNodeIdToQString(ref.nodeId.nodeId);
                node["browseName"] = uaStringToQString(ref.browseName.name);
                node["displayName"] = uaStringToQString(ref.displayName.text);
                node["nodeClass"] = static_cast<int>(ref.nodeClass);

                if (ref.nodeClass == UA_NODECLASS_VARIABLE) {
                    node["dataType"] = ""; // 占位
                    /* 深拷贝：ref 生命周期受 bResp 控制，bResp.clear 后 identifier
                     * 会被释放；必须 copy 一份 varNodeIds 自己持有。 */
                    UA_NodeId copy;
                    UA_NodeId_copy(&ref.nodeId.nodeId, &copy);
                    varNodeIds.append(copy);
                    varIndices.append(arr.size());
                } else {
                    node["dataType"] = "";
                }
                arr.append(node);
            }
        }
    } else {
        setError(uaStatusToString(bResp.responseHeader.serviceResult));
    }
    UA_BrowseResponse_clear(&bResp);

    // 第二遍：批量读 Variable 节点的 DataType 属性（一次网络往返）
    if (!varNodeIds.isEmpty()) {
        QVector<UA_ReadValueId> rvids(varNodeIds.size());
        for (int i = 0; i < varNodeIds.size(); ++i) {
            UA_ReadValueId_init(&rvids[i]);
            rvids[i].attributeId = UA_ATTRIBUTEID_DATATYPE;
            /* 深拷贝：varNodeIds[i] 在循环1末尾已 UA_NodeId_clear，直接浅拷贝会让
             * rvids[i].nodeId 持有悬垂指针，后续清理时二次释放崩溃。 */
            UA_NodeId_copy(&varNodeIds[i], &rvids[i].nodeId);
        }

        UA_ReadRequest rdReq;
        UA_ReadRequest_init(&rdReq);
        rdReq.nodesToRead = rvids.data();
        rdReq.nodesToReadSize = static_cast<size_t>(rvids.size());

        UA_ReadResponse rdResp = UA_Client_Service_read(m_client, rdReq);
        if (rdResp.responseHeader.serviceResult == UA_STATUSCODE_GOOD) {
            for (int i = 0; i < varIndices.size(); ++i) {
                if (i >= static_cast<int>(rdResp.resultsSize)) continue;
                const UA_DataValue& dv = rdResp.results[i];
                if (dv.hasValue && UA_Variant_isScalar(&dv.value) &&
                    dv.value.type == &UA_TYPES[UA_TYPES_NODEID]) {
                    UA_NodeId typeId = *static_cast<UA_NodeId*>(dv.value.data);
                    QString typeStr = dataTypeIdToName(uaNodeIdToQString(typeId));
                    QJsonObject obj = arr[varIndices[i]].toObject();
                    obj["dataType"] = typeStr;
                    arr[varIndices[i]] = obj;
                }
            }
        }
        for (int i = 0; i < rvids.size(); ++i) {
            UA_NodeId_clear(&rvids[i].nodeId);
        }
        for (int i = 0; i < varNodeIds.size(); ++i) {
            UA_NodeId_clear(&varNodeIds[i]); // 释放 C2 修复中深拷贝的 varNodeIds
        }
        UA_ReadResponse_clear(&rdResp);
    }

    return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

// ============================================================
// 辅助方法
// ============================================================

void OpcUaAdapter::setError(const QString& err)
{
    m_lastError = err;
}

QString OpcUaAdapter::uaStatusToString(quint32 statusCode)
{
    return QString::fromUtf8(UA_StatusCode_name(statusCode));
}
