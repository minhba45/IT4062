/*
 * events.c - CREATE_EVENT, LIST_EVENTS, LIST_MY_EVENTS, EVENT_DETAIL.
 * Nguoi phu trach: B
 */
#include <string.h>

#include "db.h"
#include "handlers.h"
#include "list_out.h"
#include "log.h"
#include "protocol.h"

/* Dong dau cua danh sach chi la "200|n\n". */
#define LIST_HEAD_RESERVE 32

/* Dong dau cua EVENT_DETAIL chua ca mo ta, toi da khoang 1400 byte. */
#define DETAIL_HEAD_RESERVE PROTO_MAX_LINE

static int len_between(const char *s, size_t lo, size_t hi)
{
    size_t n = strlen(s);
    return n >= lo && n <= hi;
}

int handle_create_event(Session *s, const Request *req, char *out, size_t cap)
{
    const char *name        = req->args[0];
    const char *start_time  = req->args[1];
    const char *location    = req->args[2];
    const char *description = req->args[3];

    for (int i = 0; i < 4; i++) {
        if (!proto_field_ok(req->args[i]))
            return proto_error(out, cap, RES_BAD_REQUEST, "Du lieu chua ky tu khong hop le");
    }
    if (!len_between(name, 1, PROTO_NAME_MAX))
        return proto_error(out, cap, RES_BAD_REQUEST, "Ten su kien phai dai 1-100 byte");
    if (!proto_valid_datetime(start_time))
        return proto_error(out, cap, RES_BAD_REQUEST,
                           "Thoi diem phai co dang YYYY-MM-DD HH:MM va la ngay gio co that");
    if (!len_between(location, 1, PROTO_LOCATION_MAX))
        return proto_error(out, cap, RES_BAD_REQUEST, "Dia diem phai dai 1-200 byte");
    if (!len_between(description, 0, PROTO_DESC_MAX))
        return proto_error(out, cap, RES_BAD_REQUEST, "Mo ta toi da 1000 byte");

    int event_id = db_create_event(s->user_id, name, start_time, location, description);
    if (event_id < 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Loi CSDL");

    log_info("user %d tao su kien %d", s->user_id, event_id);
    return proto_appendf(out, cap, 0, "%d|%d\n", RES_CREATED, event_id);
}

/* --- LIST_EVENTS --------------------------------------------------------- */

static int add_event_item(const EventRow *r, void *ctx)
{
    /* ITEM|event_id|ten|thoi diem|dia diem|chu su kien|so thanh vien */
    return list_add(ctx, "ITEM|%d|%s|%s|%s|%s|%d\n", r->event_id, r->name, r->start_time,
                    r->location, r->owner_name, r->member_count);
}

int handle_list_events(Session *s, const Request *req, char *out, size_t cap)
{
    (void)s;
    (void)req;

    ListOut l;
    list_begin(&l, out, cap, LIST_HEAD_RESERVE);
    if (db_list_events(add_event_item, &l) < 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Loi CSDL");
    if (l.full)
        log_warn("LIST_EVENTS bi cat con %d dong", l.count);
    return list_finish(&l, "%d|%d\n", RES_OK, l.count);
}

/* --- LIST_MY_EVENTS ------------------------------------------------------ */

static int add_my_event_item(const EventRow *r, void *ctx)
{
    /* ITEM|event_id|ten|thoi diem|dia diem|OWNER hoac MEMBER */
    return list_add(ctx, "ITEM|%d|%s|%s|%s|%s\n", r->event_id, r->name, r->start_time,
                    r->location, r->role);
}

int handle_list_my_events(Session *s, const Request *req, char *out, size_t cap)
{
    (void)req;

    ListOut l;
    list_begin(&l, out, cap, LIST_HEAD_RESERVE);
    if (db_list_my_events(s->user_id, add_my_event_item, &l) < 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Loi CSDL");
    return list_finish(&l, "%d|%d\n", RES_OK, l.count);
}

/* --- EVENT_DETAIL -------------------------------------------------------- */

static int add_member_item(const MemberRow *r, void *ctx)
{
    return list_add(ctx, "MEMBER|%s|%s\n", r->username, r->role);
}

int handle_event_detail(Session *s, const Request *req, char *out, size_t cap)
{
    (void)s;

    int event_id;
    if (proto_parse_id(req->args[0], &event_id) < 0)
        return proto_error(out, cap, RES_BAD_REQUEST, "event_id khong hop le");

    Event ev;
    int   rc = db_get_event(event_id, &ev);
    if (rc == -1)
        return proto_error(out, cap, RES_NOT_FOUND, "Khong co su kien nay");
    if (rc < 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Loi CSDL");

    ListOut l;
    list_begin(&l, out, cap, DETAIL_HEAD_RESERVE);
    if (db_list_members(event_id, add_member_item, &l) < 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Loi CSDL");

    /* 200|event_id|ten|thoi diem|dia diem|chu su kien|mo ta|so thanh vien */
    int n = list_finish(&l, "%d|%d|%s|%s|%s|%s|%s|%d\n", RES_OK, ev.event_id, ev.name,
                        ev.start_time, ev.location, ev.owner_name, ev.description, l.count);
    if (n < 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Loi server");
    return n;
}
