/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// skfbridge.cpp — Ladybird ↔ SKF(GM/T 0016-2012) 客户端证书桥。
//
// 职责：按环境变量加载 Ukey 提供的 SKF 动态库，走 GM0016 接口取出双证书并
// 在 token 内完成签名（私钥不出 token），然后把“证书链 + 桥接签名私钥”
// 挂到 libcurl 传来的 SSL_CTX 上 —— 这样服务端发起 CertificateRequest
// （双向认证）时，浏览器能自动出示自己的国密客户端证书。
//
// 环境变量（RequestServer 启动时读取并转调本库）：
//   LADYBIRD_SKF_LIBRARY  SKF 动态库路径（必填，启用本功能的开关）
//   LADYBIRD_SKF_BRIDGE   本桥接库路径（缺省 = Build/release/lib/libskfbridge.so）
//   LADYBIRD_SKF_STORE    软 Ukey 数据目录（libukeyskf0based/libukeysoft 需要时传）
//   LADYBIRD_SKF_DEVICE   设备名（缺省 = 枚举到的第一台）
//   LADYBIRD_SKF_APP      应用名（缺省 = 枚举到的第一个）
//   LADYBIRD_SKF_CONTAINER 容器名（缺省 = 枚举到的第一个）
//   LADYBIRD_SKF_PIN      用户 PIN（签名/容器访问需要时验证）
//
// 签名桥接原理：SSL 侧的 EC_KEY_METHOD 签名回调在 OpenSSL 3.x 会被 EVP
// provider 路径绕过 (legacy EC 私钥被导入默认 provider, 占位私钥 d=1 会签出
// 无效的 CertificateVerify)。所以 NTLS CertificateVerify 改走直签通道：
// TLS 侧用 dlsym 找到 skfbridge_sign_transcript, 桥接库自己算
// e = SM3(Z_A(ID="1234567812345678") || transcript) 后交 SKF_ECCSignData
// (GB/T 38636 / GmSSL 口径), 私钥同样不出 token。

#include "core/SkfApi.h"

#include <openssl/bn.h>
#include <openssl/ec.h>
#include <openssl/ecdsa.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <dlfcn.h>
#include <openssl/x509.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace uk {
// SkfApi.cpp 的加载失败文案会用到; 本桥不需要更复杂的路径处理, 给一个最小实现。
std::string baseNameOf(std::string const& path)
{
    auto pos = path.find_last_of("/\\");
    return pos == std::string::npos ? path : path.substr(pos + 1);
}
}

