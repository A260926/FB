#include "fixture.h"
#include <cmath>
#include <cstdio>
int main(){fixture f;if(fixture_open(&f))return 1;float pcm[2048];
 alSourcePlay(f.source);alcRenderSamplesSOFT(f.device,pcm,1024);ALint n=0,state=0;
 alGetSourcei(f.source,AL_BUFFERS_PROCESSED,&n);alGetSourcei(f.source,AL_SOURCE_STATE,&state);
 double err=0;for(int i=0;i<1024;i++){err=std::fmax(err,std::fabs(pcm[2*i]-.25));err=std::fmax(err,std::fabs(pcm[2*i+1]+.125));}
 if(err>1e-6||n!=3||state!=AL_STOPPED||alGetError()!=AL_NO_ERROR){std::printf("BASELINE_FAIL error=%.9g processed=%d state=%d\n",err,n,state);return 2;}
 fixture_close(&f);std::printf("BASELINE queue frames=1024 buffers=3 stereo_pcm=exact\n");return 0;}
