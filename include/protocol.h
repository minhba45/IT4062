/*
 * protocol.h - Thu vien protocol dung chung cho server va client.
 * Nguoi phu trach: A
 *
 * Moi message la mot dong van ban UTF-8 ket thuc bang '\n',
 * cac truong cach nhau bang dau gach dung '|'.
 */
#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Gioi han                                                            */
/* ------------------------------------------------------------------ */

#define PROTO_MAX_LINE 2048 /* do dai toi da mot dong, tinh ca '\n' */
#define PROTO_MAX_ARGS 8    /* so tham so toi da sau ten lenh       */
#define PROTO_DELIM    '|'

#define PROTO_USERNAME_MIN 3
#define PROTO_USERNAME_MAX 32
#define PROTO_PASSWORD_MIN 6
#define PROTO_PASSWORD_MAX 64
#define PROTO_NAME_MAX     100
#define PROTO_LOCATION_MAX 200
#define PROTO_DESC_MAX     1000

/* Kich thuoc bo dem phan hoi cua mot lenh (phan hoi danh sach co nhieu dong). */
#define PROTO_OUT_MAX (64 * 1024)

/*
 * So dong ITEM toi da moi lan goi LIST_*. Dong dai nhat (LIST_EVENTS) khoang
 * 400 byte nen mot trang luon nam gon trong PROTO_OUT_MAX. Nhan du mot trang
 * thi goi tiep "LIST_...|<ID o dong ITEM cuoi>" de lay trang sau.
 */
#define PROTO_PAGE_SIZE 100

/* ------------------------------------------------------------------ */
/* Ma phan hoi                                                         */
/* ------------------------------------------------------------------ */

enum {
    RES_OK            = 200, /* thanh cong                            */
    RES_CREATED       = 201, /* tao moi thanh cong                    */
    RES_BAD_REQUEST   = 400, /* sai cu phap hoac du lieu khong hop le */
    RES_UNAUTHORIZED  = 401, /* chua dang nhap                        */
    RES_BAD_CREDS     = 402, /* sai ten dang nhap hoac mat khau       */
    RES_FORBIDDEN     = 403, /* khong co quyen                        */
    RES_NOT_FOUND     = 404, /* khong ton tai                         */
    RES_CONFLICT      = 409, /* trung lap, xung dot                   */
    RES_GONE          = 410, /* da duoc xu ly                         */
    RES_ALREADY_LOGIN = 411, /* da dang nhap                          */
    RES_SERVER_ERROR  = 500  /* loi server                            */
};

/* ------------------------------------------------------------------ */
/* Kieu du lieu dung chung giua cac module                             */
/* ------------------------------------------------------------------ */

/* Trang thai mot ket noi. A tao va huy; B dat user_id khi LOGIN. */
typedef struct {
    int  fd;
    int  user_id; /* -1 = chua dang nhap */
    char username[PROTO_USERNAME_MAX + 1];
} Session;

/* Mot lenh da duoc tach truong. Cac con tro tro thang vao dong goc. */
typedef struct {
    char *cmd;
    char *args[PROTO_MAX_ARGS];
    int   argc;
} Request;

/*
 * Handler ghi toan bo phan hoi (co the nhieu dong, moi dong ket thuc
 * bang '\n') vao out, tra ve so byte da ghi. Tra 0 hoac so am nghia la
 * loi, dispatcher se thay bang 500.
 */
typedef int (*Handler)(Session *s, const Request *req, char *out, size_t cap);

/* Mot dong trong bang dispatch cua A. */
typedef struct {
    const char *cmd;
    Handler     fn;
    int         argc;       /* so tham so bat buoc       */
    int         need_login; /* 1 = phai dang nhap truoc  */
    int         optional;   /* so tham so tuy chon them  */
} Command;

/* ------------------------------------------------------------------ */
/* Bo dem dong: xu ly dinh goi va tach goi TCP                         */
/* ------------------------------------------------------------------ */

#define LB_CAP (PROTO_MAX_LINE + 1)

typedef struct {
    char   buf[LB_CAP];
    size_t len;
    int    discarding; /* dang bo phan con lai cua mot dong qua dai */
    int    too_long;   /* vua bo xong mot dong qua dai              */
} LineBuffer;

void lb_init(LineBuffer *lb);

/*
 * Nap toi da co the tu data vao bo dem, tra ve so byte da nhan.
 * Co the tra 0 khi bo dem day: khi do caller phai goi lb_next de lay
 * bot dong ra roi nap tiep. Vong lap nap - lay luon tien trien.
 */
size_t lb_feed(LineBuffer *lb, const char *data, size_t n);

/*
 * Lay mot dong hoan chinh, da bo '\n' va '\r' cuoi dong.
 * Tra  1 = lay duoc, da chep vao out
 *      0 = chua du du lieu
 *     -1 = vua bo mot dong qua dai, caller nen tra 400
 */
int lb_next(LineBuffer *lb, char *out, size_t cap);

/* ------------------------------------------------------------------ */
/* Phan tich va dung message                                           */
/* ------------------------------------------------------------------ */

/*
 * Tach mot dong thanh Request. Sua doi line tai cho (chen '\0').
 * Khong dung strtok vi strtok bo qua truong rong.
 * Tra 0 neu ok, -1 neu dong rong hoac qua nhieu tham so.
 */
int proto_parse(char *line, Request *req);

/*
 * Ghi noi vao out theo dinh dang printf, tra ve tong do dai moi.
 * Dung cho phan hoi nhieu dong:
 *     int n = 0;
 *     n = proto_appendf(out, cap, n, "200|%d\n", count);
 *     n = proto_appendf(out, cap, n, "ITEM|%d|%s\n", id, name);
 *     return n;
 * Neu vuot cap thi cat bot, khong bao gio tran bo dem.
 */
int proto_appendf(char *out, size_t cap, int len, const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));

/* Viet tat cho mot dong loi: "<code>|<msg>\n". */
int proto_error(char *out, size_t cap, int code, const char *msg);

/* ------------------------------------------------------------------ */
/* Kiem tra du lieu                                                    */
/* ------------------------------------------------------------------ */

/* Khong chua '|', '\r', '\n'. */
int proto_field_ok(const char *s);

/* 3-32 ky tu, chi gom chu cai, chu so va '_'. */
int proto_valid_username(const char *s);

/* 6-64 byte, khong chua '|'. */
int proto_valid_password(const char *s);

/* Dung dinh dang 'YYYY-MM-DD HH:MM' va la ngay gio co that. */
int proto_valid_datetime(const char *s);

/* Chuoi so nguyen duong. Tra 0 va dat *out neu hop le, -1 neu khong. */
int proto_parse_id(const char *s, int *out);

/*
 * Con tro trang cua lenh LIST_*: khong co tham so thi *after = 0 (trang dau),
 * co thi phai la ID hop le. Tra 0 neu ok, -1 neu khong.
 */
int proto_parse_after(const Request *req, int *after);

#ifdef __cplusplus
}
#endif

#endif /* PROTOCOL_H */