namespace {

constexpr size_t SM2_COORD = 32;              // blob 的 X/Y 前 32 字节是实际坐标
constexpr int SKF_USER_PIN_TYPE = USER_PIN;   // 1
constexpr size_t ERR_BUFSZ = 512;

uk::SkfApi g_api;
HCONTAINER g_container = nullptr;
HAPPLICATION g_application = nullptr;   // 保持打开，延迟验证 PIN 时要用
std::string g_chain_pem;                      // PEM 化的客户端证书（签名证书在前）
std::string g_enc_pem;                        // PEM 化的容器加密证书 (TLCP enc 口)
bool g_configured = false;
bool g_attached_failed = false;
bool g_pin_verified = false;      // 用户 PIN 已在本次会话验证
std::string g_pending_pin;        // 握手失败后由 UI 提供的 PIN，等待下次签名前验证
X509* g_leaf_x509 = nullptr;      // 签名证书 (双向认证时出示)
EVP_PKEY* g_skf_pkey = nullptr;   // 桥接签名私钥 (公钥 + SKF 签名回调)
unsigned char g_pub_blob[4 + ECC_MAX_XCOORDINATE_LEN * 2];  // ECCPUBLICKEYBLOB
ULONG g_pub_blob_len = 0;

void set_err(char* err, size_t errlen, std::string const& message)
{
    if (!err || errlen == 0)
        return;
    auto const n = std::min(message.size(), errlen - 1);
    std::memcpy(err, message.data(), n);
    err[n] = '\0';
}

std::string last_openssl_errors()
{
    std::string out;
    for (;;) {
        unsigned long code = ERR_get_error();
        if (code == 0)
            break;
        char buffer[256];
        ERR_error_string_n(code, buffer, sizeof(buffer));
        out += buffer;
        out += "; ";
    }
    return out;
}

// 证书 DER -> PEM 文本（含 BEGIN/END 与换行）。label 参数与 PEM 头约定保留（统一用 CERTIFICATE）。
std::string der_to_pem(uint8_t const* der_bytes, size_t len, char const*)
{
    unsigned char const* der = der_bytes;
    BIO* bio = BIO_new(BIO_s_mem());
    if (!bio)
        return {};
    X509* x = d2i_X509(nullptr, &der, static_cast<long>(len));
    if (!x) {
        BIO_free(bio);
        return {};
    }
    PEM_write_bio_X509(bio, x);
    X509_free(x);
    char* data = nullptr;
    long outlen = BIO_get_mem_data(bio, &data);
    std::string pem(data, data + (outlen > 0 ? outlen : 0));
    BIO_free(bio);
    return pem;
}

int skf_sign(int type, unsigned char const* dgst, int dgst_len, unsigned char* sig,
             unsigned int* siglen, BIGNUM const*, BIGNUM const*, EC_KEY*)
{
    (void)type;
    std::fprintf(stderr, "skfbridge: sign called type=%d dgst_len=%d head=%02x%02x%02x%02x\n",
                 type, dgst_len,
                 dgst ? dgst[0] : 0, dgst ? dgst[1] : 0, dgst ? dgst[2] : 0, dgst ? dgst[3] : 0);
    if (!g_container || !g_api.ECCSignData || !sig || !siglen)
        return 0;
    // SM2 的 e 就是 32 字节摘要（OpenSSL 已算好 Z||M 的 SM3）。
    int use_len = dgst_len > 32 ? 32 : dgst_len;
    std::vector<uint8_t> padded(32, 0);
    std::memcpy(padded.data(), dgst, static_cast<size_t>(use_len));

    ECCSIGNATUREBLOB blob {};
    ULONG rc = g_api.ECCSignData(g_container, padded.data(), 32, &blob);
    if (rc != SAR_OK) {
        std::fprintf(stderr, "skfbridge: SKF_ECCSignData failed: %s (0x%08x)\n",
                     uk::sarDescribe(rc).c_str(), rc);
        return 0;
    }

    // ECCSIGNATUREBLOB 与 ECCPUBLICKEYBLOB 同款布局: r/s 各占 64 字节槽,
    // 256 位值在槽内右对齐 (GM/T 0017), 取槽尾 32 字节。
    constexpr size_t SIG_SLOT = ECC_MAX_XCOORDINATE_LEN;  // 64
    constexpr size_t SIG_OFF = SIG_SLOT - SM2_COORD;
    ECDSA_SIG* ec_sig = ECDSA_SIG_new();
    BIGNUM* r = BN_bin2bn(blob.r + SIG_OFF, SM2_COORD, nullptr);
    BIGNUM* s = BN_bin2bn(blob.s + SIG_OFF, SM2_COORD, nullptr);
    if (!ec_sig || !r || !s || ECDSA_SIG_set0(ec_sig, r, s) != 1) {
        BN_free(r);
        BN_free(s);
        ECDSA_SIG_free(ec_sig);
        return 0;
    }
    int der_len = i2d_ECDSA_SIG(ec_sig, &sig);  // 就地写进调用者的缓冲区
    ECDSA_SIG_free(ec_sig);
    if (der_len <= 0)
        return 0;
    *siglen = static_cast<unsigned int>(der_len);
    return 1;
}

// 公钥 blob（ECCPUBLICKEYBLOB: AlgID + X[64] + Y[64], SM2 的 32 字节坐标在各自槽内右对齐,
// 见 GM/T 0017）-> EVP_PKEY（SM2 曲线 EC 公钥 + SKF 签名方法）。
EVP_PKEY* make_skf_public_key(unsigned char const* pub_blob)
{
    EC_KEY* ec = EC_KEY_new_by_curve_name(NID_sm2);
    if (!ec)
        return nullptr;

    constexpr size_t SLOT = ECC_MAX_XCOORDINATE_LEN;  // 64
    constexpr size_t BLOB_HEADER = 4;                 // BitLen (ULONG)
    BIGNUM* x = BN_bin2bn(pub_blob + BLOB_HEADER + (SLOT - SM2_COORD), SM2_COORD, nullptr);
    BIGNUM* y = BN_bin2bn(pub_blob + BLOB_HEADER + SLOT + (SLOT - SM2_COORD), SM2_COORD, nullptr);
    int ok = x && y && EC_KEY_set_public_key_affine_coordinates(ec, x, y) == 1;
    BN_free(x);
    BN_free(y);
    if (!ok) {
        EC_KEY_free(ec);
        return nullptr;
    }

    // 占位私钥 d=1: OpenSSL 的 SM2 签名入口 (ossl_sm2_sign) 会校验私钥存在,
    // 否则直接 SM2_R_INVALID_PRIVATE_KEY。真签名被 EC_KEY_METHOD 重定向到 SKF
    // (ECDSA_do_sign → skf_sign), 占位值从不参与运算。
    BIGNUM* placeholder_d = BN_new();
    BN_one(placeholder_d);
    int priv_ok = EC_KEY_set_private_key(ec, placeholder_d) == 1;
    BN_free(placeholder_d);
    if (!priv_ok) {
        EC_KEY_free(ec);
        return nullptr;
    }

    // 把签名回调换成本桥的 SKF 转发。EC_KEY_METHOD 借助静态实例常驻。
    static EC_KEY_METHOD* method = nullptr;
    if (!method) {
        method = EC_KEY_METHOD_new(EC_KEY_OpenSSL());
        EC_KEY_METHOD_set_sign(method, skf_sign, nullptr, nullptr);
    }
    EC_KEY_set_method(ec, method);

    EVP_PKEY* pkey = EVP_PKEY_new();
    if (!pkey || EVP_PKEY_assign_EC_KEY(pkey, ec) != 1) {
        EC_KEY_free(ec);
        EVP_PKEY_free(pkey);
        return nullptr;
    }
    // 把 EC 密钥别名成 SM2 类型: NTLS 客户端按 pkeys[SSL_PKEY_SM2_SIGN] 存放
    // 签名/加密双证书, EC 类型的密钥不会落进那个槽位 (见 t1_lib.c 的
    // tls_choose_sigalg_ntls)。
    if (EVP_PKEY_set_alias_type(pkey, EVP_PKEY_SM2) != 1) {
        EVP_PKEY_free(pkey);
        return nullptr;
    }
    return pkey;
}

// NTLS 握手在服务端请求客户端证书时调用 (SSL_CTX_set_client_cert_cb)。交付签名证书
// 与 SKF 桥接签名私钥 —— CertificateVerify 的签名会在 token 内完成。
int skf_client_cert_cb(SSL* ssl, X509** x509, EVP_PKEY** pkey)
{
    (void)ssl;
    if (!g_leaf_x509 || !g_skf_pkey)
        return 0;
    X509* out_x = X509_dup(g_leaf_x509);
    EVP_PKEY* out_p = make_skf_public_key(g_pub_blob);
    if (!out_x || !out_p) {
        X509_free(out_x);
        EVP_PKEY_free(out_p);
        return 0;
    }
    *x509 = out_x;
    *pkey = out_p;
    return 1;
}

}  // namespace

