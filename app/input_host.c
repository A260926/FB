#include "input_host.h"
#include <string.h>
static int publish(InputHost *h, int status) {
    if (status) return status;
    if (chewing_commit_Check(h->engine)) {
        const char *text = chewing_commit_String_static(h->engine);
        if (text && *text) {
            h->deliveries++;
            h->submit(h->state, text);
        }
    }
    return 0;
}
int host_open(InputHost *h, const char *dictionary, const char *profile,
              host_submission submit, void *state) {
    memset(h, 0, sizeof(*h));
    if (!submit) return -1;
    h->engine = chewing_new2(dictionary, profile, NULL, NULL);
    if (!h->engine) return -1;
    h->submit = submit; h->state = state;
    chewing_set_maxChiSymbolLen(h->engine, 16);
    return 0;
}
int host_key(InputHost *h, unsigned char key) {
    return publish(h, chewing_handle_Default(h->engine, key));
}
int host_enter(InputHost *h) {
    return publish(h, chewing_handle_Enter(h->engine));
}
int host_commit(InputHost *h) {
    return publish(h, chewing_commit_preedit_buf(h->engine));
}
void host_close(InputHost *h) {
    if (h->engine) chewing_delete(h->engine);
    h->engine = NULL;
}
