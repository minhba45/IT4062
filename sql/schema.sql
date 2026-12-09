-- schema.sql - CSDL ung dung quan ly su kien (SQLite).
-- Nguoi phu trach: B (bang invitations la cua C).
--
-- Ban nay de doc va duyet. Server nhung cung noi dung trong src/db/db.c
-- (SCHEMA_SQL) va tu chay khi mo CSDL, nen khong can chay tay file nay.
-- Sua mot ben thi sua ca ben kia.
--
-- Xem nhanh: sqlite3 events.db '.schema'

PRAGMA foreign_keys = ON;

CREATE TABLE IF NOT EXISTS users (
    user_id       INTEGER PRIMARY KEY AUTOINCREMENT,
    username      TEXT    NOT NULL UNIQUE,
    password_hash TEXT    NOT NULL,             -- hex SHA-256(salt || password)
    salt          TEXT    NOT NULL,             -- hex 16 byte ngau nhien
    created_at    TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%d %H:%M', 'now', 'localtime'))
);

CREATE TABLE IF NOT EXISTS events (
    event_id    INTEGER PRIMARY KEY AUTOINCREMENT,
    owner_id    INTEGER NOT NULL REFERENCES users(user_id),
    name        TEXT    NOT NULL,
    start_time  TEXT    NOT NULL,                -- 'YYYY-MM-DD HH:MM'
    location    TEXT    NOT NULL,
    description TEXT    NOT NULL DEFAULT '',
    created_at  TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%d %H:%M', 'now', 'localtime'))
);

CREATE INDEX IF NOT EXISTS ix_events_start ON events(start_time);

CREATE TABLE IF NOT EXISTS event_members (
    event_id  INTEGER NOT NULL REFERENCES events(event_id),
    user_id   INTEGER NOT NULL REFERENCES users(user_id),
    role      TEXT    NOT NULL CHECK (role IN ('OWNER', 'MEMBER')),
    joined_at TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%d %H:%M', 'now', 'localtime')),
    PRIMARY KEY (event_id, user_id)
);

CREATE INDEX IF NOT EXISTS ix_members_user ON event_members(user_id);

CREATE TABLE IF NOT EXISTS join_requests (
    request_id   INTEGER PRIMARY KEY AUTOINCREMENT,
    event_id     INTEGER NOT NULL REFERENCES events(event_id),
    user_id      INTEGER NOT NULL REFERENCES users(user_id),
    status       TEXT    NOT NULL DEFAULT 'PENDING'
                 CHECK (status IN ('PENDING', 'ACCEPTED', 'REJECTED', 'CANCELLED')),
    created_at   TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%d %H:%M', 'now', 'localtime')),
    responded_at TEXT
);

-- Moi (su kien, nguoi gui) chi co toi da mot yeu cau dang cho.
CREATE UNIQUE INDEX IF NOT EXISTS uq_requests_pending
    ON join_requests(event_id, user_id) WHERE status = 'PENDING';

-- Bang cua C. Dat san o day de ca nhom duyet mot schema chung.
CREATE TABLE IF NOT EXISTS invitations (
    invite_id    INTEGER PRIMARY KEY AUTOINCREMENT,
    event_id     INTEGER NOT NULL REFERENCES events(event_id),
    inviter_id   INTEGER NOT NULL REFERENCES users(user_id),
    invitee_id   INTEGER NOT NULL REFERENCES users(user_id),
    status       TEXT    NOT NULL DEFAULT 'PENDING'
                 CHECK (status IN ('PENDING', 'ACCEPTED', 'DECLINED', 'CANCELLED')),
    created_at   TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%d %H:%M', 'now', 'localtime')),
    responded_at TEXT
);

-- Moi (su kien, nguoi duoc moi) chi co toi da mot loi moi dang cho.
CREATE UNIQUE INDEX IF NOT EXISTS uq_invitations_pending
    ON invitations(event_id, invitee_id) WHERE status = 'PENDING';

-- Inbox lookup for LIST_INVITES, ordered by invite_id.
CREATE INDEX IF NOT EXISTS ix_invitations_inbox
    ON invitations(invitee_id, status, invite_id);
