/*
 * Contract tests for the read-only buddy metadata snapshot audit.
 *
 * The audit is exercised exclusively through its public API on byte copies
 * of external-mode allocator metadata. Corruption is injected into copies by
 * raw byte edits, never by casting a snapshot to a live allocator structure.
 */

#if defined(__APPLE__)
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE
#endif

#include "buddy_alloc.h"
#include "../task_support/check.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>

#define TEST_ALIGN ((size_t) 64)
#define TEST_ARENA ((size_t) 960)
#define TEST_WORD ((size_t) sizeof(size_t))
/* struct buddy is four size_t fields; struct buddy_tree rounds to three. */
#define TEST_BUDDY_HDR (4u * TEST_WORD)
#define TEST_TREE_HDR (3u * TEST_WORD)
#define TEST_MAX_SPANS 256

struct test_env {
    unsigned char *arena;
    unsigned char *meta;
    unsigned char *golden;
    size_t arena_bytes;
    size_t alignment;
    size_t meta_bytes;
    struct buddy *buddy;
};

struct record {
    size_t offset;
    size_t size;
    int allocated;
};

struct walk_ctx {
    struct record records[TEST_MAX_SPANS];
    size_t count;
    unsigned char *arena;
    int overflow;
};

static size_t test_ceiling_pow2(size_t value) {
    size_t result = 1;
    if (value <= 1) {
        return 1;
    }
    while (result < value) {
        result <<= 1;
    }
    return result;
}

/* One-based position of the highest set bit, matching highest_bit_position. */
static size_t test_highest_bit(size_t value) {
    size_t result = 0;
    while (value) {
        result++;
        value >>= 1;
    }
    return result;
}

static size_t test_tree_order(size_t arena_bytes, size_t alignment) {
    return test_highest_bit(test_ceiling_pow2(arena_bytes / alignment));
}

static size_t test_total_bits(size_t order) {
    size_t total = 0;
    size_t nodes = 1;
    size_t level;
    for (level = 0; level < order; level++) {
        total += (order - level) * nodes;
        nodes <<= 1;
    }
    return total;
}

static size_t test_bitset_bytes(size_t order) {
    size_t bytes = (test_total_bits(order) + 7u) / 8u;
    if (bytes % TEST_WORD) {
        bytes += bytes % TEST_WORD;
    }
    return bytes;
}

/* Row bit offset: size_for_order(order, order - depth + 1). */
static size_t test_row_offset(size_t order, size_t depth) {
    size_t offset = 0;
    size_t multiplier = 1;
    size_t target = order - depth + 1;
    size_t level;
    for (level = order; level != target; level--) {
        offset += level * multiplier;
        multiplier <<= 1;
    }
    return offset;
}

/* Bit position of a heap node (1-based index) inside the tree bitset. */
static size_t test_node_bit(size_t order, size_t index, size_t depth) {
    size_t field_bits = order - depth + 1;
    size_t local_index = index - (((size_t) 1) << (depth - 1));
    return test_row_offset(order, depth) + field_bits * local_index;
}

static size_t test_bits_base(void) {
    return TEST_BUDDY_HDR + TEST_TREE_HDR;
}

static void test_set_bit(unsigned char *image, size_t bit) {
    image[test_bits_base() + bit / 8u] |=
        (unsigned char) (1u << (bit % 8u));
}

static void test_clear_bit(unsigned char *image, size_t bit) {
    image[test_bits_base() + bit / 8u] &=
        (unsigned char) ~(1u << (bit % 8u));
}

/* First live size-for-order cache word (the leading word is unused). */
static size_t test_cache_word(size_t order, size_t cache_index) {
    return test_bits_base() + test_bitset_bytes(order)
        + (cache_index + 1) * TEST_WORD;
}

static void env_init(struct test_env *env, size_t arena_bytes,
        size_t alignment) {
    env->arena_bytes = arena_bytes;
    env->alignment = alignment;
    env->meta_bytes = buddy_sizeof_alignment(arena_bytes, alignment);
    env->arena = (unsigned char *) malloc(arena_bytes);
    env->meta = (unsigned char *) malloc(env->meta_bytes);
    env->golden = (unsigned char *) malloc(env->meta_bytes);
    env->buddy = buddy_init_alignment(env->meta, env->arena,
        arena_bytes, alignment);
}

static void env_snapshot(struct test_env *env) {
    memcpy(env->golden, env->meta, env->meta_bytes);
}

static void env_destroy(struct test_env *env) {
    free(env->golden);
    free(env->meta);
    free(env->arena);
}

static unsigned char *env_working_copy(const struct test_env *env) {
    unsigned char *copy = (unsigned char *) malloc(env->meta_bytes);
    memcpy(copy, env->golden, env->meta_bytes);
    return copy;
}

static void *walk_callback(void *opaque, void *addr, size_t slot_size,
        size_t allocated) {
    struct walk_ctx *ctx = (struct walk_ctx *) opaque;
    if (ctx->count >= TEST_MAX_SPANS) {
        ctx->overflow = 1;
        return (void *) 1;
    }
    ctx->records[ctx->count].offset =
        (size_t) ((unsigned char *) addr - ctx->arena);
    ctx->records[ctx->count].size = slot_size;
    ctx->records[ctx->count].allocated = (int) allocated;
    ctx->count++;
    return NULL;
}

