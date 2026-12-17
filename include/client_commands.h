#ifndef CLIENT_COMMANDS_H
#define CLIENT_COMMANDS_H
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif
/* Validate a wire command without modifying it; preserve empty fields. */
int client_validate_command(const char *line, char *command, size_t cap);
void client_help(FILE *out);
#ifdef __cplusplus
}
#endif

#endif
