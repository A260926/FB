/*
 * Example: sharing and transferring evbuffers with retry after
 * transient allocation failure.
 *
 * evbuffer_add_buffer_reference() and evbuffer_remove_buffer() are
 * all-or-nothing operations.  When they return -1 (for example because
 * a memory allocation failed), both the source and the destination
 * buffer are exactly as they were before the call: same contents, same
 * lengths, same shared references, same cleanup obligations, and no
 * change callbacks were queued for the failed operation.  It is
 * therefore always safe to simply retry the operation later.
 *
 * This program demonstrates the pattern with a fault-injecting
 * allocator installed through event_set_mem_functions().  It uses no
 * sockets, threads, or event loop.
 */

#include <event2/buffer.h>
#include <event2/event.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

/* An allocator that fails a bounded number of times on demand, so the
 * retry paths can be exercised deterministically. */
static int failures_remaining;

static void *
xmalloc(size_t n)
{
	if (failures_remaining > 0) {
		--failures_remaining;
		return NULL;
	}
	return malloc(n);
}

static void *
xrealloc(void *p, size_t n)
{
	if (failures_remaining > 0) {
		--failures_remaining;
		return NULL;
	}
	return realloc(p, n);
}

/* Blocks shared by reference; each is released by its cleanup once the
 * last chain referencing it is gone. */
struct block {
	char *data;
	size_t len;
	int cleaned;
};

static void
block_cleanup(const void *data, size_t len, void *arg)
{
	struct block *b = arg;
	assert(data == b->data);
	assert(len == b->len);
	assert(!b->cleaned);
	b->cleaned = 1;
	free(b->data);
}

static struct block
block_new(const char *text)
{
	struct block b;
	b.len = strlen(text);
	b.data = malloc(b.len);
	memcpy(b.data, text, b.len);
	b.cleaned = 0;
	return b;
}

/* Share a snapshot of src with dst, retrying while the operation fails
 * transiently.  Returns the number of attempts used, or -1 if the
 * operation never succeeded. */
static int
share_with_retry(struct evbuffer *dst, struct evbuffer *src, int max_attempts)
{
	int attempt;
	for (attempt = 1; attempt <= max_attempts; ++attempt) {
		if (evbuffer_add_buffer_reference(dst, src) == 0)
			return attempt;
		/* The operation failed: nothing was changed, no partial
		 * snapshot was appended, so it is safe to retry. */
	}
	return -1;
}

/* Move up to 'datlen' bytes from src to dst, retrying transient
 * failures.  Returns the number of bytes moved, or -1 if the operation
 * never succeeded. */
static int
move_with_retry(struct evbuffer *src, struct evbuffer *dst, size_t datlen,
    int max_attempts)
{
	int attempt;
	for (attempt = 1; attempt <= max_attempts; ++attempt) {
		int r = evbuffer_remove_buffer(src, dst, datlen);
		if (r >= 0)
			return r;
		/* The operation failed: no bytes were removed from src and
		 * none were appended to dst, so it is safe to retry. */
	}
	return -1;
}

int
main(int argc, char **argv)
{
	static const char *texts[3] = { "alpha-", "beta-", "gamma" };
	struct block blocks[3];
	struct evbuffer *src, *shared, *dst;
	char out[64];
	int i, attempts, moved;
	(void)argc;
	(void)argv;

	event_set_mem_functions(xmalloc, xrealloc, free);

	src = evbuffer_new();
	shared = evbuffer_new();
	dst = evbuffer_new();
	assert(src && shared && dst);

	/* A source of three independently owned reference blocks. */
	for (i = 0; i < 3; ++i) {
		blocks[i] = block_new(texts[i]);
		assert(evbuffer_add_reference(src, blocks[i].data,
			blocks[i].len, block_cleanup, &blocks[i]) == 0);
	}

	/* Share the source while two allocations fail transiently. */
	failures_remaining = 2;
	attempts = share_with_retry(shared, src, 8);
	assert(attempts == 3);	/* two failures, then success */
	assert(evbuffer_get_length(shared) == 16);
	assert(evbuffer_get_length(src) == 16);	/* source untouched */
	printf("shared after %d attempts\n", attempts);

	/* The caller may free the source; the share keeps the data. */
	evbuffer_free(src);
	src = NULL;
	assert(evbuffer_copyout(shared, out, 16) == 16);
	assert(memcmp(out, "alpha-beta-gamma", 16) == 0);

	/* Move 9 bytes out of the share while one allocation fails. */
	failures_remaining = 1;
	moved = move_with_retry(shared, dst, 9, 8);
	assert(moved == 9);
	assert(evbuffer_get_length(dst) == 9);
	assert(evbuffer_get_length(shared) == 7);
	assert(evbuffer_copyout(dst, out, 9) == 9);
	assert(memcmp(out, "alpha-bet", 9) == 0);
	printf("moved %d bytes after retry\n", moved);

	/* Releasing everything cleans each block up exactly once. */
	evbuffer_free(shared);
	evbuffer_free(dst);
	for (i = 0; i < 3; ++i)
		assert(blocks[i].cleaned);

	puts("BUFFER_SHARED_RETRY_OK");
	return 0;
}