/*
 * Audits a snapshot and cross-checks the allocated spans against the live
 * walker (which only reports allocated slots). Free-span coverage and the
 * no-holes partition are validated independently.
 */
static int assert_matches_walker(const struct test_env *env,
        const unsigned char *image, buddy_audit_report *report,
        buddy_audit_span *spans, size_t capacity,
        buddy_audit_status expected) {
    struct walk_ctx ctx;
    size_t i;
    size_t covered = 0;
    size_t allocated_seen = 0;
    size_t free_seen = 0;
    size_t walker_seen = 0;
    buddy_audit_status status;

    memset(&ctx, 0, sizeof(ctx));
    ctx.arena = env->arena;
    buddy_walk(env->buddy, walk_callback, &ctx);

    status = buddy_audit_image(image, env->meta_bytes, env->arena_bytes,
        env->alignment, spans, capacity, report);
    TASK_CHECK(status == expected);
    if (expected != BUDDY_AUDIT_OK) {
        return 0;
    }
    TASK_CHECK(!ctx.overflow);
    TASK_CHECK(report->required <= capacity);
    for (i = 0; i < report->required; i++) {
        TASK_CHECK(spans[i].offset == covered); /* no holes, ascending */
        TASK_CHECK(spans[i].size > 0);
        covered += spans[i].size;
        if (spans[i].kind == BUDDY_AUDIT_ALLOCATED) {
            TASK_CHECK(walker_seen < ctx.count);
            TASK_CHECK(spans[i].offset == ctx.records[walker_seen].offset);
            TASK_CHECK(spans[i].size == ctx.records[walker_seen].size);
            TASK_CHECK(ctx.records[walker_seen].allocated == 1);
            walker_seen++;
            allocated_seen += spans[i].size;
        } else {
            free_seen += spans[i].size;
        }
    }
    TASK_CHECK(walker_seen == ctx.count);
    TASK_CHECK(covered == env->arena_bytes);
    TASK_CHECK(allocated_seen == report->allocated_bytes);
    TASK_CHECK(free_seen == report->free_bytes);
    TASK_CHECK(report->allocated_bytes + report->free_bytes
        == env->arena_bytes);
    return 0;
}

static int all_bytes(const unsigned char *data, size_t length,
        unsigned char value) {
    size_t i;
    for (i = 0; i < length; i++) {
        if (data[i] != value) {
            return 0;
        }
    }
    return 1;
}

/*
 * Runs the audit on a corrupted copy, asserts the CORRUPT contract, then
 * retries a pristine copy and proves both the output array and the healthy
 * input are unchanged.
 */
static int assert_corrupt_then_retry(const struct test_env *env,
        unsigned char *corrupted, size_t expected_error_node,
        const buddy_audit_span *reference, size_t reference_count) {
    buddy_audit_report report;
    buddy_audit_span spans[TEST_MAX_SPANS];
    buddy_audit_span retried[TEST_MAX_SPANS];
    unsigned char *healthy;
    size_t i;

    memset(spans, 0xAB, sizeof(spans));
    memset(&report, 0, sizeof(report));
    TASK_CHECK(buddy_audit_image(corrupted, env->meta_bytes,
        env->arena_bytes, env->alignment, spans, TEST_MAX_SPANS, &report)
        == BUDDY_AUDIT_CORRUPT);
    TASK_CHECK(report.error_node == expected_error_node);
    TASK_CHECK(report.required == 0);
    TASK_CHECK(report.allocated_bytes == 0);
    TASK_CHECK(report.free_bytes == 0);
    TASK_CHECK(all_bytes((unsigned char *) spans, sizeof(spans), 0xAB));

    healthy = env_working_copy(env);
    TASK_CHECK(buddy_audit_image(healthy, env->meta_bytes,
        env->arena_bytes, env->alignment, retried, TEST_MAX_SPANS, &report)
        == BUDDY_AUDIT_OK);
    TASK_CHECK(report.required == reference_count);
    for (i = 0; i < reference_count; i++) {
        TASK_CHECK(retried[i].offset == reference[i].offset);
        TASK_CHECK(retried[i].size == reference[i].size);
        TASK_CHECK(retried[i].kind == reference[i].kind);
    }
    TASK_CHECK(memcmp(healthy, env->golden, env->meta_bytes) == 0);
    free(healthy);
    return 0;
}

static int assert_healthy_partition(const struct test_env *env,
        const unsigned char *image, buddy_audit_report *report,
        buddy_audit_span *spans) {
    size_t i;
    size_t end = 0;
    TASK_CHECK(buddy_audit_image(image, env->meta_bytes, env->arena_bytes,
        env->alignment, spans, TEST_MAX_SPANS, report) == BUDDY_AUDIT_OK);
    TASK_CHECK(report->required > 0);
    TASK_CHECK(report->error_node == 0);
    for (i = 0; i < report->required; i++) {
        TASK_CHECK(spans[i].offset == end);
        TASK_CHECK(spans[i].size > 0);
        end += spans[i].size;
    }
    TASK_CHECK(end == env->arena_bytes);
    for (i = 0; i < report->required; i++) {
        TASK_CHECK(spans[i].offset + spans[i].size <= env->arena_bytes);
    }
    return 0;
}

