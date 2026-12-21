/*
 * tst_opcua_secure_loopback.cpp — OPC UA 安全策略（Basic256Sha256/Sign&Encrypt）
 * 本机环回集成测试。
 *
 * 覆盖：
 *   - 服务端证书未被信任 → 连接失败、信任目录不落文件、pending 指纹等于服务端证书；
 *   - 用户信任服务端证书后重连 → 成功；
 *   - pending 后拒绝 → 不落文件、保持断开；
 *   - 双向信任后读 / 写 / DataChange 订阅全链路；
 *   - 客户端证书与私钥不匹配 → 连接被拒绝且有明确错误。
 *
 * 测试证书全部在 QTemporaryDir 中现生成（TestCertFactory），信任库也注入到
 * QTemporaryDir（OpcUaSecurityConfig::trustDir），绝不触碰真实用户目录。
 */
#include <QtTest>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTcpSocket>
#include <QTemporaryDir>

#include <atomic>
#include <chrono>
#include <cstring>
#include <thread>

#include <open62541.h>

#include "adapter/OpcUaAdapter.h"
#include "adapter/OpcUaTrustStore.h"

#include "TestCertFactory.h"

namespace {

constexpr quint16 kServerPort = 48450;
constexpr const char* kServerUri = "urn:DeviceForge:test:server";
constexpr const char* kClientUri = "urn:DeviceForge:test:client";

QByteArray readAllBytes(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}

bool bytesToByteString(const QByteArray& bytes, UA_ByteString& out)
{
    if (UA_ByteString_allocBuffer(&out, static_cast<size_t>(bytes.size()))
        != UA_STATUSCODE_GOOD) {
        return false;
    }
    std::memcpy(out.data, bytes.constData(), static_cast<size_t>(bytes.size()));
    return true;
}

QString uaStatusText(UA_StatusCode st)
{
    return QString::fromUtf8(UA_StatusCode_name(st));
}

// 进程内安全服务端：只提供 None（发现端点）与 Basic256Sha256，信任客户端证书。
// 刻意不用 UA_ServerConfig_setDefaultWithSecurityPolicies：它会同时启用
// Aes256_Sha256_RsaPss 等更强策略，客户端会择优选中它们，测试就不再是
// Basic256Sha256 的实证。
struct SecureTestServer {
    UA_Server* server = nullptr;
    std::thread worker;
    std::atomic<bool> running{false};
    bool started = false;

    ~SecureTestServer() { stop(); }

