/*
 * server.c - Vong lap epoll, nhan ket noi, doc ghi khong chan.
 * Nguoi phu trach: A
 *
 * Ky thuat lap trinh mang dung o day:
 *   - multiplexing bang epoll, mot luong phuc vu nhieu client
 *   - socket khong chan (O_NONBLOCK), khong client nao chan ca server
 *   - bo dem doc rieng cho moi ket noi, xu ly dinh goi va tach goi TCP
 *   - hang doi gui rieng cho moi ket noi, bat EPOLLOUT khi gui chua het
 *   - dong ket noi im lang qua lau bang timeout cua epoll_wait
 */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "handlers.h"
#include "log.h"
#include "protocol.h"
#include "server.h"
#include "session.h"

Client g_clients[MAX_CLIENTS];

static int g_epfd      = -1;
static int g_listen_fd = -1;

static int g_fd_limit     = MAX_CLIENTS; /* tu choi client co fd >= muc nay */
static int g_idle_timeout = IDLE_TIMEOUT_SEC;

static volatile sig_atomic_t g_stop = 0;

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1;
}

/* ------------------------------------------------------------------ */
/* Tien ich socket                                                     */
/* ------------------------------------------------------------------ */

static int set_nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0)
        return -1;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static int make_listen_socket(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        log_error("socket(): %s", strerror(errno));
        return -1;
    }

    int yes = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes) < 0)
        log_warn("SO_REUSEADDR: %s", strerror(errno));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port        = htons((uint16_t)port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof addr) < 0) {
        log_error("bind(cong %d): %s", port, strerror(errno));
        close(fd);
        return -1;
    }

    if (listen(fd, SOMAXCONN) < 0) {
        log_error("listen(): %s", strerror(errno));
        close(fd);
        return -1;
    }

    if (set_nonblocking(fd) < 0) {
        log_error("set_nonblocking(listen): %s", strerror(errno));
        close(fd);
        return -1;
    }
    return fd;
}

/*
 * Chua lai FD_RESERVE fd cho server. Neu de client dung het fd thi accept()
 * tra EMFILE, ket noi van nam trong hang doi va epoll bao lien tuc lam CPU
 * 100%, dong thoi SQLite khong mo duoc file journal.
 */
static void setup_fd_limit(void)
{
    struct rlimit rl;
    if (getrlimit(RLIMIT_NOFILE, &rl) < 0)
        return;

    rlim_t want = MAX_CLIENTS + FD_RESERVE;
    if (rl.rlim_cur < want) {
        rl.rlim_cur = rl.rlim_max < want ? rl.rlim_max : want;
        if (setrlimit(RLIMIT_NOFILE, &rl) < 0)
            log_warn("setrlimit(NOFILE): %s", strerror(errno));
        getrlimit(RLIMIT_NOFILE, &rl);
    }
    if (rl.rlim_cur < want)
        g_fd_limit = (int)rl.rlim_cur - FD_RESERVE;
    log_info("nhan client co fd < %d", g_fd_limit);
}

/* Chi goi epoll_ctl khi tap co thuc su doi. */
static void epoll_want(Client *c, unsigned events)
{
    if (c->events == events)
        return;

    struct epoll_event ev;
    memset(&ev, 0, sizeof ev);
    ev.events  = events;
    ev.data.fd = c->fd;

    if (epoll_ctl(g_epfd, EPOLL_CTL_MOD, c->fd, &ev) < 0) {
        log_warn("epoll_ctl(MOD, fd %d): %s", c->fd, strerror(errno));
        return;
    }
    c->events = events;
}

/* ------------------------------------------------------------------ */
/* Bo dem gui                                                          */
/* ------------------------------------------------------------------ */

static void out_free(OutBuf *o)
{
    free(o->data);
    o->data = NULL;
    o->cap  = 0;
    o->off  = 0;
    o->len  = 0;
}

/* Don phan da gui ve dau bo dem de khoi phinh to. */
static void out_compact(OutBuf *o)
{
    if (o->off == 0)
        return;
    if (o->len > 0)
        memmove(o->data, o->data + o->off, o->len);
    o->off = 0;
}

static int out_append(OutBuf *o, const char *data, size_t n)
{
    if (n == 0)
        return 0;

    if (o->off > 0 && o->off + o->len + n > o->cap)
        out_compact(o);

    if (o->off + o->len + n > o->cap) {
        size_t want = o->cap ? o->cap : OUT_BUF_INIT;
        while (want < o->len + n)
            want *= 2;
        if (want > OUT_BUF_MAX)
            return -1; /* client doc qua cham, hang doi vuot muc cho phep */

        char *p = realloc(o->data, want);
        if (p == NULL)
            return -1;
        o->data = p;
        o->cap  = want;
    }

    memcpy(o->data + o->off + o->len, data, n);
    o->len += n;
    return 0;
}

