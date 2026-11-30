/*
** asan_pool.c
**
** Demonstrates the optional TLSF_ASAN build of TLSF. It performs a real
** 9-byte allocation, writes and reads every requested byte, then queries the
** AddressSanitizer shadow for the byte just past the request and for the
** freed object's first byte. It also prints the original request length
** recovered through tlsf_requested_size.
**
** Build (the same flags the task harness uses):
**   cc -std=c99 -g -O1 -fsanitize=address -fno-omit-frame-pointer \
**      -DTLSF_ASAN=1 -I. tlsf.c examples/asan_pool.c -o asan_pool
*/
#include "tlsf.h"
#include <sanitizer/asan_interface.h>

#include <stdio.h>
#include <stdlib.h>

#define POOL_BYTES (1u << 16)

int main(void)
{
	void* backing = malloc(POOL_BYTES);
	if (!backing)
	{
		return 1;
	}

	tlsf_t tlsf = tlsf_create_with_pool(backing, POOL_BYTES);
	if (!tlsf)
	{
		free(backing);
		return 1;
	}

	/* A real 9-byte allocation: only those nine bytes are addressable. */
	unsigned char* p = tlsf_malloc(tlsf, 9);
	if (!p)
	{
		tlsf_destroy(tlsf);
		free(backing);
		return 1;
	}

	for (int i = 0; i < 9; ++i)
	{
		p[i] = (unsigned char)(i + 1);
	}

	unsigned sum = 0;
	for (int i = 0; i < 9; ++i)
	{
		sum += p[i];
	}

	const size_t requested = tlsf_requested_size(p);
	const int tail_poison = __asan_address_is_poisoned(p + 9);

	tlsf_free(tlsf, p);
	const int freed_poison = __asan_address_is_poisoned(p);

	tlsf_destroy(tlsf);
	/* Destroy restores pool accessibility; return the backing memory. */
	__asan_unpoison_memory_region(backing, POOL_BYTES);
	free(backing);

	if (sum != 45)
	{
		return 1;
	}

	printf("ASAN_POOL requested=%zu tail_poison=%d freed_poison=%d\n",
		requested, tail_poison, freed_poison);
	return 0;
}
