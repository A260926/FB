// Sweep every gray level through the float exp/log round trip and compare
// truncation vs round-to-nearest against the exact integer input.
#include <stdio.h>
#include <math.h>
int main(void){
	int bad_trunc = 0, bad_round = 0;
	printf("level  exact  trunc  round  float-domain value\n");
	for(int g=0; g<=255; g++){
		float J = (float)exp((double)g/255.0);
		double back = log((double)J)*255.0;
		long vt = (long)back;
		long vr = (long)floor(back + 0.5);
		int et = (vt != g);
		int er = (vr != g);
		bad_trunc += et;
		bad_round += er;
		if(et || er) printf("%5d %5d %6ld %6ld   %.9f\n", g, g, vt, vr, back);
	}
	printf("truncation differs on %d/256 levels; rounding differs on %d/256\n",
	       bad_trunc, bad_round);
	return 0;
}
