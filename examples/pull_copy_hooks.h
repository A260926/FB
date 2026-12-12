#include <string.h>
#undef memcpy
#undef memmove
void *audio_memcpy(void *dest, const void *src, size_t bytes);
void *audio_memmove(void *dest, const void *src, size_t bytes);
#define memcpy audio_memcpy
#define memmove audio_memmove