/*
 * layout group
 */

static int layout_healthy_partition(void) {
    struct test_env env;
    buddy_audit_report report;
    buddy_audit_span spans[TEST_MAX_SPANS];
    unsigned char *work;
    size_t allocated_objects = 0;
    size_t i;

    env_init(&env, TEST_ARENA, TEST_ALIGN);
    TASK_CHECK(env.buddy != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 64) != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 128) != NULL);
    env_snapshot(&env);

    work = env_working_copy(&env);
    TASK_CHECK(assert_healthy_partition(&env, work, &report, spans) == 0);
    TASK_CHECK(report.allocated_bytes == 192);
    TASK_CHECK(report.free_bytes == 768);
    for (i = 0; i < report.required; i++) {
        if (spans[i].kind == BUDDY_AUDIT_ALLOCATED) {
            allocated_objects++;
        }
    }
    TASK_CHECK(allocated_objects == 2);
    /* Slot identity: 128 at 768 then 64 at 896, no coalescing. */
    TASK_CHECK(spans[report.required - 2].offset == 768);
    TASK_CHECK(spans[report.required - 2].size == 128);
    TASK_CHECK(spans[report.required - 1].offset == 896);
    TASK_CHECK(spans[report.required - 1].size == 64);
    TASK_CHECK(memcmp(work, env.golden, env.meta_bytes) == 0);
    TASK_CHECK(assert_matches_walker(&env, work, &report, spans, TEST_MAX_SPANS,
        BUDDY_AUDIT_OK) == 0);

    free(work);
    env_destroy(&env);
    return 0;
}

static int layout_geometry_validation(void) {
    struct test_env env;
    buddy_audit_report report;
    buddy_audit_span spans[TEST_MAX_SPANS];
    unsigned char *work;

    env_init(&env, TEST_ARENA, TEST_ALIGN);
    TASK_CHECK(env.buddy != NULL);
    env_snapshot(&env);
    work = env_working_copy(&env);

    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, TEST_ARENA, 48,
        spans, TEST_MAX_SPANS, &report) == BUDDY_AUDIT_INVALID);
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, TEST_ARENA,
        sizeof(size_t) / 2, spans, TEST_MAX_SPANS, &report)
        == BUDDY_AUDIT_INVALID);
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, 0, TEST_ALIGN,
        spans, TEST_MAX_SPANS, &report) == BUDDY_AUDIT_INVALID);
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, TEST_ARENA + 1,
        TEST_ALIGN, spans, TEST_MAX_SPANS, &report) == BUDDY_AUDIT_INVALID);
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, SIZE_MAX,
        TEST_ALIGN, spans, TEST_MAX_SPANS, &report) == BUDDY_AUDIT_INVALID);
    TASK_CHECK(buddy_audit_image(NULL, env.meta_bytes, TEST_ARENA,
        TEST_ALIGN, spans, TEST_MAX_SPANS, &report) == BUDDY_AUDIT_INVALID);
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, TEST_ARENA,
        TEST_ALIGN, NULL, 4, &report) == BUDDY_AUDIT_INVALID);
    TASK_CHECK(report.required == 0 && report.allocated_bytes == 0
        && report.free_bytes == 0 && report.error_node == 0);
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, TEST_ARENA,
        TEST_ALIGN, spans, TEST_MAX_SPANS, NULL) == BUDDY_AUDIT_INVALID);

    /* Truncation: every statistic is zeroed. */
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes - 1, TEST_ARENA,
        TEST_ALIGN, spans, TEST_MAX_SPANS, &report)
        == BUDDY_AUDIT_TRUNCATED);
    TASK_CHECK(report.required == 0 && report.allocated_bytes == 0
        && report.free_bytes == 0 && report.error_node == 0);

    /* Extra trailing bytes are ignored even when filled with garbage. */
    {
        unsigned char *padded = (unsigned char *) malloc(env.meta_bytes + 17);
        memcpy(padded, work, env.meta_bytes);
        memset(padded + env.meta_bytes, 0xCD, 17);
        TASK_CHECK(buddy_audit_image(padded, env.meta_bytes + 17,
            TEST_ARENA, TEST_ALIGN, spans, TEST_MAX_SPANS, &report)
            == BUDDY_AUDIT_OK);
        TASK_CHECK(report.allocated_bytes == 0);
        free(padded);
    }

    free(work);
    env_destroy(&env);
    return 0;
}

