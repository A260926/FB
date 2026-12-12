#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

typedef struct { int32_t x, q, rev; } A;

static int cmp_idx;
static const A *g;

/* sort by x ascending (as in a[]) */
static int cmp_x(const void *pa, const void *pb)
{
	int a = *(const int*)pa, b = *(const int*)pb;
	if (g[a].x != g[b].x) return g[a].x < g[b].x? -1 : 1;
	return a < b? -1 : 1;
}

int main(int argc, char **argv)
{
	FILE *fp = fopen(argv[1], "r");
	int BW = atoi(argv[2]), QWIN = atoi(argv[3]), XWIN = atoi(argv[4]);
	char line[512];
	int n = 0, cap = 1<<20;
	A *a = malloc(cap * sizeof(A));
	while (fgets(line, sizeof line, fp)) {
		long xx, qq; char st[8], nm[64];
		sscanf(line, "%*s\t%63s\t%ld\t%7s\t%ld", nm, &xx, st, &qq);
		if (n == cap) { cap <<= 1; a = realloc(a, cap * sizeof(A)); }
		a[n].x = (int32_t)xx; a[n].q = (int32_t)qq; a[n].rev = st[0] == '-'; ++n;
	}
	fclose(fp);

	/* anchors are already in a[] order (sorted by full x). */
	/* count exact-valid pairs by brute scan over x-window (the original cost model) */
	long long orig_iter = 0, valid = 0, maxvalid = 0;
	for (int i = 0, lo = 0; i < n; ++i) {
		while (lo < i && (a[lo].rev != a[i].rev || (long long)a[i].x - a[lo].x > XWIN)) ++lo;
		long long c = 0;
		for (int j = lo; j < i; ++j) {
			int32_t dq = a[i].q - a[j].q, dr = a[i].x - a[j].x;
			if (a[j].rev != a[i].rev) continue;
			if (dq <= 0 || dq > QWIN || dr <= 0) continue;
			if (dr > XWIN) continue;
			if ((dr > dq ? dr - dq : dq - dr) > BW) continue;
			++c;
		}
		orig_iter += i - lo;
		valid += c; if (c > maxvalid) maxvalid = c;
	}
	printf("n=%d orig_scan=%lld valid=%lld avg_valid=%.2f max_valid=%lld\n",
		   n, orig_iter, valid, (double)valid/n, maxvalid);
	return 0;
}
