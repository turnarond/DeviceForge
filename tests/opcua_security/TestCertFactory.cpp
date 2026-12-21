/*
 * TestCertFactory.cpp — 测试用自签名证书/私钥工厂（mbedTLS 3.6.8 x509write）。
 *
 * 只用于测试：调用方负责把输出路径指向 QTemporaryDir；本文件不含任何真实
 * 证书/私钥，生成物也绝不会被写入仓库。
 */
#include "TestCertFactory.h"

#include <QByteArray>
#include <QFile>

#include <cstring>

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/pk.h>
#include <mbedtls/rsa.h>
#include <mbedtls/x509.h>
#include <mbedtls/x509_crt.h>

namespace {

// 所有 mbedTLS 上下文的生命周期容器：析构统一释放，失败路径只需 return false。
struct MbedtlsContexts {
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_pk_context key;
    mbedtls_x509write_cert crt;

    MbedtlsContexts()
    {
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&drbg);
        mbedtls_pk_init(&key);
        mbedtls_x509write_crt_init(&crt);
    }
    ~MbedtlsContexts()
    {
        mbedtls_x509write_crt_free(&crt);
        mbedtls_pk_free(&key);
        mbedtls_ctr_drbg_free(&drbg);
        mbedtls_entropy_free(&entropy);
    }
    MbedtlsContexts(const MbedtlsContexts&) = delete;
    MbedtlsContexts& operator=(const MbedtlsContexts&) = delete;
};

QString mbedError(const QString& step, int code)
{
    char text[256] = {0};
    mbedtls_strerror(code, text, sizeof(text) - 1);
    return QStringLiteral("%1失败：%2（mbedTLS 错误 %3）")
        .arg(step, QString::fromLatin1(text))
        .arg(code);
}

bool writeFile(const QString& path, const QByteArray& data, QString& errorOut)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        errorOut = QStringLiteral("无法写入 %1：%2").arg(path, f.errorString());
        return false;
    }
    if (f.write(data) != data.size()) {
        errorOut = QStringLiteral("写入不完整：%1").arg(path);
        return false;
    }
    return true;
}

} // namespace

