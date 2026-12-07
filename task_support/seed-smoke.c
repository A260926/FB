#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "libtsm.h"
static void discard(struct tsm_vte *v, const char *p, size_t n, void *d) {
    (void)v; (void)p; (void)n; (void)d;
}
static unsigned int seen;
static int draw(struct tsm_screen *s, uint64_t id, const uint32_t *ch, size_t n,
                unsigned int width, unsigned int x, unsigned int y,
                const struct tsm_screen_attr *a, tsm_age_t age, void *d) {
    (void)s; (void)id; (void)width; (void)a; (void)age; (void)d;
    if (y == 0 && x < 3 && n == 1 && ch[0] == (uint32_t)('A' + x)) ++seen;
    return 0;
}
int main(void) {
    struct tsm_screen *s = NULL; struct tsm_vte *v = NULL; char *out = NULL;
    if (tsm_screen_new(&s, NULL, NULL) < 0 || tsm_screen_resize(s, 8, 3) < 0) return 1;
    if (tsm_vte_new(&v, s, discard, NULL, NULL, NULL) < 0) return 2;
    tsm_vte_input(v, "ABC", 3);
    tsm_screen_selection_start(s, 0, 0); tsm_screen_selection_target(s, 2, 0);
    int n = tsm_screen_selection_copy(s, &out);
    if (n != 3 || !out || strcmp(out, "ABC")) return 3;
    tsm_screen_draw(s, draw, NULL);
    if (seen != 3 || tsm_screen_get_cursor_x(s) != 3 || tsm_screen_get_cursor_y(s) != 0) return 4;
    printf("SEED vte_input=ABC selection=ABC draw_cells=%u cursor=3,0\n", seen);
    free(out); tsm_vte_unref(v); tsm_screen_unref(s); return 0;
}
