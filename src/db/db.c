/*
 * db.c - Tang truy xuat CSDL bang SQLite.
 * Nguoi phu trach: B
 *
 * Moi truy van dung prepared statement va bind tham so, khong bao gio
 * ghep chuoi SQL tu du lieu nguoi dung (tranh SQL injection).
 */
#include <stdio.h>
#include <string.h>

#include <sqlite3.h>

#include "db.h"
#include "log.h"

static sqlite3 *g_db;

#define NOW_SQL "strftime('%Y-%m-%d %H:%M', 'now', 'localtime')"

/*
 * Trang tiep theo cua danh sach su kien xep theo (start_time, event_id).
 * ?1 la event_id cuoi trang truoc, 0 neu la trang dau. Dung con tro thay cho
 * OFFSET de su kien them vao giua hai lan goi khong lam trung hay sot dong.
 */
#define AFTER_EVENT_SQL                                          \
    " (?1 = 0 OR (e.start_time, e.event_id) >"                   \
    "  (SELECT start_time, event_id FROM events WHERE event_id = ?1))" \
    " ORDER BY e.start_time, e.event_id LIMIT ?2"

/* Giong het sql/schema.sql. Sua mot ben thi sua ca ben kia. */
static const char *SCHEMA_SQL =
    "CREATE TABLE IF NOT EXISTS users ("
    "  user_id       INTEGER PRIMARY KEY AUTOINCREMENT,"
    "  username      TEXT    NOT NULL UNIQUE,"
    "  password_hash TEXT    NOT NULL,"
    "  salt          TEXT    NOT NULL,"
    "  created_at    TEXT    NOT NULL DEFAULT (" NOW_SQL "));"

    "CREATE TABLE IF NOT EXISTS events ("
    "  event_id    INTEGER PRIMARY KEY AUTOINCREMENT,"
    "  owner_id    INTEGER NOT NULL REFERENCES users(user_id),"
    "  name        TEXT    NOT NULL,"
    "  start_time  TEXT    NOT NULL,"
    "  location    TEXT    NOT NULL,"
    "  description TEXT    NOT NULL DEFAULT '',"
    "  created_at  TEXT    NOT NULL DEFAULT (" NOW_SQL "));"
    "CREATE INDEX IF NOT EXISTS ix_events_start ON events(start_time);"

    "CREATE TABLE IF NOT EXISTS event_members ("
    "  event_id  INTEGER NOT NULL REFERENCES events(event_id),"
    "  user_id   INTEGER NOT NULL REFERENCES users(user_id),"
    "  role      TEXT    NOT NULL CHECK (role IN ('OWNER', 'MEMBER')),"
    "  joined_at TEXT    NOT NULL DEFAULT (" NOW_SQL "),"
    "  PRIMARY KEY (event_id, user_id));"
    "CREATE INDEX IF NOT EXISTS ix_members_user ON event_members(user_id);"

    "CREATE TABLE IF NOT EXISTS join_requests ("
    "  request_id   INTEGER PRIMARY KEY AUTOINCREMENT,"
    "  event_id     INTEGER NOT NULL REFERENCES events(event_id),"
    "  user_id      INTEGER NOT NULL REFERENCES users(user_id),"
    "  status       TEXT    NOT NULL DEFAULT 'PENDING'"
    "               CHECK (status IN ('PENDING', 'ACCEPTED', 'REJECTED', 'CANCELLED')),"
    "  created_at   TEXT    NOT NULL DEFAULT (" NOW_SQL "),"
    "  responded_at TEXT);"
    "CREATE UNIQUE INDEX IF NOT EXISTS uq_requests_pending"
    "  ON join_requests(event_id, user_id) WHERE status = 'PENDING';"

    "CREATE TABLE IF NOT EXISTS invitations ("
    "  invite_id    INTEGER PRIMARY KEY AUTOINCREMENT,"
    "  event_id     INTEGER NOT NULL REFERENCES events(event_id),"
    "  inviter_id   INTEGER NOT NULL REFERENCES users(user_id),"
    "  invitee_id   INTEGER NOT NULL REFERENCES users(user_id),"
    "  status       TEXT    NOT NULL DEFAULT 'PENDING'"
    "               CHECK (status IN ('PENDING', 'ACCEPTED', 'DECLINED', 'CANCELLED')),"
    "  created_at   TEXT    NOT NULL DEFAULT (" NOW_SQL "),"
    "  responded_at TEXT);"
    "CREATE UNIQUE INDEX IF NOT EXISTS uq_invitations_pending"
    "  ON invitations(event_id, invitee_id) WHERE status = 'PENDING';"
    "CREATE INDEX IF NOT EXISTS ix_invitations_inbox"
    "  ON invitations(invitee_id, status, invite_id);";

