// OpenSSL 3: size of a slot matched by number, and the cost of fetching an implementation.
#include <stdio.h>
#include <openssl/core.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include "timing.h"

enum { N = 1 << 11 };

int main(void)
{
    static const unsigned char msg[64];
    unsigned char out[EVP_MAX_MD_SIZE];
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    EVP_MD *md = EVP_MD_fetch(nullptr, "SHA256", nullptr);
    if (!ctx || !md) return 1;
    int ok = 1;
    double hash, fetch;
    printf("OpenSSL %s\n", OpenSSL_version(OPENSSL_VERSION_STRING));
    printf("  one slot OSSL_DISPATCH      : %zu bytes\n", sizeof(OSSL_DISPATCH));
    BEST_OF(hash,
        for (int i = 0; i < N; i++)
            ok &= EVP_DigestInit_ex2(ctx, md, nullptr)
                  && EVP_DigestUpdate(ctx, msg, sizeof msg)
                  && EVP_DigestFinal_ex(ctx, out, nullptr);
    );
    BEST_OF(fetch,
        for (int i = 0; i < N; i++) {
            EVP_MD *m = EVP_MD_fetch(nullptr, "SHA256", nullptr);
            ok &= m != nullptr;
            EVP_MD_free(m);
        }
    );
    printf("  one lookup (EVP_MD_fetch)   : %.1fx hashing 64 bytes"
           " with an already fetched SHA-256\n",
           fetch / hash);
    EVP_MD_free(md);
    EVP_MD_CTX_free(ctx);
    return !ok;
}