static int layout_realloc_resize_lifecycle(void) {
    struct test_env env;
    buddy_audit_report report;
    buddy_audit_span spans[TEST_MAX_SPANS];
    unsigned char *work;
    void *ptr;

    env_init(&env, 2048, TEST_ALIGN);
    TASK_CHECK(env.buddy != NULL);

    ptr = buddy_malloc(env.buddy, 128);
    TASK_CHECK(ptr != NULL);
    ptr = buddy_realloc(env.buddy, ptr, 256, false);
    TASK_CHECK(ptr != NULL);
    env_snapshot(&env);
    work = env_working_copy(&env);
    TASK_CHECK(assert_matches_walker(&env, work, &report, spans, TEST_MAX_SPANS,
        BUDDY_AUDIT_OK) == 0);
    free(work);

    TASK_CHECK(buddy_resize(env.buddy, 1920) != NULL);
    env.arena_bytes = 1920;
    env.meta_bytes = buddy_sizeof_alignment(1920, TEST_ALIGN);
    env_snapshot(&env);
    work = env_working_copy(&env);
    TASK_CHECK(assert_matches_walker(&env, work, &report, spans, TEST_MAX_SPANS,
        BUDDY_AUDIT_OK) == 0);
    TASK_CHECK(report.free_bytes == buddy_arena_free_size(env.buddy));
    free(work);

    TASK_CHECK(buddy_resize(env.buddy, 960) != NULL);
    env.arena_bytes = 960;
    env.meta_bytes = buddy_sizeof_alignment(960, TEST_ALIGN);
    env_snapshot(&env);
    work = env_working_copy(&env);
    TASK_CHECK(assert_matches_walker(&env, work, &report, spans, TEST_MAX_SPANS,
        BUDDY_AUDIT_OK) == 0);
    TASK_CHECK(report.free_bytes == buddy_arena_free_size(env.buddy));
    free(work);

    ptr = buddy_realloc(env.buddy, ptr, 64, false);
    TASK_CHECK(ptr != NULL);
    env_snapshot(&env);
    work = env_working_copy(&env);
    TASK_CHECK(assert_matches_walker(&env, work, &report, spans, TEST_MAX_SPANS,
        BUDDY_AUDIT_OK) == 0);
    free(work);

    buddy_free(env.buddy, ptr);
    env_snapshot(&env);
    work = env_working_copy(&env);
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, env.arena_bytes,
        env.alignment, spans, TEST_MAX_SPANS, &report) == BUDDY_AUDIT_OK);
    TASK_CHECK(report.allocated_bytes == 0);
    TASK_CHECK(report.free_bytes == env.arena_bytes);
    free(work);

    env_destroy(&env);
    return 0;
}

static int layout_range_reservation(void) {
    struct test_env env;
    buddy_audit_report report;
    buddy_audit_span spans[TEST_MAX_SPANS];
    unsigned char *work;
    size_t reserved = 0;
    size_t i;

    env_init(&env, 1024, TEST_ALIGN);
    TASK_CHECK(env.buddy != NULL);
    buddy_reserve_range(env.buddy, env.arena + 128, 192);
    env_snapshot(&env);
    work = env_working_copy(&env);

    TASK_CHECK(assert_matches_walker(&env, work, &report, spans, TEST_MAX_SPANS,
        BUDDY_AUDIT_OK) == 0);
    for (i = 0; i < report.required; i++) {
        if (spans[i].kind == BUDDY_AUDIT_ALLOCATED &&
                spans[i].offset >= 128 &&
                spans[i].offset + spans[i].size <= 320) {
            reserved += spans[i].size;
        }
    }
    TASK_CHECK(reserved == 192);
    free(work);

    buddy_unsafe_release_range(env.buddy, env.arena + 128, 192);
    env_snapshot(&env);
    work = env_working_copy(&env);
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, env.arena_bytes,
        env.alignment, spans, TEST_MAX_SPANS, &report) == BUDDY_AUDIT_OK);
    TASK_CHECK(report.allocated_bytes == 0);
    TASK_CHECK(memcmp(work, env.golden, env.meta_bytes) == 0);
    free(work);

    env_destroy(&env);
    return 0;
}