bool generateTestCertificate(const QString& commonName, const QString& sanUri,
                             const QString& certPath, const QString& keyPath,
                             QString& errorOut, const QDateTime& notBefore,
                             const QDateTime& notAfter)
{
    errorOut.clear();
    if (commonName.isEmpty() || sanUri.isEmpty()) {
        errorOut = QStringLiteral("commonName 与 sanUri 不得为空");
        return false;
    }

    MbedtlsContexts ctx;

    // 1) 确定性 personalization 的 DRBG（熵源来自系统）。
    const char personalization[] = "DeviceForge-test-cert-factory";
    int ret = mbedtls_ctr_drbg_seed(&ctx.drbg, mbedtls_entropy_func, &ctx.entropy,
                                   reinterpret_cast<const unsigned char*>(personalization),
                                   sizeof(personalization) - 1);
    if (ret != 0) {
        errorOut = mbedError(QStringLiteral("初始化随机数发生器"), ret);
        return false;
    }

    // 2) RSA-2048 密钥对。
    ret = mbedtls_pk_setup(&ctx.key, mbedtls_pk_info_from_type(MBEDTLS_PK_RSA));
    if (ret != 0) {
        errorOut = mbedError(QStringLiteral("初始化 RSA 密钥上下文"), ret);
        return false;
    }
    ret = mbedtls_rsa_gen_key(mbedtls_pk_rsa(ctx.key), mbedtls_ctr_drbg_random, &ctx.drbg,
                             2048, 65537);
    if (ret != 0) {
        errorOut = mbedError(QStringLiteral("生成 RSA-2048 密钥"), ret);
        return false;
    }

    // 3) 证书主体：自签名（subject == issuer == 同一把密钥）。
    const QByteArray subject = QStringLiteral("CN=%1").arg(commonName).toUtf8();
    mbedtls_x509write_crt_set_version(&ctx.crt, MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_md_alg(&ctx.crt, MBEDTLS_MD_SHA256);
    mbedtls_x509write_crt_set_subject_key(&ctx.crt, &ctx.key);
    mbedtls_x509write_crt_set_issuer_key(&ctx.crt, &ctx.key);

    ret = mbedtls_x509write_crt_set_subject_name(&ctx.crt, subject.constData());
    if (ret != 0) {
        errorOut = mbedError(QStringLiteral("设置证书 subject"), ret);
        return false;
    }
    ret = mbedtls_x509write_crt_set_issuer_name(&ctx.crt, subject.constData());
    if (ret != 0) {
        errorOut = mbedError(QStringLiteral("设置证书 issuer"), ret);
        return false;
    }

    // 4) 有效期（UTC："YYYYMMDDhhmmss"）。默认相对当前时间，不硬编码年份，
    //    否则测试证书会在某一年之后集体过期（或在未来日期前不可用）。
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const QDateTime validFrom = notBefore.isValid() ? notBefore : now.addDays(-1);
    const QDateTime validUntil = notAfter.isValid() ? notAfter : now.addYears(10);
    const QByteArray validFromStr =
        validFrom.toUTC().toString(QStringLiteral("yyyyMMddhhmmss")).toLatin1();
    const QByteArray validUntilStr =
        validUntil.toUTC().toString(QStringLiteral("yyyyMMddhhmmss")).toLatin1();
    ret = mbedtls_x509write_crt_set_validity(&ctx.crt, validFromStr.constData(),
                                            validUntilStr.constData());
    if (ret != 0) {
        errorOut = mbedError(QStringLiteral("设置证书有效期"), ret);
        return false;
    }

    // 5) 扩展：非 CA、密钥用途、SKI/AKI。
    ret = mbedtls_x509write_crt_set_basic_constraints(&ctx.crt, 0, 0);
    if (ret != 0) {
        errorOut = mbedError(QStringLiteral("设置 basicConstraints"), ret);
        return false;
    }
    ret = mbedtls_x509write_crt_set_key_usage(
        &ctx.crt, MBEDTLS_X509_KU_DIGITAL_SIGNATURE | MBEDTLS_X509_KU_NON_REPUDIATION
                      | MBEDTLS_X509_KU_KEY_ENCIPHERMENT
                      | MBEDTLS_X509_KU_DATA_ENCIPHERMENT);
    if (ret != 0) {
        errorOut = mbedError(QStringLiteral("设置 keyUsage"), ret);
        return false;
    }
    ret = mbedtls_x509write_crt_set_subject_key_identifier(&ctx.crt);
    if (ret != 0) {
        errorOut = mbedError(QStringLiteral("设置 subjectKeyIdentifier"), ret);
        return false;
    }
    ret = mbedtls_x509write_crt_set_authority_key_identifier(&ctx.crt);
    if (ret != 0) {
        errorOut = mbedError(QStringLiteral("设置 authorityKeyIdentifier"), ret);
        return false;
    }

    // 6) SAN URI（OPC UA ApplicationUri）。
    const QByteArray sanBytes = sanUri.toUtf8();
    mbedtls_x509_san_list san;
    std::memset(&san, 0, sizeof(san));
    san.node.type = MBEDTLS_X509_SAN_UNIFORM_RESOURCE_IDENTIFIER;
    san.node.san.unstructured_name.p =
        reinterpret_cast<unsigned char*>(const_cast<char*>(sanBytes.constData()));
    san.node.san.unstructured_name.len = static_cast<size_t>(sanBytes.size());
    san.next = nullptr;
    ret = mbedtls_x509write_crt_set_subject_alternative_name(&ctx.crt, &san);
    if (ret != 0) {
        errorOut = mbedError(QStringLiteral("设置 SAN URI"), ret);
        return false;
    }

    // 7) 序列号（固定非零值即可：信任库按整证书指纹区分，不依赖序列号）。
    unsigned char serial[] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF};
    ret = mbedtls_x509write_crt_set_serial_raw(&ctx.crt, serial, sizeof(serial));
    if (ret != 0) {
        errorOut = mbedError(QStringLiteral("设置序列号"), ret);
        return false;
    }

    // 8) 输出 PEM：证书 + 私钥。
    unsigned char certBuf[8192];
    std::memset(certBuf, 0, sizeof(certBuf));
    ret = mbedtls_x509write_crt_pem(&ctx.crt, certBuf, sizeof(certBuf),
                                   mbedtls_ctr_drbg_random, &ctx.drbg);
    if (ret != 0) {
        errorOut = mbedError(QStringLiteral("生成证书 PEM"), ret);
        return false;
    }
    const QByteArray certPem(reinterpret_cast<const char*>(certBuf));

    unsigned char keyBuf[8192];
    std::memset(keyBuf, 0, sizeof(keyBuf));
    ret = mbedtls_pk_write_key_pem(&ctx.key, keyBuf, sizeof(keyBuf));
    if (ret != 0) {
        errorOut = mbedError(QStringLiteral("生成私钥 PEM"), ret);
        return false;
    }
    const QByteArray keyPem(reinterpret_cast<const char*>(keyBuf));

    if (!writeFile(certPath, certPem, errorOut))
        return false;
    if (!writeFile(keyPath, keyPem, errorOut)) {
        QFile::remove(certPath); // 不留下半套证书/私钥
        return false;
    }
    return true;
}
