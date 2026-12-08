/*
 * list_out.c - Dung phan hoi danh sach, xem list_out.h.
 * Nguoi phu trach: B
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "list_out.h"

void list_begin(ListOut *l, char *out, size_t cap, size_t reserve)
{
    l->out     = out;
    l->cap     = cap;
    l->reserve = reserve < cap ? reserve : cap;
    l->len     = l->reserve;
    l->count   = 0;
    l->full    = 0;
}

int list_add(ListOut *l, const char *fmt, ...)
{
    if (l->full)
        return 1;

    size_t  room = l->cap - l->len;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(l->out + l->len, room, fmt, ap);
    va_end(ap);

    if (n < 0 || (size_t)n >= room) {
        l->full = 1; /* bo dong dang do, giu cac dong truoc */
        return 1;
    }
    l->len += (size_t)n;
    l->count++;
    return 0;
}

int list_finish(ListOut *l, const char *fmt, ...)
{
    char    head[4096];
    va_list ap;
    va_start(ap, fmt);
    int h = vsnprintf(head, sizeof head, fmt, ap);
    va_end(ap);

    if (h < 0 || (size_t)h >= sizeof head || (size_t)h > l->reserve)
        return -1;

    size_t body = l->len - l->reserve;
    memmove(l->out + h, l->out + l->reserve, body);
    memcpy(l->out, head, (size_t)h);

    size_t total = (size_t)h + body;
    if (total < l->cap)
        l->out[total] = '\0';
    return (int)total;
}
