/*
 * test_sha256.c - Kiem tra SHA-256 bang cac vector chuan (FIPS 180-4, NIST).
 * Chay: make test
 */
#include <stdio.h>
#include <string.h>

#include "sha256.h"

static int g_pass, g_fail;

static void check_hash(const char *input, size_t n, const char *expect, const char *what)
{
    uint8_t digest[SHA256_DIGEST_LEN];
    char    hex[SHA256_HEX_LEN + 1];
    sha256(input, n, digest);
    hex_encode(digest, sizeof digest, hex);
    if (strcmp(hex, expect) == 0) {
        g_pass++;
    } else {
        g_fail++;
        printf("  THAT BAI: %s\n    duoc %s\n    can  %s\n", what, hex, expect);
    }
}

int main(void)
{
    printf("SHA-256\n");

    check_hash("", 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
               "chuoi rong");
    check_hash("abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
               "abc");

    const char *two_blocks = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    check_hash(two_blocks, strlen(two_blocks),
               "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
               "56 byte (hai khoi)");

    /* Mot trieu chu 'a', nap tung manh 1000 byte de thu sha256_update nhieu lan. */
    char chunk[1000];
    memset(chunk, 'a', sizeof chunk);
    Sha256Ctx c;
    sha256_init(&c);
    for (int i = 0; i < 1000; i++)
        sha256_update(&c, chunk, sizeof chunk);
    uint8_t digest[SHA256_DIGEST_LEN];
    char    hex[SHA256_HEX_LEN + 1];
    sha256_final(&c, digest);
    hex_encode(digest, sizeof digest, hex);
    if (strcmp(hex, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0") == 0) {
        g_pass++;
    } else {
        g_fail++;
        printf("  THAT BAI: mot trieu chu a\n");
    }

    printf("\nDat %d, that bai %d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