extern "C" {

// 加载 SKF 库并打开到“容器就绪”状态。成功返回 0。
int skfbridge_configure(char const* lib_path, char const* store_dir, char const* device_name,
                        char const* app_name, char const* container_name, char const* pin,
                        char* err, size_t errlen)
{
    if (g_configured)
        return 0;
    std::string problem;
    auto fail = [&](std::string const& what) {
        problem = what;
        set_err(err, errlen, what);
        return -1;
    };

    std::string load_err;
    if (!uk::loadSkfApi(g_api, lib_path ? lib_path : "", "skf", load_err))
        return fail("SKF 库加载失败: " + load_err);

    // 软 Ukey 需要先指明数据目录，才能找到设备。
    if (store_dir && *store_dir && g_api.Soft_SetStoreDir) {
        if (g_api.Soft_SetStoreDir(store_dir) != SAR_OK)
            problem = "Soft_SetStoreDir 失败 (继续尝试)";
    }

    char name_buffer[4096];
    ULONG name_len = sizeof(name_buffer);
    if (device_name && *device_name) {
        name_len = static_cast<ULONG>(strlen(device_name));
        std::memcpy(name_buffer, device_name, name_len + 1);
    } else {
        name_len = sizeof(name_buffer);
        if (g_api.EnumDev(TRUE, name_buffer, &name_len) != SAR_OK)
            return fail("SKF_EnumDev 失败: 没有可用设备");
        name_len = static_cast<ULONG>(strlen(name_buffer));
    }
    DEVHANDLE device = nullptr;
    if (g_api.ConnectDev(name_buffer, &device) != SAR_OK)
        return fail("SKF_ConnectDev 失败");

    char app_buffer[4096];
    ULONG app_len = sizeof(app_buffer);
    HAPPLICATION application = nullptr;
    if (app_name && *app_name) {
        app_len = static_cast<ULONG>(strlen(app_name));
        std::memcpy(app_buffer, app_name, app_len + 1);
        if (g_api.OpenApplication(device, app_buffer, &application) != SAR_OK)
            return fail("SKF_OpenApplication 失败");
    } else {
        if (g_api.EnumApplication(device, app_buffer, &app_len) != SAR_OK || app_len == 0)
            return fail("SKF_EnumApplication 失败: 没有应用");
        app_len = static_cast<ULONG>(strlen(app_buffer));
        if (g_api.OpenApplication(device, app_buffer, &application) != SAR_OK)
            return fail("SKF_OpenApplication 失败");
    }

    // 签名前需要通过用户 PIN。已登录视为成功。
    if (pin && *pin && g_api.VerifyPIN) {
        ULONG retry = 0;
        ULONG rc = g_api.VerifyPIN(application, SKF_USER_PIN_TYPE, const_cast<LPSTR>(pin), &retry);
        if (rc != SAR_OK && rc != SAR_USER_ALREADY_LOGGED_IN)
            return fail("SKF_VerifyPIN 失败: " + uk::sarDescribe(rc));
        g_pin_verified = true;
    }

    g_application = application;

    char cont_buffer[4096];
    ULONG cont_len = sizeof(cont_buffer);
    if (container_name && *container_name) {
        cont_len = static_cast<ULONG>(strlen(container_name));
        std::memcpy(cont_buffer, container_name, cont_len + 1);
        if (g_api.OpenContainer(application, cont_buffer, &g_container) != SAR_OK)
            return fail("SKF_OpenContainer 失败");
    } else {
        if (g_api.EnumContainer(application, cont_buffer, &cont_len) != SAR_OK || cont_len == 0)
            return fail("SKF_EnumContainer 失败: 没有容器");
        cont_len = static_cast<ULONG>(strlen(cont_buffer));
        if (g_api.OpenContainer(application, cont_buffer, &g_container) != SAR_OK)
            return fail("SKF_OpenContainer 失败");
    }

    // 导出签名证书（双向认证时出示的那张）。
    // NB: 精简版 SKF 库可能缺这些符号（UK_BIND 只记录 missing 不失败），判空防呆，
    // 否则空指针调用直接段错误。
    if (!g_api.ExportCertificate)
        return fail("SKF_ExportCertificate 不可用 (库缺少该符号?)");
    ULONG cert_len = 0;
    if (g_api.ExportCertificate(g_container, TRUE, nullptr, &cert_len) != SAR_OK || cert_len == 0)
        return fail("SKF_ExportCertificate(签名) 失败: 无法取得长度");
    std::vector<uint8_t> der(cert_len);
    if (g_api.ExportCertificate(g_container, TRUE, der.data(), &cert_len) != SAR_OK)
        return fail("SKF_ExportCertificate(签名) 失败");
    g_chain_pem = der_to_pem(der.data(), der.size(), "CERTIFICATE");
    if (g_chain_pem.empty())
        return fail("证书 DER -> PEM 失败");

    // 导出加密证书：TLCP 双向认证的 enc 口必须用容器里真正的加密证书
    // （Tongsuo 的 SSL_CTX_use_enc_certificate 会校验其密钥用法，放 CA 证书会静默失败
    // 导致客户端回空 Certificate 链）。
    ULONG enc_len = 0;
    if (g_api.ExportCertificate(g_container, FALSE, nullptr, &enc_len) == SAR_OK && enc_len > 0) {
        std::vector<uint8_t> enc_der(enc_len);
        if (g_api.ExportCertificate(g_container, FALSE, enc_der.data(), &enc_len) == SAR_OK)
            g_enc_pem = der_to_pem(enc_der.data(), enc_der.size(), "CERTIFICATE");
    }

    g_pub_blob_len = sizeof(g_pub_blob);
    if (!g_api.ExportPublicKey)
        return fail("SKF_ExportPublicKey 不可用 (库缺少该符号?)");
    if (g_api.ExportPublicKey(g_container, TRUE, g_pub_blob, &g_pub_blob_len) != SAR_OK)
        return fail("SKF_ExportPublicKey(签名) 失败");

    (void)problem;
    g_configured = true;
    return 0;
}

// 把“签名证书链 + SKF 签名私钥(桥接)”挂到 SSL_CTX。成功返回 0。
int skfbridge_attach_ssl(void* ssl_ctx_void, char* err, size_t errlen)
{
    SSL_CTX* ctx = static_cast<SSL_CTX*>(ssl_ctx_void);
    if (!ctx)
        return -1;
    if (!g_configured) {
        set_err(err, errlen, "skfbridge 未配置 (缺少 LADYBIRD_SKF_LIBRARY?)");
        return -1;
    }
    if (g_attached_failed) {
        set_err(err, errlen, "skfbridge 此前挂载失败 (见日志)");
        return -1;
    }

    // ECCPUBLICKEYBLOB = AlgID(4) + XCoordinate[64] + YCoordinate[64]; 实际坐标各取前 32 字节
    if (g_pub_blob_len == 0) {
        g_attached_failed = true;
        set_err(err, errlen, "没有已导出的签名公钥");
        return -1;
    }

    EVP_PKEY* pkey = make_skf_public_key(g_pub_blob);
    if (!pkey) {
        g_attached_failed = true;
        set_err(err, errlen, "构造 SKF 桥接公钥失败");
        return -1;
    }

    BIO* bio = BIO_new_mem_buf(g_chain_pem.data(), static_cast<int>(g_chain_pem.size()));
    X509* leaf = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr);
    bool ok = leaf != nullptr;
    if (ok)
        ok = SSL_CTX_use_certificate(ctx, leaf) == 1;
    if (ok)
        ok = SSL_CTX_use_PrivateKey(ctx, pkey) == 1;
    if (ok)
        ok = SSL_CTX_check_private_key(ctx) == 1;
    X509_free(leaf);
    EVP_PKEY_free(pkey);
    BIO_free(bio);
    if (!ok) {
        g_attached_failed = true;
        std::string what = "SSL_CTX 挂载客户端证书失败: " + last_openssl_errors();
        set_err(err, errlen, what);
        return -1;
    }

    // NTLS 客户端的 CertificateRequest 处理只认 client_cert_cb —— 没有它就会发空证书链。
    // 保存证书/密钥并在回调里逐连接交付 (回调拿走所有权)。
    X509_free(g_leaf_x509);
    g_leaf_x509 = X509_dup(leaf);
    EVP_PKEY_free(g_skf_pkey);
    g_skf_pkey = make_skf_public_key(g_pub_blob);
    SSL_CTX_set_client_cert_cb(ctx, skf_client_cert_cb);

    // GmSSL 的 TLCP 校验要求客户端链自带签发 CA (直到根): [sign, enc, CA...]。
    // Tongsuo 组链时故意不含根, 所以从 LADYBIRD_SKF_CA_FILE (PEM) 追加签发链。
    {
        char const* ca_file = getenv("LADYBIRD_SKF_CA_FILE");
        if (ca_file && *ca_file) {
            BIO* ca_bio = BIO_new_file(ca_file, "r");
            if (ca_bio) {
                for (;;) {
                    X509* ca_x = PEM_read_bio_X509(ca_bio, nullptr, nullptr, nullptr);
                    if (!ca_x)
                        break;
                    if (SSL_CTX_add_extra_chain_cert(ctx, ca_x) != 1) {
                        // ctx 持有失败时自行释放
                        X509_free(ca_x);
                    }
                }
                BIO_free(ca_bio);
            }
        }
    }

    // NTLS(TLCP) 双向认证走国密双证书口：签名证书/私钥 + 加密证书分别设置。
    // Tongsuo 的符号直接取自进程内已加载的 libssl (RTLD_DEFAULT)。
    using UseCertFn = int (*)(SSL_CTX*, X509*);
    using UseKeyFn = int (*)(SSL_CTX*, EVP_PKEY*);
    auto sign_cert_fn = reinterpret_cast<UseCertFn>(dlsym(RTLD_DEFAULT, "SSL_CTX_use_sign_certificate"));
    auto enc_cert_fn = reinterpret_cast<UseCertFn>(dlsym(RTLD_DEFAULT, "SSL_CTX_use_enc_certificate"));
    auto sign_key_fn = reinterpret_cast<UseKeyFn>(dlsym(RTLD_DEFAULT, "SSL_CTX_use_sign_PrivateKey"));
    if (sign_cert_fn && sign_key_fn) {
        // 签名口: 已构造的桥接 EVP_PKEY (签名转 SKF)。
        EVP_PKEY* sign_pkey = make_skf_public_key(g_pub_blob);
        X509* sign_x = nullptr;
        {
            unsigned char const* der = nullptr;
            BIO* bio = BIO_new_mem_buf(g_chain_pem.data(), static_cast<int>(g_chain_pem.size()));
            if (bio) {
                sign_x = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr);
                BIO_free(bio);
            }
        }
        bool ntls_ok = sign_pkey && sign_x;
        if (ntls_ok) {
            ntls_ok = sign_cert_fn(ctx, sign_x) == 1 && sign_key_fn(ctx, sign_pkey) == 1;
        }
        X509_free(sign_x);
        EVP_PKEY_free(sign_pkey);
        if (!ntls_ok) {
            std::string what = "NTLS 签名口挂载失败: " + last_openssl_errors();
            set_err(err, errlen, what);
            return -1;
        }

        // 加密口放容器里真正的加密证书 (Tongsuo 会校验 enc 证书的密钥用法)。
        // 最终客户端链 = [签名证书, 加密证书, 签发CA...] —— GmSSL 的 x509_certs_verify
        // 逐级找签发者: sign 的签发者 CA 在链尾 (extra chain), enc 由同一 CA 签发,
        // 三张都能上溯到自签根, 校验通过。
        if (enc_cert_fn && !g_enc_pem.empty()) {
            BIO* enc_bio = BIO_new_mem_buf(g_enc_pem.data(), static_cast<int>(g_enc_pem.size()));
            if (enc_bio) {
                X509* enc_x = PEM_read_bio_X509(enc_bio, nullptr, nullptr, nullptr);
                BIO_free(enc_bio);
                if (enc_x) {
                    if (enc_cert_fn(ctx, enc_x) != 1)
                        fprintf(stderr, "skfbridge: enc 证书挂载失败: %s\n",
                                last_openssl_errors().c_str());
                    X509_free(enc_x);
                }
            }
        } else if (enc_cert_fn) {
            fprintf(stderr, "skfbridge: 容器没有加密证书, TLCP enc 口为空\n");
        }
    }
    return 0;
}

