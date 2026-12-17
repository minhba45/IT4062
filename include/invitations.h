#ifndef INVITATIONS_H
#define INVITATIONS_H
#include "db.h"
typedef struct {
    int id, event_id, inviter_id, invitee_id;
    char status[16];
    char event_name[PROTO_NAME_MAX + 1];
} Invitation;
/* Return a protocol status (201/200 or an error); commit before success. */
int db_create_invitation(int event_id, int inviter, const char *username,
                         Invitation *out);
int db_accept_invitation(int id, int user_id, Invitation *out);
int db_decline_invitation(int id, int user_id, Invitation *out);
/* Complete wire response, or -1: one page of invitations with ID > after. */
int db_list_invitations(int user_id, int after, char *out, size_t cap);
#endif
