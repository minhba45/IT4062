/*
 * db.h - Tang truy xuat CSDL.
 * Nguoi phu trach: B (rieng cac ham ve loi moi la cua C).
 *
 * Quy uoc gia tri tra ve cho moi ham db_*: so am la loi CSDL, khi do
 * handler tra 500. Cac gia tri con lai theo mo ta tung ham.
 */
#ifndef DB_H
#define DB_H

#include "protocol.h"

typedef struct {
    int  event_id;
    int  owner_id;
    char owner_name[PROTO_USERNAME_MAX + 1];
    char name[PROTO_NAME_MAX + 1];
    char start_time[20]; /* "YYYY-MM-DD HH:MM" */
    char location[PROTO_LOCATION_MAX + 1];
    char description[PROTO_DESC_MAX + 1];
} Event;

/* --- Vong doi, B lam ------------------------------------------------- */
int  db_open(const char *path);
void db_close(void);

/* --- B cung cap, C goi ----------------------------------------------- */
int db_get_user_id(const char *username);               /* -1 neu khong co      */
int db_get_event(int event_id, Event *out);             /* -1 neu khong co      */
int db_is_member(int event_id, int user_id);            /* 1 neu la thanh vien  */
int db_add_member(int event_id, int user_id, const char *role);
int db_close_pending_request(int event_id, int user_id);

/* --- C cung cap, B goi ----------------------------------------------- */
int db_has_pending_invite(int event_id, int user_id);   /* 1 neu dang cho       */
int db_close_pending_invitation(int event_id, int user_id);

#endif /* DB_H */
