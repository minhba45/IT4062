/*
 * protocol.c - Thu vien protocol dung chung cho server va client.
 * Nguoi phu trach: A
 */
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "protocol.h"

/* ------------------------------------------------------------------ */
/* Bo dem dong                                                         */
/* ------------------------------------------------------------------ */

void lb_init(LineBuffer *lb)
{
    lb->len        = 0;
    lb->discarding = 0;
    lb->too_long   = 0;
}

size_t lb_feed(LineBuffer *lb, const char *data, size_t n)
{
    if (n == 0)
        return 0;

    /* Dang bo phan con lai cua mot dong qua dai: nuot den het '\n'. */
    if (lb->discarding) {
        const char *nl = memchr(data, '\n', n);
        if (nl == NULL)
            return n;
        lb->discarding = 0;
        lb->too_long   = 1;
        return (size_t)(nl - data) + 1;
    }

    size_t space = LB_CAP - lb->len;
    if (space == 0) {
        if (memchr(lb->buf, '\n', lb->len) != NULL)
            return 0; /* con dong nguyen ven, caller phai goi lb_next */

        /* Day ma chua thay '\n': dong nay qua dai, bo di. */
        lb->len        = 0;
        lb->discarding = 1;
        return 0;
    }

    size_t take = (n < space) ? n : space;
    memcpy(lb->buf + lb->len, data, take);
    lb->len += take;
    return take;
}

int lb_next(LineBuffer *lb, char *out, size_t cap)
{
    if (cap == 0)
        return 0;

    /* Dong qua dai den truoc moi du lieu con lai trong bo dem. */
    if (lb->too_long) {
        lb->too_long = 0;
        return -1;
    }

    char *nl = memchr(lb->buf, '\n', lb->len);
    if (nl == NULL)
        return 0;

    size_t line_len = (size_t)(nl - lb->buf);
    size_t copy     = line_len;

    if (copy > 0 && lb->buf[copy - 1] == '\r')
        copy--; /* chap nhan ca "\r\n" de test tay bang nc hoac telnet */

    if (copy >= cap)
        copy = cap - 1;

    memcpy(out, lb->buf, copy);
    out[copy] = '\0';

    size_t consumed = line_len + 1;
    memmove(lb->buf, lb->buf + consumed, lb->len - consumed);
    lb->len -= consumed;
    /* The limit includes LF, including when an overlong line arrives whole. */
    if (consumed > PROTO_MAX_LINE) return -1;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Phan tich va dung message                                           */
/* ------------------------------------------------------------------ */

int proto_parse(char *line, Request *req)
{
    req->argc = 0;
    req->cmd  = line;

    if (line[0] == '\0')
        return -1;

    /*
     * Tu duyet chuoi thay vi dung strtok: strtok bo qua truong rong nen
     * "CREATE_EVENT|ten|gio|noi|" se mat truong mo ta rong o cuoi.
     */
    char *p = line;
    while ((p = strchr(p, PROTO_DELIM)) != NULL) {
        *p++ = '\0';
        if (req->argc >= PROTO_MAX_ARGS)
            return -1;
        req->args[req->argc++] = p;
    }

    if (req->cmd[0] == '\0')
        return -1;
    return 0;
}

int proto_appendf(char *out, size_t cap, int len, const char *fmt, ...)
{
    if (cap == 0)
        return 0;
    if (len < 0)
        len = 0;
    if ((size_t)len >= cap - 1)
        return (int)cap - 1; /* da day, bo qua phan sau */

    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(out + len, cap - (size_t)len, fmt, ap);
    va_end(ap);

    if (n < 0)
        return len;
    if ((size_t)n >= cap - (size_t)len)
        return (int)cap - 1; /* bi cat */
    return len + n;
}

int proto_error(char *out, size_t cap, int code, const char *msg)
{
    return proto_appendf(out, cap, 0, "%d|%s\n", code, msg);
}

/* ------------------------------------------------------------------ */
/* Kiem tra du lieu                                                    */
/* ------------------------------------------------------------------ */

int proto_field_ok(const char *s)
{
    for (; *s != '\0'; s++) {
        if (*s == PROTO_DELIM || *s == '\r' || *s == '\n')
            return 0;
    }
    return 1;
}

int proto_valid_username(const char *s)
{
    size_t n = strlen(s);
    if (n < PROTO_USERNAME_MIN || n > PROTO_USERNAME_MAX)
        return 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (!isalnum(c) && c != '_')
            return 0;
    }
    return 1;
}

int proto_valid_password(const char *s)
{
    size_t n = strlen(s);
    if (n < PROTO_PASSWORD_MIN || n > PROTO_PASSWORD_MAX)
        return 0;
    return proto_field_ok(s);
}

static int days_in_month(int year, int month)
{
    static const int d[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (month == 2) {
        int leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
        return leap ? 29 : 28;
    }
    return d[month - 1];
}

int proto_valid_datetime(const char *s)
{
    /* Khuon bat buoc: YYYY-MM-DD HH:MM */
    static const char *mask = "nnnn-nn-nn nn:nn";

    if (strlen(s) != strlen(mask))
        return 0;

    for (size_t i = 0; mask[i] != '\0'; i++) {
        if (mask[i] == 'n') {
            if (!isdigit((unsigned char)s[i]))
                return 0;
        } else if (s[i] != mask[i]) {
            return 0;
        }
    }

    int year  = atoi(s);
    int month = atoi(s + 5);
    int day   = atoi(s + 8);
    int hour  = atoi(s + 11);
    int min   = atoi(s + 14);

    if (year < 1970 || year > 9999)
        return 0;
    if (month < 1 || month > 12)
        return 0;
    if (day < 1 || day > days_in_month(year, month))
        return 0;
    if (hour > 23 || min > 59)
        return 0;
    return 1;
}

int proto_parse_id(const char *s, int *out)
{
    if (s[0] == '\0')
        return -1;

    long v = 0;
    for (const char *p = s; *p != '\0'; p++) {
        if (!isdigit((unsigned char)*p))
            return -1;
        v = v * 10 + (*p - '0');
        if (v > 2147483647L)
            return -1;
    }
    if (v <= 0)
        return -1;

    *out = (int)v;
    return 0;
}

int proto_parse_after(const Request *req, int *after)
{
    *after = 0;
    return req->argc == 0 ? 0 : proto_parse_id(req->args[0], after);
}
