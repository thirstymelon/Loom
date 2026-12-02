#include "loom_runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dlfcn.h>
#include <sys/socket.h>

/* Dynamic OpenSSL function pointers */
typedef const void* (*fn_TLS_client_method)(void);
typedef const void* (*fn_TLS_server_method)(void);
typedef void* (*fn_SSL_CTX_new)(const void*);
typedef void (*fn_SSL_CTX_free)(void*);
typedef int (*fn_SSL_CTX_set_default_verify_paths)(void*);
typedef int (*fn_SSL_CTX_load_verify_locations)(void*, const char*, const char*);
typedef int (*fn_SSL_CTX_use_certificate_file)(void*, const char*, int);
typedef int (*fn_SSL_CTX_use_PrivateKey_file)(void*, const char*, int);
typedef int (*fn_SSL_CTX_check_private_key)(const void*);
typedef void (*fn_SSL_CTX_set_verify)(void*, int, void*);
typedef void (*fn_SSL_CTX_set_verify_depth)(void*, int);
typedef void* (*fn_SSL_new)(void*);
typedef void (*fn_SSL_free)(void*);
typedef int (*fn_SSL_set_fd)(void*, int);
typedef int (*fn_SSL_set1_host)(void*, const char*);
typedef long (*fn_SSL_ctrl)(void*, int, long, void*);
typedef int (*fn_SSL_connect)(void*);
typedef int (*fn_SSL_accept)(void*);
typedef int (*fn_SSL_write)(void*, const void*, int);
typedef int (*fn_SSL_read)(void*, void*, int);
typedef int (*fn_SSL_shutdown)(void*);
typedef int (*fn_SSL_set_alpn_protos)(void*, const unsigned char*, unsigned int);
typedef void (*fn_SSL_get0_alpn_selected)(const void*, const unsigned char**, unsigned int*);

typedef void* (*fn_EVP_CIPHER_CTX_new)(void);
typedef void (*fn_EVP_CIPHER_CTX_free)(void*);
typedef const void* (*fn_EVP_aes_128_gcm)(void);
typedef const void* (*fn_EVP_aes_128_ecb)(void);
typedef const void* (*fn_EVP_sha256)(void);
typedef int (*fn_EVP_EncryptInit_ex)(void*, const void*, void*, const unsigned char*, const unsigned char*);
typedef int (*fn_EVP_EncryptUpdate)(void*, unsigned char*, int*, const unsigned char*, int);
typedef int (*fn_EVP_EncryptFinal_ex)(void*, unsigned char*, int*);
typedef int (*fn_EVP_DecryptInit_ex)(void*, const void*, void*, const unsigned char*, const unsigned char*);
typedef int (*fn_EVP_DecryptUpdate)(void*, unsigned char*, int*, const unsigned char*, int);
typedef int (*fn_EVP_DecryptFinal_ex)(void*, unsigned char*, int*);
typedef int (*fn_EVP_CIPHER_CTX_ctrl)(void*, int, int, void*);
typedef unsigned char* (*fn_HMAC)(const void*, const void*, int, const unsigned char*, size_t, unsigned char*, unsigned int*);
typedef const void* (*fn_EVP_sha512)(void);
typedef int (*fn_EVP_Digest)(const void*, size_t, unsigned char*, unsigned int*, const void*, void*);

typedef struct {
    void* ssl_lib;
    void* crypto_lib;
    fn_TLS_client_method TLS_client_method;
    fn_TLS_server_method TLS_server_method;
    fn_SSL_CTX_new SSL_CTX_new;
    fn_SSL_CTX_free SSL_CTX_free;
    fn_SSL_CTX_set_default_verify_paths SSL_CTX_set_default_verify_paths;
    fn_SSL_CTX_load_verify_locations SSL_CTX_load_verify_locations;
    fn_SSL_CTX_use_certificate_file SSL_CTX_use_certificate_file;
    fn_SSL_CTX_use_PrivateKey_file SSL_CTX_use_PrivateKey_file;
    fn_SSL_CTX_check_private_key SSL_CTX_check_private_key;
    fn_SSL_CTX_set_verify SSL_CTX_set_verify;
    fn_SSL_CTX_set_verify_depth SSL_CTX_set_verify_depth;
    fn_SSL_new SSL_new;
    fn_SSL_free SSL_free;
    fn_SSL_set_fd SSL_set_fd;
    fn_SSL_set1_host SSL_set1_host;
    fn_SSL_ctrl SSL_ctrl;
    fn_SSL_connect SSL_connect;
    fn_SSL_accept SSL_accept;
    fn_SSL_write SSL_write;
    fn_SSL_read SSL_read;
    fn_SSL_shutdown SSL_shutdown;
    fn_SSL_set_alpn_protos SSL_set_alpn_protos;
    fn_SSL_get0_alpn_selected SSL_get0_alpn_selected;

    fn_EVP_CIPHER_CTX_new EVP_CIPHER_CTX_new;
    fn_EVP_CIPHER_CTX_free EVP_CIPHER_CTX_free;
    fn_EVP_aes_128_gcm EVP_aes_128_gcm;
    fn_EVP_aes_128_ecb EVP_aes_128_ecb;
    fn_EVP_sha256 EVP_sha256;
    fn_EVP_sha512 EVP_sha512;
    fn_EVP_Digest EVP_Digest;
    fn_EVP_EncryptInit_ex EVP_EncryptInit_ex;
    fn_EVP_EncryptUpdate EVP_EncryptUpdate;
    fn_EVP_EncryptFinal_ex EVP_EncryptFinal_ex;
    fn_EVP_DecryptInit_ex EVP_DecryptInit_ex;
    fn_EVP_DecryptUpdate EVP_DecryptUpdate;
    fn_EVP_DecryptFinal_ex EVP_DecryptFinal_ex;
    fn_EVP_CIPHER_CTX_ctrl EVP_CIPHER_CTX_ctrl;
    fn_HMAC HMAC;

    int initialized;
} OpenSSLDispatch;

static OpenSSLDispatch g_openssl = {0};

