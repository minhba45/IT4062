/*
 * joins.c - REQUEST_JOIN, LIST_REQUESTS, ACCEPT_REQUEST.
 * Nguoi phu trach: B
 *
 * Thu tu kiem tra chung cua nhom (cung tinh huong luon ra cung ma):
 *   400 du lieu -> 401 (dispatcher) -> 404 -> 403 -> 410 -> 409
 * Thong bao real-time chi day SAU khi da ghi CSDL thanh cong.
 */
#include <string.h>

#include "db.h"
#include "handlers.h"
#include "list_out.h"
#include "log.h"
#include "protocol.h"
#include "session.h"

#define LIST_HEAD_RESERVE 32

int handle_request_join(Session *s, const Request *req, char *out, size_t cap)
{
    int event_id;
    if (proto_parse_id(req->args[0], &event_id) < 0)
        return proto_error(out, cap, RES_BAD_REQUEST, "event_id khong hop le");

    Event ev;
    int   rc = db_get_event(event_id, &ev);
    if (rc == -1)
        return proto_error(out, cap, RES_NOT_FOUND, "Khong co su kien nay");
    if (rc < 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Loi CSDL");

    int member = db_is_member(event_id, s->user_id);
    if (member < 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Loi CSDL");
    if (member)
        return proto_error(out, cap, RES_CONFLICT, "Ban da la thanh vien cua su kien nay");

    int pending = db_has_pending_request(event_id, s->user_id);
    if (pending < 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Loi CSDL");
    if (pending)
        return proto_error(out, cap, RES_CONFLICT, "Ban da gui yeu cau, dang cho duyet");

    int invited = db_has_pending_invite(event_id, s->user_id);
    if (invited < 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Loi CSDL");
    if (invited)
        return proto_error(out, cap, RES_CONFLICT, "Ban da duoc moi, hay chap nhan loi moi");

    int request_id = db_create_request(event_id, s->user_id);
    if (request_id < 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Loi CSDL");
    if (request_id == 0) /* chi xay ra neu kiem tra o tren bi lot */
        return proto_error(out, cap, RES_CONFLICT, "Ban da gui yeu cau, dang cho duyet");

    log_info("user %d gui yeu cau %d vao su kien %d", s->user_id, request_id, event_id);

    /* Da ghi xong (autocommit), bao cho chu su kien neu dang online. */
    push_to_userf(ev.owner_id, "NOTI|NEW_REQUEST|%d|%d|%s|%s", request_id, event_id, ev.name,
                  s->username);

    return proto_appendf(out, cap, 0, "%d|%d\n", RES_CREATED, request_id);
}

/* --- LIST_REQUESTS ------------------------------------------------------- */

static int add_request_item(const RequestRow *r, void *ctx)
{
    /* ITEM|request_id|event_id|ten su kien|nguoi gui|thoi diem gui */
    return list_add(ctx, "ITEM|%d|%d|%s|%s|%s\n", r->request_id, r->event_id, r->event_name,
                    r->username, r->created_at);
}

int handle_list_requests(Session *s, const Request *req, char *out, size_t cap)
{
    (void)req;

    ListOut l;
    list_begin(&l, out, cap, LIST_HEAD_RESERVE);
    if (db_list_requests_for_owner(s->user_id, add_request_item, &l) < 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Loi CSDL");
    return list_finish(&l, "%d|%d\n", RES_OK, l.count);
}

/* --- ACCEPT_REQUEST ------------------------------------------------------ */

int handle_accept_request(Session *s, const Request *req, char *out, size_t cap)
{
    int request_id;
    if (proto_parse_id(req->args[0], &request_id) < 0)
        return proto_error(out, cap, RES_BAD_REQUEST, "request_id khong hop le");

    JoinRequest jr;
    int         found = db_get_request(request_id, &jr);
    if (found < 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Loi CSDL");
    if (found == 0)
        return proto_error(out, cap, RES_NOT_FOUND, "Khong co yeu cau nay");

    Event ev;
    int   rc = db_get_event(jr.event_id, &ev);
    if (rc == -1)
        return proto_error(out, cap, RES_NOT_FOUND, "Khong co su kien nay");
    if (rc < 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Loi CSDL");

    if (ev.owner_id != s->user_id)
        return proto_error(out, cap, RES_FORBIDDEN, "Chi chu su kien moi duoc duyet yeu cau");

    if (strcmp(jr.status, "PENDING") != 0)
        return proto_error(out, cap, RES_GONE, "Yeu cau da duoc xu ly");

    rc = db_accept_request(request_id);
    if (rc < 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Loi CSDL");
    if (rc == 1)
        return proto_error(out, cap, RES_GONE, "Yeu cau da duoc xu ly");

    log_info("user %d duyet yeu cau %d, user %d vao su kien %d", s->user_id, request_id,
             jr.user_id, jr.event_id);

    /* Transaction da COMMIT, bao cho nguoi gui yeu cau. */
    push_to_userf(jr.user_id, "NOTI|REQUEST_ACCEPTED|%d|%d|%s", request_id, jr.event_id,
                  ev.name);

    return proto_appendf(out, cap, 0, "%d|%d\n", RES_OK, jr.event_id);
}
