/*
 * sha256.h - Bam SHA-256 (FIPS 180-4), tu cai dat de khong phu thuoc OpenSSL.
 * Nguoi phu trach: B
 *
 * Dung de luu mat khau: hash = SHA-256(salt || password), xem src/handlers/auth.c.
 */
#ifndef SHA256_H
#define SHA256_H

#include <stddef.h>
#include <stdint.h>

#define SHA256_DIGEST_LEN 32
#define SHA256_HEX_LEN    64 /* khong tinh '\0' */

typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t  block[64];
    size_t   used;
} Sha256Ctx;

void sha256_init(Sha256Ctx *c);
void sha256_update(Sha256Ctx *c, const void *data, size_t n);
void sha256_final(Sha256Ctx *c, uint8_t out[SHA256_DIGEST_LEN]);

/* Bam mot lan. */
void sha256(const void *data, size_t n, uint8_t out[SHA256_DIGEST_LEN]);

/* Doi n byte sang chuoi hex chu thuong, out can 2n + 1 byte. */
void hex_encode(const uint8_t *in, size_t n, char *out);

#endif /* SHA256_H */