/* ------------------------------------------------------------------ */
/* Tien ich                                                            */
/* ------------------------------------------------------------------ */

static int prepare(sqlite3_stmt **st, const char *sql)
{
    if (sqlite3_prepare_v2(g_db, sql, -1, st, NULL) != SQLITE_OK) {
        log_error("sqlite prepare: %s", sqlite3_errmsg(g_db));
        *st = NULL;
        return -1;
    }
    return 0;
}

static int exec_sql(const char *sql)
{
    char *err = NULL;
    if (sqlite3_exec(g_db, sql, NULL, NULL, &err) != SQLITE_OK) {
        log_error("sqlite exec: %s", err != NULL ? err : sqlite3_errmsg(g_db));
        sqlite3_free(err);
        return -1;
    }
    return 0;
}

static const char *col_text(sqlite3_stmt *st, int i)
{
    const unsigned char *s = sqlite3_column_text(st, i);
    return s != NULL ? (const char *)s : "";
}

static void copy_col(char *dst, size_t cap, sqlite3_stmt *st, int i)
{
    snprintf(dst, cap, "%s", col_text(st, i));
}

static void log_step_error(void)
{
    log_error("sqlite step: %s", sqlite3_errmsg(g_db));
}

/* Chay mot cau lenh khong tra dong. Tra 0 ok, 1 neu vi pham rang buoc, -1 loi. */
static int step_done(sqlite3_stmt *st)
{
    int rc = sqlite3_step(st);
    if (rc == SQLITE_DONE)
        return 0;
    if (rc == SQLITE_CONSTRAINT)
        return 1;
    log_step_error();
    return -1;
}

/* Tra gia tri cot 0 cua dong dau tien (vi du COUNT), -1 neu loi. */
static int query_int(sqlite3_stmt *st)
{
    int rc = sqlite3_step(st);
    if (rc == SQLITE_ROW)
        return sqlite3_column_int(st, 0);
    if (rc == SQLITE_DONE)
        return 0;
    log_step_error();
    return -1;
}

/* ------------------------------------------------------------------ */
/* Vong doi va transaction                                             */
/* ------------------------------------------------------------------ */

int db_open(const char *path)
{
    if (sqlite3_open(path, &g_db) != SQLITE_OK) {
        log_error("sqlite open '%s': %s", path, sqlite3_errmsg(g_db));
        sqlite3_close(g_db);
        g_db = NULL;
        return -1;
    }

    sqlite3_busy_timeout(g_db, 2000);

    if (exec_sql("PRAGMA foreign_keys = ON;") < 0 || exec_sql(SCHEMA_SQL) < 0) {
        db_close();
        return -1;
    }
    return 0;
}

void db_close(void)
{
    if (g_db != NULL) {
        sqlite3_close(g_db);
        g_db = NULL;
    }
}

struct sqlite3 *db_handle(void)
{
    return g_db;
}

int db_begin(void)
{
    return exec_sql("BEGIN IMMEDIATE;");
}

int db_commit(void)
{
    if (exec_sql("COMMIT;") < 0) {
        db_rollback();
        return -1;
    }
    return 0;
}

void db_rollback(void)
{
    /* Khong ghi log neu khong co transaction dang mo. */
    if (!sqlite3_get_autocommit(g_db))
        sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
}

/* ------------------------------------------------------------------ */
/* Tai khoan                                                           */
/* ------------------------------------------------------------------ */

int db_get_user_id(const char *username)
{
    sqlite3_stmt *st;
    if (prepare(&st, "SELECT user_id FROM users WHERE username = ?") < 0)
        return -2;
    sqlite3_bind_text(st, 1, username, -1, SQLITE_STATIC);

    int id;
    int rc = sqlite3_step(st);
    if (rc == SQLITE_ROW) {
        id = sqlite3_column_int(st, 0);
    } else if (rc == SQLITE_DONE) {
        id = -1;
    } else {
        log_step_error();
        id = -2;
    }
    sqlite3_finalize(st);
    return id;
}

