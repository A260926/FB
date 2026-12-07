#ifndef CLIENT_INPUT_HOST_H
#define CLIENT_INPUT_HOST_H
#include "chewing.h"
#include <stddef.h>
typedef void (*host_submission)(void *state, const char *text);
typedef struct {
    ChewingContext *engine;
    host_submission submit;
    void *state;
    unsigned deliveries;
} InputHost;
int host_open(InputHost *host, const char *dictionary, const char *profile,
              host_submission submit, void *state);
int host_key(InputHost *host, unsigned char key);
int host_enter(InputHost *host);
int host_commit(InputHost *host);
void host_close(InputHost *host);
#endif