static int init_openssl(void) {
    if (g_openssl.initialized) return g_openssl.ssl_lib != NULL;

    const char* ssl_paths[] = {
        "/opt/homebrew/lib/libssl.dylib",
        "/usr/local/lib/libssl.dylib",
        "libssl.dylib",
        "libssl.so.3",
        "libssl.so",
        NULL
    };
    const char* crypto_paths[] = {
        "/opt/homebrew/lib/libcrypto.dylib",
        "/usr/local/lib/libcrypto.dylib",
        "libcrypto.dylib",
        "libcrypto.so.3",
        "libcrypto.so",
        NULL
    };

    void* ssl = NULL;
    for (int i = 0; ssl_paths[i]; ++i) {
        ssl = dlopen(ssl_paths[i], RTLD_LAZY | RTLD_GLOBAL);
        if (ssl) break;
    }
    void* crypto = NULL;
    for (int i = 0; crypto_paths[i]; ++i) {
        crypto = dlopen(crypto_paths[i], RTLD_LAZY | RTLD_GLOBAL);
        if (crypto) break;
    }

    if (!ssl) {
        g_openssl.initialized = 1;
        return 0;
    }

    g_openssl.ssl_lib = ssl;
    g_openssl.crypto_lib = crypto;
    g_openssl.TLS_client_method = (fn_TLS_client_method)dlsym(ssl, "TLS_client_method");
    g_openssl.TLS_server_method = (fn_TLS_server_method)dlsym(ssl, "TLS_server_method");
    g_openssl.SSL_CTX_new = (fn_SSL_CTX_new)dlsym(ssl, "SSL_CTX_new");
    g_openssl.SSL_CTX_free = (fn_SSL_CTX_free)dlsym(ssl, "SSL_CTX_free");
    g_openssl.SSL_CTX_set_default_verify_paths = (fn_SSL_CTX_set_default_verify_paths)dlsym(ssl, "SSL_CTX_set_default_verify_paths");
    g_openssl.SSL_CTX_load_verify_locations = (fn_SSL_CTX_load_verify_locations)dlsym(ssl, "SSL_CTX_load_verify_locations");
    g_openssl.SSL_CTX_use_certificate_file = (fn_SSL_CTX_use_certificate_file)dlsym(ssl, "SSL_CTX_use_certificate_file");
    g_openssl.SSL_CTX_use_PrivateKey_file = (fn_SSL_CTX_use_PrivateKey_file)dlsym(ssl, "SSL_CTX_use_PrivateKey_file");
    g_openssl.SSL_CTX_check_private_key = (fn_SSL_CTX_check_private_key)dlsym(ssl, "SSL_CTX_check_private_key");
    g_openssl.SSL_CTX_set_verify = (fn_SSL_CTX_set_verify)dlsym(ssl, "SSL_CTX_set_verify");
    g_openssl.SSL_CTX_set_verify_depth = (fn_SSL_CTX_set_verify_depth)dlsym(ssl, "SSL_CTX_set_verify_depth");
    g_openssl.SSL_new = (fn_SSL_new)dlsym(ssl, "SSL_new");
    g_openssl.SSL_free = (fn_SSL_free)dlsym(ssl, "SSL_free");
    g_openssl.SSL_set_fd = (fn_SSL_set_fd)dlsym(ssl, "SSL_set_fd");
    g_openssl.SSL_set1_host = (fn_SSL_set1_host)dlsym(ssl, "SSL_set1_host");
    g_openssl.SSL_ctrl = (fn_SSL_ctrl)dlsym(ssl, "SSL_ctrl");
    g_openssl.SSL_connect = (fn_SSL_connect)dlsym(ssl, "SSL_connect");
    g_openssl.SSL_accept = (fn_SSL_accept)dlsym(ssl, "SSL_accept");
    g_openssl.SSL_write = (fn_SSL_write)dlsym(ssl, "SSL_write");
    g_openssl.SSL_read = (fn_SSL_read)dlsym(ssl, "SSL_read");
    g_openssl.SSL_shutdown = (fn_SSL_shutdown)dlsym(ssl, "SSL_shutdown");
    g_openssl.SSL_set_alpn_protos = (fn_SSL_set_alpn_protos)dlsym(ssl, "SSL_set_alpn_protos");
    g_openssl.SSL_get0_alpn_selected = (fn_SSL_get0_alpn_selected)dlsym(ssl, "SSL_get0_alpn_selected");

    if (crypto) {
        g_openssl.EVP_CIPHER_CTX_new = (fn_EVP_CIPHER_CTX_new)dlsym(crypto, "EVP_CIPHER_CTX_new");
        g_openssl.EVP_CIPHER_CTX_free = (fn_EVP_CIPHER_CTX_free)dlsym(crypto, "EVP_CIPHER_CTX_free");
        g_openssl.EVP_aes_128_gcm = (fn_EVP_aes_128_gcm)dlsym(crypto, "EVP_aes_128_gcm");
        g_openssl.EVP_aes_128_ecb = (fn_EVP_aes_128_ecb)dlsym(crypto, "EVP_aes_128_ecb");
        g_openssl.EVP_sha256 = (fn_EVP_sha256)dlsym(crypto, "EVP_sha256");
        g_openssl.EVP_EncryptInit_ex = (fn_EVP_EncryptInit_ex)dlsym(crypto, "EVP_EncryptInit_ex");
        g_openssl.EVP_EncryptUpdate = (fn_EVP_EncryptUpdate)dlsym(crypto, "EVP_EncryptUpdate");
        g_openssl.EVP_EncryptFinal_ex = (fn_EVP_EncryptFinal_ex)dlsym(crypto, "EVP_EncryptFinal_ex");
        g_openssl.EVP_DecryptInit_ex = (fn_EVP_DecryptInit_ex)dlsym(crypto, "EVP_DecryptInit_ex");
        g_openssl.EVP_DecryptUpdate = (fn_EVP_DecryptUpdate)dlsym(crypto, "EVP_DecryptUpdate");
        g_openssl.EVP_DecryptFinal_ex = (fn_EVP_DecryptFinal_ex)dlsym(crypto, "EVP_DecryptFinal_ex");
        g_openssl.EVP_CIPHER_CTX_ctrl = (fn_EVP_CIPHER_CTX_ctrl)dlsym(crypto, "EVP_CIPHER_CTX_ctrl");
        g_openssl.HMAC = (fn_HMAC)dlsym(crypto, "HMAC");
        g_openssl.EVP_sha512 = (fn_EVP_sha512)dlsym(crypto, "EVP_sha512");
        g_openssl.EVP_Digest = (fn_EVP_Digest)dlsym(crypto, "EVP_Digest");
    }

    g_openssl.initialized = 1;
    return g_openssl.TLS_client_method && g_openssl.SSL_CTX_new && g_openssl.SSL_new;
}

typedef struct {
    void* ctx;
    void* ssl;
    int fd;
    char* host;
} LoomTlsSession;

int64_t loom_tls_client_new(const char* host, const char* ca_path) {
    if (!init_openssl()) {
        return -1;
    }

    void* ctx = g_openssl.SSL_CTX_new(g_openssl.TLS_client_method());
    if (!ctx) return -1;

    if (ca_path && *ca_path) {
        if (g_openssl.SSL_CTX_load_verify_locations) {
            g_openssl.SSL_CTX_load_verify_locations(ctx, ca_path, NULL);
        }
    } else {
        if (g_openssl.SSL_CTX_set_default_verify_paths) {
            g_openssl.SSL_CTX_set_default_verify_paths(ctx);
        }
    }

    void* ssl = g_openssl.SSL_new(ctx);
    if (!ssl) {
        g_openssl.SSL_CTX_free(ctx);
        return -1;
    }

    if (host && *host) {
        if (g_openssl.SSL_set1_host) {
            g_openssl.SSL_set1_host(ssl, host);
        }
        if (g_openssl.SSL_ctrl) {
            /* SSL_CTRL_SET_TLSEXT_HOSTNAME = 55, TLSEXT_NAMETYPE_host_name = 0 */
            g_openssl.SSL_ctrl(ssl, 55, 0, (void*)host);
        }
    }

    LoomTlsSession* sess = (LoomTlsSession*)malloc(sizeof(LoomTlsSession));
    if (!sess) {
        g_openssl.SSL_free(ssl);
        g_openssl.SSL_CTX_free(ctx);
        return -1;
    }

    sess->ctx = ctx;
    sess->ssl = ssl;
    sess->fd = -1;
    sess->host = host ? strdup(host) : NULL;

    return (int64_t)(intptr_t)sess;
}

