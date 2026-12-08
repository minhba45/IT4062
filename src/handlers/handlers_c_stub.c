/*
 * handlers_c_stub.c - CHO C THAY THE.
 *
 * INVITE chi day mot NOTI de A kiem tra duong day thong bao real-time,
 * khong luu gi ca. C thay bang src/handlers/invites.c lam that roi xoa
 * file nay.
 */
#include <string.h>

#include "db.h"
#include "handlers.h"
#include "protocol.h"
#include "session.h"

static int not_done(char *out, size_t cap)
{
    return proto_appendf(out, cap, 0, "%d|Chuc nang chua cai dat (phan cua C)\n",
                         RES_SERVER_ERROR);
}

int handle_invite(Session *s, const Request *req, char *out, size_t cap)
{
    int event_id;
    if (proto_parse_id(req->args[0], &event_id) < 0)
        return proto_error(out, cap, RES_BAD_REQUEST, "event_id khong hop le");

    const char *invitee = req->args[1];
    int         target  = db_get_user_id(invitee);
    if (target < 0)
        return proto_error(out, cap, RES_NOT_FOUND, "Khong co nguoi dung nay");

    /* Ban that cua C: kiem tra quyen, ghi CSDL roi moi day thong bao. */
    push_to_userf(target, "NOTI|NEW_INVITE|%d|%d|%s|%s", 1, event_id,
                  "(stub)", s->username);

    return proto_appendf(out, cap, 0, "%d|%d\n", RES_CREATED, 1);
}

int handle_list_invites(Session *s, const Request *req, char *out, size_t cap)
{
    (void)s;
    (void)req;
    return not_done(out, cap);
}

int handle_accept_invite(Session *s, const Request *req, char *out, size_t cap)
{
    (void)s;
    (void)req;
    return not_done(out, cap);
}
