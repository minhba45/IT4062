#include "handlers.h"
#include "invitations.h"
#include "session.h"

static int error(char *out, size_t cap, int code)
{
    const char *msg = "Lỗi cơ sở dữ liệu";
    switch (code) {
    case 400: msg="Dữ liệu lời mời không hợp lệ"; break;
    case 401: msg="Chưa đăng nhập"; break;
    case 403: msg="Bạn không có quyền thực hiện thao tác này"; break;
    case 404: msg="Không tìm thấy sự kiện, người dùng hoặc lời mời"; break;
    case 409: msg="Đã là thành viên hoặc đã có lời mời đang chờ"; break;
    case 410: msg="Lời mời đã được xử lý"; break;
    }
    return proto_error(out,cap,code,msg);
}

int handle_invite(Session *s, const Request *req, char *out, size_t cap)
{
    int event;
    if (req->argc!=2 || proto_parse_id(req->args[0],&event)<0 ||
        !proto_valid_username(req->args[1])) return error(out,cap,400);
    if (s->user_id<0) return error(out,cap,401);
    Invitation invite;
    int code=db_create_invitation(event,s->user_id,req->args[1],&invite);
    if (code!=201) return error(out,cap,code);
    push_to_userf(invite.invitee_id,"NOTI|NEW_INVITE|%d|%d|%s|%s",
        invite.id,event,invite.event_name,s->username);
    return proto_appendf(out,cap,0,"201|%d\n",invite.id);
}

int handle_list_invites(Session *s, const Request *req, char *out, size_t cap)
{
    int after;
    if (proto_parse_after(req,&after)<0) return error(out,cap,400);
    if (s->user_id<0) return error(out,cap,401);
    int n=db_list_invitations(s->user_id,after,out,cap);
    return n<0 ? error(out,cap,500) : n;
}

int handle_accept_invite(Session *s, const Request *req, char *out, size_t cap)
{
    int id;
    if (req->argc!=1 || proto_parse_id(req->args[0],&id)<0) return error(out,cap,400);
    if (s->user_id<0) return error(out,cap,401);
    Invitation invite;
    int code=db_accept_invitation(id,s->user_id,&invite);
    if (code!=200) return error(out,cap,code);
    push_to_userf(invite.inviter_id,"NOTI|INVITE_ACCEPTED|%d|%d|%s|%s",
        id,invite.event_id,invite.event_name,s->username);
    return proto_appendf(out,cap,0,"200|%d\n",invite.event_id);
}

/* No NOTI to the inviter: declining is private, and the event is unchanged. */
int handle_decline_invite(Session *s, const Request *req, char *out, size_t cap)
{
    int id;
    if (req->argc!=1 || proto_parse_id(req->args[0],&id)<0) return error(out,cap,400);
    if (s->user_id<0) return error(out,cap,401);
    Invitation invite;
    int code=db_decline_invitation(id,s->user_id,&invite);
    if (code!=200) return error(out,cap,code);
    return proto_appendf(out,cap,0,"200|%d\n",invite.event_id);
}