int db_create_user(const char *username, const char *hash_hex, const char *salt_hex)
{
    sqlite3_stmt *st;
    if (prepare(&st, "INSERT INTO users (username, password_hash, salt) VALUES (?, ?, ?)") < 0)
        return -1;
    sqlite3_bind_text(st, 1, username, -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 2, hash_hex, -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 3, salt_hex, -1, SQLITE_STATIC);

    int rc = step_done(st);
    sqlite3_finalize(st);
    if (rc < 0)
        return -1;
    if (rc == 1)
        return 0; /* UNIQUE(username) */
    return (int)sqlite3_last_insert_rowid(g_db);
}

int db_get_user_auth(const char *username, int *user_id, char *hash_hex, char *salt_hex)
{
    sqlite3_stmt *st;
    if (prepare(&st, "SELECT user_id, password_hash, salt FROM users WHERE username = ?") < 0)
        return -1;
    sqlite3_bind_text(st, 1, username, -1, SQLITE_STATIC);

    int found;
    int rc = sqlite3_step(st);
    if (rc == SQLITE_ROW) {
        *user_id = sqlite3_column_int(st, 0);
        copy_col(hash_hex, 65, st, 1);
        copy_col(salt_hex, 33, st, 2);
        found = 1;
    } else if (rc == SQLITE_DONE) {
        found = 0;
    } else {
        log_step_error();
        found = -1;
    }
    sqlite3_finalize(st);
    return found;
}

/* ------------------------------------------------------------------ */
/* Su kien va thanh vien                                               */
/* ------------------------------------------------------------------ */

int db_get_event(int event_id, Event *out)
{
    sqlite3_stmt *st;
    if (prepare(&st,
                "SELECT e.event_id, e.owner_id, u.username, e.name, e.start_time,"
                "       e.location, e.description"
                "  FROM events e JOIN users u ON u.user_id = e.owner_id"
                " WHERE e.event_id = ?") < 0)
        return -2;
    sqlite3_bind_int(st, 1, event_id);

    int ret;
    int rc = sqlite3_step(st);
    if (rc == SQLITE_ROW) {
        out->event_id = sqlite3_column_int(st, 0);
        out->owner_id = sqlite3_column_int(st, 1);
        copy_col(out->owner_name, sizeof out->owner_name, st, 2);
        copy_col(out->name, sizeof out->name, st, 3);
        copy_col(out->start_time, sizeof out->start_time, st, 4);
        copy_col(out->location, sizeof out->location, st, 5);
        copy_col(out->description, sizeof out->description, st, 6);
        ret = 0;
    } else if (rc == SQLITE_DONE) {
        ret = -1;
    } else {
        log_step_error();
        ret = -2;
    }
    sqlite3_finalize(st);
    return ret;
}

int db_is_member(int event_id, int user_id)
{
    sqlite3_stmt *st;
    if (prepare(&st, "SELECT COUNT(*) FROM event_members WHERE event_id = ? AND user_id = ?") < 0)
        return -1;
    sqlite3_bind_int(st, 1, event_id);
    sqlite3_bind_int(st, 2, user_id);
    int n = query_int(st);
    sqlite3_finalize(st);
    return n < 0 ? -1 : (n > 0);
}

int db_add_member(int event_id, int user_id, const char *role)
{
    sqlite3_stmt *st;
    if (prepare(&st, "INSERT INTO event_members (event_id, user_id, role) VALUES (?, ?, ?)") < 0)
        return -1;
    sqlite3_bind_int(st, 1, event_id);
    sqlite3_bind_int(st, 2, user_id);
    sqlite3_bind_text(st, 3, role, -1, SQLITE_STATIC);
    int rc = step_done(st);
    sqlite3_finalize(st);
    return rc; /* 0 ok, 1 da la thanh vien (PRIMARY KEY), -1 loi */
}

