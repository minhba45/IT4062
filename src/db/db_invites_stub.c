/*
 * db_invites_stub.c - BAN TAM THOI, C XOA FILE NAY khi lam invites that.
 *
 * Hai ham ve loi moi ma B goi (REQUEST_JOIN, ACCEPT_REQUEST). Khi chua co
 * phan cua C thi coi nhu khong ai co loi moi dang cho.
 *
 * C thay bang ban that truy van bang invitations (schema da co san trong
 * src/db/db.c va sql/schema.sql), dung db_handle() de lay ket noi.
 * Luu y: db_close_pending_invitation duoc goi BEN TRONG transaction cua
 * ACCEPT_REQUEST, nen khong duoc tu BEGIN/COMMIT.
 */
#include "db.h"

int db_has_pending_invite(int event_id, int user_id)
{
    (void)event_id;
    (void)user_id;
    return 0;
}

int db_close_pending_invitation(int event_id, int user_id)
{
    (void)event_id;
    (void)user_id;
    return 0;
}
