#ifndef DB_H
#define DB_H

#include <time.h>

typedef void (*history_cb)(const char *nick, time_t ts,
                           const char *room, const char *text, void *arg);

int  db_init(const char *path);
void db_close(void);

int db_save_message(const char *nick, const char *room,
                    const char *text, int is_private, const char *recipient);

int db_get_history(const char *room, int n, history_cb cb, void *arg);

#endif /* DB_H */
