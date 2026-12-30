/* Probe Tongsuo NTLS behavior against servers, in two modes:
   mode n: NTLS_client_method + SSL_CTX_enable_ntls + SSL_OP_NO_TICKET  (our patch today)
   mode t: TLS_client_method  + SSL_CTX_enable_ntls + SSL_OP_NO_TICKET  (dual-stack style) */
#include <openssl/ssl.h>
#include <openssl/err.h>
#include <stdio.h>
#include <string.h>

static int attempt(const char *host, const char *port, int iterations, int dual)
{
    int failed = 0;
    for (int i = 1; i <= iterations; i++) {
        SSL_CTX *ctx = SSL_CTX_new(dual ? TLS_client_method() : NTLS_client_method());
        if (!ctx) { printf("[%2d] ctx failed\n", i); failed++; continue; }
        SSL_CTX_enable_ntls(ctx);
        SSL_CTX_set_options(ctx, SSL_OP_NO_TICKET);
        SSL *ssl = SSL_new(ctx);
        BIO *bio = BIO_new_connect(host);
        BIO_set_conn_port(bio, port);
        BIO_set_nbio(bio, 0);
        if (BIO_do_connect(bio) <= 0) {
            printf("[%2d] connect to %s failed\n", i, host);
            failed++;
        } else {
            SSL_set_bio(ssl, bio, bio);
        SSL_set_tlsext_host_name(ssl, host);
        SSL_set1_host(ssl, host);
            int rc = SSL_connect(ssl);
            if (rc == 1) {
                const char *v = SSL_get_version(ssl);
                const SSL_CIPHER *c = SSL_get_current_cipher(ssl);
                char name[128] = "?";
                if (c) snprintf(name, sizeof(name), "%s", SSL_CIPHER_get_name(c));
                printf("[%2d] %s OK  version=%s cipher=%s\n", i, host, v, name);
            } else {
                unsigned long e = ERR_get_error();
                char buf[256] = "";
                ERR_error_string_n(e, buf, sizeof(buf));
                printf("[%2d] %s handshake failed: %s\n", i, host, buf);
                ERR_clear_error();
                failed++;
            }
        }
        SSL_free(ssl); /* ssl owns bio after SSL_set_bio; do not free it again */
        SSL_CTX_free(ctx);
    }
    return failed;
}

int main(int argc, char **argv)
{
    if (argc < 5) { printf("usage: probe <n|t> <host> <port> <iterations>\n"); return 2; }
    SSL_load_error_strings();
    OpenSSL_add_ssl_algorithms();
    printf("lib=%s mode=%c\n", OpenSSL_version(OPENSSL_VERSION), argv[1][0]);
    int bad = attempt(argv[2], argv[3], atoi(argv[4]), argv[1][0] == 't');
    printf("== %d failed\n", bad);
    return bad != 0;
}
