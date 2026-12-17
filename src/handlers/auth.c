/*
 * auth.c - REGISTER, LOGIN.
 * Nguoi phu trach: B
 *
 * Mat khau: server tao salt ngau nhien 16 byte (/dev/urandom), luu
 *     password_hash = hex(SHA-256(salt_bytes || password))
 *     salt          = hex(salt_bytes)
 * Khong bao gio luu mat khau ro.
 */
#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#include "db.h"
#include "handlers.h"
#include "log.h"
#include "protocol.h"
#include "session.h"
#include "sha256.h"

#define SALT_LEN 16

static int random_bytes(uint8_t *buf, size_t n)
{
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return -1;

    size_t got = 0;
    while (got < n) {
        ssize_t r = read(fd, buf + got, n - got);
        if (r <= 0) {
            close(fd);
            return -1;
        }
        got += (size_t)r;
    }
    close(fd);
    return 0;
}

static int hex_value(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/* Tra so byte giai ma duoc, -1 neu chuoi hex hong. */
static int hex_decode(const char *hex, uint8_t *out, size_t cap)
{
    size_t n = strlen(hex);
    if (n % 2 != 0 || n / 2 > cap)
        return -1;
    for (size_t i = 0; i < n / 2; i++) {
        int hi = hex_value(hex[2 * i]);
        int lo = hex_value(hex[2 * i + 1]);
        if (hi < 0 || lo < 0)
            return -1;
        out[i] = (uint8_t)(hi << 4 | lo);
    }
    return (int)(n / 2);
}

/* hash_hex can SHA256_HEX_LEN + 1 byte. */
static void hash_password(const uint8_t *salt, size_t salt_len, const char *password,
                          char *hash_hex)
{
    uint8_t   digest[SHA256_DIGEST_LEN];
    Sha256Ctx c;
    sha256_init(&c);
    sha256_update(&c, salt, salt_len);
    sha256_update(&c, password, strlen(password));
    sha256_final(&c, digest);
    hex_encode(digest, sizeof digest, hash_hex);
}

/* So sanh khong dung som, tranh lo thong tin qua thoi gian phan hoi. */
static int equal_const_time(const char *a, const char *b, size_t n)
{
    unsigned char diff = 0;
    for (size_t i = 0; i < n; i++)
        diff |= (unsigned char)(a[i] ^ b[i]);
    return diff == 0;
}

int handle_register(Session *s, const Request *req, char *out, size_t cap)
{
    (void)s;
    const char *username = req->args[0];
    const char *password = req->args[1];

    if (!proto_valid_username(username))
        return proto_error(out, cap, RES_BAD_REQUEST,
                           "Tên đăng nhập phải dài 3-32 ký tự, chỉ gồm chữ không dấu, số và _");
    if (!proto_valid_password(password))
        return proto_error(out, cap, RES_BAD_REQUEST, "Mật khẩu phải dài 6-64 byte");

    uint8_t salt[SALT_LEN];
    if (random_bytes(salt, sizeof salt) < 0) {
        log_error("khong doc duoc /dev/urandom");
        return proto_error(out, cap, RES_SERVER_ERROR, "Lỗi server");
    }

    char salt_hex[2 * SALT_LEN + 1];
    char hash_hex[SHA256_HEX_LEN + 1];
    hex_encode(salt, sizeof salt, salt_hex);
    hash_password(salt, sizeof salt, password, hash_hex);

    int user_id = db_create_user(username, hash_hex, salt_hex);
    if (user_id < 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Lỗi cơ sở dữ liệu");
    if (user_id == 0)
        return proto_error(out, cap, RES_CONFLICT, "Tên đăng nhập đã tồn tại");

    log_info("dang ky tai khoan '%s' (user_id %d)", username, user_id);
    return proto_error(out, cap, RES_CREATED, "Đăng ký thành công");
}

int handle_login(Session *s, const Request *req, char *out, size_t cap)
{
    const char *username = req->args[0];
    const char *password = req->args[1];

    if (s->user_id >= 0)
        return proto_error(out, cap, RES_ALREADY_LOGIN, "Phiên này đã đăng nhập");

    /* Sai dinh dang thi chac chan khong co tai khoan nao khop. */
    if (!proto_valid_username(username) || !proto_valid_password(password))
        return proto_error(out, cap, RES_BAD_REQUEST,
                           "Tên đăng nhập hoặc mật khẩu sai định dạng");

    int  user_id;
    char stored_hash[SHA256_HEX_LEN + 1];
    char salt_hex[2 * SALT_LEN + 1];
    int  found = db_get_user_auth(username, &user_id, stored_hash, salt_hex);
    if (found < 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Lỗi cơ sở dữ liệu");

    int ok = 0;
    if (found == 1) {
        uint8_t salt[SALT_LEN];
        int     salt_len = hex_decode(salt_hex, salt, sizeof salt);
        char    hash_hex[SHA256_HEX_LEN + 1];
        if (salt_len < 0) {
            log_error("salt hong cua user_id %d", user_id);
            return proto_error(out, cap, RES_SERVER_ERROR, "Lỗi cơ sở dữ liệu");
        }
        hash_password(salt, (size_t)salt_len, password, hash_hex);
        ok = strlen(stored_hash) == SHA256_HEX_LEN &&
             equal_const_time(hash_hex, stored_hash, SHA256_HEX_LEN);
    }

    /* Khong noi ro sai ten hay sai mat khau. */
    if (!ok)
        return proto_error(out, cap, RES_BAD_CREDS, "Sai tên đăng nhập hoặc mật khẩu");

    if (session_login(s, user_id, username) < 0)
        return proto_error(out, cap, RES_ALREADY_LOGIN, "Tài khoản đang đăng nhập ở nơi khác");

    return proto_appendf(out, cap, 0, "%d|%d|%s\n", RES_OK, user_id, username);
}