static int layout_truncation_guard_page(void) {
    struct test_env env;
    long page_size = sysconf(_SC_PAGESIZE);
    size_t mapping_bytes;
    unsigned char *mapping;
    unsigned char *placed;
    pid_t pid;
    int status;

    TASK_CHECK(page_size > 0);
    env_init(&env, TEST_ARENA, TEST_ALIGN);
    TASK_CHECK(env.buddy != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 64) != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 128) != NULL);
    env_snapshot(&env);

    mapping_bytes = (size_t) page_size * 2u;
    mapping = (unsigned char *) mmap(NULL, mapping_bytes,
        PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    TASK_CHECK(mapping != MAP_FAILED);
    TASK_CHECK(mprotect(mapping + page_size, (size_t) page_size,
        PROT_NONE) == 0);

    /* A truncated image ending exactly at the inaccessible page. */
    placed = mapping + (size_t) page_size - 64u;
    memcpy(placed, env.golden, 64u);
    pid = fork();
    TASK_CHECK(pid >= 0);
    if (pid == 0) {
        buddy_audit_report child_report;
        buddy_audit_status child_status = buddy_audit_image(placed, 64,
            TEST_ARENA, TEST_ALIGN, NULL, 0, &child_report);
        if (child_status == BUDDY_AUDIT_TRUNCATED &&
                child_report.required == 0 &&
                child_report.allocated_bytes == 0 &&
                child_report.free_bytes == 0 &&
                child_report.error_node == 0) {
            _exit(42);
        }
        _exit(43);
    }
    TASK_CHECK(waitpid(pid, &status, 0) == pid);
    TASK_CHECK(WIFEXITED(status)); /* a crash signal must not count */
    TASK_CHECK(WEXITSTATUS(status) == 42);

    /* A full image ending at the boundary must audit without faulting. */
    placed = mapping + (size_t) page_size - env.meta_bytes;
    memcpy(placed, env.golden, env.meta_bytes);
    pid = fork();
    TASK_CHECK(pid >= 0);
    if (pid == 0) {
        buddy_audit_report child_report;
        buddy_audit_status child_status = buddy_audit_image(placed,
            env.meta_bytes, TEST_ARENA, TEST_ALIGN, NULL, 0,
            &child_report);
        if (child_status == BUDDY_AUDIT_NO_SPACE &&
                child_report.allocated_bytes == 192 &&
                child_report.free_bytes == 768) {
            _exit(44);
        }
        _exit(45);
    }
    TASK_CHECK(waitpid(pid, &status, 0) == pid);
    TASK_CHECK(WIFEXITED(status));
    TASK_CHECK(WEXITSTATUS(status) == 44);

    TASK_CHECK(munmap(mapping, mapping_bytes) == 0);
    env_destroy(&env);
    return 0;
}

/*
 * tree group
 */

static int tree_noncanonical_same_popcount(void) {
    struct test_env env;
    buddy_audit_report report;
    buddy_audit_span reference[TEST_MAX_SPANS];
    unsigned char *work;
    size_t order;
    size_t bit;
    size_t healthy_required;

    env_init(&env, TEST_ARENA, TEST_ALIGN);
    TASK_CHECK(env.buddy != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 64) != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 128) != NULL);
    env_snapshot(&env);
    TASK_CHECK(assert_healthy_partition(&env, env.golden, &report, reference) == 0);
    healthy_required = report.required;

    /*
     * Node 4 (depth 3) carries a 3-bit unary field. Rewrite it as 101:
     * the popcount is unchanged but the low-ones-then-zeroes rule is broken.
     * The legacy invariant checker accepts this; the audit must not.
     */
    work = env_working_copy(&env);
    order = test_tree_order(TEST_ARENA, TEST_ALIGN);
    bit = test_node_bit(order, 4, 3);
    test_clear_bit(work, bit);
    test_clear_bit(work, bit + 1);
    test_clear_bit(work, bit + 2);
    test_set_bit(work, bit);
    test_set_bit(work, bit + 2);
    TASK_CHECK(assert_corrupt_then_retry(&env, work, 4, reference, healthy_required) == 0);
    free(work);

    env_destroy(&env);
    return 0;
}

static int tree_deep_summary_mismatch(void) {
    struct test_env env;
    buddy_audit_report report;
    buddy_audit_span reference[TEST_MAX_SPANS];
    unsigned char *work;
    size_t order;
    size_t healthy_required;

    env_init(&env, TEST_ARENA, TEST_ALIGN);
    TASK_CHECK(env.buddy != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 64) != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 128) != NULL);
    env_snapshot(&env);
    TASK_CHECK(assert_healthy_partition(&env, env.golden, &report, reference) == 0);
    healthy_required = report.required;

    /* Flip free leaf 17 to allocated; parent 8's summary then lies. */
    work = env_working_copy(&env);
    order = test_tree_order(TEST_ARENA, TEST_ALIGN);
    test_set_bit(work, test_node_bit(order, 17, 5));
    TASK_CHECK(assert_corrupt_then_retry(&env, work, 8, reference, healthy_required) == 0);
    free(work);

    env_destroy(&env);
    return 0;
}

