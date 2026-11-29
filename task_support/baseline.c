#include "duktape.h"

#include <stdio.h>
#include <stdlib.h>

static void require_result(duk_context *ctx, const char *expression, int expected) {
    if (duk_peval_string(ctx, expression) != DUK_EXEC_SUCCESS) {
        fprintf(stderr, "baseline script failed: %s\n", duk_safe_to_string(ctx, -1));
        exit(1);
    }
    if (!duk_is_number(ctx, -1) || duk_get_int(ctx, -1) != expected) {
        fprintf(stderr, "expected %d, got %s\n", expected, duk_safe_to_string(ctx, -1));
        exit(1);
    }
    duk_pop(ctx);
}

static void require_view_data(duk_context *ctx, unsigned char *expected) {
    duk_size_t length = 0;
    void *data;

    duk_get_global_string(ctx, "parent");
    data = duk_get_buffer_data(ctx, -1, &length);
    if (data != expected || length != 2) {
        fputs("host view does not alias expected slice\n", stderr);
        exit(1);
    }
    duk_pop(ctx);
}

int main(void) {
    unsigned char first[] = { 1, 4, 7, 2 };
    unsigned char next[] = { 8, 9, 12, 3 };
    duk_context *ctx = duk_create_heap_default();
    if (ctx == NULL) {
        fputs("failed to create Duktape heap\n", stderr);
        return 1;
    }

    duk_push_external_buffer(ctx);
    duk_config_buffer(ctx, 0, first, sizeof(first));
    duk_push_buffer_object(ctx, 0, 1, 2, DUK_BUFOBJ_UINT8ARRAY);
    duk_put_global_string(ctx, "parent");
    require_result(ctx, "var child = parent.subarray(1); parent[0] * 100 + child[0]", 407);
    require_view_data(ctx, first + 1);
    require_result(ctx, "child[0] = 5; parent[1]", 5);
    if (first[2] != 5) {
        fputs("child write did not reach first host array\n", stderr);
        return 1;
    }

    duk_config_buffer(ctx, 0, next, sizeof(next));
    require_result(ctx, "parent[0] * 100 + child[0]", 912);
    require_view_data(ctx, next + 1);
    duk_destroy_heap(ctx);
    puts("BASELINE_DUK_EXTERNAL direct=4 child=7 write=5 rebound=9/12 c_slice=2");
    return 0;
}
