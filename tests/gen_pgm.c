// Deterministic synthetic PGM frames for SRAD testing (test scaffolding).
// Usage: gen_pgm <mode> <rows> <cols> <out.pgm>
//   mode bright : high-gain frame, gray levels clustered near 255
//   mode dark   : dark, low-contrast frame, levels clustered near the bottom
//   mode speckle: wide-range multiplicative speckle over a smooth field
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

static unsigned long rng_state = 0x123456789abcdef0UL;
static unsigned long xrnd(void){
	unsigned long x = rng_state;
	x ^= x << 13; x ^= x >> 7; x ^= x << 17;
	rng_state = x;
	return x;
}
// uniform in [0,1)
static double urand(void){ return (xrnd() >> 11) * (1.0 / 9007199254740992.0); }

int main(int argc, char** argv){
	if(argc != 5){ fprintf(stderr, "usage: gen_pgm mode rows cols out\n"); return 2; }
	const char* mode = argv[1];
	int rows = atoi(argv[2]), cols = atoi(argv[3]);
	FILE* f = fopen(argv[4], "w");
	if(!f){ perror("open"); return 1; }
	fprintf(f, "P2\n%d %d\n255\n", cols, rows);

	for(int i=0;i<rows;i++){
		for(int j=0;j<cols;j++){
			double v;
			if(mode[0] == 'b'){
				// bright high-gain: 215..255 with fine speckle
				v = 235.0 + 18.0*sin(i*0.11)*sin(j*0.07) + (urand()-0.5)*14.0;
			}
			else if(mode[0] == 'd'){
				// dark low-contrast: 6..34 with a faint gradient
				v = 18.0 + 8.0*((double)j/cols) + 3.0*sin(i*0.2) + (urand()-0.5)*6.0;
			}
			else{
				// multiplicative speckle over a smooth 40..210 field
				double base = 125.0 + 85.0*sin(i*0.02)*cos(j*0.017);
				double mult = 0.55 + urand()*0.9;	// 0.55..1.45
				v = base * mult;
			}
			int iv = (int)floor(v + 0.5);
			if(iv < 0) iv = 0; if(iv > 255) iv = 255;
			fprintf(f, "%d ", iv);
		}
		fprintf(f, "\n");
	}
	fclose(f);
	return 0;
}