int32_t loom_tls_connect(int64_t handle, int32_t fd) {
    if (handle <= 0) return -1;
    LoomTlsSession* sess = (LoomTlsSession*)(intptr_t)handle;
    sess->fd = fd;

    if (!g_openssl.SSL_set_fd(sess->ssl, fd)) {
        return -1;
    }

    int res = g_openssl.SSL_connect(sess->ssl);
    return res == 1 ? 0 : -1;
}

int64_t loom_tls_send(int64_t handle, const char* data, int64_t len) {
    if (handle <= 0 || !data || len < 0) return -1;
    LoomTlsSession* sess = (LoomTlsSession*)(intptr_t)handle;
    int written = g_openssl.SSL_write(sess->ssl, data, (int)len);
    return (int64_t)written;
}

int64_t loom_tls_receive(int64_t handle, char* buf, int64_t capacity) {
    if (handle <= 0 || !buf || capacity <= 0) return -1;
    LoomTlsSession* sess = (LoomTlsSession*)(intptr_t)handle;
    int read_bytes = g_openssl.SSL_read(sess->ssl, buf, (int)capacity);
    return (int64_t)read_bytes;
}

int32_t loom_tls_close(int64_t handle) {
    if (handle <= 0) return -1;
    LoomTlsSession* sess = (LoomTlsSession*)(intptr_t)handle;
    if (sess->ssl) {
        if (g_openssl.SSL_shutdown) g_openssl.SSL_shutdown(sess->ssl);
        if (g_openssl.SSL_free) g_openssl.SSL_free(sess->ssl);
    }
    if (sess->ctx && g_openssl.SSL_CTX_free) {
        g_openssl.SSL_CTX_free(sess->ctx);
    }
    if (sess->host) free(sess->host);
    free(sess);
    return 0;
}

int32_t loom_tls_set_alpn(int64_t handle, const char* alpn_str) {
    if (handle <= 0 || !alpn_str || !init_openssl() || !g_openssl.SSL_set_alpn_protos) return -1;
    LoomTlsSession* sess = (LoomTlsSession*)(intptr_t)handle;
    unsigned char wire[256];
    size_t wire_len = 0;
    const char* p = alpn_str;
    while (*p && wire_len < 250) {
        const char* next = strchr(p, ',');
        size_t len = next ? (size_t)(next - p) : strlen(p);
        if (len > 0 && len <= 255 && wire_len + 1 + len <= sizeof(wire)) {
            wire[wire_len++] = (unsigned char)len;
            memcpy(&wire[wire_len], p, len);
            wire_len += len;
        }
        if (!next) break;
        p = next + 1;
    }
    if (wire_len == 0) return -1;
    return g_openssl.SSL_set_alpn_protos(sess->ssl, wire, (unsigned int)wire_len) == 0 ? 0 : -1;
}

int64_t loom_tls_get_alpn(int64_t handle, char* out_buf, int64_t capacity) {
    if (handle <= 0 || !out_buf || capacity <= 0 || !init_openssl() || !g_openssl.SSL_get0_alpn_selected) return -1;
    LoomTlsSession* sess = (LoomTlsSession*)(intptr_t)handle;
    const unsigned char* proto = NULL;
    unsigned int proto_len = 0;
    g_openssl.SSL_get0_alpn_selected(sess->ssl, &proto, &proto_len);
    if (!proto || proto_len == 0) {
        out_buf[0] = '\0';
        return 0;
    }
    size_t copy_len = proto_len < (size_t)capacity - 1 ? proto_len : (size_t)capacity - 1;
    memcpy(out_buf, proto, copy_len);
    out_buf[copy_len] = '\0';
    return (int64_t)copy_len;
}

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int hex_to_bytes(const char* hex, unsigned char* out, size_t max_out) {
    if (!hex) return 0;
    size_t len = strlen(hex);
    if (len % 2 != 0 || len / 2 > max_out) return 0;
    for (size_t i = 0; i < len / 2; ++i) {
        int hi = hex_val(hex[2 * i]);
        int lo = hex_val(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) return 0;
        out[i] = (unsigned char)((hi << 4) | lo);
    }
    return (int)(len / 2);
}

static void bytes_to_hex(const unsigned char* in, size_t len, char* out) {
    static const char hex_digits[] = "0123456789abcdef";
    for (size_t i = 0; i < len; ++i) {
        out[2 * i] = hex_digits[(in[i] >> 4) & 0x0f];
        out[2 * i + 1] = hex_digits[in[i] & 0x0f];
    }
    out[2 * len] = '\0';
}

static void hkdf_extract(const unsigned char* salt, size_t salt_len, const unsigned char* ikm, size_t ikm_len, unsigned char* prk) {
    unsigned int out_len = 32;
    g_openssl.HMAC(g_openssl.EVP_sha256(), salt, (int)salt_len, ikm, ikm_len, prk, &out_len);
}

static void hkdf_expand_label(const unsigned char* secret, const char* label, size_t out_len, unsigned char* out) {
    unsigned char info[64];
    info[0] = (unsigned char)((out_len >> 8) & 0xff);
    info[1] = (unsigned char)(out_len & 0xff);
    size_t label_len = strlen(label);
    size_t full_label_len = 6 + label_len;
    info[2] = (unsigned char)full_label_len;
    memcpy(&info[3], "tls13 ", 6);
    memcpy(&info[9], label, label_len);
    info[9 + label_len] = 0x00;
    size_t info_len = 10 + label_len;

    unsigned char t[64];
    unsigned char block[128];
    memcpy(block, info, info_len);
    block[info_len] = 0x01;
    unsigned int hmac_len = 32;
    g_openssl.HMAC(g_openssl.EVP_sha256(), secret, 32, block, info_len + 1, t, &hmac_len);
    memcpy(out, t, out_len);
}

static const unsigned char g_quic_v1_salt[20] = {
    0x38, 0x7b, 0x77, 0x11, 0xe7, 0x69, 0x67, 0x07, 0x9a, 0x02,
    0x69, 0xf5, 0x4f, 0x0f, 0x00, 0xf0, 0xe2, 0x77, 0x4e, 0xeb
};

int32_t loom_quic_initial_keys(const char* dcid_hex, char* out_buf, int64_t capacity) {
    if (!init_openssl() || !g_openssl.HMAC || !g_openssl.EVP_sha256) return -1;
    unsigned char dcid[32];
    int dcid_len = hex_to_bytes(dcid_hex, dcid, sizeof(dcid));
    if (dcid_len <= 0) return -1;

    unsigned char initial_secret[32];
    hkdf_extract(g_quic_v1_salt, 20, dcid, (size_t)dcid_len, initial_secret);

    unsigned char client_secret[32];
    hkdf_expand_label(initial_secret, "client in", 32, client_secret);

    unsigned char client_key[16];
    unsigned char client_iv[12];
    unsigned char client_hp[16];
    hkdf_expand_label(client_secret, "quic key", 16, client_key);
    hkdf_expand_label(client_secret, "quic iv", 12, client_iv);
    hkdf_expand_label(client_secret, "quic hp", 16, client_hp);

    char key_hex[33], iv_hex[25], hp_hex[33];
    bytes_to_hex(client_key, 16, key_hex);
    bytes_to_hex(client_iv, 12, iv_hex);
    bytes_to_hex(client_hp, 16, hp_hex);
    snprintf(out_buf, (size_t)capacity, "%s:%s:%s", key_hex, iv_hex, hp_hex);
    return 0;
}