int db_create_event(int owner_id, const char *name, const char *start_time,
                    const char *location, const char *description)
{
    if (db_begin() < 0)
        return -1;

    sqlite3_stmt *st;
    if (prepare(&st,
                "INSERT INTO events (owner_id, name, start_time, location, description)"
                " VALUES (?, ?, ?, ?, ?)") < 0) {
        db_rollback();
        return -1;
    }
    sqlite3_bind_int(st, 1, owner_id);
    sqlite3_bind_text(st, 2, name, -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 3, start_time, -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 4, location, -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 5, description, -1, SQLITE_STATIC);
    int rc = step_done(st);
    sqlite3_finalize(st);
    if (rc != 0) {
        db_rollback();
        return -1;
    }

    int event_id = (int)sqlite3_last_insert_rowid(g_db);
    if (db_add_member(event_id, owner_id, "OWNER") != 0) {
        db_rollback();
        return -1;
    }
    if (db_commit() < 0)
        return -1;
    return event_id;
}

int db_list_events(int after, EventRowFn fn, void *ctx)
{
    sqlite3_stmt *st;
    if (prepare(&st,
                "SELECT e.event_id, e.name, e.start_time, e.location, u.username,"
                "       (SELECT COUNT(*) FROM event_members m WHERE m.event_id = e.event_id)"
                "  FROM events e JOIN users u ON u.user_id = e.owner_id"
                " WHERE e.start_time >= date('now', 'localtime') AND" AFTER_EVENT_SQL) < 0)
        return -1;
    sqlite3_bind_int(st, 1, after);
    sqlite3_bind_int(st, 2, PROTO_PAGE_SIZE);

    int rc;
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        EventRow row = {
            .event_id     = sqlite3_column_int(st, 0),
            .name         = col_text(st, 1),
            .start_time   = col_text(st, 2),
            .location     = col_text(st, 3),
            .owner_name   = col_text(st, 4),
            .member_count = sqlite3_column_int(st, 5),
            .role         = "",
        };
        if (fn(&row, ctx) != 0) {
            rc = SQLITE_DONE;
            break;
        }
    }
    if (rc != SQLITE_DONE)
        log_step_error();
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? 0 : -1;
}

int db_list_my_events(int user_id, int after, EventRowFn fn, void *ctx)
{
    sqlite3_stmt *st;
    if (prepare(&st,
                "SELECT e.event_id, e.name, e.start_time, e.location, m.role"
                "  FROM event_members m JOIN events e ON e.event_id = m.event_id"
                " WHERE m.user_id = ?3 AND" AFTER_EVENT_SQL) < 0)
        return -1;
    sqlite3_bind_int(st, 1, after);
    sqlite3_bind_int(st, 2, PROTO_PAGE_SIZE);
    sqlite3_bind_int(st, 3, user_id);

    int rc;
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        EventRow row = {
            .event_id   = sqlite3_column_int(st, 0),
            .name       = col_text(st, 1),
            .start_time = col_text(st, 2),
            .location   = col_text(st, 3),
            .owner_name = "",
            .role       = col_text(st, 4),
        };
        if (fn(&row, ctx) != 0) {
            rc = SQLITE_DONE;
            break;
        }
    }
    if (rc != SQLITE_DONE)
        log_step_error();
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? 0 : -1;
}

int db_list_members(int event_id, MemberRowFn fn, void *ctx)
{
    sqlite3_stmt *st;
    if (prepare(&st,
                "SELECT u.username, m.role"
                "  FROM event_members m JOIN users u ON u.user_id = m.user_id"
                " WHERE m.event_id = ?"
                " ORDER BY m.role = 'OWNER' DESC, m.joined_at, u.username") < 0)
        return -1;
    sqlite3_bind_int(st, 1, event_id);

    int rc;
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        MemberRow row = { .username = col_text(st, 0), .role = col_text(st, 1) };
        if (fn(&row, ctx) != 0) {
            rc = SQLITE_DONE;
            break;
        }
    }
    if (rc != SQLITE_DONE)
        log_step_error();
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? 0 : -1;
}

/* ------------------------------------------------------------------ */
/* Yeu cau tham gia                                                    */
/* ------------------------------------------------------------------ */

int db_has_pending_request(int event_id, int user_id)
{
    sqlite3_stmt *st;
    if (prepare(&st,
                "SELECT COUNT(*) FROM join_requests"
                " WHERE event_id = ? AND user_id = ? AND status = 'PENDING'") < 0)
        return -1;
    sqlite3_bind_int(st, 1, event_id);
    sqlite3_bind_int(st, 2, user_id);
    int n = query_int(st);
    sqlite3_finalize(st);
    return n < 0 ? -1 : (n > 0);
}

