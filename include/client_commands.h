#ifndef CLIENT_COMMANDS_H
#define CLIENT_COMMANDS_H
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif
/* Validate a wire command without modifying it; preserve empty fields. */
int client_validate_command(const char *line, char *command, size_t cap);
void client_help(FILE *out);
/* Idle time before sending PING (PING_INTERVAL_SEC, default 60 s); 0 = never. */
int client_ping_interval_ms(void);
#ifdef __cplusplus
}
#endif

#endif
