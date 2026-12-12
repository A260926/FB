#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

typedef struct { int32_t x, q, rev; int64_t X; } A;

int main(int argc, char **argv)
{
	FILE *fp = fopen(argv[1], "r");
	int BW = atoi(argv[2]);
	char line[512];
	int n = 0, cap = 1<<20;
	A *a = malloc(cap * sizeof(A));
	while (fgets(line, sizeof line, fp)) {
		long xx, qq; char st[8], nm[64];
		sscanf(line, "%*s\t%63s\t%ld\t%7s\t%ld", nm, &xx, st, &qq);
		if (n == cap) { cap <<= 1; a = realloc(a, cap * sizeof(A)); }
		a[n].x = (int32_t)xx; a[n].q = (int32_t)qq; a[n].rev = st[0]=='-';
		a[n].X = ((int64_t)a[n].rev << 63) | (xx & 0xffffffffLL); ++n;
	}
	fclose(fp);
	for (int i = 1; i < n; ++i) if (a[i].X < a[i-1].X) { printf("NOT SORTED at %d\n", i); break; }

	/* hash buckets keyed by diagonal d = tpos - q, width BW; count entries scanned in 3 buckets per i */
	/* d fits in ~34 bits; use offset + linear map? use khash-like open addressing */
	int64_t nslots = (int64_t)n * 4 + 16;
	int64_t *key = malloc(nslots * sizeof(int64_t));
	int32_t *head = malloc(nslots * sizeof(int32_t));   /* latest entry per bucket */
	int32_t *next = malloc(n * sizeof(int32_t));
	for (int64_t k = 0; k < nslots; ++k) key[k] = INT64_MIN, head[k] = -1;
	int64_t scan = 0, valid = 0, maxscan = 0;

	#define HASH(d) ((uint64_t)(d) * 0x9e3779b97f4a7c15ULL)
	for (int i = 0; i < n; ++i) {
		int32_t di = a[i].x - a[i].q;
		int64_t b0 = di / BW - 1, b1 = di / BW + 2;
		int64_t c = 0;
		/* walk the three buckets, then insert i */
		for (int64_t b = b0; b < b1; ++b) {
			uint64_t h = HASH(b);
			for (int64_t s = h % nslots; ; s = (s + 1) % nslots) {
				if (key[s] == b) {
					for (int32_t j = head[s]; j >= 0; j = next[j]) {
						++scan;
						int32_t dq = a[i].q - a[j].q, dr = a[i].x - a[j].x;
						if (dq <= 0 || dq > 5000) continue;
						if (dr == 0) continue;
						if ((dr > dq ? dr - dq : dq - dr) > BW) continue;
						++c; ++valid;
					}
					break;
				} else if (key[s] == INT64_MIN) break;
			}
		}
		if (c > maxscan) maxscan = c;
		/* insert */
		uint64_t h = HASH(di / BW);
		for (int64_t s = h % nslots; ; s = (s + 1) % nslots) {
			if (key[s] == INT64_MIN) { key[s] = di / BW; head[s] = i; next[i] = -1; break; }
			else if (key[s] == di / BW) { next[i] = head[s]; head[s] = i; break; }
		}
	}
	printf("n=%d bucket_scan=%lld avg_scan=%.2f valid=%lld avg_valid=%.2f max_valid=%lld\n",
		   n, scan, (double)scan/n, valid, (double)valid/n, maxscan);
	return 0;
}