int32_t loom_quic_hp(const char* hp_hex, const char* sample_hex, char* out_mask_hex) {
    if (!init_openssl() || !g_openssl.EVP_CIPHER_CTX_new || !g_openssl.EVP_aes_128_ecb) return -1;
    unsigned char hp[16];
    unsigned char sample[16];
    if (hex_to_bytes(hp_hex, hp, 16) != 16 || hex_to_bytes(sample_hex, sample, 16) != 16) return -1;

    void* ctx = g_openssl.EVP_CIPHER_CTX_new();
    if (!ctx) return -1;
    g_openssl.EVP_EncryptInit_ex(ctx, g_openssl.EVP_aes_128_ecb(), NULL, hp, NULL);
    unsigned char mask[16];
    int out_len = 0;
    g_openssl.EVP_EncryptUpdate(ctx, mask, &out_len, sample, 16);
    g_openssl.EVP_CIPHER_CTX_free(ctx);

    bytes_to_hex(mask, 5, out_mask_hex);
    return 0;
}

int32_t loom_quic_encrypt(const char* key_hex, const char* iv_hex, uint64_t pkt_num, const char* ad_hex, const char* plain_hex, char* out_hex, int64_t max_out) {
    if (!init_openssl() || !g_openssl.EVP_CIPHER_CTX_new || !g_openssl.EVP_aes_128_gcm) return -1;
    unsigned char key[16], iv[12], nonce[12];
    if (hex_to_bytes(key_hex, key, 16) != 16 || hex_to_bytes(iv_hex, iv, 12) != 12) return -1;

    memcpy(nonce, iv, 12);
    for (int i = 0; i < 8; ++i) {
        nonce[11 - i] ^= (unsigned char)((pkt_num >> (i * 8)) & 0xff);
    }

    unsigned char ad[256];
    int ad_len = hex_to_bytes(ad_hex, ad, sizeof(ad));

    unsigned char plain[4096];
    int plain_len = hex_to_bytes(plain_hex, plain, sizeof(plain));

    void* ctx = g_openssl.EVP_CIPHER_CTX_new();
    if (!ctx) return -1;
    g_openssl.EVP_EncryptInit_ex(ctx, g_openssl.EVP_aes_128_gcm(), NULL, NULL, NULL);
    g_openssl.EVP_CIPHER_CTX_ctrl(ctx, 0x9, 12, NULL);
    g_openssl.EVP_EncryptInit_ex(ctx, NULL, NULL, key, nonce);

    int len = 0;
    if (ad_len > 0) {
        g_openssl.EVP_EncryptUpdate(ctx, NULL, &len, ad, ad_len);
    }
    unsigned char cipher[4096 + 16];
    int cipher_len = 0;
    if (plain_len > 0) {
        g_openssl.EVP_EncryptUpdate(ctx, cipher, &cipher_len, plain, plain_len);
    }
    int final_len = 0;
    g_openssl.EVP_EncryptFinal_ex(ctx, cipher + cipher_len, &final_len);
    cipher_len += final_len;

    unsigned char tag[16];
    g_openssl.EVP_CIPHER_CTX_ctrl(ctx, 0x10, 16, tag);
    g_openssl.EVP_CIPHER_CTX_free(ctx);

    memcpy(cipher + cipher_len, tag, 16);
    cipher_len += 16;

    if ((size_t)max_out < (size_t)(cipher_len * 2 + 1)) return -1;
    bytes_to_hex(cipher, (size_t)cipher_len, out_hex);
    return 0;
}

int32_t loom_quic_decrypt(const char* key_hex, const char* iv_hex, uint64_t pkt_num, const char* ad_hex, const char* cipher_hex, char* out_hex, int64_t max_out) {
    if (!init_openssl() || !g_openssl.EVP_CIPHER_CTX_new || !g_openssl.EVP_aes_128_gcm) return -1;
    unsigned char key[16], iv[12], nonce[12];
    if (hex_to_bytes(key_hex, key, 16) != 16 || hex_to_bytes(iv_hex, iv, 12) != 12) return -1;

    memcpy(nonce, iv, 12);
    for (int i = 0; i < 8; ++i) {
        nonce[11 - i] ^= (unsigned char)((pkt_num >> (i * 8)) & 0xff);
    }

    unsigned char ad[256];
    int ad_len = hex_to_bytes(ad_hex, ad, sizeof(ad));

    unsigned char cipher_and_tag[4096];
    int ct_len = hex_to_bytes(cipher_hex, cipher_and_tag, sizeof(cipher_and_tag));
    if (ct_len < 16) return -1;
    int cipher_len = ct_len - 16;
    unsigned char* tag = cipher_and_tag + cipher_len;

    void* ctx = g_openssl.EVP_CIPHER_CTX_new();
    if (!ctx) return -1;
    g_openssl.EVP_DecryptInit_ex(ctx, g_openssl.EVP_aes_128_gcm(), NULL, NULL, NULL);
    g_openssl.EVP_CIPHER_CTX_ctrl(ctx, 0x9, 12, NULL);
    g_openssl.EVP_DecryptInit_ex(ctx, NULL, NULL, key, nonce);

    int len = 0;
    if (ad_len > 0) {
        g_openssl.EVP_DecryptUpdate(ctx, NULL, &len, ad, ad_len);
    }
    unsigned char plain[4096];
    int plain_len = 0;
    if (cipher_len > 0) {
        g_openssl.EVP_DecryptUpdate(ctx, plain, &plain_len, cipher_and_tag, cipher_len);
    }
    g_openssl.EVP_CIPHER_CTX_ctrl(ctx, 0x11, 16, tag);
    int final_res = g_openssl.EVP_DecryptFinal_ex(ctx, plain + plain_len, &len);
    g_openssl.EVP_CIPHER_CTX_free(ctx);

    if (final_res <= 0) return -1;
    plain_len += len;

    if ((size_t)max_out < (size_t)(plain_len * 2 + 1)) return -1;
    bytes_to_hex(plain, (size_t)plain_len, out_hex);
    return 0;
}
#include "loom_runtime.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

/* Matches Net_Error enum in stdlib/Net.loom */
enum {
    LOOM_NET_ERR_IO = 1,
    LOOM_NET_ERR_CONNECTION_REFUSED = 2,
    LOOM_NET_ERR_TIMED_OUT = 3,
    LOOM_NET_ERR_ADDR_IN_USE = 4,
    LOOM_NET_ERR_WOULD_BLOCK = 5,
    LOOM_NET_ERR_HOST_NOT_FOUND = 6,
    LOOM_NET_ERR_BROKEN_PIPE = 7,
    LOOM_NET_ERR_TLS_HANDSHAKE = 8,
    LOOM_NET_ERR_INVALID_FD = 9,
    LOOM_NET_ERR_CLOSED = 10
};

