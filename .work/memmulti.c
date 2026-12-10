/* Single-process memory probe: decode every listed file with channels 0,
   report per-file verdicts and final getrusage peak RSS. */
#define QOI_IMPLEMENTATION
#include "qoi.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>

static unsigned char *load(const char *p, int *n) {
	FILE *f = fopen(p, "rb");
	if (!f) { fprintf(stderr, "cannot open %s\n", p); return NULL; }
	fseek(f, 0, SEEK_END);
	long sz = ftell(f);
	fseek(f, 0, SEEK_SET);
	unsigned char *b = malloc((size_t)sz ? (size_t)sz : 1);
	if (fread(b, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); free(b); return NULL; }
	fclose(f);
	*n = (int)sz;
	return b;
}

int main(int argc, char **argv) {
	int ok = 0, fail = 0;
	for (int i = 1; i < argc; i++) {
		int size = 0;
		unsigned char *buf = load(argv[i], &size);
		if (!buf) { printf("LOADFAIL\t%s\n", argv[i]); fail++; continue; }
		qoi_desc d;
		void *px = qoi_decode(buf, size, &d, 0);
		if (px) { ok++; free(px); } else { fail++; }
		free(buf);
	}
	struct rusage ru;
	getrusage(RUSAGE_SELF, &ru);
	printf("FILES=%d OK=%d REJECTED=%d maxrss_bytes=%ld (%.2f MiB)\n",
		argc - 1, ok, fail, ru.ru_maxrss, (double)ru.ru_maxrss / 1024.0 / 1024.0);
	return 0;
}
