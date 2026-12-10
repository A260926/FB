/* Batch corpus runner for qoi.h - scratch tool. Decodes every file given on
   the command line in channels 0, 3 and 4 and reports the ch=0 verdict. */
#define QOI_IMPLEMENTATION
#include "qoi.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *load_file(const char *path, int *out_size) {
	FILE *f = fopen(path, "rb");
	if (!f) {
		fprintf(stderr, "cannot open %s\n", path);
		return NULL;
	}
	fseek(f, 0, SEEK_END);
	long sz = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (sz < 0) { fclose(f); return NULL; }
	unsigned char *buf = malloc((size_t)sz ? (size_t)sz : 1);
	if (!buf) { fclose(f); return NULL; }
	size_t rd = fread(buf, 1, (size_t)sz, f);
	fclose(f);
	if (rd != (size_t)sz) { free(buf); return NULL; }
	*out_size = (int)sz;
	return buf;
}

int main(int argc, char **argv) {
	int failures = 0;
	for (int i = 1; i < argc; i++) {
		int size = 0;
		unsigned char *buf = load_file(argv[i], &size);
		if (!buf) { failures++; continue; }
		qoi_desc d0;
		void *p0 = qoi_decode(buf, size, &d0, 0);
		qoi_desc d3;
		void *p3 = qoi_decode(buf, size, &d3, 3);
		qoi_desc d4;
		void *p4 = qoi_decode(buf, size, &d4, 4);
		printf("%s\t%s\t", p0 ? "OK" : "FAIL", argv[i]);
		if (p0) {
			printf("%ux%u\t%u", d0.width, d0.height, d0.channels);
		} else {
			printf("-");
		}
		printf("\n");
		if (p0) free(p0);
		if (p3) free(p3);
		if (p4) free(p4);
		free(buf);
	}
	return failures ? 1 : 0;
}
