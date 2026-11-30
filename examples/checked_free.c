/* ----------------------------------------------------------------------------
  Checked-free example.

  Demonstrates one rejected (interior) address and one successful checked free of
  an exact live user start address, verifying object contents around the calls,
  then prints `CHECKED_FREE_EXAMPLE_OK`.

  Provides `int main(void)`. The task runner compiles this file with
  `-Dmain=task_example_main` and links a wrapper that counts the calls reaching
  the production entry point, so this file must call `mi_free_checked` directly
  (it does) for both the rejection and the success.
-----------------------------------------------------------------------------*/
#include "mimalloc.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
  // Two objects. The freed one is large enough to occupy a singleton page so
  // the interior test below is meaningful and the page is not shared with
  // `kept`.
  unsigned char* victim = (unsigned char*)mi_malloc(256 * 1024);
  unsigned char* kept   = (unsigned char*)mi_malloc(128);
  if (victim == NULL || kept == NULL) {
    fprintf(stderr, "CHECKED_FREE_EXAMPLE_FAILED: allocation\n");
    return 1;
  }
  memset(victim, 0xA5, 256 * 1024);
  memset(kept, 0x5A, 128);

  // 1) Reject an interior address of the live `victim`. It must not be read or
  //    modified, and `victim` must remain usable.
  mi_checked_free_result_t rejected = mi_free_checked((uintptr_t)victim + sizeof(void*));
  if (rejected != MI_CHECKED_REJECTED) {
    fprintf(stderr, "CHECKED_FREE_EXAMPLE_FAILED: interior not rejected\n");
    return 1;
  }
  for (size_t i = 0; i < 256 * 1024; i++) {
    if (victim[i] != 0xA5) {
      fprintf(stderr, "CHECKED_FREE_EXAMPLE_FAILED: rejected object modified\n");
      return 1;
    }
  }

  // 2) Release the exact user start address of `victim`.
  mi_checked_free_result_t freed = mi_free_checked((uintptr_t)victim);
  if (freed != MI_CHECKED_FREED) {
    fprintf(stderr, "CHECKED_FREE_EXAMPLE_FAILED: exact address not freed\n");
    return 1;
  }
  // A second attempt on the same (now dead) integer is rejected.
  if (mi_free_checked((uintptr_t)victim) != MI_CHECKED_REJECTED) {
    fprintf(stderr, "CHECKED_FREE_EXAMPLE_FAILED: double checked free accepted\n");
    return 1;
  }

  // The other object is untouched and still valid.
  for (size_t i = 0; i < 128; i++) {
    if (kept[i] != 0x5A) {
      fprintf(stderr, "CHECKED_FREE_EXAMPLE_FAILED: unrelated object modified\n");
      return 1;
    }
  }
  mi_free(kept);

  puts("CHECKED_FREE_EXAMPLE_OK");
  return 0;
}
