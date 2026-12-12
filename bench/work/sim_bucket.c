#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

typedef struct { int32_t x, q; uint64_t X; } A;

static int cmp_idx;
static const A *g;

static int cmp_x(const void *pa, const void *pb)
{
	int a = *(const int*)pa, b = *(const int*)pb;
	if (g[a].X != g[b].X) return g[a].X < g[b].X? -1 : 1;
	return a < b? -1 : 1;
}

int main(int argc, char **argv)
{
	FILE *fp = fopen(argv[1], "r");
	int BW = atoi(argv[2]), MAXD = atoi(argv[3]);
	char line[512];
	int n = 0, cap = 1<<20;
	A *a = malloc(cap * sizeof(A));
	while (fgets(line, sizeof line, fp)) {
		long xx, qq; char st[8], nm[64];
		sscanf(line, "%*s\t%63s\t%ld\t%7s\t%ld", nm, &xx, st, &qq);
		if (n == cap) { cap <<= 1; a = realloc(a, cap * sizeof(A)); }
		a[n].x = (int32_t)xx; a[n].q = (int32_t)qq;
		a[n].X = ((uint64_t)(st[0] == '-') << 63) | ((uint64_t)xx & 0xffffffffULL);
		++n;
	}
	fclose(fp);

	/* bucket enumeration: same group, |di-dj| <= BW, dq in (0, MAXD] */
	long long tot = 0, maxc = 0;
	for (int i = 0, lo = 0; i < n; ++i) {
		int32_t di = a[i].x - a[i].q;
		long long c = 0;
		/* scan back while same group and x within MAXD (enough since dq<=MAXD implies x diff<=MAXD+bw... not exactly) */
		for (int j = i - 1; j >= 0; --j) {
			if ((a[j].X >> 32) != (a[i].X >> 32)) break;
			int32_t dq = a[i].q - a[j].q;
			if (dq <= 0) continue;          /* can't use x-order break: q not monotone */
			if (dq > MAXD) continue;
			int32_t dd = di - (a[j].x - a[j].q);
			if (dd < -BW || dd > BW) continue;
			++c;
		}
		tot += c; if (c > maxc) maxc = c;
	}
	printf("n=%d bucket_pairs=%lld avg=%.2f max=%lld\n", n, tot, (double)tot/n, maxc);
	return 0;
}
