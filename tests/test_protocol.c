/*
 * test_protocol.c - Unit test cho thu vien protocol cua A.
 * Chay: make test
 */
#include <stdio.h>
#include <string.h>

#include "protocol.h"

static int g_pass, g_fail;

static void check(int ok, const char *what)
{
    if (ok) {
        g_pass++;
    } else {
        g_fail++;
        printf("  THAT BAI: %s\n", what);
    }
}

/* Nap du lieu theo dung cach server lam: nap va lay xen ke nhau. */
static int feed_all(LineBuffer *lb, const char *data, char lines[][PROTO_MAX_LINE + 1],
                    int max_lines)
{
    size_t n = strlen(data);
    size_t off = 0;
    int    got = 0;

    while (off < n) {
        off += lb_feed(lb, data + off, n - off);
        for (;;) {
            char line[PROTO_MAX_LINE + 1];
            int  r = lb_next(lb, line, sizeof line);
            if (r == 0)
                break;
            if (got < max_lines) {
                if (r < 0)
                    snprintf(lines[got], PROTO_MAX_LINE + 1, "<QUA_DAI>");
                else
                    snprintf(lines[got], PROTO_MAX_LINE + 1, "%s", line);
                got++;
            }
        }
    }
    return got;
}

static void test_line_buffer(void)
{
    printf("Bo dem dong\n");

    char lines[8][PROTO_MAX_LINE + 1];
    LineBuffer lb;

    /* Dinh goi: nhieu lenh trong mot lan gui */
    lb_init(&lb);
    int n = feed_all(&lb, "LOGIN|an|123456\nLOGOUT\n", lines, 8);
    check(n == 2, "dinh goi: tach duoc 2 dong");
    check(n == 2 && strcmp(lines[0], "LOGIN|an|123456") == 0, "dinh goi: dong 1");
    check(n == 2 && strcmp(lines[1], "LOGOUT") == 0, "dinh goi: dong 2");

    /* Tach goi: mot lenh den lam nhieu manh */
    lb_init(&lb);
    n  = feed_all(&lb, "LOG", lines, 8);
    check(n == 0, "tach goi: chua du thi chua tra dong nao");
    n  = feed_all(&lb, "IN|an|12", lines, 8);
    check(n == 0, "tach goi: van chua du");
    n  = feed_all(&lb, "3456\n", lines, 8);
    check(n == 1 && strcmp(lines[0], "LOGIN|an|123456") == 0, "tach goi: ghep lai dung");

    /* Chap nhan ca CRLF */
    lb_init(&lb);
    n = feed_all(&lb, "LOGOUT\r\n", lines, 8);
    check(n == 1 && strcmp(lines[0], "LOGOUT") == 0, "bo \\r cuoi dong");

    /* Dong qua dai bi bo, dong sau do van doc duoc */
    lb_init(&lb);
    char big[PROTO_MAX_LINE * 2 + 16];
    memset(big, 'x', sizeof big);
    strcpy(big + sizeof(big) - 10, "\nLOGOUT\n");
    n = feed_all(&lb, big, lines, 8);
    check(n == 2, "dong qua dai: tra 2 ket qua");
    check(n == 2 && strcmp(lines[0], "<QUA_DAI>") == 0, "dong qua dai: bao loi");
    check(n == 2 && strcmp(lines[1], "LOGOUT") == 0, "dong qua dai: dong sau van doc duoc");

    /* The limit counts LF: 2048 is valid, 2049 must be rejected even whole. */
    char boundary[PROTO_MAX_LINE + 16];
    memset(boundary, 'x', PROTO_MAX_LINE - 1);
    strcpy(boundary + PROTO_MAX_LINE - 1, "\n");
    lb_init(&lb);
    n = feed_all(&lb, boundary, lines, 8);
    check(n == 1 && strlen(lines[0]) == PROTO_MAX_LINE - 1, "dong dung 2048 byte");
    memset(boundary, 'x', PROTO_MAX_LINE);
    strcpy(boundary + PROTO_MAX_LINE, "\nLOGOUT\n");
    lb_init(&lb);
    n = feed_all(&lb, boundary, lines, 8);
    check(n == 2 && strcmp(lines[0], "<QUA_DAI>") == 0, "dong 2049 byte bi tu choi");
    check(n == 2 && strcmp(lines[1], "LOGOUT") == 0, "doc tiep sau dong 2049 byte");

    /* Dong trang */
    lb_init(&lb);
    n = feed_all(&lb, "\n\nLOGOUT\n", lines, 8);
    check(n == 3 && lines[0][0] == '\0' && strcmp(lines[2], "LOGOUT") == 0,
          "dong trang khong lam hong bo dem");
}

