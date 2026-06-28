#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sqlite3.h>
#include "db.h"

static sqlite3 *g_db;

int db_init(const char *path) {
    if (sqlite3_open(path, &g_db) != SQLITE_OK) {
        fprintf(stderr, "db_init: %s\n", sqlite3_errmsg(g_db));
        return -1;
    }

    const char *schema =
        "CREATE TABLE IF NOT EXISTS messages ("
        "  id        INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  ts        INTEGER NOT NULL,"
        "  nick      TEXT    NOT NULL,"
        "  room      TEXT    NOT NULL,"
        "  content   TEXT    NOT NULL,"
        "  is_priv   INTEGER NOT NULL DEFAULT 0,"
        "  recipient TEXT"
        ");"
        "CREATE INDEX IF NOT EXISTS idx_room_ts ON messages(room, ts);";

    char *err = NULL;
    if (sqlite3_exec(g_db, schema, NULL, NULL, &err) != SQLITE_OK) {
        fprintf(stderr, "db_init schema: %s\n", err);
        sqlite3_free(err);
        return -1;
    }
    return 0;
}

void db_close(void) {
    if (g_db) {
        sqlite3_close(g_db);
        g_db = NULL;
    }
}

int db_save_message(const char *nick, const char *room,
                    const char *text, int is_private, const char *recipient) {
    const char *sql =
        "INSERT INTO messages(ts,nick,room,content,is_priv,recipient)"
        " VALUES(?,?,?,?,?,?);";

    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL) != SQLITE_OK)
        return -1;

    sqlite3_bind_int64(stmt, 1, (sqlite3_int64)time(NULL));
    sqlite3_bind_text(stmt, 2, nick,      -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 3, room,      -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 4, text,      -1, SQLITE_STATIC);
    sqlite3_bind_int (stmt, 5, is_private);
    if (recipient)
        sqlite3_bind_text(stmt, 6, recipient, -1, SQLITE_STATIC);
    else
        sqlite3_bind_null(stmt, 6);

    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return (rc == SQLITE_DONE) ? 0 : -1;
}

int db_get_history(const char *room, int n, history_cb cb, void *arg) {
    /* Fetch the last n messages for the room, oldest-first. */
    const char *sql =
        "SELECT nick, ts, room, content FROM messages"
        " WHERE room=? AND is_priv=0"
        " ORDER BY ts DESC LIMIT ?;";

    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL) != SQLITE_OK)
        return -1;

    sqlite3_bind_text(stmt, 1, room, -1, SQLITE_STATIC);
    sqlite3_bind_int (stmt, 2, n);

    /* Collect rows first so we can emit them oldest-first. */
    typedef struct { char nick[64]; time_t ts; char room[64]; char text[4096]; } Row;
    Row rows[200];
    int count = 0;

    while (sqlite3_step(stmt) == SQLITE_ROW && count < 200) {
        snprintf(rows[count].nick, sizeof rows[count].nick,
                 "%s", (const char *)sqlite3_column_text(stmt, 0));
        rows[count].ts = (time_t)sqlite3_column_int64(stmt, 1);
        snprintf(rows[count].room, sizeof rows[count].room,
                 "%s", (const char *)sqlite3_column_text(stmt, 2));
        snprintf(rows[count].text, sizeof rows[count].text,
                 "%s", (const char *)sqlite3_column_text(stmt, 3));
        count++;
    }
    sqlite3_finalize(stmt);

    /* Reverse so oldest comes first. */
    for (int i = count - 1; i >= 0; i--)
        cb(rows[i].nick, rows[i].ts, rows[i].room, rows[i].text, arg);

    return count;
}
