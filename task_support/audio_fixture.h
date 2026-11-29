#pragma once
#include "ALACEncoder.h"
#include "ALACDecoder.h"
#include "ALACBitUtilities.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <vector>
static AudioFormatDescription pcm_format() {
 AudioFormatDescription f={}; f.mSampleRate=16000;f.mFormatID=kALACFormatLinearPCM;
 f.mFormatFlags=kALACFormatFlagIsSignedInteger|kALACFormatFlagIsPacked;
 f.mBytesPerPacket=2;f.mFramesPerPacket=1;f.mBytesPerFrame=2;f.mChannelsPerFrame=1;f.mBitsPerChannel=16;return f;
}
static AudioFormatDescription alac_format() {
 AudioFormatDescription f={};f.mSampleRate=16000;f.mFormatID=kALACFormatAppleLossless;
 f.mFormatFlags=1;f.mFramesPerPacket=4096;f.mChannelsPerFrame=1;return f;
}
static std::vector<int16_t> sound(unsigned n,unsigned phase=0) {
 std::vector<int16_t> a(n);for(unsigned i=0;i<n;++i)a[i]=(int16_t)(((i+phase)*97%5000)-2500);return a;
}
static int decode_packet(ALACEncoder &e,const std::vector<unsigned char>&p,unsigned bytes,unsigned n,std::vector<int16_t>&out) {
 unsigned char cookie[128]={};uint32_t size=sizeof(cookie);e.GetMagicCookie(cookie,&size);
 ALACDecoder d;if(d.Init(cookie,size))return 1;
 out.assign(n+16,0);BitBuffer b;BitBufferInit(&b,const_cast<unsigned char*>(p.data()),bytes);
 uint32_t got=0;if(d.Decode(&b,(uint8_t*)out.data(),n,1,&got)||got!=n)return 2;out.resize(n);return 0;
}