    bool start(const QByteArray& certPem, const QByteArray& keyPem,
               const QByteArray& trustedClientDer, quint16 port, QString& errorOut)
    {
        errorOut.clear();
        server = UA_Server_new();
        if (!server) {
            errorOut = QStringLiteral("UA_Server_new 失败");
            return false;
        }
        UA_ServerConfig* conf = UA_Server_getConfig(server);

        UA_ByteString cert = UA_BYTESTRING_NULL;
        UA_ByteString key = UA_BYTESTRING_NULL;
        UA_ByteString trust = UA_BYTESTRING_NULL;
        if (!bytesToByteString(certPem, cert) || !bytesToByteString(keyPem, key)
            || !bytesToByteString(trustedClientDer, trust)) {
            UA_ByteString_clear(&cert);
            UA_ByteString_clear(&key);
            UA_ByteString_clear(&trust);
            errorOut = QStringLiteral("测试证书内存分配失败");
            UA_Server_delete(server);
            server = nullptr;
            return false;
        }

        UA_StatusCode st = UA_ServerConfig_setBasics_withPort(conf, port);
        if (st == UA_STATUSCODE_GOOD) {
            // ApplicationUri 必须与证书 SAN URI 一致（端点描述/ServerArray 同源）。
            UA_String_clear(&conf->applicationDescription.applicationUri);
            conf->applicationDescription.applicationUri = UA_STRING_ALLOC(kServerUri);

            // 信任客户端证书：SecureChannel 与 Session 两组 PKI 都要配置。
            UA_TrustListDataType trustList;
            UA_TrustListDataType_init(&trustList);
            trustList.specifiedLists |= UA_TRUSTLISTMASKS_TRUSTEDCERTIFICATES;
            st = UA_Array_copy(&trust, 1, (void**)&trustList.trustedCertificates,
                               &UA_TYPES[UA_TYPES_BYTESTRING]);
            if (st == UA_STATUSCODE_GOOD) {
                trustList.trustedCertificatesSize = 1;
                UA_NodeId appGroup = UA_NS0ID(
                    SERVERCONFIGURATION_CERTIFICATEGROUPS_DEFAULTAPPLICATIONGROUP);
                UA_NodeId userGroup = UA_NS0ID(
                    SERVERCONFIGURATION_CERTIFICATEGROUPS_DEFAULTUSERTOKENGROUP);
                st = UA_CertificateGroup_Memorystore(&conf->secureChannelPKI, &appGroup,
                                                    &trustList, conf->logging, nullptr);
                if (st == UA_STATUSCODE_GOOD) {
                    st = UA_CertificateGroup_Memorystore(&conf->sessionPKI, &userGroup,
                                                        &trustList, conf->logging,
                                                        nullptr);
                }
            }
            UA_TrustListDataType_clear(&trustList);
        }
        if (st == UA_STATUSCODE_GOOD)
            st = UA_ServerConfig_addSecurityPolicyNone(conf, &cert);
        if (st == UA_STATUSCODE_GOOD)
            st = UA_ServerConfig_addSecurityPolicyBasic256Sha256(conf, &cert, &key);
        if (st == UA_STATUSCODE_GOOD)
            st = UA_AccessControl_default(conf, true, nullptr, 0, nullptr);
        if (st == UA_STATUSCODE_GOOD)
            st = UA_ServerConfig_addAllEndpoints(conf);

        UA_ByteString_clear(&cert);
        UA_ByteString_clear(&key);
        UA_ByteString_clear(&trust);
        if (st != UA_STATUSCODE_GOOD) {
            errorOut = QStringLiteral("安全服务端配置失败: %1").arg(uaStatusText(st));
            UA_Server_delete(server);
            server = nullptr;
            return false;
        }

        // 一个可读可写的测试变量：ns=1;s=test.var（Int32）。
        {
            UA_VariableAttributes attr = UA_VariableAttributes_default;
            UA_Int32 initial = 42;
            UA_Variant_setScalar(&attr.value, &initial, &UA_TYPES[UA_TYPES_INT32]);
            attr.dataType = UA_TYPES[UA_TYPES_INT32].typeId;
            attr.accessLevel = UA_ACCESSLEVELMASK_READ | UA_ACCESSLEVELMASK_WRITE;
            char nodeIdStr[] = "test.var";
            char browseNameStr[] = "TestVar";
            UA_NodeId newNodeId = UA_NODEID_NULL;
            st = UA_Server_addVariableNode(
                server, UA_NODEID_STRING(1, nodeIdStr),
                UA_NODEID_NUMERIC(0, UA_NS0ID_OBJECTSFOLDER),
                UA_NODEID_NUMERIC(0, UA_NS0ID_ORGANIZES),
                UA_QUALIFIEDNAME(1, browseNameStr),
                UA_NODEID_NUMERIC(0, UA_NS0ID_BASEDATAVARIABLETYPE), attr, nullptr,
                &newNodeId);
            UA_NodeId_clear(&newNodeId);
            if (st != UA_STATUSCODE_GOOD) {
                errorOut = QStringLiteral("测试变量节点创建失败: %1").arg(uaStatusText(st));
                UA_Server_delete(server);
                server = nullptr;
                return false;
            }
        }

        st = UA_Server_run_startup(server);
        if (st != UA_STATUSCODE_GOOD) {
            errorOut = QStringLiteral("服务端启动失败: %1").arg(uaStatusText(st));
            UA_Server_delete(server);
            server = nullptr;
            return false;
        }
        started = true;
        running = true;
        worker = std::thread([this] {
            while (running.load()) {
                UA_Server_run_iterate(server, false);
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        });

        // 就绪探测：端口 accept 后才返回，避免首个连接用例撞上未监听的竞态。
        QTcpSocket probe;
        probe.connectToHost(QStringLiteral("127.0.0.1"), port);
        if (!probe.waitForConnected(5000)) {
            errorOut = QStringLiteral("服务端端口 %1 未就绪").arg(port);
            stop();
            return false;
        }
        probe.abort();
        return true;
    }

    void stop()
    {
        if (!server)
            return;
        if (running.exchange(false) && worker.joinable())
            worker.join();
        if (started) {
            UA_Server_run_shutdown(server);
            started = false;
        }
        UA_Server_delete(server);
        server = nullptr;
    }
};

} // namespace

class TstOpcUaSecureLoopback : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();

    void untrustedServerCertFailsAndWritesNothing();
    void acceptedServerCertReconnects();
    void rejectedServerCertLeavesNoFile();
    void secureLoopback_readWriteSubscribe();
    void certKeyMismatchRejectedBeforeConnect();

private:
    OpcUaSecurityConfig securityConfig() const;
    DeviceInfo deviceInfo() const;
    QByteArray serverCertDer() const;
    QByteArray clientCertDer() const;

    QTemporaryDir m_certDir;   // 证书/私钥
    QTemporaryDir m_trustTemp; // 信任库（设计 §6.6：测试用临时信任目录）
    QString m_serverCertPath;
    QString m_serverKeyPath;
    QString m_clientCertPath;
    QString m_clientKeyPath;
    QString m_otherKeyPath;
    QString m_trustDir;
    SecureTestServer m_server;
};

