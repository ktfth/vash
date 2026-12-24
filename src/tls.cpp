#include "conn.hpp"

#include <openssl/ssl.h>

#include <stdexcept>

namespace vash {
namespace {
int alpn(SSL*, const unsigned char** out, unsigned char* out_size,
         const unsigned char* in, unsigned in_size, void*) {
    static constexpr unsigned char offered[]{2, 'h', '2', 8, 'h', 't', 't', 'p', '/', '1', '.', '1'};
    unsigned char* selected = nullptr;
    if (SSL_select_next_proto(&selected, out_size, offered, sizeof(offered), in, in_size) !=
        OPENSSL_NPN_NEGOTIATED) {
        return SSL_TLSEXT_ERR_ALERT_FATAL;
    }
    *out = selected;
    return SSL_TLSEXT_ERR_OK;
}
}

void configure_tls(ssl::context& context, const std::string& cert, const std::string& key) {
    auto* handle = context.native_handle();
    if (SSL_CTX_set_min_proto_version(handle, TLS1_2_VERSION) != 1 ||
        SSL_CTX_set_cipher_list(handle, "ECDHE+AESGCM:ECDHE+CHACHA20") != 1) {
        throw std::runtime_error("TLS policy");
    }
    SSL_CTX_set_options(handle, SSL_OP_NO_COMPRESSION | SSL_OP_NO_RENEGOTIATION);
    SSL_CTX_set_alpn_select_cb(handle, alpn, nullptr);
    context.use_certificate_chain_file(cert);
    context.use_private_key_file(key, ssl::context::pem);
    if (SSL_CTX_check_private_key(handle) != 1) {
        throw std::runtime_error("TLS key mismatch");
    }
}
}
