#include "ALACEncoder.h"
#include "ALACDecoder.h"
#include "ALACBitUtilities.h"
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#define REQUIRE(x) do { if (!(x)) { std::fprintf(stderr,"baseline failed line=%d: %s\n",__LINE__,#x); std::exit(1); } } while(0)
static void roundtrip(unsigned channels, unsigned depth, unsigned limit, unsigned frames) {
    AudioFormatDescription in = {}, out = {};
    in.mSampleRate = out.mSampleRate = 48000;
    in.mFormatID = kALACFormatLinearPCM;
    in.mFormatFlags = kALACFormatFlagIsSignedInteger | kALACFormatFlagIsPacked | kALACFormatFlagsNativeEndian;
    in.mBytesPerFrame = in.mBytesPerPacket = channels * (depth / 8);
    in.mFramesPerPacket = 1;
    in.mChannelsPerFrame = out.mChannelsPerFrame = channels;
    in.mBitsPerChannel = depth;
    out.mFormatID = kALACFormatAppleLossless;
    out.mFormatFlags = depth == 16 ? 1 : 3;
    out.mFramesPerPacket = limit;
    ALACEncoder enc;
    enc.SetFrameSize(limit);
    REQUIRE(enc.InitializeEncoder(out) == 0);
    std::vector<unsigned char> pcm(frames * in.mBytesPerFrame);
    for (unsigned i=0;i<frames;++i) for (unsigned c=0;c<channels;++c) {
        int32_t v = (int32_t(i % 101) - 50) * (int32_t(c)+1) * (depth==24 ? 1537 : 7);
        if (depth == 16) { int16_t s = int16_t(v); std::memcpy(&pcm[(i*channels+c)*2], &s, 2); }
        else {
            unsigned char *p = &pcm[(i*channels+c)*3];
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
            p[0]=unsigned(v)>>16; p[1]=unsigned(v)>>8; p[2]=unsigned(v);
#else
            p[0]=unsigned(v); p[1]=unsigned(v)>>8; p[2]=unsigned(v)>>16;
#endif
        }
    }
    const std::vector<unsigned char> original = pcm;
    std::vector<unsigned char> packet((limit+16)*channels*(depth/8+1)+4096, 0);
    int32_t bytes = int32_t(pcm.size());
    REQUIRE(enc.Encode(in,out,pcm.data(),packet.data(),&bytes)==0);
    REQUIRE(bytes>0 && unsigned(bytes)<packet.size()-16);
    REQUIRE(pcm==original);
    REQUIRE(((packet[2]>>1)&1)==0); // actually exercise compressed syntax
    std::vector<unsigned char> cookie(enc.GetMagicCookieSize(channels));
    uint32_t cookieSize=uint32_t(cookie.size());
    enc.GetMagicCookie(cookie.data(),&cookieSize);
    REQUIRE(cookieSize==cookie.size());
    ALACDecoder dec;
    REQUIRE(dec.Init(cookie.data(),cookieSize)==0);
    std::vector<unsigned char> decoded(pcm.size()+32,0xa5);
    BitBuffer bits;
    BitBufferInit(&bits,packet.data(),uint32_t(bytes));
    uint32_t produced=0;
    REQUIRE(dec.Decode(&bits,decoded.data(),limit,channels,&produced)==0);
    REQUIRE(produced==frames);
    REQUIRE(std::memcmp(decoded.data(),pcm.data(),pcm.size())==0);
    for (size_t i=pcm.size();i<decoded.size();++i) REQUIRE(decoded[i]==0xa5);
    std::printf("ROUNDTRIP channels=%u depth=%u limit=%u frames=%u bytes=%d compressed=1 pcm_equal=1\n",channels,depth,limit,frames,bytes);
}
int main() {
    roundtrip(1,16,4096,4096);
    roundtrip(2,16,4096,4096);
    roundtrip(2,24,4096,257);
    roundtrip(6,24,4096,4096);
    roundtrip(2,16,65535,65535);
    std::puts("ALAC_BASELINE_OK cases=5");
}