static _Thread_local int32_t g_last_net_err = 0;
static _Thread_local char g_net_str_buf[4096];

static int32_t map_errno_to_net_error(int err) {
    switch (err) {
        case ECONNREFUSED: return LOOM_NET_ERR_CONNECTION_REFUSED;
        case ETIMEDOUT: return LOOM_NET_ERR_TIMED_OUT;
        case EADDRINUSE: return LOOM_NET_ERR_ADDR_IN_USE;
        case EAGAIN:
#if defined(EWOULDBLOCK) && EWOULDBLOCK != EAGAIN
        case EWOULDBLOCK:
#endif
            return LOOM_NET_ERR_WOULD_BLOCK;
        case EPIPE:
        case ECONNRESET:
            return LOOM_NET_ERR_BROKEN_PIPE;
        case EBADF:
        case ENOTSOCK:
            return LOOM_NET_ERR_INVALID_FD;
        case ENOTCONN:
            return LOOM_NET_ERR_CLOSED;
        case EHOSTUNREACH:
        case ENETUNREACH:
            return LOOM_NET_ERR_HOST_NOT_FOUND;
        default:
            return LOOM_NET_ERR_IO;
    }
}

int32_t loom_sock_last_error(void) {
    if (g_last_net_err != 0) return g_last_net_err;
    return map_errno_to_net_error(errno);
}

const char* loom_sock_resolve(const char* host) {
    g_last_net_err = 0;
    g_net_str_buf[0] = '\0';
    if (!host || !host[0]) {
        g_last_net_err = LOOM_NET_ERR_HOST_NOT_FOUND;
        return g_net_str_buf;
    }
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo* res = NULL;
    if (getaddrinfo(host, NULL, &hints, &res) != 0 || !res) {
        g_last_net_err = LOOM_NET_ERR_HOST_NOT_FOUND;
        return g_net_str_buf;
    }
    void* addr_ptr = NULL;
    if (res->ai_family == AF_INET) {
        addr_ptr = &((struct sockaddr_in*)res->ai_addr)->sin_addr;
    } else if (res->ai_family == AF_INET6) {
        addr_ptr = &((struct sockaddr_in6*)res->ai_addr)->sin6_addr;
    }
    if (!addr_ptr || !inet_ntop(res->ai_family, addr_ptr, g_net_str_buf, sizeof(g_net_str_buf))) {
        g_last_net_err = LOOM_NET_ERR_HOST_NOT_FOUND;
        g_net_str_buf[0] = '\0';
    }
    freeaddrinfo(res);
    return g_net_str_buf;
}

const char* loom_sock_resolve_all(const char* host) {
    g_last_net_err = 0;
    g_net_str_buf[0] = '\0';
    if (!host || !host[0]) {
        g_last_net_err = LOOM_NET_ERR_HOST_NOT_FOUND;
        return g_net_str_buf;
    }
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo* res = NULL;
    if (getaddrinfo(host, NULL, &hints, &res) != 0 || !res) {
        g_last_net_err = LOOM_NET_ERR_HOST_NOT_FOUND;
        return g_net_str_buf;
    }
    size_t used = 0;
    for (struct addrinfo* p = res; p != NULL; p = p->ai_next) {
        char tmp[INET6_ADDRSTRLEN];
        void* addr_ptr = NULL;
        if (p->ai_family == AF_INET) {
            addr_ptr = &((struct sockaddr_in*)p->ai_addr)->sin_addr;
        } else if (p->ai_family == AF_INET6) {
            addr_ptr = &((struct sockaddr_in6*)p->ai_addr)->sin6_addr;
        }
        if (addr_ptr && inet_ntop(p->ai_family, addr_ptr, tmp, sizeof(tmp))) {
            size_t len = strlen(tmp);
            if (used + len + 2 < sizeof(g_net_str_buf)) {
                if (used > 0) g_net_str_buf[used++] = '\n';
                memcpy(g_net_str_buf + used, tmp, len);
                used += len;
                g_net_str_buf[used] = '\0';
            }
        }
    }
    freeaddrinfo(res);
    if (used == 0) g_last_net_err = LOOM_NET_ERR_HOST_NOT_FOUND;
    return g_net_str_buf;
}

int32_t loom_sock_connect_timeout(const char* host, int32_t port, int32_t timeout_ms) {
    g_last_net_err = 0;
    if (!host || port <= 0 || port > 65535) {
        g_last_net_err = LOOM_NET_ERR_HOST_NOT_FOUND;
        return -1;
    }
    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);

    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo* res = NULL;
    if (getaddrinfo(host, port_str, &hints, &res) != 0 || !res) {
        g_last_net_err = LOOM_NET_ERR_HOST_NOT_FOUND;
        return -1;
    }

    int fd = -1;
    int last_err = ECONNREFUSED;
    for (struct addrinfo* p = res; p != NULL; p = p->ai_next) {
        fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd < 0) {
            last_err = errno;
            continue;
        }
        int flags = fcntl(fd, F_GETFL, 0);
        if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);

        int rc = connect(fd, p->ai_addr, p->ai_addrlen);
        if (rc == 0) {
            if (flags >= 0) fcntl(fd, F_SETFL, flags);
            freeaddrinfo(res);
            return fd;
        }
        if (errno == EINPROGRESS) {
            struct pollfd pfd;
            pfd.fd = fd;
            pfd.events = POLLOUT;
            pfd.revents = 0;
            int pr = poll(&pfd, 1, timeout_ms);
            if (pr > 0) {
                int so_err = 0;
                socklen_t slen = sizeof(so_err);
                if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &slen) == 0 && so_err == 0) {
                    if (flags >= 0) fcntl(fd, F_SETFL, flags);
                    freeaddrinfo(res);
                    return fd;
                }
                last_err = (so_err != 0) ? so_err : ECONNREFUSED;
            } else if (pr == 0) {
                last_err = ETIMEDOUT;
            } else {
                last_err = errno;
            }
        } else {
            last_err = errno;
        }
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    g_last_net_err = map_errno_to_net_error(last_err);
    return -1;
}

int32_t loom_sock_shutdown(int32_t fd, int32_t mode) {
    g_last_net_err = 0;
    if (fd < 0) {
        g_last_net_err = LOOM_NET_ERR_INVALID_FD;
        return -1;
    }
    int how = SHUT_RDWR;
    if (mode == 0) how = SHUT_RD;
    else if (mode == 1) how = SHUT_WR;
    if (shutdown(fd, how) != 0) {
        g_last_net_err = map_errno_to_net_error(errno);
        return -1;
    }
    return 0;
}

static int32_t set_sock_opt_bool(int32_t fd, int level, int optname, int32_t enable) {
    g_last_net_err = 0;
    if (fd < 0) {
        g_last_net_err = LOOM_NET_ERR_INVALID_FD;
        return -1;
    }
    int val = enable ? 1 : 0;
    if (setsockopt(fd, level, optname, &val, sizeof(val)) != 0) {
        g_last_net_err = map_errno_to_net_error(errno);
        return -1;
    }
    return 0;
}

