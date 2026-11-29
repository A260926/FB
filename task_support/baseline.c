#include "fixture.h"
#include <stdio.h>
int main(void){struct fixture f;size_t i;sox_effects_chain_t*c=fixture_chain(&f,1);
 int rc=sox_flow_effects(c,0,0);if(f.received!=80)return 2;
 for(i=0;i<80;i++)if(f.pcm[i]!=(sox_sample_t)((i+11)*12345)*(i%2?-1:1))return 3;
 sox_delete_effects_chain(c);printf("BASELINE trim frames=40 stereo_pcm=exact status=%d\n",rc);return 0;}