int skfbridge_configured()
{
    return g_configured ? 1 : 0;
}

// NTLS CertificateVerify 直签通道（见文件头注释）:
//   e = SM3( Z_A || transcript ), Z_A = SM3(ENTLa||ID||a||b||Gx||Gy||Px||Py)
// 签名用 SKF_ECCSignData(e)（输入就是摘要 e, GM/T 0016），输出 DER 编码 (r,s)。
// Tongsuo 的 tls_construct_cert_verify_ntls 用 dlsym 找到本符号后绕过 EVP 直调。
int skfbridge_sign_transcript(unsigned char const* data, size_t len,
                              unsigned char* sig, unsigned int* siglen)
{
    if (!g_configured || !data || !len || !sig || !siglen || !g_api.ECCSignData)
        return 0;

    // PIN 尚未验证时，先试 UI 提供的 PIN；还不行就标记 pin_needed 并放弃本次签名。
    if (!g_pin_verified && g_api.VerifyPIN && g_application) {
        if (!g_pending_pin.empty()) {
            ULONG retry = 0;
            ULONG rc = g_api.VerifyPIN(g_application, SKF_USER_PIN_TYPE,
                                       const_cast<LPSTR>(g_pending_pin.c_str()), &retry);
            if (rc == SAR_OK || rc == SAR_USER_ALREADY_LOGGED_IN) {
                g_pin_verified = true;
                g_pending_pin.clear();
            } else {
                g_pending_pin.clear();
            }
        }
    }
    if (!g_pin_verified)
        return 0;

    // SM2 曲线参数 + 基点（只用标准 sm2p256v1, 不依赖证书解析）。
    EC_KEY* ec = EC_KEY_new_by_curve_name(NID_sm2);
    if (!ec)
        return 0;
    EC_GROUP const* group = EC_KEY_get0_group(ec);
    EC_POINT const* G = group ? EC_GROUP_get0_generator(group) : nullptr;
    BIGNUM *pa = BN_new(), *pb = BN_new(), *pp = BN_new();
    BIGNUM *gx = BN_new(), *gy = BN_new(), *px = BN_new(), *py = BN_new();
    BN_CTX* bnctx = BN_CTX_new();
    bool ok = group && G && pa && pb && pp && gx && gy && px && py && bnctx
        && EC_GROUP_get_curve(group, pp, pa, pb, bnctx) == 1
        && EC_POINT_get_affine_coordinates(group, G, gx, gy, bnctx) == 1;

    // 公钥 P 来自 ECCPUBLICKEYBLOB: AlgID(4) + X[64] + Y[64], 坐标右对齐。
    constexpr size_t SLOT = ECC_MAX_XCOORDINATE_LEN;
    constexpr size_t OFF = SLOT - SM2_COORD;
    unsigned char abuf[32], bbuf[32], gxbuf[32], gybuf[32], pxbuf[32], pybuf[32];
    ok = ok
        && BN_bn2binpad(pa, abuf, SM2_COORD) == SM2_COORD
        && BN_bn2binpad(pb, bbuf, SM2_COORD) == SM2_COORD
        && BN_bn2binpad(gx, gxbuf, SM2_COORD) == SM2_COORD
        && BN_bn2binpad(gy, gybuf, SM2_COORD) == SM2_COORD
        && BN_bin2bn(g_pub_blob + 4 + OFF, SM2_COORD, px) != nullptr
        && BN_bin2bn(g_pub_blob + 4 + SLOT + OFF, SM2_COORD, py) != nullptr
        && BN_bn2binpad(px, pxbuf, SM2_COORD) == SM2_COORD
        && BN_bn2binpad(py, pybuf, SM2_COORD) == SM2_COORD
        && EC_KEY_set_public_key_affine_coordinates(ec, px, py) == 1;
    BN_free(pa); BN_free(pb); BN_free(pp);
    BN_free(gx); BN_free(gy); BN_free(px); BN_free(py);
    BN_CTX_free(bnctx);
    EC_KEY_free(ec);
    if (!ok)
        return 0;

    // Z_A
    char const* id = "1234567812345678";
    size_t idlen = std::strlen(id);
    std::vector<uint8_t> zin;
    zin.reserve(2 + idlen + 6 * SM2_COORD);
    zin.push_back(0x00);                                // ENTL 高字节
    zin.push_back(static_cast<unsigned char>(idlen * 8));
    zin.insert(zin.end(), id, id + idlen);
    for (unsigned char const* buf : { abuf, bbuf, gxbuf, gybuf, pxbuf, pybuf })
        zin.insert(zin.end(), buf, buf + SM2_COORD);

    EVP_MD const* sm3 = EVP_sm3();
    unsigned char z[32];
    unsigned int zlen = 0;
    if (!sm3
        || EVP_Digest(zin.data(), zin.size(), z, &zlen, sm3, nullptr) != 1
        || zlen != 32)
        return 0;

    // e = SM3(Z || transcript)
    EVP_MD_CTX* mctx = EVP_MD_CTX_new();
    unsigned char e[32];
    unsigned int elen = 0;
    ok = mctx != nullptr
        && EVP_DigestInit_ex(mctx, sm3, nullptr) == 1
        && EVP_DigestUpdate(mctx, z, zlen) == 1
        && EVP_DigestUpdate(mctx, data, len) == 1
        && EVP_DigestFinal_ex(mctx, e, &elen) == 1
        && elen == 32;
    EVP_MD_CTX_free(mctx);
    if (!ok)
        return 0;

    // SKF 签名（输入 = 摘要 e）, r/s 槽右对齐。
    ECCSIGNATUREBLOB blob {};
    ULONG rc = g_api.ECCSignData(g_container, e, elen, &blob);
    if (rc != SAR_OK) {
        std::fprintf(stderr, "skfbridge: SKF_ECCSignData failed: %s (0x%08x)\n",
                     uk::sarDescribe(rc).c_str(), rc);
        return 0;
    }
    ECDSA_SIG* esig = ECDSA_SIG_new();
    BIGNUM* r = BN_bin2bn(blob.r + OFF, SM2_COORD, nullptr);
    BIGNUM* sv = BN_bin2bn(blob.s + OFF, SM2_COORD, nullptr);
    ok = esig && r && sv && ECDSA_SIG_set0(esig, r, sv) == 1;
    if (!ok) {
        BN_free(r);
        BN_free(sv);
        ECDSA_SIG_free(esig);
        return 0;
    }
    unsigned char* outp = sig;
    int der_len = i2d_ECDSA_SIG(esig, &outp);
    ECDSA_SIG_free(esig);
    if (der_len <= 0)
        return 0;
    *siglen = static_cast<unsigned int>(der_len);
    return 1;
}