int32_t loom_sock_set_nodelay(int32_t fd, int32_t enable) {
    return set_sock_opt_bool(fd, IPPROTO_TCP, TCP_NODELAY, enable);
}

int32_t loom_sock_set_keepalive(int32_t fd, int32_t enable) {
    return set_sock_opt_bool(fd, SOL_SOCKET, SO_KEEPALIVE, enable);
}

int32_t loom_sock_set_reuseaddr(int32_t fd, int32_t enable) {
    return set_sock_opt_bool(fd, SOL_SOCKET, SO_REUSEADDR, enable);
}

int32_t loom_sock_set_broadcast(int32_t fd, int32_t enable) {
    return set_sock_opt_bool(fd, SOL_SOCKET, SO_BROADCAST, enable);
}

static const char* format_sockaddr(const struct sockaddr_storage* ss) {
    char ip[INET6_ADDRSTRLEN];
    uint16_t port = 0;
    if (ss->ss_family == AF_INET) {
        const struct sockaddr_in* s4 = (const struct sockaddr_in*)ss;
        if (!inet_ntop(AF_INET, &s4->sin_addr, ip, sizeof(ip))) return "";
        port = ntohs(s4->sin_port);
        snprintf(g_net_str_buf, sizeof(g_net_str_buf), "%s:%u", ip, (unsigned)port);
    } else if (ss->ss_family == AF_INET6) {
        const struct sockaddr_in6* s6 = (const struct sockaddr_in6*)ss;
        if (!inet_ntop(AF_INET6, &s6->sin6_addr, ip, sizeof(ip))) return "";
        port = ntohs(s6->sin6_port);
        snprintf(g_net_str_buf, sizeof(g_net_str_buf), "[%s]:%u", ip, (unsigned)port);
    } else {
        g_net_str_buf[0] = '\0';
    }
    return g_net_str_buf;
}

const char* loom_sock_peer_addr(int32_t fd) {
    g_last_net_err = 0;
    g_net_str_buf[0] = '\0';
    if (fd < 0) {
        g_last_net_err = LOOM_NET_ERR_INVALID_FD;
        return g_net_str_buf;
    }
    struct sockaddr_storage ss;
    socklen_t len = sizeof(ss);
    if (getpeername(fd, (struct sockaddr*)&ss, &len) != 0) {
        g_last_net_err = map_errno_to_net_error(errno);
        return g_net_str_buf;
    }
    return format_sockaddr(&ss);
}

const char* loom_sock_local_addr(int32_t fd) {
    g_last_net_err = 0;
    g_net_str_buf[0] = '\0';
    if (fd < 0) {
        g_last_net_err = LOOM_NET_ERR_INVALID_FD;
        return g_net_str_buf;
    }
    struct sockaddr_storage ss;
    socklen_t len = sizeof(ss);
    if (getsockname(fd, (struct sockaddr*)&ss, &len) != 0) {
        g_last_net_err = map_errno_to_net_error(errno);
        return g_net_str_buf;
    }
    return format_sockaddr(&ss);
}

#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
#include <sys/event.h>
#define LOOM_USE_KQUEUE 1
#elif defined(__linux__)
#include <sys/epoll.h>
#define LOOM_USE_EPOLL 1
#endif
#include <sys/un.h>
#include <sys/uio.h>

#define LOOM_POLLER_INIT_CAP 1024

typedef struct {
    int32_t reactor_fd;
    int32_t* ready_fds;
    uint32_t* ready_events;
    int32_t ready_cap;
    int32_t ready_count;
} LoomPoller;

void* loom_sock_poller_new(void) {
    LoomPoller* p = (LoomPoller*)calloc(1, sizeof(LoomPoller));
    if (!p) return NULL;
#if defined(LOOM_USE_KQUEUE)
    p->reactor_fd = kqueue();
#elif defined(LOOM_USE_EPOLL)
    p->reactor_fd = epoll_create1(0);
#else
    p->reactor_fd = -1;
#endif
    if (p->reactor_fd < 0) {
        free(p);
        return NULL;
    }
    p->ready_cap = LOOM_POLLER_INIT_CAP;
    p->ready_fds = (int32_t*)calloc((size_t)p->ready_cap, sizeof(int32_t));
    p->ready_events = (uint32_t*)calloc((size_t)p->ready_cap, sizeof(uint32_t));
    return (void*)p;
}

void loom_sock_poller_free(void* ptr) {
    if (!ptr) return;
    LoomPoller* p = (LoomPoller*)ptr;
    if (p->reactor_fd >= 0) close(p->reactor_fd);
    free(p->ready_fds);
    free(p->ready_events);
    free(p);
}

int32_t loom_sock_poller_add(void* ptr, int32_t fd, int32_t want_read, int32_t want_write) {
    if (!ptr || fd < 0) return -1;
    LoomPoller* p = (LoomPoller*)ptr;
#if defined(LOOM_USE_KQUEUE)
    struct kevent evs[2];
    EV_SET(&evs[0], fd, EVFILT_READ, want_read ? (EV_ADD | EV_ENABLE) : (EV_ADD | EV_DISABLE), 0, 0, NULL);
    EV_SET(&evs[1], fd, EVFILT_WRITE, want_write ? (EV_ADD | EV_ENABLE) : (EV_ADD | EV_DISABLE), 0, 0, NULL);
    return kevent(p->reactor_fd, evs, 2, NULL, 0, NULL) < 0 ? -1 : 0;
#elif defined(LOOM_USE_EPOLL)
    struct epoll_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.data.fd = fd;
    if (want_read) ev.events |= EPOLLIN;
    if (want_write) ev.events |= EPOLLOUT;
    if (epoll_ctl(p->reactor_fd, EPOLL_CTL_MOD, fd, &ev) == 0) return 0;
    return epoll_ctl(p->reactor_fd, EPOLL_CTL_ADD, fd, &ev) < 0 ? -1 : 0;
#else
    (void)p; (void)want_read; (void)want_write;
    return -1;
#endif
}

int32_t loom_sock_poller_remove(void* ptr, int32_t fd) {
    if (!ptr || fd < 0) return -1;
    LoomPoller* p = (LoomPoller*)ptr;
#if defined(LOOM_USE_KQUEUE)
    struct kevent evs[2];
    EV_SET(&evs[0], fd, EVFILT_READ, EV_DELETE, 0, 0, NULL);
    EV_SET(&evs[1], fd, EVFILT_WRITE, EV_DELETE, 0, 0, NULL);
    kevent(p->reactor_fd, evs, 2, NULL, 0, NULL);
    return 0;
#elif defined(LOOM_USE_EPOLL)
    return epoll_ctl(p->reactor_fd, EPOLL_CTL_DEL, fd, NULL) < 0 ? -1 : 0;
#else
    (void)p;
    return -1;
#endif
}

