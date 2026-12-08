/*
 * log.c - Ghi log ra stderr kem moc thoi gian.
 * Nguoi phu trach: A
 */
#include <stdarg.h>
#include <stdio.h>
#include <time.h>

#include "log.h"

static int g_level = LOG_INFO;

void log_set_level(int level)
{
    g_level = level;
}

void log_write(int level, const char *fmt, ...)
{
    static const char *names[] = { "ERROR", "WARN ", "INFO ", "DEBUG" };

    if (level > g_level)
        return;
    if (level < LOG_ERROR || level > LOG_DEBUG)
        level = LOG_INFO;

    char      stamp[20];
    time_t    now = time(NULL);
    struct tm tm_buf;

    localtime_r(&now, &tm_buf);
    strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &tm_buf);

    fprintf(stderr, "%s [%s] ", stamp, names[level]);

    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);

    fputc('\n', stderr);
    fflush(stderr);
}