static int tree_full_parent_origins(void) {
    struct test_env env;
    buddy_audit_report report;
    buddy_audit_span spans[TEST_MAX_SPANS];
    unsigned char *work;
    size_t whole_blocks = 0;
    size_t child_blocks = 0;
    size_t i;
    void *block;
    void *first;
    void *second;

    /* Origin one: a single allocation covers a whole 256-byte node. */
    env_init(&env, TEST_ARENA, TEST_ALIGN);
    TASK_CHECK(env.buddy != NULL);
    block = buddy_malloc(env.buddy, 256);
    TASK_CHECK(block != NULL);
    env_snapshot(&env);
    work = env_working_copy(&env);
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, env.arena_bytes,
        env.alignment, spans, TEST_MAX_SPANS, &report) == BUDDY_AUDIT_OK);
    for (i = 0; i < report.required; i++) {
        if (spans[i].kind == BUDDY_AUDIT_ALLOCATED &&
                spans[i].size == 256) {
            whole_blocks++;
        }
    }
    TASK_CHECK(whole_blocks == 1);
    TASK_CHECK(report.allocated_bytes == 256);
    free(work);
    env_destroy(&env);

    /*
     * Origin two: two 128-byte allocations fill one 256-byte parent.
     * Allocate and release the parent first so both children land in it
     * deterministically, on a power-of-two arena with no virtual tail.
     */
    env_init(&env, 1024, TEST_ALIGN);
    TASK_CHECK(env.buddy != NULL);
    block = buddy_malloc(env.buddy, 256);
    TASK_CHECK(block != NULL);
    TASK_CHECK((unsigned char *) block - env.arena == 0);
    buddy_free(env.buddy, block);
    first = buddy_malloc(env.buddy, 128);
    second = buddy_malloc(env.buddy, 128);
    TASK_CHECK(first != NULL && second != NULL);
    TASK_CHECK((unsigned char *) first - env.arena == 0);
    TASK_CHECK((unsigned char *) second - env.arena == 128);
    env_snapshot(&env);
    work = env_working_copy(&env);
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, env.arena_bytes,
        env.alignment, spans, TEST_MAX_SPANS, &report) == BUDDY_AUDIT_OK);
    for (i = 0; i < report.required; i++) {
        if (spans[i].kind == BUDDY_AUDIT_ALLOCATED &&
                spans[i].size == 128) {
            child_blocks++;
        }
    }
    TASK_CHECK(child_blocks == 2); /* independent allocations never merge */
    TASK_CHECK(report.allocated_bytes == 256);
    free(work);
    env_destroy(&env);
    return 0;
}

static int tree_virtual_tail_960(void) {
    struct test_env env;
    buddy_audit_report report;
    buddy_audit_span reference[TEST_MAX_SPANS];
    unsigned char *work;
    size_t order;
    size_t i;
    size_t healthy_required;

    env_init(&env, TEST_ARENA, TEST_ALIGN);
    TASK_CHECK(env.buddy != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 64) != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 128) != NULL);
    env_snapshot(&env);
    TASK_CHECK(assert_healthy_partition(&env, env.golden, &report, reference) == 0);
    healthy_required = report.required;

    /* The healthy image never publishes the 64-byte virtual tail. */
    for (i = 0; i < report.required; i++) {
        TASK_CHECK(reference[i].offset + reference[i].size
            <= TEST_ARENA);
    }

    /* Clear virtual leaf 31 (byte offset 960): reservation is broken. */
    work = env_working_copy(&env);
    order = test_tree_order(TEST_ARENA, TEST_ALIGN);
    test_clear_bit(work, test_node_bit(order, 31, 5));
    TASK_CHECK(assert_corrupt_then_retry(&env, work, 15, reference, healthy_required) == 0);
    free(work);

    env_destroy(&env);
    return 0;
}

static int tree_forged_cache_and_heads(void) {
    struct test_env env;
    buddy_audit_report report;
    buddy_audit_span reference[TEST_MAX_SPANS];
    buddy_audit_span spans[TEST_MAX_SPANS];
    unsigned char *work;
    size_t order;
    size_t healthy_required;

    env_init(&env, TEST_ARENA, TEST_ALIGN);
    TASK_CHECK(env.buddy != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 64) != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 128) != NULL);
    env_snapshot(&env);
    TASK_CHECK(assert_healthy_partition(&env, env.golden, &report, reference) == 0);
    healthy_required = report.required;
    order = test_tree_order(TEST_ARENA, TEST_ALIGN);

    /* Forged size-for-order cache word: corruption with error_node 0. */
    work = env_working_copy(&env);
    work[test_cache_word(order, 1)] ^= 0x55u;
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, env.arena_bytes,
        env.alignment, spans, TEST_MAX_SPANS, &report)
        == BUDDY_AUDIT_CORRUPT);
    TASK_CHECK(report.error_node == 0);
    TASK_CHECK(report.required == 0 && report.allocated_bytes == 0
        && report.free_bytes == 0);
    free(work);

    /* Forged buddy header flags (embedded/relative mode). */
    work = env_working_copy(&env);
    work[3 * TEST_WORD] = 1;
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, env.arena_bytes,
        env.alignment, spans, TEST_MAX_SPANS, &report)
        == BUDDY_AUDIT_CORRUPT);
    TASK_CHECK(report.error_node == 0);
    free(work);

    /* Forged tree head: order byte. */
    work = env_working_copy(&env);
    work[TEST_BUDDY_HDR + 2 * TEST_WORD] =
        (unsigned char) (order + 1);
    TASK_CHECK(assert_corrupt_then_retry(&env, work, 0, reference, healthy_required) == 0);
    free(work);

    /* Forged tree flags: experimental change tracking. */
    work = env_working_copy(&env);
    work[TEST_BUDDY_HDR + 2 * TEST_WORD + 1] = 1;
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, env.arena_bytes,
        env.alignment, spans, TEST_MAX_SPANS, &report)
        == BUDDY_AUDIT_CORRUPT);
    TASK_CHECK(report.error_node == 0);
    free(work);

    env_destroy(&env);
    return 0;
}