int32_t loom_sock_poller_wait(void* ptr, int32_t timeout_ms) {
    g_last_net_err = 0;
    if (!ptr) {
        g_last_net_err = LOOM_NET_ERR_INVALID_FD;
        return -1;
    }
    LoomPoller* p = (LoomPoller*)ptr;
    p->ready_count = 0;
#if defined(LOOM_USE_KQUEUE)
    struct kevent kev[256];
    struct timespec ts;
    struct timespec* tsp = NULL;
    if (timeout_ms >= 0) {
        ts.tv_sec = timeout_ms / 1000;
        ts.tv_nsec = (long)(timeout_ms % 1000) * 1000000L;
        tsp = &ts;
    }
    int n = kevent(p->reactor_fd, NULL, 0, kev, 256, tsp);
    if (n < 0) {
        g_last_net_err = map_errno_to_net_error(errno);
        return -1;
    }
    for (int i = 0; i < n; ++i) {
        int32_t fd = (int32_t)kev[i].ident;
        uint32_t mask = 0;
        if (kev[i].filter == EVFILT_READ) mask |= 1u;
        if (kev[i].filter == EVFILT_WRITE) mask |= 2u;
        if (kev[i].flags & (EV_EOF | EV_ERROR)) mask |= 4u;
        int found = 0;
        for (int32_t j = 0; j < p->ready_count; ++j) {
            if (p->ready_fds[j] == fd) {
                p->ready_events[j] |= mask;
                found = 1;
                break;
            }
        }
        if (!found && p->ready_count < p->ready_cap) {
            p->ready_fds[p->ready_count] = fd;
            p->ready_events[p->ready_count] = mask;
            p->ready_count++;
        }
    }
    return p->ready_count;
#elif defined(LOOM_USE_EPOLL)
    struct epoll_event eev[256];
    int n = epoll_wait(p->reactor_fd, eev, 256, timeout_ms);
    if (n < 0) {
        g_last_net_err = map_errno_to_net_error(errno);
        return -1;
    }
    for (int i = 0; i < n && p->ready_count < p->ready_cap; ++i) {
        uint32_t mask = 0;
        if (eev[i].events & EPOLLIN) mask |= 1u;
        if (eev[i].events & EPOLLOUT) mask |= 2u;
        if (eev[i].events & (EPOLLERR | EPOLLHUP)) mask |= 4u;
        p->ready_fds[p->ready_count] = eev[i].data.fd;
        p->ready_events[p->ready_count] = mask;
        p->ready_count++;
    }
    return p->ready_count;
#else
    (void)timeout_ms;
    return -1;
#endif
}

int32_t loom_sock_poller_get_fd(void* ptr, int32_t idx) {
    if (!ptr) return -1;
    LoomPoller* p = (LoomPoller*)ptr;
    if (idx < 0 || idx >= p->ready_count) return -1;
    return p->ready_fds[idx];
}

uint32_t loom_sock_poller_get_events(void* ptr, int32_t idx) {
    if (!ptr) return 0;
    LoomPoller* p = (LoomPoller*)ptr;
    if (idx < 0 || idx >= p->ready_count) return 0;
    return p->ready_events[idx];
}

int64_t loom_sock_tls_server_new(const char* cert_path, const char* key_path, const char* ca_path, int32_t require_client_cert) {
    if (!init_openssl() || !g_openssl.TLS_server_method || !g_openssl.SSL_CTX_new) return 0;
    void* ctx = g_openssl.SSL_CTX_new(g_openssl.TLS_server_method());
    if (!ctx) return 0;
    /* SSL_FILETYPE_PEM == 1 */
    if (!g_openssl.SSL_CTX_use_certificate_file || g_openssl.SSL_CTX_use_certificate_file(ctx, cert_path, 1) != 1) {
        g_openssl.SSL_CTX_free(ctx);
        return 0;
    }
    if (!g_openssl.SSL_CTX_use_PrivateKey_file || g_openssl.SSL_CTX_use_PrivateKey_file(ctx, key_path, 1) != 1) {
        g_openssl.SSL_CTX_free(ctx);
        return 0;
    }
    if (g_openssl.SSL_CTX_check_private_key && g_openssl.SSL_CTX_check_private_key(ctx) != 1) {
        g_openssl.SSL_CTX_free(ctx);
        return 0;
    }
    if (ca_path && ca_path[0] && g_openssl.SSL_CTX_load_verify_locations) {
        if (g_openssl.SSL_CTX_load_verify_locations(ctx, ca_path, NULL) != 1) {
            g_openssl.SSL_CTX_free(ctx);
            return 0;
        }
    }
    if (require_client_cert && g_openssl.SSL_CTX_set_verify) {
        /* SSL_VERIFY_PEER (1) | SSL_VERIFY_FAIL_IF_NO_PEER_CERT (2) == 3 */
        g_openssl.SSL_CTX_set_verify(ctx, 3, NULL);
        if (g_openssl.SSL_CTX_set_verify_depth) g_openssl.SSL_CTX_set_verify_depth(ctx, 4);
    }
    return (int64_t)(intptr_t)ctx;
}

void loom_sock_tls_server_free(int64_t ctx_handle) {
    if (ctx_handle <= 0 || !g_openssl.SSL_CTX_free) return;
    g_openssl.SSL_CTX_free((void*)(intptr_t)ctx_handle);
}

int64_t loom_sock_tls_accept(int64_t ctx_handle, int32_t client_fd) {
    if (ctx_handle <= 0 || client_fd < 0 || !g_openssl.SSL_new || !g_openssl.SSL_accept) return 0;
    void* ctx = (void*)(intptr_t)ctx_handle;
    void* ssl = g_openssl.SSL_new(ctx);
    if (!ssl) return 0;
    if (g_openssl.SSL_set_fd(ssl, client_fd) != 1 || g_openssl.SSL_accept(ssl) != 1) {
        g_openssl.SSL_free(ssl);
        return 0;
    }
    LoomTlsSession* h = (LoomTlsSession*)calloc(1, sizeof(LoomTlsSession));
    if (!h) {
        g_openssl.SSL_free(ssl);
        return 0;
    }
    h->ssl = ssl;
    h->ctx = NULL; /* Shared server ctx owned by Tls_Listener */
    h->fd = client_fd;
    return (int64_t)(intptr_t)h;
}

int32_t loom_sock_set_dual_stack(int32_t fd, int32_t enable) {
    g_last_net_err = 0;
    if (fd < 0) {
        g_last_net_err = LOOM_NET_ERR_INVALID_FD;
        return -1;
    }
    int v6only = enable ? 0 : 1;
    if (setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &v6only, sizeof(v6only)) != 0) {
        g_last_net_err = map_errno_to_net_error(errno);
        return -1;
    }
    return 0;
}

int32_t loom_sock_unix_connect(const char* path) {
    g_last_net_err = 0;
    if (!path || strlen(path) >= sizeof(((struct sockaddr_un*)0)->sun_path)) {
        g_last_net_err = LOOM_NET_ERR_IO;
        return -1;
    }
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        g_last_net_err = map_errno_to_net_error(errno);
        return -1;
    }
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, path, sizeof(addr.sun_path) - 1);
    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) != 0) {
        g_last_net_err = map_errno_to_net_error(errno);
        close(fd);
        return -1;
    }
    return fd;
}

