/*
 * list_out.h - Dung phan hoi danh sach "200|n" + dung n dong.
 * Nguoi phu trach: B
 *
 * Van de: bo dem phan hoi co han (PROTO_OUT_MAX) va proto_appendf am
 * tham cat bot, nen neu ghi "200|n" truoc roi moi ghi n dong thi khi bi
 * cat client se cho mai nhung dong khong toi.
 *
 * Cach lam: ghi cac dong phan tu vao bo dem, chua san mot khoang o dau,
 * dung lai khi het cho (chi them nguyen dong), cuoi cung moi ghi dong dau
 * voi so dong THUC TE roi doi phan tu len sat sau no.
 *
 *     ListOut l;
 *     list_begin(&l, out, cap, 64);
 *     ... list_add(&l, "ITEM|%d|%s\n", id, name);   // tra 1 khi da day
 *     return list_finish(&l, "200|%d\n", l.count);
 */
#ifndef LIST_OUT_H
#define LIST_OUT_H

#include <stddef.h>

typedef struct {
    char  *out;
    size_t cap;
    size_t reserve; /* khoang danh cho dong dau */
    size_t len;     /* vi tri ghi tiep theo, tinh tu dau out */
    int    count;   /* so dong phan tu da ghi tron ven */
    int    full;
} ListOut;

/* reserve phai du cho dong dau dai nhat (tinh ca '\n'). */
void list_begin(ListOut *l, char *out, size_t cap, size_t reserve);

/* Them mot dong phan tu. Tra 0 neu da them, 1 neu het cho (khong them gi). */
int list_add(ListOut *l, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

/* Ghi dong dau va tra ve tong do dai phan hoi; -1 neu dong dau qua dai. */
int list_finish(ListOut *l, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

#endif /* LIST_OUT_H */
