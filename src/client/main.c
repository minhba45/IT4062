/* Linux CLI: poll stdin + nonblocking socket, exactly one outstanding command. */
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "client_commands.h"
#include "protocol.h"

static long long milliseconds(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (long long)t.tv_sec*1000+t.tv_nsec/1000000;
}

static int connect_server(const char *host, const char *port)
{
    struct addrinfo hints={.ai_family=AF_UNSPEC,.ai_socktype=SOCK_STREAM}, *list;
    int rc=getaddrinfo(host,port,&hints,&list);
    if (rc) { fprintf(stderr,"Địa chỉ: %s\n",gai_strerror(rc)); return -1; }
    int fd=-1;
    for (struct addrinfo *p=list;p;p=p->ai_next) {
        fd=socket(p->ai_family,p->ai_socktype,p->ai_protocol);
        if (fd<0) continue;
        int flags=fcntl(fd,F_GETFL,0);
        if (flags<0 || fcntl(fd,F_SETFL,flags|O_NONBLOCK)<0) { close(fd); fd=-1; continue; }
        rc=connect(fd,p->ai_addr,p->ai_addrlen);
        if (rc<0 && errno==EINPROGRESS) {
            struct pollfd pollfd={.fd=fd,.events=POLLOUT};
            do { rc=poll(&pollfd,1,5000); } while (rc<0 && errno==EINTR);
            int error=0; socklen_t size=sizeof error;
            if (rc>0 && getsockopt(fd,SOL_SOCKET,SO_ERROR,&error,&size)==0 && !error) rc=0;
            else rc=-1;
        }
        if (!rc) break;
        close(fd); fd=-1;
    }
    freeaddrinfo(list);
    return fd;
}

static int count_value(const char *s, int *value)
{
    if (!strcmp(s,"0")) { *value=0; return 0; }
    return proto_parse_id(s,value);
}