int db_create_request(int event_id, int user_id)
{
    sqlite3_stmt *st;
    if (prepare(&st, "INSERT INTO join_requests (event_id, user_id) VALUES (?, ?)") < 0)
        return -1;
    sqlite3_bind_int(st, 1, event_id);
    sqlite3_bind_int(st, 2, user_id);
    int rc = step_done(st);
    sqlite3_finalize(st);
    if (rc < 0)
        return -1;
    if (rc == 1)
        return 0; /* uq_requests_pending */
    return (int)sqlite3_last_insert_rowid(g_db);
}

int db_get_request(int request_id, JoinRequest *out)
{
    sqlite3_stmt *st;
    if (prepare(&st,
                "SELECT request_id, event_id, user_id, status"
                "  FROM join_requests WHERE request_id = ?") < 0)
        return -1;
    sqlite3_bind_int(st, 1, request_id);

    int ret;
    int rc = sqlite3_step(st);
    if (rc == SQLITE_ROW) {
        out->request_id = sqlite3_column_int(st, 0);
        out->event_id   = sqlite3_column_int(st, 1);
        out->user_id    = sqlite3_column_int(st, 2);
        copy_col(out->status, sizeof out->status, st, 3);
        ret = 1;
    } else if (rc == SQLITE_DONE) {
        ret = 0;
    } else {
        log_step_error();
        ret = -1;
    }
    sqlite3_finalize(st);
    return ret;
}

int db_close_pending_request(int event_id, int user_id)
{
    sqlite3_stmt *st;
    if (prepare(&st,
                "UPDATE join_requests SET status = 'CANCELLED', responded_at = " NOW_SQL
                " WHERE event_id = ? AND user_id = ? AND status = 'PENDING'") < 0)
        return -1;
    sqlite3_bind_int(st, 1, event_id);
    sqlite3_bind_int(st, 2, user_id);
    int rc = step_done(st);
    sqlite3_finalize(st);
    if (rc != 0)
        return -1;
    return sqlite3_changes(g_db);
}

int db_accept_request(int request_id)
{
    JoinRequest jr;
    int         found = db_get_request(request_id, &jr);
    if (found < 0)
        return -1;
    if (found == 0)
        return 1;

    if (db_begin() < 0)
        return -1;

    sqlite3_stmt *st;
    if (prepare(&st,
                "UPDATE join_requests SET status = 'ACCEPTED', responded_at = " NOW_SQL
                " WHERE request_id = ? AND status = 'PENDING'") < 0)
        goto fail;
    sqlite3_bind_int(st, 1, request_id);
    int rc = step_done(st);
    sqlite3_finalize(st);
    if (rc != 0)
        goto fail;
    if (sqlite3_changes(g_db) != 1) {
        db_rollback();
        return 1; /* da duoc xu ly */
    }

    /* Yeu cau con cho thi nguoi gui chua la thanh vien; neu la roi thi bo qua. */
    if (db_add_member(jr.event_id, jr.user_id, "MEMBER") < 0)
        goto fail;
    if (db_close_pending_invitation(jr.event_id, jr.user_id) < 0)
        goto fail;

    return db_commit();

fail:
    db_rollback();
    return -1;
}

int db_list_requests_for_owner(int owner_id, int after, RequestRowFn fn, void *ctx)
{
    sqlite3_stmt *st;
    if (prepare(&st,
                "SELECT r.request_id, r.event_id, e.name, u.username, r.created_at"
                "  FROM join_requests r"
                "  JOIN events e ON e.event_id = r.event_id"
                "  JOIN users u  ON u.user_id  = r.user_id"
                " WHERE e.owner_id = ? AND r.status = 'PENDING' AND r.request_id > ?"
                " ORDER BY r.request_id LIMIT ?") < 0)
        return -1;
    sqlite3_bind_int(st, 1, owner_id);
    sqlite3_bind_int(st, 2, after);
    sqlite3_bind_int(st, 3, PROTO_PAGE_SIZE);

    int rc;
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        RequestRow row = {
            .request_id = sqlite3_column_int(st, 0),
            .event_id   = sqlite3_column_int(st, 1),
            .event_name = col_text(st, 2),
            .username   = col_text(st, 3),
            .created_at = col_text(st, 4),
        };
        if (fn(&row, ctx) != 0) {
            rc = SQLITE_DONE;
            break;
        }
    }
    if (rc != SQLITE_DONE)
        log_step_error();
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? 0 : -1;
}