int32_t loom_sock_unix_listen(const char* path, int32_t backlog) {
    g_last_net_err = 0;
    if (!path || strlen(path) >= sizeof(((struct sockaddr_un*)0)->sun_path)) {
        g_last_net_err = LOOM_NET_ERR_IO;
        return -1;
    }
    unlink(path);
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        g_last_net_err = map_errno_to_net_error(errno);
        return -1;
    }
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, path, sizeof(addr.sun_path) - 1);
    if (bind(fd, (struct sockaddr*)&addr, sizeof(addr)) != 0 || listen(fd, backlog > 0 ? backlog : 128) != 0) {
        g_last_net_err = map_errno_to_net_error(errno);
        close(fd);
        return -1;
    }
    return fd;
}

int32_t loom_sock_unix_accept(int32_t listen_fd) {
    g_last_net_err = 0;
    if (listen_fd < 0) {
        g_last_net_err = LOOM_NET_ERR_INVALID_FD;
        return -1;
    }
    int cfd = accept(listen_fd, NULL, NULL);
    if (cfd < 0) {
        g_last_net_err = map_errno_to_net_error(errno);
        return -1;
    }
    return cfd;
}

void loom_sock_unlink(const char* path) {
    if (path && path[0]) unlink(path);
}

static _Thread_local char g_udp_last_peer_ip[INET6_ADDRSTRLEN];
static _Thread_local uint16_t g_udp_last_peer_port = 0;

int64_t loom_sock_udp_recv_peer(int32_t fd, char* out_buf, int64_t cap) {
    g_last_net_err = 0;
    g_udp_last_peer_ip[0] = '\0';
    g_udp_last_peer_port = 0;
    if (fd < 0 || !out_buf || cap <= 0) {
        g_last_net_err = LOOM_NET_ERR_INVALID_FD;
        return -1;
    }
    struct sockaddr_storage ss;
    socklen_t slen = sizeof(ss);
    ssize_t n = recvfrom(fd, out_buf, (size_t)cap, 0, (struct sockaddr*)&ss, &slen);
    if (n < 0) {
        g_last_net_err = map_errno_to_net_error(errno);
        return -1;
    }
    if (ss.ss_family == AF_INET) {
        const struct sockaddr_in* s4 = (const struct sockaddr_in*)&ss;
        inet_ntop(AF_INET, &s4->sin_addr, g_udp_last_peer_ip, sizeof(g_udp_last_peer_ip));
        g_udp_last_peer_port = ntohs(s4->sin_port);
    } else if (ss.ss_family == AF_INET6) {
        const struct sockaddr_in6* s6 = (const struct sockaddr_in6*)&ss;
        inet_ntop(AF_INET6, &s6->sin6_addr, g_udp_last_peer_ip, sizeof(g_udp_last_peer_ip));
        g_udp_last_peer_port = ntohs(s6->sin6_port);
    }
    return (int64_t)n;
}

const char* loom_sock_udp_last_ip(void) {
    return g_udp_last_peer_ip;
}

int32_t loom_sock_udp_last_port(void) {
    return (int32_t)g_udp_last_peer_port;
}

int64_t loom_sock_send_vectored(int32_t fd, const void* b1, int64_t l1, const void* b2, int64_t l2) {
    g_last_net_err = 0;
    if (fd < 0) {
        g_last_net_err = LOOM_NET_ERR_INVALID_FD;
        return -1;
    }
    struct iovec iov[2];
    int cnt = 0;
    if (b1 && l1 > 0) { iov[cnt].iov_base = (void*)b1; iov[cnt].iov_len = (size_t)l1; cnt++; }
    if (b2 && l2 > 0) { iov[cnt].iov_base = (void*)b2; iov[cnt].iov_len = (size_t)l2; cnt++; }
    if (cnt == 0) return 0;
    ssize_t n = writev(fd, iov, cnt);
    if (n < 0) {
        g_last_net_err = map_errno_to_net_error(errno);
        return -1;
    }
    return (int64_t)n;
}

int64_t loom_sock_sendfile(int32_t sock_fd, int32_t file_fd, int64_t offset, int64_t count) {
    g_last_net_err = 0;
    if (sock_fd < 0 || file_fd < 0 || count < 0) {
        g_last_net_err = LOOM_NET_ERR_INVALID_FD;
        return -1;
    }
#if defined(__APPLE__)
    off_t len = (off_t)count;
    if (sendfile(file_fd, sock_fd, (off_t)offset, &len, NULL, 0) != 0) {
        g_last_net_err = map_errno_to_net_error(errno);
        if (len > 0) return (int64_t)len;
        return -1;
    }
    return (int64_t)len;
#elif defined(__linux__)
    off_t off = (off_t)offset;
    ssize_t n = sendfile(sock_fd, file_fd, &off, (size_t)count);
    if (n < 0) {
        g_last_net_err = map_errno_to_net_error(errno);
        return -1;
    }
    return (int64_t)n;
#else
    (void)offset;
    g_last_net_err = LOOM_NET_ERR_IO;
    return -1;
#endif
}

int32_t loom_crypto_sha256(const uint8_t* data, int64_t len, uint8_t* out32) {
    if (!out32 || len < 0) return -1;
    if (!init_openssl() || !g_openssl.EVP_Digest || !g_openssl.EVP_sha256) return -1;
    unsigned int out_len = 0;
    const void* empty_ptr = (const void*)"";
    int ok = g_openssl.EVP_Digest(data ? (const void*)data : empty_ptr, (size_t)len, out32, &out_len, g_openssl.EVP_sha256(), NULL);
    return ok == 1 ? 0 : -1;
}

int32_t loom_crypto_sha512(const uint8_t* data, int64_t len, uint8_t* out64) {
    if (!out64 || len < 0) return -1;
    if (!init_openssl() || !g_openssl.EVP_Digest || !g_openssl.EVP_sha512) return -1;
    unsigned int out_len = 0;
    const void* empty_ptr = (const void*)"";
    int ok = g_openssl.EVP_Digest(data ? (const void*)data : empty_ptr, (size_t)len, out64, &out_len, g_openssl.EVP_sha512(), NULL);
    return ok == 1 ? 0 : -1;
}

int32_t loom_crypto_hmac_sha256(const uint8_t* key, int64_t key_len, const uint8_t* data, int64_t data_len, uint8_t* out32) {
    if (!out32 || key_len < 0 || data_len < 0) return -1;
    if (!init_openssl() || !g_openssl.HMAC || !g_openssl.EVP_sha256) return -1;
    unsigned int out_len = 0;
    const uint8_t empty = 0;
    unsigned char* res = g_openssl.HMAC(
        g_openssl.EVP_sha256(),
        key ? (const void*)key : (const void*)&empty, (int)key_len,
        data ? (const unsigned char*)data : (const unsigned char*)&empty, (size_t)data_len,
        out32, &out_len);
    return res ? 0 : -1;
}

int32_t loom_crypto_ct_equal(const uint8_t* a, const uint8_t* b, int64_t len) {
    if (len < 0) return 0;
    if (len == 0) return 1;
    if (!a || !b) return 0;
    volatile uint8_t diff = 0;
    for (int64_t i = 0; i < len; ++i) {
        diff |= (uint8_t)(a[i] ^ b[i]);
    }
    return diff == 0 ? 1 : 0;
}