// UI 侧在站点触发签名失败后弹 PIN 框，把 PIN 交给桥；下一次签名前验证。0 = 成功。
int skfbridge_set_pin(char const* pin)
{
    if (!g_configured || !pin)
        return -1;
    g_pending_pin = pin;
    if (!g_pin_verified && g_api.VerifyPIN && g_application) {
        ULONG retry = 0;
        ULONG rc = g_api.VerifyPIN(g_application, SKF_USER_PIN_TYPE, const_cast<LPSTR>(pin), &retry);
        if (rc == SAR_OK || rc == SAR_USER_ALREADY_LOGGED_IN) {
            g_pin_verified = true;
            g_pending_pin.clear();
            return 0;
        }
        g_pending_pin.clear();
        return rc == (ULONG)-1 ? -1 : 1;  // 1 = PIN 错误，可重试
    }
    return 0;
}

// 配置完成但 PIN 还没验证时为 1：签名必然失败，UI 应先提示。
int skfbridge_pin_needed()
{
    return (g_configured && !g_pin_verified) ? 1 : 0;
}

// 探活（GM/T 0016 健康检查）：加载库 -> 枚举设备 -> 连接 -> 取设备状态 -> 断开。
// 返回 0 = 可用；-1 = 不可用，err 里是原因。不动已配置的全局状态。
int skfbridge_probe(char const* lib_path, char* err, size_t errlen)
{
    std::string problem;
    auto fail = [&](std::string const& what) {
        problem = what;
        return -1;
    };
    uk::SkfApi api;
    std::string load_err;
    if (!uk::loadSkfApi(api, lib_path ? lib_path : "", "skf", load_err))
        return fail("加载失败: " + load_err);

    char name_buffer[4096];
    ULONG name_len = sizeof(name_buffer);
    if (!api.EnumDev || api.EnumDev(TRUE, name_buffer, &name_len) != SAR_OK || name_len == 0)
        return fail("SKF_EnumDev 失败: 没有可用设备");
    name_len = static_cast<ULONG>(strnlen(name_buffer, sizeof(name_buffer)));

    DEVHANDLE device = nullptr;
    if (!api.ConnectDev || api.ConnectDev(name_buffer, &device) != SAR_OK || !device)
        return fail("SKF_ConnectDev 失败: 无法连接设备");

    int result = 0;
    if (api.GetDevState) {
        ULONG state = 0;
        if (api.GetDevState(name_buffer, &state) != SAR_OK)
            result = fail("SKF_GetDevState 失败");
    }
    if (result == 0 && api.DisConnectDev)
        api.DisConnectDev(device);
    (void)problem;
    if (err && errlen) {
        std::strncpy(err, problem.c_str(), errlen - 1);
        err[errlen - 1] = '\0';
    }
    return result;
}

}  // extern "C"

