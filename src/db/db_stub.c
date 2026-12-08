/*
 * db_stub.c - BAN TAM THOI, B XOA FILE NAY khi lam CSDL that.
 *
 * Luu tai khoan trong bo nho, khong luu xuong dia. Chi de A chay thu
 * duoc phan session va day thong bao truoc khi B lam xong SQLite.
 *
 * B thay bang src/db/db.c dung sqlite3 va theo dung chu ky trong
 * include/db.h.
 */
#include <stdio.h>
#include <string.h>

#include "db.h"
#include "log.h"

#define STUB_MAX_USERS 256

static struct {
    char username[PROTO_USERNAME_MAX + 1];
    char password[PROTO_PASSWORD_MAX + 1];
} g_users[STUB_MAX_USERS];

static int g_user_count;

int db_open(const char *path)
{
    (void)path;
    g_user_count = 0;
    log_warn("dang dung db_stub.c: du lieu chi nam trong bo nho");
    return 0;
}

void db_close(void)
{
    g_user_count = 0;
}

int db_get_user_id(const char *username)
{
    for (int i = 0; i < g_user_count; i++) {
        if (strcmp(g_users[i].username, username) == 0)
            return i + 1; /* user_id bat dau tu 1 */
    }
    return -1;
}

/* Dung boi handlers_b_stub.c. B khong can giu hai ham nay. */
int stub_add_user(const char *username, const char *password);
int stub_check_password(const char *username, const char *password);

int stub_add_user(const char *username, const char *password)
{
    if (db_get_user_id(username) > 0)
        return -2; /* trung ten */
    if (g_user_count >= STUB_MAX_USERS)
        return -1;

    snprintf(g_users[g_user_count].username,
             sizeof g_users[g_user_count].username, "%s", username);
    snprintf(g_users[g_user_count].password,
             sizeof g_users[g_user_count].password, "%s", password);
    g_user_count++;
    return g_user_count;
}

int stub_check_password(const char *username, const char *password)
{
    int id = db_get_user_id(username);
    if (id < 0)
        return -1;
    if (strcmp(g_users[id - 1].password, password) != 0)
        return -1;
    return id;
}

/* --- Phan con lai B va C cai dat that --------------------------------- */

int db_get_event(int event_id, Event *out)
{
    (void)event_id;
    (void)out;
    return -1;
}

int db_is_member(int event_id, int user_id)
{
    (void)event_id;
    (void)user_id;
    return 0;
}

int db_add_member(int event_id, int user_id, const char *role)
{
    (void)event_id;
    (void)user_id;
    (void)role;
    return -1;
}

int db_close_pending_request(int event_id, int user_id)
{
    (void)event_id;
    (void)user_id;
    return 0;
}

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