/* NOTI never consumes a response header or an ITEM/MEMBER count. */
static int receive_line(char *line, const char *command, int quiet, int *waiting, int *remaining)
{
    static int rows; /* ITEM count announced by the current header */
    char original[PROTO_MAX_LINE+1];
    snprintf(original,sizeof original,"%s",line);
    Request r;
    if (proto_parse(line,&r)<0) return -1;
    for (int i=0;i<r.argc;i++) if (!proto_field_ok(r.args[i])) return -1;
    if (!strcmp(r.cmd,"NOTI")) {
        int fields=0;
        if (r.argc && (!strcmp(r.args[0],"NEW_INVITE") || !strcmp(r.args[0],"INVITE_ACCEPTED") ||
                      !strcmp(r.args[0],"NEW_REQUEST"))) fields=5;
        else if (r.argc && !strcmp(r.args[0],"REQUEST_ACCEPTED")) fields=4;
        else if (r.argc && !strcmp(r.args[0],"IDLE_TIMEOUT")) fields=2;
        if (!fields || r.argc!=fields) return -1;
        printf("[Thông báo] %s\n",original);
        return 0;
    }
    if (!*waiting) return -1;
    if (*remaining) {
        int detail=!strcmp(command,"EVENT_DETAIL");
        int fields=detail ? 2 : !strcmp(command,"LIST_EVENTS") ? 6 : 5;
        if (strcmp(r.cmd,detail ? "MEMBER" : "ITEM") || r.argc!=fields) return -1;
        --*remaining;
    } else {
        if (strlen(r.cmd)!=3 || strspn(r.cmd,"0123456789")!=3) return -1;
        int code=atoi(r.cmd);
        if (code>=400 && code<=599) {
            if (r.argc!=1) return -1;
        } else if (code==200 || code==201) {
            if (!strncmp(command,"LIST_",5)) {
                if (code!=200 || r.argc!=1 || count_value(r.args[0],remaining)<0) return -1;
                rows=*remaining;
            } else if (!strcmp(command,"EVENT_DETAIL")) {
                if (code!=200 || r.argc!=7 || count_value(r.args[6],remaining)<0) return -1;
            } else if (!strcmp(command,"LOGIN")) {
                if (code!=200 || r.argc!=2) return -1;
            } else if (r.argc!=1) return -1;
        } else return -1;
    }
    if (!quiet) puts(original);
    if (!*remaining) {
        *waiting=0;
        /* A full page may not be the last one: show the command for the next. */
        if (!strcmp(r.cmd,"ITEM") && rows==PROTO_PAGE_SIZE)
            printf("[Còn tiếp] %s|%s\n",command,r.args[0]);
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc>3 || (argc>1 && (!strcmp(argv[1],"--help") || !strcmp(argv[1],"-h")))) {
        printf("Cách dùng: %s [host=127.0.0.1] [port=5500]\n",argv[0]);
        client_help(stdout);
        return argc>3 ? 1 : 0;
    }
    const char *host=argc>1 ? argv[1] : "127.0.0.1", *port=argc>2 ? argv[2] : "5500";
    int port_number;
    if (proto_parse_id(port,&port_number)<0 || port_number>65535) {
        fputs("Cổng không hợp lệ\n",stderr); return 1;
    }
    signal(SIGPIPE,SIG_IGN);
    setvbuf(stdout,NULL,_IONBF,0);
    int fd=connect_server(host,port);
    if (fd<0) { fputs("Không kết nối được server\n",stderr); return 1; }
    int interactive=isatty(STDIN_FILENO),waiting=0,remaining=0,status=0;
    if (interactive) { client_help(stdout); fputs("> ",stdout); }
    char input[PROTO_MAX_LINE],sendbuf[PROTO_MAX_LINE],command[32]="";
    size_t input_len=0,send_len=0,sent=0;
    int dropping=0,quiet=0,ping=client_ping_interval_ms();
    long long deadline=0,last_sent=milliseconds();
    LineBuffer incoming; lb_init(&incoming);
    for (;;) {
        int timeout=-1;
        if (waiting) {
            long long left=deadline-milliseconds();
            if (left<=0) { fputs("Hết thời gian chờ phản hồi\n",stderr); status=1; break; }
            timeout=(int)left;
        } else if (ping) {
            /* Idle user: PING so the server does not close the connection. */
            long long left=last_sent+ping-milliseconds();
            if (left<=0) {
                strcpy(command,"PING"); memcpy(sendbuf,"PING\n",5);
                send_len=5; sent=0; waiting=1; remaining=0; quiet=1;
                last_sent=milliseconds(); deadline=last_sent+30000;
                continue;
            }
            timeout=(int)left;
        }
        struct pollfd fds[2]={{.fd=fd,.events=POLLIN|(sent<send_len ? POLLOUT : 0)},
            {.fd=waiting ? -1 : STDIN_FILENO,.events=POLLIN}};
        int rc=poll(fds,2,timeout);
        if (rc<0) { if (errno==EINTR) continue; perror("poll"); status=1; break; }
        if (!rc) continue;
        if (fds[0].revents&POLLOUT) {
            ssize_t n=send(fd,sendbuf+sent,send_len-sent,MSG_NOSIGNAL);
            if (n>0) sent+=(size_t)n;
            else if (n<0 && errno!=EINTR && errno!=EAGAIN && errno!=EWOULDBLOCK) { status=1; break; }
        }
        if (fds[0].revents&(POLLIN|POLLHUP|POLLERR)) {
            char buf[4096];
            ssize_t n=recv(fd,buf,sizeof buf,0);
            if (!n) { fputs("Server đã ngắt kết nối\n",stderr); status=1; break; }
            if (n<0 && errno!=EINTR && errno!=EAGAIN && errno!=EWOULDBLOCK) { perror("recv"); status=1; break; }
            if (n>0) {
                if (memchr(buf,'\0',(size_t)n)) { status=1; break; }
                size_t off=0;
                while (off<(size_t)n) {
                    off+=lb_feed(&incoming,buf+off,(size_t)n-off);
                    char line[PROTO_MAX_LINE+1];
                    while ((rc=lb_next(&incoming,line,sizeof line))!=0) {
                        if (rc<0 || receive_line(line,command,quiet,&waiting,&remaining)<0) {
                            fputs("Phản hồi server không đúng giao thức\n",stderr); status=1; goto done;
                        }
                        if (!waiting && interactive && !quiet) fputs("> ",stdout);
                        if (!waiting) quiet=0;
                    }
                }
            }
        }
        if (!waiting && fds[1].revents&(POLLIN|POLLHUP)) {
            char c;
            ssize_t n=read(STDIN_FILENO,&c,1);
            if (!n) {
                if (input_len || dropping) { fputs("Dòng cuối phải kết thúc bằng LF\n",stderr); status=1; }
                break;
            }
            if (n<0) { if (errno==EINTR) continue; perror("stdin"); status=1; break; }
            if (c=='\n') {
                if (input_len && input[input_len-1]=='\r') input_len--;
                input[input_len]='\0';
                if (dropping) fputs("Lệnh quá dài hoặc chứa byte NUL\n",stderr);
                else if (!strcmp(input,"QUIT")) break;
                else if (!strcmp(input,"HELP")) client_help(stdout);
                else if (input_len) {
                    if (client_validate_command(input,command,sizeof command)<0)
                        fputs("Lệnh không hợp lệ. Nhập HELP để xem cú pháp.\n",stderr);
                    else {
                        memcpy(sendbuf,input,input_len); sendbuf[input_len]='\n';
                        send_len=input_len+1; sent=0; waiting=1; remaining=0;
                        last_sent=milliseconds(); deadline=last_sent+30000;
                    }
                }
                input_len=0; dropping=0;
                if (!waiting && interactive) fputs("> ",stdout);
            } else if (!dropping) {
                if (c=='\0' || input_len>=sizeof input-1) dropping=1;
                else input[input_len++]=c;
            }
        }
        if (fds[1].revents&(POLLERR|POLLNVAL) || fds[0].revents&POLLNVAL) { status=1; break; }
    }
done:
    close(fd);
    return status;
}
