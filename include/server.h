/*
 * server.h - Vong lap epoll, quan ly ket noi va bo dem gui.
 * Nguoi phu trach: A
 */
#ifndef SERVER_H
#define SERVER_H

#include <stddef.h>
#include <time.h>

#include "protocol.h"

#define MAX_CLIENTS      1024        /* cung la gioi han fd           */
#define DEFAULT_PORT     5500
#define IDLE_TIMEOUT_SEC 600         /* doi bang bien moi truong cung ten */
#define FD_RESERVE       32          /* fd danh cho epoll, SQLite, /dev/urandom */
#define OUT_BUF_INIT     4096
#define OUT_BUF_MAX      (1024 * 1024) /* hang doi gui toi da moi client */

/* Bo dem gui cho mot client. Du lieu dang cho nam o [off, off + len). */
typedef struct {
    char  *data;
    size_t cap;
    size_t off;
    size_t len;
} OutBuf;

typedef struct {
    int        fd;
    int        in_use;
    unsigned   events;      /* co epoll dang dang ky */
    Session    sess;
    LineBuffer in;
    OutBuf     out;
    time_t     last_active;
    char       peer[48];    /* "ip:port", dung de ghi log */
} Client;

/* Bang client, danh chi muc theo fd. session.c duyet mang nay. */
extern Client g_clients[MAX_CLIENTS];

/* Chay server tren cong port. Tra 0 khi dung binh thuong, -1 neu loi. */
int server_run(int port);

/* Tra client dang mo tren fd, hoac NULL. */
Client *client_by_fd(int fd);

/* Tra client dang dang nhap bang user_id, hoac NULL. */
Client *client_by_user(int user_id);

/* Dua du lieu vao hang doi gui roi thu gui ngay. Tra 0 ok, -1 loi. */
int client_queue(Client *c, const char *data, size_t n);

/* Dong ket noi va don dep. reason chi dung de ghi log. */
void client_close(Client *c, const char *reason);

#endif /* SERVER_H */
