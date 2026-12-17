#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "client_commands.h"
#include "protocol.h"

static const struct { const char *name; int argc; int optional; const char *usage; } commands[] = {
    {"REGISTER",2,0,"REGISTER|username|password"},
    {"LOGIN",2,0,"LOGIN|username|password"},
    {"LOGOUT",0,0,"LOGOUT"},
    {"CREATE_EVENT",4,0,"CREATE_EVENT|tên|YYYY-MM-DD HH:MM|địa điểm|mô tả (có thể rỗng)"},
    {"LIST_EVENTS",0,1,"LIST_EVENTS hoặc LIST_EVENTS|event_id cuối trang trước"},
    {"LIST_MY_EVENTS",0,1,"LIST_MY_EVENTS hoặc LIST_MY_EVENTS|event_id cuối trang trước"},
    {"EVENT_DETAIL",1,0,"EVENT_DETAIL|event_id"},
    {"REQUEST_JOIN",1,0,"REQUEST_JOIN|event_id"},
    {"LIST_REQUESTS",0,1,"LIST_REQUESTS hoặc LIST_REQUESTS|request_id cuối trang trước"},
    {"ACCEPT_REQUEST",1,0,"ACCEPT_REQUEST|request_id"},
    {"INVITE",2,0,"INVITE|event_id|username"},
    {"LIST_INVITES",0,1,"LIST_INVITES hoặc LIST_INVITES|invite_id cuối trang trước"},
    {"ACCEPT_INVITE",1,0,"ACCEPT_INVITE|invite_id"},
    {"DECLINE_INVITE",1,0,"DECLINE_INVITE|invite_id"},
    {"PING",0,0,"PING (client tự gửi khi rảnh để giữ kết nối)"},
};

void client_help(FILE *out)
{
    fputs("Nhập lệnh theo mẫu (phân biệt HOA/thường):\n",out);
    for (size_t i=0;i<sizeof commands/sizeof commands[0];i++)
        fprintf(out,"  %s\n",commands[i].usage);
    fputs("  HELP: xem trợ giúp; QUIT: thoát.\n"
          "Các trường không được chứa |, CR hoặc LF. Mật khẩu dài 6–64 byte.\n"
          "Phản hồi và thông báo NOTI được hiển thị ngay, kể cả khi đang nhập lệnh.\n",out);
}

int client_ping_interval_ms(void)
{
    const char *value=getenv("PING_INTERVAL_SEC");
    int seconds=value ? atoi(value) : 60;
    return seconds>0 && seconds<=86400 ? seconds*1000 : 0;
}

int client_validate_command(const char *line, char *command, size_t cap)
{
    size_t len=strlen(line);
    if (len+1>PROTO_MAX_LINE || strchr(line,'\r') || strchr(line,'\n')) return -1;
    char copy[PROTO_MAX_LINE];
    memcpy(copy,line,len+1);
    Request r;
    if (proto_parse(copy,&r)<0) return -1;
    size_t i;
    for (i=0;i<sizeof commands/sizeof commands[0];i++)
        if (!strcmp(r.cmd,commands[i].name)) break;
    if (i==sizeof commands/sizeof commands[0] ||
        r.argc<commands[i].argc || r.argc>commands[i].argc+commands[i].optional) return -1;
    for (int j=0;j<r.argc;j++) if (!proto_field_ok(r.args[j])) return -1;
    if (!strcmp(r.cmd,"REGISTER") || !strcmp(r.cmd,"LOGIN")) {
        if (!proto_valid_username(r.args[0]) || !proto_valid_password(r.args[1])) return -1;
    } else if (!strcmp(r.cmd,"CREATE_EVENT")) {
        size_t name=strlen(r.args[0]),location=strlen(r.args[2]);
        if (!name || name>PROTO_NAME_MAX || !location || location>PROTO_LOCATION_MAX ||
            strlen(r.args[3])>PROTO_DESC_MAX || !proto_valid_datetime(r.args[1])) return -1;
    } else if (r.argc) {
        int id;
        if (proto_parse_id(r.args[0],&id)<0) return -1;
        if (!strcmp(r.cmd,"INVITE") && !proto_valid_username(r.args[1])) return -1;
    }
    if (strlen(r.cmd)>=cap) return -1;
    snprintf(command,cap,"%s",r.cmd);
    return 0;
}
