#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

typedef struct { int32_t x, q; } P;

int main(int argc, char **argv)
{
	FILE *fp = fopen(argv[1], "r");
	int WX = atoi(argv[2]), WQ = atoi(argv[3]);
	char line[512];
	int n = 0, cap = 1<<20;
	P *p = malloc(cap * sizeof(P));
	while (fgets(line, sizeof line, fp)) {
		char *s = line;
		/* SD\tref\tx\t+\tq\tspan\t0 */
		int f = 0; long x, q;
		while (*s && f < 5) {
			if (*s == '\t') ++f;
			++s;
		}
		/* s at field 5 (q); fields: 0 SD,1 ref,2 x,3 strand,4 q */
		if (n == cap) { cap <<= 1; p = realloc(p, cap * sizeof(P)); }
		/* parse with sscanf for reliability */
		long xx, qq; char st[8], nm[64];
		sscanf(line, "%*s\t%63s\t%ld\t%7s\t%ld", nm, &xx, st, &qq);
		p[n].x = (int32_t)xx; p[n].q = (int32_t)qq; ++n;
	}
	fclose(fp);
	long long tot = 0, maxc = 0;
	int sorted = 1;
	for (int i = 0; i < n; ++i) if (i && p[i].x < p[i-1].x) sorted = 0;
	/* a is sorted by full x; assume sorted by x */
	for (int i = 0, lo = 0; i < n; ++i) {
		while (p[lo].x < p[i].x - WX) ++lo;
		long long c = 0;
		for (int j = lo; j < i; ++j) {
			int32_t dq = p[i].q - p[j].q;
			if (dq > 0 && dq <= WQ) ++c;
		}
		tot += c; if (c > maxc) maxc = c;
	}
	printf("n=%d sorted_by_x=%d pairs=%lld avg=%.2f max=%lld\n", n, sorted, tot, (double)tot/n, maxc);
	return 0;
}