static void test_parse(void)
{
    printf("Tach truong\n");

    char    line[PROTO_MAX_LINE];
    Request req;

    strcpy(line, "LOGIN|an|123456");
    check(proto_parse(line, &req) == 0, "parse LOGIN");
    check(strcmp(req.cmd, "LOGIN") == 0 && req.argc == 2, "LOGIN co 2 tham so");
    check(strcmp(req.args[0], "an") == 0 && strcmp(req.args[1], "123456") == 0,
          "LOGIN dung gia tri");

    /* Truong rong o cuoi phai duoc giu, day la cho strtok sai */
    strcpy(line, "CREATE_EVENT|Hop lop|2026-12-20 18:00|Ha Noi|");
    check(proto_parse(line, &req) == 0, "parse CREATE_EVENT");
    check(req.argc == 4, "CREATE_EVENT co 4 tham so");
    check(req.args[3][0] == '\0', "giu truong mo ta rong o cuoi");

    /* Truong rong o giua */
    strcpy(line, "CREATE_EVENT||2026-12-20 18:00|Ha Noi|mo ta");
    check(proto_parse(line, &req) == 0 && req.argc == 4 && req.args[0][0] == '\0',
          "giu truong rong o giua");

    strcpy(line, "LOGOUT");
    check(proto_parse(line, &req) == 0 && req.argc == 0, "lenh khong tham so");

    strcpy(line, "");
    check(proto_parse(line, &req) < 0, "tu choi dong rong");

    strcpy(line, "A|1|2|3|4|5|6|7|8|9");
    check(proto_parse(line, &req) < 0, "tu choi qua nhieu tham so");
}

static void test_appendf(void)
{
    printf("Dung phan hoi\n");

    char out[64];
    int  n = 0;

    n = proto_appendf(out, sizeof out, n, "%d|%d\n", RES_OK, 2);
    n = proto_appendf(out, sizeof out, n, "ITEM|%d|%s\n", 3, "Hop lop");
    check(strcmp(out, "200|2\nITEM|3|Hop lop\n") == 0, "noi nhieu dong");
    check(n == (int)strlen(out), "tra ve dung do dai");

    char small[12];
    int  m = proto_appendf(small, sizeof small, 0, "%s", "chuoi rat dai qua co");
    check(m <= (int)sizeof small - 1, "cat bot khi vuot bo dem");
    check(small[sizeof small - 1] == '\0' || strlen(small) < sizeof small,
          "khong tran bo dem");

    n = proto_error(out, sizeof out, RES_NOT_FOUND, "Khong co su kien");
    check(strcmp(out, "404|Khong co su kien\n") == 0, "proto_error");
    check(n == (int)strlen(out), "proto_error tra dung do dai");
}

static void test_validate(void)
{
    printf("Kiem tra du lieu\n");

    check(proto_valid_username("an_bc"), "username hop le");
    check(!proto_valid_username("an"), "username qua ngan");
    check(!proto_valid_username("an bc"), "username co dau cach");
    check(!proto_valid_username("an-bc"), "username co dau gach ngang");

    check(proto_valid_password("123456"), "password 6 ky tu");
    check(!proto_valid_password("12345"), "password qua ngan");
    check(!proto_valid_password("12345|6"), "password co dau gach dung");

    check(proto_valid_datetime("2026-12-20 18:00"), "thoi diem hop le");
    check(proto_valid_datetime("2024-02-29 00:00"), "nam nhuan 2024");
    check(!proto_valid_datetime("2026-02-29 00:00"), "2026 khong nhuan");
    check(!proto_valid_datetime("2026-13-01 00:00"), "thang 13");
    check(!proto_valid_datetime("2026-12-20 24:00"), "gio 24");
    check(!proto_valid_datetime("2026-12-20"), "thieu phan gio");
    check(!proto_valid_datetime("2026/12/20 18:00"), "sai dau phan cach");

    check(!proto_field_ok("a|b"), "truong co dau gach dung");
    check(proto_field_ok("Hop lop K66"), "truong binh thuong");

    int id = 0;
    check(proto_parse_id("12", &id) == 0 && id == 12, "doc id");
    check(proto_parse_id("0", &id) < 0, "tu choi id 0");
    check(proto_parse_id("-3", &id) < 0, "tu choi id am");
    check(proto_parse_id("12a", &id) < 0, "tu choi id co chu");
    check(proto_parse_id("", &id) < 0, "tu choi id rong");
}

int main(void)
{
    test_line_buffer();
    test_parse();
    test_appendf();
    test_validate();

    printf("\nDat %d, that bai %d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