/* Gui toi da co the. Con lai thi bat EPOLLOUT de gui tiep sau. */
static int client_flush(Client *c)
{
    while (c->out.len > 0) {
        ssize_t n = send(c->fd, c->out.data + c->out.off, c->out.len, MSG_NOSIGNAL);

        if (n > 0) {
            c->out.off += (size_t)n;
            c->out.len -= (size_t)n;
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            epoll_want(c, EPOLLIN | EPOLLOUT);
            return 0;
        }
        client_close(c, strerror(errno));
        return -1;
    }

    out_compact(&c->out);
    epoll_want(c, EPOLLIN);
    return 0;
}

int client_queue(Client *c, const char *data, size_t n)
{
    if (c == NULL || !c->in_use)
        return -1;

    if (out_append(&c->out, data, n) < 0) {
        client_close(c, "hang doi gui day");
        return -1;
    }
    return client_flush(c);
}

/* ------------------------------------------------------------------ */
/* Vong doi client                                                     */
/* ------------------------------------------------------------------ */

Client *client_by_fd(int fd)
{
    if (fd < 0 || fd >= MAX_CLIENTS)
        return NULL;
    return g_clients[fd].in_use ? &g_clients[fd] : NULL;
}

Client *client_by_user(int user_id)
{
    if (user_id < 0)
        return NULL;

    for (int fd = 0; fd < MAX_CLIENTS; fd++) {
        if (g_clients[fd].in_use && g_clients[fd].sess.user_id == user_id)
            return &g_clients[fd];
    }
    return NULL;
}

void client_close(Client *c, const char *reason)
{
    if (c == NULL || !c->in_use)
        return;

    log_info("dong ket noi fd %d (%s)%s%s: %s", c->fd, c->peer,
             c->sess.user_id >= 0 ? ", user " : "",
             c->sess.user_id >= 0 ? c->sess.username : "",
             reason ? reason : "khong ro");

    epoll_ctl(g_epfd, EPOLL_CTL_DEL, c->fd, NULL);
    close(c->fd);

    out_free(&c->out);
    memset(c, 0, sizeof *c);
    c->fd            = -1;
    c->sess.user_id  = -1;
}

static void accept_new(void)
{
    for (;;) {
        struct sockaddr_in addr;
        socklen_t          len = sizeof addr;

        int fd = accept(g_listen_fd, (struct sockaddr *)&addr, &len);
        if (fd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                return;
            if (errno == EINTR || errno == ECONNABORTED)
                continue;
            log_warn("accept(): %s", strerror(errno));
            return;
        }

        if (fd >= g_fd_limit) {
            const char *msg = "500|Server quá tải\n";
            send(fd, msg, strlen(msg), MSG_NOSIGNAL);
            close(fd);
            log_warn("tu choi ket noi: fd %d vuot gioi han %d", fd, g_fd_limit);
            continue;
        }

        if (set_nonblocking(fd) < 0) {
            log_warn("set_nonblocking(fd %d): %s", fd, strerror(errno));
            close(fd);
            continue;
        }

        int yes = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes);

        Client *c = &g_clients[fd];
        memset(c, 0, sizeof *c);
        c->fd           = fd;
        c->in_use       = 1;
        c->events       = 0;
        c->last_active  = time(NULL);
        c->sess.fd      = fd;
        c->sess.user_id = -1;
        lb_init(&c->in);

        char ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &addr.sin_addr, ip, sizeof ip);
        snprintf(c->peer, sizeof c->peer, "%s:%u", ip, (unsigned)ntohs(addr.sin_port));

        struct epoll_event ev;
        memset(&ev, 0, sizeof ev);
        ev.events  = EPOLLIN;
        ev.data.fd = fd;

        if (epoll_ctl(g_epfd, EPOLL_CTL_ADD, fd, &ev) < 0) {
            log_warn("epoll_ctl(ADD, fd %d): %s", fd, strerror(errno));
            close(fd);
            memset(c, 0, sizeof *c);
            continue;
        }
        c->events = EPOLLIN;

        log_info("ket noi moi fd %d tu %s (dang mo: %d)", fd, c->peer,
                 session_count_clients());
    }
}

/* ------------------------------------------------------------------ */
/* Doc va xu ly lenh                                                   */
/* ------------------------------------------------------------------ */

/* Lay het cac dong hoan chinh trong bo dem ra xu ly. */
static void drain_lines(Client *c)
{
    static char out[PROTO_OUT_MAX]; /* dung static de khoi ton stack */
    char        line[PROTO_MAX_LINE + 1];

    for (;;) {
        int r = lb_next(&c->in, line, sizeof line);
        if (r == 0)
            return;

        if (r < 0) {
            int n = proto_error(out, sizeof out, RES_BAD_REQUEST, "Dòng quá dài");
            if (client_queue(c, out, (size_t)n) < 0)
                return;
            continue;
        }

        c->last_active = time(NULL);

        if (line[0] == '\0')
            continue; /* dong trang, bo qua */

        int n = dispatch(&c->sess, line, out, sizeof out);
        if (n <= 0)
            n = proto_error(out, sizeof out, RES_SERVER_ERROR, "Lỗi server");

        if (client_queue(c, out, (size_t)n) < 0)
            return; /* client da bi dong */
    }
}

