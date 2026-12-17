/*
 * db.h - Tang truy xuat CSDL (SQLite, file events.db).
 * Nguoi phu trach: B (rieng cac ham ve loi moi la cua C).
 *
 * Quy uoc gia tri tra ve cho moi ham db_*: so am la loi CSDL, khi do
 * handler tra 500. Cac gia tri con lai theo mo ta tung ham.
 * Ngoai le giu tu ban dau: db_get_user_id va db_get_event tra -1 khi
 * KHONG CO, va -2 khi loi CSDL.
 *
 * Server chay mot luong (epoll) nen chi co mot ket noi SQLite toan cuc,
 * khong can khoa.
 *
 * Moc thoi gian trong CSDL luu dang "YYYY-MM-DD HH:MM" gio dia phuong,
 * in thang ra protocol va so sanh chuoi = so sanh thoi gian.
 */
#ifndef DB_H
#define DB_H

#include "protocol.h"

struct sqlite3;

#define DB_TIME_LEN 16 /* "YYYY-MM-DD HH:MM" */

typedef struct {
    int  event_id;
    int  owner_id;
    char owner_name[PROTO_USERNAME_MAX + 1];
    char name[PROTO_NAME_MAX + 1];
    char start_time[20]; /* "YYYY-MM-DD HH:MM" */
    char location[PROTO_LOCATION_MAX + 1];
    char description[PROTO_DESC_MAX + 1];
} Event;

/* --- Vong doi, B lam ------------------------------------------------- */
int  db_open(const char *path);
void db_close(void);

/*
 * Transaction dung chung cho B va C. Khong long nhau: ACCEPT_REQUEST
 * (B) va ACCEPT_INVITE (C) moi ben tu BEGIN mot lan roi goi ham cua ben
 * kia; cac ham db_* duoi day KHONG tu mo transaction (tru khi ghi ro).
 */
int  db_begin(void);    /* BEGIN IMMEDIATE. 0 ok, -1 loi */
int  db_commit(void);   /* 0 ok, -1 loi (da tu ROLLBACK)  */
void db_rollback(void);

/* Ket noi SQLite dang mo, de C viet truy van bang invitations. */
struct sqlite3 *db_handle(void);

/* --- B cung cap, C goi ----------------------------------------------- */
int db_get_user_id(const char *username);               /* -1 neu khong co      */
int db_get_event(int event_id, Event *out);             /* 0 co, -1 khong co    */
int db_is_member(int event_id, int user_id);            /* 1 neu la thanh vien  */
/* role: "OWNER" hoac "MEMBER". 0 ok, 1 neu da la thanh vien. */
int db_add_member(int event_id, int user_id, const char *role);
/* Dong (CANCELLED) yeu cau dang cho cua user cho su kien. Tra so dong da dong. */
int db_close_pending_request(int event_id, int user_id);

/* --- C cung cap, B goi ----------------------------------------------- */
int db_has_pending_invite(int event_id, int user_id);   /* 1 neu dang cho       */
int db_close_pending_invitation(int event_id, int user_id);

/* --- B dung noi bo: tai khoan ---------------------------------------- */

/* Tra user_id (> 0), 0 neu username da ton tai. */
int db_create_user(const char *username, const char *hash_hex, const char *salt_hex);

/*
 * Lay thong tin dang nhap. hash_hex can 65 byte, salt_hex can 33 byte.
 * Tra 1 neu co, 0 neu khong co username nay.
 */
int db_get_user_auth(const char *username, int *user_id, char *hash_hex, char *salt_hex);

/* --- B dung noi bo: su kien ------------------------------------------ */

/* Tao su kien va them nguoi tao lam OWNER trong MOT transaction. Tra event_id. */
int db_create_event(int owner_id, const char *name, const char *start_time,
                    const char *location, const char *description);

/* Mot dong khi duyet danh sach. Con tro chi hop le trong callback. */
typedef struct {
    int         event_id;
    const char *name;
    const char *start_time;
    const char *location;
    const char *owner_name;   /* LIST_EVENTS    */
    int         member_count; /* LIST_EVENTS    */
    const char *role;         /* LIST_MY_EVENTS */
} EventRow;

typedef struct {
    const char *username;
    const char *role;
} MemberRow;

typedef struct {
    int         request_id;
    int         event_id;
    const char *event_name;
    const char *username;   /* nguoi gui yeu cau */
    const char *created_at;
} RequestRow;

/* Callback tra 0 de duyet tiep, khac 0 de dung. */
typedef int (*EventRowFn)(const EventRow *row, void *ctx);
typedef int (*MemberRowFn)(const MemberRow *row, void *ctx);
typedef int (*RequestRowFn)(const RequestRow *row, void *ctx);

/*
 * Cac ham duyet tra 0 neu ok, -1 neu loi. Danh sach phan trang: moi lan toi da
 * PROTO_PAGE_SIZE dong, bat dau ngay sau phan tu co ID la after (0 = tu dau).
 */
int db_list_events(int after, EventRowFn fn, void *ctx);  /* theo start_time, tu hom nay */
int db_list_my_events(int user_id, int after, EventRowFn fn, void *ctx); /* theo start_time */
int db_list_members(int event_id, MemberRowFn fn, void *ctx);  /* OWNER truoc     */

/* --- B dung noi bo: yeu cau tham gia --------------------------------- */

typedef struct {
    int  request_id;
    int  event_id;
    int  user_id;     /* nguoi gui */
    char status[16];  /* PENDING, ACCEPTED, REJECTED, CANCELLED */
} JoinRequest;

int db_has_pending_request(int event_id, int user_id);  /* 1 neu dang cho */

/* Tra request_id (> 0), 0 neu da co yeu cau dang cho. */
int db_create_request(int event_id, int user_id);

/* 1 neu co, 0 neu khong co. */
int db_get_request(int request_id, JoinRequest *out);

/*
 * Trong MOT transaction: dat yeu cau thanh ACCEPTED, them thanh vien,
 * dong loi moi dang cho (db_close_pending_invitation cua C).
 * Tra 0 ok, 1 neu yeu cau khong con PENDING.
 */
int db_accept_request(int request_id);

/* Yeu cau dang cho gui toi cac su kien owner_id lam chu, theo request_id. */
int db_list_requests_for_owner(int owner_id, int after, RequestRowFn fn, void *ctx);

#endif /* DB_H */