/*
 * publication group
 */

static int publication_capacity_protocol(void) {
    struct test_env env;
    buddy_audit_report report;
    buddy_audit_span spans[TEST_MAX_SPANS];
    unsigned char *work;

    env_init(&env, TEST_ARENA, TEST_ALIGN);
    TASK_CHECK(env.buddy != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 64) != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 128) != NULL);
    env_snapshot(&env);
    work = env_working_copy(&env);

    /* NULL/0 capacity query. */
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, env.arena_bytes,
        env.alignment, NULL, 0, &report) == BUDDY_AUDIT_NO_SPACE);
    TASK_CHECK(report.required > 1);
    TASK_CHECK(report.allocated_bytes == 192);
    TASK_CHECK(report.free_bytes == 768);
    TASK_CHECK(report.error_node == 0);

    /* One slot short: statistics only, array untouched. */
    memset(spans, 0xAB, sizeof(spans));
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, env.arena_bytes,
        env.alignment, spans, report.required - 1, &report)
        == BUDDY_AUDIT_NO_SPACE);
    TASK_CHECK(all_bytes((unsigned char *) spans, sizeof(spans), 0xAB));
    TASK_CHECK(report.allocated_bytes == 192 && report.free_bytes == 768);

    /* Exact capacity publishes the full partition. */
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, env.arena_bytes,
        env.alignment, spans, report.required, &report) == BUDDY_AUDIT_OK);

    /* Oversized capacity leaves the surplus entries untouched. */
    memset(spans, 0xCD, sizeof(spans));
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, env.arena_bytes,
        env.alignment, spans, TEST_MAX_SPANS, &report) == BUDDY_AUDIT_OK);
    TASK_CHECK(all_bytes((unsigned char *) (spans + report.required),
        (TEST_MAX_SPANS - report.required) * sizeof(buddy_audit_span),
        0xCD));
    TASK_CHECK(memcmp(work, env.golden, env.meta_bytes) == 0);

    free(work);
    env_destroy(&env);
    return 0;
}

static int publication_failure_keeps_outputs_untouched(void) {
    struct test_env env;
    buddy_audit_report report;
    buddy_audit_span spans[TEST_MAX_SPANS];
    unsigned char *work;
    size_t order;

    env_init(&env, TEST_ARENA, TEST_ALIGN);
    TASK_CHECK(env.buddy != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 64) != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 128) != NULL);
    env_snapshot(&env);

    /* Corruption followed by a healthy retry on a fresh copy. */
    work = env_working_copy(&env);
    order = test_tree_order(TEST_ARENA, TEST_ALIGN);
    test_set_bit(work, test_node_bit(order, 17, 5));
    memset(spans, 0x77, sizeof(spans));
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, env.arena_bytes,
        env.alignment, spans, TEST_MAX_SPANS, &report)
        == BUDDY_AUDIT_CORRUPT);
    TASK_CHECK(all_bytes((unsigned char *) spans, sizeof(spans), 0x77));
    free(work);

    work = env_working_copy(&env);
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, env.arena_bytes,
        env.alignment, spans, TEST_MAX_SPANS, &report) == BUDDY_AUDIT_OK);
    TASK_CHECK(report.allocated_bytes == 192 && report.free_bytes == 768);
    TASK_CHECK(memcmp(work, env.golden, env.meta_bytes) == 0);

    /* Capacity shortfall followed by a healthy retry. */
    memset(spans, 0x77, sizeof(spans));
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, env.arena_bytes,
        env.alignment, spans, 1, &report) == BUDDY_AUDIT_NO_SPACE);
    TASK_CHECK(all_bytes((unsigned char *) spans, sizeof(spans), 0x77));
    TASK_CHECK(buddy_audit_image(work, env.meta_bytes, env.arena_bytes,
        env.alignment, spans, TEST_MAX_SPANS, &report) == BUDDY_AUDIT_OK);
    TASK_CHECK(memcmp(work, env.golden, env.meta_bytes) == 0);

    free(work);
    env_destroy(&env);
    return 0;
}

