/*
 * session.c - Quan ly phien dang nhap va day thong bao real-time.
 * Nguoi phu trach: A
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "log.h"
#include "protocol.h"
#include "server.h"
#include "session.h"

int session_login(Session *s, int user_id, const char *username)
{
    if (user_id < 0)
        return -1;

    /* Mot tai khoan chi duoc online o mot ket noi. */
    Client *other = client_by_user(user_id);
    if (other != NULL && other->fd != s->fd)
        return -1;

    s->user_id = user_id;
    snprintf(s->username, sizeof s->username, "%s", username);

    log_info("dang nhap: %s (id %d) tren fd %d, dang online: %d",
             s->username, user_id, s->fd, session_count_online());
    return 0;
}

void session_logout(Session *s)
{
    if (s->user_id < 0)
        return;

    log_info("dang xuat: %s (id %d) tren fd %d", s->username, s->user_id, s->fd);
    s->user_id     = -1;
    s->username[0] = '\0';
}

int session_is_online(int user_id)
{
    return client_by_user(user_id) != NULL;
}

int session_count_clients(void)
{
    int n = 0;
    for (int fd = 0; fd < MAX_CLIENTS; fd++) {
        if (g_clients[fd].in_use)
            n++;
    }
    return n;
}

int session_count_online(void)
{
    int n = 0;
    for (int fd = 0; fd < MAX_CLIENTS; fd++) {
        if (g_clients[fd].in_use && g_clients[fd].sess.user_id >= 0)
            n++;
    }
    return n;
}

int push_to_user(int user_id, const char *line)
{
    Client *c = client_by_user(user_id);
    if (c == NULL) {
        log_debug("khong day duoc toi user %d: dang offline", user_id);
        return 0;
    }

    char   msg[PROTO_MAX_LINE + 1];
    size_t n = (size_t)snprintf(msg, sizeof msg, "%s\n", line);
    if (n >= sizeof msg)
        n = sizeof msg - 1;

    if (client_queue(c, msg, n) < 0)
        return -1;

    log_debug("day toi user %d (fd %d): %s", user_id, c->fd, line);
    return 1;
}

int push_to_userf(int user_id, const char *fmt, ...)
{
    char line[PROTO_MAX_LINE];

    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);

    return push_to_user(user_id, line);
}