void TstOpcUaSecureLoopback::initTestCase()
{
    QVERIFY(m_certDir.isValid());
    QVERIFY(m_trustTemp.isValid());
    m_trustDir = m_trustTemp.path() + QStringLiteral("/trusted");

    m_serverCertPath = m_certDir.filePath(QStringLiteral("server.pem"));
    m_serverKeyPath = m_certDir.filePath(QStringLiteral("server.key"));
    m_clientCertPath = m_certDir.filePath(QStringLiteral("client.pem"));
    m_clientKeyPath = m_certDir.filePath(QStringLiteral("client.key"));
    m_otherKeyPath = m_certDir.filePath(QStringLiteral("other.key"));

    QString err;
    QVERIFY2(generateTestCertificate(QStringLiteral("DeviceForge Test Server"),
                                     QString::fromLatin1(kServerUri), m_serverCertPath,
                                     m_serverKeyPath, err),
             qPrintable(err));
    QVERIFY2(generateTestCertificate(QStringLiteral("DeviceForge Test Client"),
                                     QString::fromLatin1(kClientUri), m_clientCertPath,
                                     m_clientKeyPath, err),
             qPrintable(err));
    // 另一把合法 RSA 私钥：用于「证书与私钥不匹配」用例。
    QVERIFY2(generateTestCertificate(QStringLiteral("DeviceForge Test Other"),
                                     QStringLiteral("urn:DeviceForge:test:other"),
                                     m_certDir.filePath(QStringLiteral("other.pem")),
                                     m_otherKeyPath, err),
             qPrintable(err));

    QVERIFY2(m_server.start(readAllBytes(m_serverCertPath), readAllBytes(m_serverKeyPath),
                            clientCertDer(), kServerPort, err),
             qPrintable(err));
}

void TstOpcUaSecureLoopback::cleanupTestCase()
{
    m_server.stop();
}

void TstOpcUaSecureLoopback::init()
{
    // 每个用例从空信任库开始。
    QDir(m_trustDir).removeRecursively();
}

OpcUaSecurityConfig TstOpcUaSecureLoopback::securityConfig() const
{
    OpcUaSecurityConfig cfg;
    cfg.security = OpcUaSecurityMode::Basic256Sha256_SignAndEncrypt;
    cfg.auth = OpcUaAuthMode::Anonymous;
    cfg.clientCertPath = m_clientCertPath.toStdString();
    cfg.clientKeyPath = m_clientKeyPath.toStdString();
    cfg.trustDir = m_trustDir.toStdString();
    return cfg;
}

DeviceInfo TstOpcUaSecureLoopback::deviceInfo() const
{
    DeviceInfo d;
    d.ip = "127.0.0.1";
    d.port = kServerPort;
    d.protocol = "opcua";
    return d;
}

QByteArray TstOpcUaSecureLoopback::serverCertDer() const
{
    return derFromPemFirstCertificate(readAllBytes(m_serverCertPath));
}

QByteArray TstOpcUaSecureLoopback::clientCertDer() const
{
    return derFromPemFirstCertificate(readAllBytes(m_clientCertPath));
}

void TstOpcUaSecureLoopback::untrustedServerCertFailsAndWritesNothing()
{
    OpcUaAdapter adapter;
    adapter.setSecurityConfig(securityConfig());
    AuthInfo auth;
    QVERIFY(!adapter.connect(deviceInfo(), auth));
    QVERIFY(!adapter.isConnected());
    QVERIFY(!adapter.lastError().empty());

    PendingServerCert pending;
    QVERIFY(adapter.takePendingServerCertificate(pending));
    QCOMPARE(QString::fromStdString(pending.fingerprintHex),
             QString::fromLatin1(certificateFingerprintHex(serverCertDer())));
    QVERIFY(!pending.pem.empty());
    // 取走即清空
    QVERIFY(!adapter.takePendingServerCertificate(pending));

    OpcUaTrustStore store(m_trustDir);
    QVERIFY(!store.contains(serverCertDer()));
    QVERIFY(!QFileInfo::exists(store.pathFor(serverCertDer())));
}

void TstOpcUaSecureLoopback::acceptedServerCertReconnects()
{
    {
        OpcUaTrustStore store(m_trustDir);
        QString err;
        const QByteArray der = serverCertDer();
        QVERIFY2(store.add(der, pemFromDer(der), err), qPrintable(err));
    }

    OpcUaAdapter adapter;
    adapter.setSecurityConfig(securityConfig());
    AuthInfo auth;
    QVERIFY2(adapter.connect(deviceInfo(), auth), adapter.lastError().c_str());
    QVERIFY(adapter.isConnected());
    // 连接成功即清空 pending，无待确认证书。
    PendingServerCert pending;
    QVERIFY(!adapter.takePendingServerCertificate(pending));
    adapter.disconnect();
    QVERIFY(!adapter.isConnected());
}