static int publication_unaligned_and_trailing_bytes(void) {
    struct test_env env;
    buddy_audit_report aligned_report;
    buddy_audit_report shifted_report;
    buddy_audit_span aligned_spans[TEST_MAX_SPANS];
    buddy_audit_span shifted_spans[TEST_MAX_SPANS];
    unsigned char *raw;
    unsigned char *shifted;
    size_t i;

    env_init(&env, TEST_ARENA, TEST_ALIGN);
    TASK_CHECK(env.buddy != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 64) != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 128) != NULL);
    env_snapshot(&env);

    TASK_CHECK(buddy_audit_image(env.golden, env.meta_bytes,
        env.arena_bytes, env.alignment, aligned_spans, TEST_MAX_SPANS,
        &aligned_report) == BUDDY_AUDIT_OK);

    /* Deliberately misaligned image base. */
    raw = (unsigned char *) malloc(env.meta_bytes + 16);
    shifted = raw + 1;
    memcpy(shifted, env.golden, env.meta_bytes);
    TASK_CHECK(buddy_audit_image(shifted, env.meta_bytes, env.arena_bytes,
        env.alignment, shifted_spans, TEST_MAX_SPANS, &shifted_report)
        == BUDDY_AUDIT_OK);
    TASK_CHECK(shifted_report.required == aligned_report.required);
    TASK_CHECK(shifted_report.allocated_bytes ==
        aligned_report.allocated_bytes);
    TASK_CHECK(shifted_report.free_bytes == aligned_report.free_bytes);
    for (i = 0; i < aligned_report.required; i++) {
        TASK_CHECK(shifted_spans[i].offset == aligned_spans[i].offset);
        TASK_CHECK(shifted_spans[i].size == aligned_spans[i].size);
        TASK_CHECK(shifted_spans[i].kind == aligned_spans[i].kind);
    }
    TASK_CHECK(memcmp(shifted, env.golden, env.meta_bytes) == 0);
    free(raw);

    env_destroy(&env);
    return 0;
}

static int publication_walker_cross_check_patterns(void) {
    struct test_env env;
    buddy_audit_report report;
    buddy_audit_span spans[TEST_MAX_SPANS];
    unsigned char *work;
    void *blocks[16];
    size_t i;

    /* Empty power-of-two arena: one maximal free block. */
    env_init(&env, 1024, TEST_ALIGN);
    TASK_CHECK(env.buddy != NULL);
    env_snapshot(&env);
    work = env_working_copy(&env);
    TASK_CHECK(assert_matches_walker(&env, work, &report, spans, TEST_MAX_SPANS,
        BUDDY_AUDIT_OK) == 0);
    TASK_CHECK(report.required == 1);
    TASK_CHECK(spans[0].kind == BUDDY_AUDIT_FREE && spans[0].size == 1024);
    free(work);
    env_destroy(&env);

    /* Fully populated leaves: sixteen independent 64-byte allocations. */
    env_init(&env, 1024, TEST_ALIGN);
    TASK_CHECK(env.buddy != NULL);
    for (i = 0; i < 16; i++) {
        blocks[i] = buddy_malloc(env.buddy, TEST_ALIGN);
        TASK_CHECK(blocks[i] != NULL);
    }
    env_snapshot(&env);
    work = env_working_copy(&env);
    TASK_CHECK(assert_matches_walker(&env, work, &report, spans, TEST_MAX_SPANS,
        BUDDY_AUDIT_OK) == 0);
    TASK_CHECK(report.required == 16);
    TASK_CHECK(report.allocated_bytes == 1024 && report.free_bytes == 0);
    free(work);

    /* Free alternating leaves and compare against the live walker. */
    for (i = 0; i < 16; i += 2) {
        buddy_free(env.buddy, blocks[i]);
    }
    env_snapshot(&env);
    work = env_working_copy(&env);
    TASK_CHECK(assert_matches_walker(&env, work, &report, spans, TEST_MAX_SPANS,
        BUDDY_AUDIT_OK) == 0);
    TASK_CHECK(report.allocated_bytes == 512);
    TASK_CHECK(report.free_bytes == 512);
    free(work);
    env_destroy(&env);

    /* Mixed sizes and frees on the non-power-of-two arena. */
    env_init(&env, TEST_ARENA, TEST_ALIGN);
    TASK_CHECK(env.buddy != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 64) != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 256) != NULL);
    TASK_CHECK(buddy_malloc(env.buddy, 128) != NULL);
    env_snapshot(&env);
    work = env_working_copy(&env);
    TASK_CHECK(assert_matches_walker(&env, work, &report, spans, TEST_MAX_SPANS,
        BUDDY_AUDIT_OK) == 0);
    TASK_CHECK(report.allocated_bytes == 448);
    TASK_CHECK(report.free_bytes == 512);
    free(work);
    env_destroy(&env);
    return 0;
}

const struct task_case task_cases[] = {
    {"layout", "healthy_partition", layout_healthy_partition},
    {"layout", "geometry_validation", layout_geometry_validation},
    {"layout", "realloc_resize_lifecycle", layout_realloc_resize_lifecycle},
    {"layout", "range_reservation", layout_range_reservation},
    {"layout", "truncation_guard_page", layout_truncation_guard_page},
    {"tree", "noncanonical_same_popcount", tree_noncanonical_same_popcount},
    {"tree", "deep_summary_mismatch", tree_deep_summary_mismatch},
    {"tree", "full_parent_origins", tree_full_parent_origins},
    {"tree", "virtual_tail_960", tree_virtual_tail_960},
    {"tree", "forged_cache_and_heads", tree_forged_cache_and_heads},
    {"publication", "capacity_protocol", publication_capacity_protocol},
    {"publication", "failure_keeps_outputs_untouched",
        publication_failure_keeps_outputs_untouched},
    {"publication", "unalign_and_trailing_bytes",
        publication_unaligned_and_trailing_bytes},
    {"publication", "walker_cross_check_patterns",
        publication_walker_cross_check_patterns}
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
