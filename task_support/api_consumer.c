/* Calls the real proposed API through both direct C linkage and proc lookup. */
#include "fixture.h"
#include <math.h>
#include <stdio.h>
int main(void){struct fixture f;ALint64SOFT frames[]={0};ALfloat gains[]={0.5f};ALint64SOFT clock=-1;float pcm[256];int i;
 if(fixture_open(&f))return 1;
 if(!alIsExtensionPresent("AL_SOFT_source_gain_envelope")||!alGetProcAddress("alSourceGainEnvelopeSOFT")||alGetEnumValue("AL_SOURCE_RENDERED_FRAMES_SOFT")!=AL_SOURCE_RENDERED_FRAMES_SOFT)return 2;
 alSourceGainEnvelopeSOFT(f.source,1,frames,gains);if(alGetError()!=AL_NO_ERROR)return 3;
 alGetSourcei64vSOFT(f.source,AL_SOURCE_RENDERED_FRAMES_SOFT,&clock);if(alGetError()!=AL_NO_ERROR||clock)return 4;
 alSourcePlay(f.source);alcRenderSamplesSOFT(f.device,pcm,128);
 alGetSourcei64vSOFT(f.source,AL_SOURCE_RENDERED_FRAMES_SOFT,&clock);if(alGetError()!=AL_NO_ERROR||clock!=128)return 5;
 for(i=64;i<128;i++)if(fabs(pcm[2*i]-.125)>1e-6||fabs(pcm[2*i+1]+.0625)>1e-6)return 6;
 fixture_close(&f);puts("API_CONSUMER envelope=0.5 frames=128 exact");return 0;}