void TstOpcUaSecureLoopback::rejectedServerCertLeavesNoFile()
{
    OpcUaAdapter adapter;
    adapter.setSecurityConfig(securityConfig());
    AuthInfo auth;
    QVERIFY(!adapter.connect(deviceInfo(), auth));

    PendingServerCert pending;
    QVERIFY(adapter.takePendingServerCertificate(pending));
    // 用户拒绝：不写信任库。
    OpcUaTrustStore store(m_trustDir);
    QVERIFY(!store.contains(serverCertDer()));
    QVERIFY(!adapter.isConnected());

    // 拒绝后重试：仍然失败，且重新给出 pending（证书依旧未被信任）。
    QVERIFY(!adapter.connect(deviceInfo(), auth));
    QVERIFY(adapter.takePendingServerCertificate(pending));
    QVERIFY(!store.contains(serverCertDer()));
    QVERIFY(!adapter.isConnected());
}

void TstOpcUaSecureLoopback::secureLoopback_readWriteSubscribe()
{
    {
        OpcUaTrustStore store(m_trustDir);
        QString err;
        const QByteArray der = serverCertDer();
        QVERIFY2(store.add(der, pemFromDer(der), err), qPrintable(err));
    }

    OpcUaAdapter adapter;
    adapter.setSecurityConfig(securityConfig());
    AuthInfo auth;
    QVERIFY2(adapter.connect(deviceInfo(), auth), adapter.lastError().c_str());
    QVERIFY(adapter.isConnected());

    // 读：Server CurrentTime（ns=0;i=2258）必须可读。
    const QString timeNode = QStringLiteral("ns=0;i=2258");
    const QVariantMap read = adapter.readNodes({timeNode});
    QVERIFY2(read.value(timeNode).isValid(), "CurrentTime 读取失败");

    // 写：ns=1;s=test.var → 77，再读回。
    const QString varNode = QStringLiteral("ns=1;s=test.var");
    const QMap<QString, QString> wr = adapter.writeNodes({varNode}, {QVariant(77)});
    QCOMPARE(wr.value(varNode), QStringLiteral("Good"));
    QCOMPARE(adapter.readNodes({varNode}).value(varNode).toInt(), 77);

    // 订阅：DataChange 收到 88。
    int lastValue = -1;
    QString lastNode;
    QString lastQuality;
    const quint32 subId = adapter.subscribeDataChange(
        {varNode}, [&](const QString& nodeId, const QVariant& value, quint64,
                       const QString& quality) {
            lastNode = nodeId;
            lastValue = value.toInt();
            lastQuality = quality;
        });
    QVERIFY(subId != 0);

    QCOMPARE(adapter.writeNodes({varNode}, {QVariant(88)}).value(varNode),
             QStringLiteral("Good"));
    QElapsedTimer timer;
    timer.start();
    while (lastValue != 88 && timer.elapsed() < 5000)
        adapter.runIterate(100);
    QCOMPARE(lastValue, 88);
    QCOMPARE(lastNode, varNode);
    QCOMPARE(lastQuality, QStringLiteral("Good"));

    adapter.unsubscribeAll();
    adapter.disconnect();
    QVERIFY(!adapter.isConnected());
}

void TstOpcUaSecureLoopback::certKeyMismatchRejectedBeforeConnect()
{
    // 证书与私钥不匹配：连接必须被拒绝并给出明确错误，绝不能进入已连接状态。
    //
    // 偏差登记（见 task-5-report）：open62541 1.5.5 没有 pre-connect 的证书/私钥
    // 配对校验（UA_CertificateUtils_checkKeyPair 仅用于 GDS 路径），不匹配只能在
    // SecureChannel 握手时被对端拒绝。因此本用例先信任服务端证书，确保失败确实来自
    // 客户端证书/私钥不匹配（而不是服务端证书未信任），再断言连接失败且错误非空。
    {
        OpcUaTrustStore store(m_trustDir);
        QString err;
        const QByteArray der = serverCertDer();
        QVERIFY2(store.add(der, pemFromDer(der), err), qPrintable(err));
    }

    OpcUaSecurityConfig cfg = securityConfig();
    cfg.clientKeyPath = m_otherKeyPath.toStdString();

    OpcUaAdapter adapter;
    adapter.setSecurityConfig(cfg);
    AuthInfo auth;
    QVERIFY(!adapter.connect(deviceInfo(), auth));
    QVERIFY(!adapter.isConnected());
    QVERIFY(!QString::fromStdString(adapter.lastError()).isEmpty());
}

QTEST_MAIN(TstOpcUaSecureLoopback)
#include "tst_opcua_secure_loopback.moc"