#ifdef SKF_STANDALONE
// 独立自检: 不依赖 Ladybird —— 直接走配置 -> 证书导出 -> 对内存 SSL_CTX 挂载。
//   ./skfbridge_selftest <skf.so> [store_dir] [pin] [app] [container]
#include <openssl/ssl.h>
#include <dlfcn.h>
int main(int argc, char** argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <skf.so> [store_dir] [pin] [app] [container]\n", argv[0]);
        return 2;
    }
    char err[ERR_BUFSZ] = {0};
    char const* store = argc > 2 ? argv[2] : "";
    char const* pin = argc > 3 ? argv[3] : "";
    char const* app = argc > 4 ? argv[4] : "";
    char const* cont = argc > 5 ? argv[5] : "";
    if (skfbridge_configure(argv[1], store, "", app, cont, pin, err, sizeof(err)) != 0) {
        std::fprintf(stderr, "configure: %s\n", err);
        return 1;
    }
    std::printf("configure ok\n");
    SSL_CTX* ctx = SSL_CTX_new(TLS_client_method());
    if (skfbridge_attach_ssl(ctx, err, sizeof(err)) != 0) {
        std::fprintf(stderr, "attach: %s\n", err);
        return 1;
    }
    std::printf("attach ok\n");
    SSL_CTX_free(ctx);
    return 0;
}
#endif
