#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sqlite3.h>
#include "invitations.h"

static int pending(int event, int user, int close)
{
    sqlite3_stmt *st = NULL;
    const char *sql = close ?
        "UPDATE invitations SET status='CANCELLED',responded_at=strftime('%Y-%m-%d %H:%M','now','localtime') WHERE event_id=? AND invitee_id=? AND status='PENDING'" :
        "SELECT 1 FROM invitations WHERE event_id=? AND invitee_id=? AND status='PENDING'";
    if (sqlite3_prepare_v2(db_handle(), sql, -1, &st, NULL) != SQLITE_OK)
        return -1;
    sqlite3_bind_int(st, 1, event);
    sqlite3_bind_int(st, 2, user);
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE && rc != SQLITE_ROW) return -1;
    return close ? 0 : rc == SQLITE_ROW;
}

int db_has_pending_invite(int event, int user) { return pending(event, user, 0); }
int db_close_pending_invitation(int event, int user) { return pending(event, user, 1); }

static int finish(int code)
{
    if (code == RES_OK || code == RES_CREATED) {
        if (db_commit() == 0) return code;
        code = RES_SERVER_ERROR;
    }
    db_rollback();
    return code;
}

int db_create_invitation(int event_id, int inviter, const char *username, Invitation *out)
{
    sqlite3 *db = db_handle();
    if (db_begin() < 0) return 500;
    Event event;
    int rc = db_get_event(event_id, &event);
    int target = db_get_user_id(username);
    if (rc < -1 || target < -1) return finish(500);
    if (rc == -1 || target == -1) return finish(404);
    rc = db_is_member(event_id, inviter);
    if (rc < 0) return finish(500);
    if (!rc) return finish(403);
    rc = db_is_member(event_id, target);
    if (rc < 0) return finish(500);
    if (rc) return finish(409);
    rc = db_has_pending_invite(event_id, target);
    if (rc < 0) return finish(500);
    if (rc) return finish(409);
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db, "INSERT INTO invitations(event_id,inviter_id,invitee_id) VALUES(?,?,?)",
                         -1, &st, NULL) != SQLITE_OK) return finish(500);
    sqlite3_bind_int(st, 1, event_id);
    sqlite3_bind_int(st, 2, inviter);
    sqlite3_bind_int(st, 3, target);
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) return finish(500);
    *out = (Invitation){.id = (int)sqlite3_last_insert_rowid(db), .event_id = event_id,
                         .inviter_id = inviter, .invitee_id = target};
    snprintf(out->event_name, sizeof out->event_name, "%s", event.name);
    return finish(201);
}

/* Load an invitation that `user` may still answer: 200, or 403/404/410/500. */
static int load_pending(int id, int user, Invitation *out)
{
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db_handle(), "SELECT i.event_id,i.inviter_id,i.invitee_id,i.status,e.name "
        "FROM invitations i JOIN events e ON e.event_id=i.event_id WHERE i.invite_id=?",
        -1, &st, NULL) != SQLITE_OK) return 500;
    sqlite3_bind_int(st, 1, id);
    int rc = sqlite3_step(st);
    if (rc != SQLITE_ROW) {
        sqlite3_finalize(st);
        return rc == SQLITE_DONE ? 404 : 500;
    }
    *out = (Invitation){.id=id, .event_id=sqlite3_column_int(st,0),
        .inviter_id=sqlite3_column_int(st,1), .invitee_id=sqlite3_column_int(st,2)};
    snprintf(out->status, sizeof out->status, "%s", sqlite3_column_text(st,3));
    snprintf(out->event_name, sizeof out->event_name, "%s", sqlite3_column_text(st,4));
    sqlite3_finalize(st);
    if (out->invitee_id != user) return 403;
    if (strcmp(out->status,"PENDING")) return 410;
    return 200;
}

static int set_status(int id, const char *status)
{
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db_handle(), "UPDATE invitations SET status=?,responded_at=strftime('%Y-%m-%d %H:%M','now','localtime') WHERE invite_id=?",
                         -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_text(st,1,status,-1,SQLITE_STATIC);
    sqlite3_bind_int(st,2,id);
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? 0 : -1;
}

int db_accept_invitation(int id, int user, Invitation *out)
{
    if (db_begin() < 0) return 500;
    int rc = load_pending(id,user,out);
    if (rc != 200) return finish(rc);
    rc = db_is_member(out->event_id,user);
    if (rc < 0) return finish(500);
    if (rc) return finish(409);
    if (set_status(id,"ACCEPTED") < 0 || db_add_member(out->event_id,user,"MEMBER") != 0 ||
        db_close_pending_request(out->event_id,user) < 0 ||
        db_close_pending_invitation(out->event_id,user) < 0) return finish(500);
    return finish(200);
}

int db_decline_invitation(int id, int user, Invitation *out)
{
    if (db_begin() < 0) return 500;
    int rc = load_pending(id,user,out);
    if (rc != 200) return finish(rc);
    return finish(set_status(id,"DECLINED") < 0 ? 500 : 200);
}

int db_list_invitations(int user, int after, char *out, size_t cap)
{
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db_handle(),
        "SELECT i.invite_id,i.event_id,e.name,u.username,i.created_at FROM invitations i "
        "JOIN events e ON e.event_id=i.event_id JOIN users u ON u.user_id=i.inviter_id "
        "WHERE i.invitee_id=? AND i.status='PENDING' AND i.invite_id>? ORDER BY i.invite_id LIMIT ?",
        -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_int(st,1,user);
    sqlite3_bind_int(st,2,after);
    sqlite3_bind_int(st,3,PROTO_PAGE_SIZE);
    char *items = malloc(cap);
    if (!items) { sqlite3_finalize(st); return -1; }
    size_t len=0;
    int count=0, rc;
    while ((rc=sqlite3_step(st)) == SQLITE_ROW) {
        int n=snprintf(items+len,cap-len,"ITEM|%d|%d|%s|%s|%s\n",
            sqlite3_column_int(st,0),sqlite3_column_int(st,1),sqlite3_column_text(st,2),
            sqlite3_column_text(st,3),sqlite3_column_text(st,4));
        if (n<0 || (size_t)n>=cap-len || n>PROTO_MAX_LINE) { rc=SQLITE_TOOBIG; break; }
        len+=(size_t)n;
        count++;
    }
    sqlite3_finalize(st);
    int header=snprintf(out,cap,"200|%d\n",count);
    if (rc!=SQLITE_DONE || header<0 || (size_t)header+len>=cap) { free(items); return -1; }
    memcpy(out+header,items,len);
    out[header+len]='\0';
    free(items);
    return header+(int)len;
}
