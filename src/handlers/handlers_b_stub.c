/*
 * handlers_b_stub.c - CHO B THAY THE.
 *
 * REGISTER va LOGIN chay tam bang bo nho de A thu duoc session va day
 * thong bao. Cac lenh con lai tra 500 cho den khi B cai dat that.
 *
 * B tach thanh cac file that, vi du:
 *   src/handlers/auth.c    REGISTER, LOGIN
 *   src/handlers/events.c  CREATE_EVENT, LIST_*, EVENT_DETAIL
 *   src/handlers/joins.c   REQUEST_JOIN, LIST_REQUESTS, ACCEPT_REQUEST
 * roi xoa file nay.
 */
#include <string.h>

#include "db.h"
#include "handlers.h"
#include "protocol.h"
#include "session.h"

int stub_add_user(const char *username, const char *password);
int stub_check_password(const char *username, const char *password);

static int not_done(char *out, size_t cap, const char *who)
{
    return proto_appendf(out, cap, 0, "%d|Chuc nang chua cai dat (phan cua %s)\n",
                         RES_SERVER_ERROR, who);
}

/* --- Tai khoan (ban tam) --------------------------------------------- */

int handle_register(Session *s, const Request *req, char *out, size_t cap)
{
    (void)s;
    const char *username = req->args[0];
    const char *password = req->args[1];

    if (!proto_valid_username(username))
        return proto_error(out, cap, RES_BAD_REQUEST, "Ten dang nhap khong hop le");
    if (!proto_valid_password(password))
        return proto_error(out, cap, RES_BAD_REQUEST, "Mat khau khong hop le");

    int rc = stub_add_user(username, password);
    if (rc == -2)
        return proto_error(out, cap, RES_CONFLICT, "Ten dang nhap da ton tai");
    if (rc < 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Khong tao duoc tai khoan");

    return proto_error(out, cap, RES_CREATED, "Dang ky thanh cong");
}

int handle_login(Session *s, const Request *req, char *out, size_t cap)
{
    const char *username = req->args[0];
    const char *password = req->args[1];

    if (s->user_id >= 0)
        return proto_error(out, cap, RES_ALREADY_LOGIN, "Phien nay da dang nhap");

    int user_id = stub_check_password(username, password);
    if (user_id < 0)
        return proto_error(out, cap, RES_BAD_CREDS,
                           "Sai ten dang nhap hoac mat khau");

    if (session_login(s, user_id, username) < 0)
        return proto_error(out, cap, RES_ALREADY_LOGIN,
                           "Tai khoan dang dang nhap o noi khac");

    return proto_appendf(out, cap, 0, "%d|%d|%s\n", RES_OK, user_id, username);
}

/* --- Su kien ---------------------------------------------------------- */

int handle_create_event(Session *s, const Request *req, char *out, size_t cap)
{
    (void)s;
    (void)req;
    return not_done(out, cap, "B");
}

int handle_list_events(Session *s, const Request *req, char *out, size_t cap)
{
    (void)s;
    (void)req;
    return not_done(out, cap, "B");
}

int handle_list_my_events(Session *s, const Request *req, char *out, size_t cap)
{
    (void)s;
    (void)req;
    return not_done(out, cap, "B");
}

int handle_event_detail(Session *s, const Request *req, char *out, size_t cap)
{
    (void)s;
    (void)req;
    return not_done(out, cap, "B");
}

/* --- Yeu cau tham gia ------------------------------------------------- */

int handle_request_join(Session *s, const Request *req, char *out, size_t cap)
{
    (void)s;
    (void)req;
    return not_done(out, cap, "B");
}

int handle_list_requests(Session *s, const Request *req, char *out, size_t cap)
{
    (void)s;
    (void)req;
    return not_done(out, cap, "B");
}

int handle_accept_request(Session *s, const Request *req, char *out, size_t cap)
{
    (void)s;
    (void)req;
    return not_done(out, cap, "B");
}