static void on_readable(Client *c)
{
    char buf[8192];

    for (;;) {
        ssize_t n = recv(c->fd, buf, sizeof buf, 0);

        if (n == 0) {
            client_close(c, "client dong ket noi");
            return;
        }
        if (n < 0) {
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                return;
            client_close(c, strerror(errno));
            return;
        }

        /*
         * Nap va lay xen ke nhau: mot lan recv co the chua nhieu lenh
         * (dinh goi) hoac nua lenh (tach goi). lb_feed co the nhan it hon
         * so byte dua vao khi bo dem day, phan con lai nap o vong sau.
         */
        size_t off = 0;
        while (off < (size_t)n) {
            off += lb_feed(&c->in, buf + off, (size_t)n - off);
            drain_lines(c);
            if (!c->in_use)
                return;
        }
        drain_lines(c);
        if (!c->in_use)
            return;
    }
}

static void on_writable(Client *c)
{
    client_flush(c);
}

/* ------------------------------------------------------------------ */
/* Dong ket noi im lang qua lau                                        */
/* ------------------------------------------------------------------ */

static void sweep_idle(void)
{
    time_t now = time(NULL);

    for (int fd = 0; fd < MAX_CLIENTS; fd++) {
        Client *c = &g_clients[fd];
        if (!c->in_use)
            continue;
        if (now - c->last_active < g_idle_timeout)
            continue;

        /* NOTI vi day khong phai phan hoi cua lenh nao. Con du lieu gui do
         * dang thi thoi, tranh chen vao giua mot dong. */
        const char *msg = "NOTI|IDLE_TIMEOUT|Ngắt kết nối vì im lặng quá lâu\n";
        if (c->out.len == 0)
            send(c->fd, msg, strlen(msg), MSG_NOSIGNAL);
        client_close(c, "qua thoi gian cho");
    }
}

/* ------------------------------------------------------------------ */
/* Vong lap chinh                                                      */
/* ------------------------------------------------------------------ */

int server_run(int port)
{
    struct sigaction sa;

    /* Ghi vao socket da dong tra EPIPE thay vi giet tien trinh. */
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = SIG_IGN;
    sigaction(SIGPIPE, &sa, NULL);

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    for (int i = 0; i < MAX_CLIENTS; i++) {
        g_clients[i].fd           = -1;
        g_clients[i].sess.user_id = -1;
    }

    const char *idle = getenv("IDLE_TIMEOUT_SEC");
    if (idle != NULL && atoi(idle) > 0)
        g_idle_timeout = atoi(idle);
    setup_fd_limit();

    g_listen_fd = make_listen_socket(port);
    if (g_listen_fd < 0)
        return -1;

    g_epfd = epoll_create1(0);
    if (g_epfd < 0) {
        log_error("epoll_create1(): %s", strerror(errno));
        close(g_listen_fd);
        return -1;
    }

    struct epoll_event ev;
    memset(&ev, 0, sizeof ev);
    ev.events  = EPOLLIN;
    ev.data.fd = g_listen_fd;

    if (epoll_ctl(g_epfd, EPOLL_CTL_ADD, g_listen_fd, &ev) < 0) {
        log_error("epoll_ctl(ADD, listen): %s", strerror(errno));
        close(g_listen_fd);
        close(g_epfd);
        return -1;
    }

    log_info("server dang lang nghe tren cong %d", port);

    struct epoll_event events[64];

    while (!g_stop) {
        int n = epoll_wait(g_epfd, events, 64, 1000);

        if (n < 0) {
            if (errno == EINTR)
                continue;
            log_error("epoll_wait(): %s", strerror(errno));
            break;
        }

        for (int i = 0; i < n; i++) {
            int fd = events[i].data.fd;

            if (fd == g_listen_fd) {
                accept_new();
                continue;
            }

            Client *c = client_by_fd(fd);
            if (c == NULL)
                continue;

            if (events[i].events & (EPOLLHUP | EPOLLERR)) {
                client_close(c, "ket noi loi hoac bi dong");
                continue;
            }
            if (events[i].events & EPOLLOUT) {
                on_writable(c);
                if (!c->in_use)
                    continue;
            }
            if (events[i].events & EPOLLIN)
                on_readable(c);
        }

        sweep_idle();
    }

    log_info("dang tat server...");

    for (int fd = 0; fd < MAX_CLIENTS; fd++) {
        if (g_clients[fd].in_use)
            client_close(&g_clients[fd], "server tat");
    }

    close(g_listen_fd);
    close(g_epfd);
    return 0;
}
