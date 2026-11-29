#include "fixture.h"
#include <string.h>
int fixture_open(struct fixture*f){
 const ALCint attrs[]={ALC_FORMAT_CHANNELS_SOFT,ALC_STEREO_SOFT,ALC_FORMAT_TYPE_SOFT,ALC_FLOAT_SOFT,ALC_FREQUENCY,48000,ALC_OUTPUT_LIMITER_SOFT,ALC_FALSE,ALC_HRTF_SOFT,ALC_FALSE,0};
 short pcm[2048];int i,k;const int sizes[]={127,257,640};
 memset(f,0,sizeof(*f));f->device=alcLoopbackOpenDeviceSOFT(0);if(!f->device)return 1;
 f->context=alcCreateContext(f->device,attrs);if(!f->context||!alcMakeContextCurrent(f->context))return 2;
 alDistanceModel(AL_NONE);alGenSources(1,&f->source);alSourcei(f->source,AL_SOURCE_SPATIALIZE_SOFT,AL_FALSE);alSourcei(f->source,AL_DIRECT_CHANNELS_SOFT,AL_TRUE);
 alGenBuffers(3,f->buffers);
 for(k=0;k<3;k++){for(i=0;i<sizes[k];i++){pcm[2*i]=8192;pcm[2*i+1]=-4096;}alBufferData(f->buffers[k],AL_FORMAT_STEREO16,pcm,sizes[k]*4,48000);}
 alSourceQueueBuffers(f->source,3,f->buffers);return alGetError()!=AL_NO_ERROR;
}
void fixture_close(struct fixture*f){alDeleteSources(1,&f->source);alDeleteBuffers(3,f->buffers);alcMakeContextCurrent(0);alcDestroyContext(f->context);alcCloseDevice(f->device);}
