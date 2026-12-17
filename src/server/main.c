/*
 * main.c - Diem vao cua server.
 * Nguoi phu trach: A
 *
 * Cach dung: ./bin/server [cong] [duong_dan_csdl]
 * Mac dinh:  ./bin/server 5500 events.db
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "db.h"
#include "log.h"
#include "protocol.h"
#include "server.h"

static void usage(const char *prog)
{
    fprintf(stderr,
            "Cach dung: %s [cong] [duong_dan_csdl]\n"
            "  cong            mac dinh %d\n"
            "  duong_dan_csdl  mac dinh events.db\n"
            "Bien moi truong:\n"
            "  LOG_LEVEL=0..3  0 error, 1 warn, 2 info (mac dinh), 3 debug\n"
            "  IDLE_TIMEOUT_SEC=n  dong ket noi im lang qua n giay (mac dinh %d)\n",
            prog, DEFAULT_PORT, IDLE_TIMEOUT_SEC);
}

int main(int argc, char **argv)
{
    int         port    = DEFAULT_PORT;
    const char *db_path = "events.db";

    if (argc > 1) {
        if (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
            usage(argv[0]);
            return 0;
        }
        port = atoi(argv[1]);
        if (port <= 0 || port > 65535) {
            fprintf(stderr, "Cong khong hop le: %s\n", argv[1]);
            return 1;
        }
    }
    if (argc > 2)
        db_path = argv[2];

    const char *lvl = getenv("LOG_LEVEL");
    if (lvl != NULL)
        log_set_level(atoi(lvl));

    if (db_open(db_path) < 0) {
        log_error("khong mo duoc CSDL '%s'", db_path);
        return 1;
    }
    log_info("da mo CSDL '%s'", db_path);

    int rc = server_run(port);

    db_close();
    log_info("server da dung");
    return rc == 0 ? 0 : 1;
}
