/*
 * dispatch.c - Bang lenh va dinh tuyen toi handler cua B va C.
 * Nguoi phu trach: A
 *
 * Them lenh moi: khai bao handler trong include/handlers.h roi them
 * mot dong vao g_commands. Khong sua gi khac.
 */
#include <stddef.h>
#include <string.h>

#include "handlers.h"
#include "log.h"
#include "protocol.h"
#include "session.h"

/* LOGOUT thuoc phan session nen A tu xu ly tai day. */
static int handle_logout(Session *s, const Request *req, char *out, size_t cap)
{
    (void)req;
    session_logout(s);
    return proto_error(out, cap, RES_OK, "Đã đăng xuất");
}

/*
 * PING: client gui dinh ky de server biet ket noi con song. Viec nhan duoc
 * mot dong da cap nhat last_active (server.c) nen o day chi can tra loi.
 */
static int handle_ping(Session *s, const Request *req, char *out, size_t cap)
{
    (void)s;
    (void)req;
    return proto_error(out, cap, RES_OK, "PONG");
}

/*  ten lenh        handler         so tham so  can dang nhap  tham so tuy chon */
static const Command g_commands[] = {
    { "PING",           handle_ping,           0, 0, 0 },
    { "REGISTER",       handle_register,       2, 0, 0 },
    { "LOGIN",          handle_login,          2, 0, 0 },
    { "LOGOUT",         handle_logout,         0, 1, 0 },

    { "CREATE_EVENT",   handle_create_event,   4, 1, 0 },
    { "LIST_EVENTS",    handle_list_events,    0, 1, 1 },
    { "LIST_MY_EVENTS", handle_list_my_events, 0, 1, 1 },
    { "EVENT_DETAIL",   handle_event_detail,   1, 1, 0 },

    { "REQUEST_JOIN",   handle_request_join,   1, 1, 0 },
    { "LIST_REQUESTS",  handle_list_requests,  0, 1, 1 },
    { "ACCEPT_REQUEST", handle_accept_request, 1, 1, 0 },

    { "INVITE",         handle_invite,         2, 1, 0 },
    { "LIST_INVITES",   handle_list_invites,   0, 1, 1 },
    { "ACCEPT_INVITE",  handle_accept_invite,  1, 1, 0 },
    { "DECLINE_INVITE", handle_decline_invite, 1, 1, 0 },
};

#define N_COMMANDS (sizeof g_commands / sizeof g_commands[0])

static const Command *find_command(const char *name)
{
    for (size_t i = 0; i < N_COMMANDS; i++) {
        if (strcmp(g_commands[i].cmd, name) == 0)
            return &g_commands[i];
    }
    return NULL;
}

int dispatch(Session *s, char *line, char *out, size_t cap)
{
    Request req;

    if (proto_parse(line, &req) < 0)
        return proto_error(out, cap, RES_BAD_REQUEST, "Cú pháp không hợp lệ");

    const Command *cmd = find_command(req.cmd);
    if (cmd == NULL) {
        log_debug("fd %d: lenh la '%s'", s->fd, req.cmd);
        return proto_error(out, cap, RES_BAD_REQUEST, "Lệnh không hợp lệ");
    }

    if (req.argc < cmd->argc || req.argc > cmd->argc + cmd->optional)
        return proto_appendf(out, cap, 0, "%d|Lệnh %s cần đúng %d tham số\n",
                             RES_BAD_REQUEST, cmd->cmd, cmd->argc);

    /* Invitation data errors precede authentication errors, per protocol. */
    if (cmd->fn == handle_invite || cmd->fn == handle_accept_invite ||
        cmd->fn == handle_decline_invite) {
        int id;
        if (proto_parse_id(req.args[0], &id) < 0 ||
            (cmd->fn == handle_invite && !proto_valid_username(req.args[1])))
            return proto_error(out, cap, RES_BAD_REQUEST, "Dữ liệu lời mời không hợp lệ");
    }

    if (cmd->need_login && s->user_id < 0)
        return proto_error(out, cap, RES_UNAUTHORIZED, "Chưa đăng nhập");

    int n = cmd->fn(s, &req, out, cap);
    if (n <= 0)
        return proto_error(out, cap, RES_SERVER_ERROR, "Lỗi server");

    log_debug("fd %d user %d: %s -> %.3s", s->fd, s->user_id, cmd->cmd, out);
    return n;
}
