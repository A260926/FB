#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include <cstdlib>
static unsigned g_cpu_limit=1, g_failures=0;
#include "CFHDEncoder.h"
#include "CFHDDecoder.h"
#include "CFHDMetadata.h"
#include "CFHDMetadataTags.h"

static void decode(std::vector<unsigned char> &sample,
                   std::vector<unsigned short> &out) {
    CFHD_DecoderRef d = NULL;
    int w = 0, h = 0;
    CFHD_PixelFormat format = CFHD_PIXEL_FORMAT_UNKNOWN;
    assert(CFHD_OpenDecoder(&d, NULL) == CFHD_ERROR_OKAY);
    assert(CFHD_PrepareToDecode(d, 128, 64, CFHD_PIXEL_FORMAT_RG48,
        CFHD_DECODED_RESOLUTION_FULL, CFHD_DECODING_FLAGS_NONE,
        sample.data(), sample.size(), &w, &h, &format) == CFHD_ERROR_OKAY);
    assert(w == 128 && h == 64 && format == CFHD_PIXEL_FORMAT_RG48);
    CFHD_MetadataRef md=NULL; uint32_t cpus=g_cpu_limit;
    assert(CFHD_OpenMetadata(&md)==CFHD_ERROR_OKAY);
    assert(CFHD_InitSampleMetadata(md,METADATATYPE_ORIGINAL,sample.data(),sample.size())==CFHD_ERROR_OKAY);
    assert(CFHD_SetActiveMetadata(d,md,TAG_CPU_MAX,METADATATYPE_HIDDEN,&cpus,sizeof(cpus))==CFHD_ERROR_OKAY);
    uint32_t pixel_bytes=0, image_bytes=0; int32_t image_pitch=0;
    assert(CFHD_GetPixelSize(format,&pixel_bytes)==CFHD_ERROR_OKAY && pixel_bytes==6);
    assert(CFHD_GetImagePitch(w,format,&image_pitch)==CFHD_ERROR_OKAY && image_pitch==128*6);
    assert(CFHD_GetImageSize(w,h,format,VIDEO_SELECT_DEFAULT,STEREO3D_TYPE_DEFAULT,&image_bytes)==CFHD_ERROR_OKAY && image_bytes==128*64*6);
    out.assign(128 * 64 * 3, 0);
    assert(((uintptr_t)out.data()&15)==0);
    printf("API_PRECONDITIONS width=%d height=%d pitch=%d size=%u pixel=%u alignment16=1 cpu_limit=%u\n",w,h,image_pitch,image_bytes,pixel_bytes,g_cpu_limit);
    assert(CFHD_DecodeSample(d, sample.data(), sample.size(), out.data(),
        128 * 6) == CFHD_ERROR_OKAY);
    assert(CFHD_CloseMetadata(md)==CFHD_ERROR_OKAY);
    assert(CFHD_CloseDecoder(d) == CFHD_ERROR_OKAY);
}
int main(int argc, char **argv) {
    if(argc==2)g_cpu_limit=(unsigned)strtoul(argv[1],NULL,10);
    const int w = 128, h = 64;
    CFHD_EncoderRef e = NULL;
    std::vector<unsigned short> input(w * h * 3), previous, decoded, again;
    size_t total = 0;
    unsigned changed = 0;
    assert(CFHD_OpenEncoder(&e, NULL) == CFHD_ERROR_OKAY);
    assert(CFHD_PrepareToEncode(e, w, h, CFHD_PIXEL_FORMAT_RG48,
        CFHD_ENCODED_FORMAT_RGB_444, CFHD_ENCODING_FLAGS_NONE,
        CFHD_ENCODING_QUALITY_FILMSCAN1) == CFHD_ERROR_OKAY);
    for (int f = 0; f < 2; ++f) {
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            input[(y*w+x)*3+0] = 4000 + ((x * 271 + y * 99 + f * 9000) % 48000);
            input[(y*w+x)*3+1] = 5000 + ((x * 71 + y * 433 + f * 7000) % 47000);
            input[(y*w+x)*3+2] = 6000 + ((x * 137 + y * 23 + f * 5000) % 46000);
        }
        assert(((uintptr_t)input.data()&15)==0);
        assert(CFHD_EncodeSample(e, input.data(), w * 6) == CFHD_ERROR_OKAY);
        void *p = NULL; size_t n = 0;
        assert(CFHD_GetSampleData(e, &p, &n) == CFHD_ERROR_OKAY);
        assert(p && n > 128);
        std::vector<unsigned char> sample((unsigned char*)p, (unsigned char*)p+n);
        total += n;
        decode(sample, decoded); decode(sample, again);
        unsigned mismatches=0,maximum=0;for(size_t k=0;k<decoded.size();++k){unsigned a=decoded[k],b=again[k];unsigned diff=a>b?a-b:b-a;if(diff){++mismatches;maximum=diff>maximum?diff:maximum;}}
        printf("CPUM_PROBE cpu_limit=%u frame=%d mismatches=%u max=%u\n",g_cpu_limit,f,mismatches,maximum);if(mismatches)++g_failures;
        unsigned long long energy = 0;
        for (size_t i = 0; i < decoded.size(); ++i) {
            energy += decoded[i];
            if (f && decoded[i] != previous[i]) ++changed;
        }
        assert(energy > 1000000 && decoded.front() != decoded.back());
        previous = decoded;
    }
    assert(changed > w * h);
    assert(CFHD_CloseEncoder(e) == CFHD_ERROR_OKAY);
    printf("PROBE_FINISHED frames=2 width=128 height=64 pixels=16384 content_checked=1 changed_values=%u encoded_bytes=%zu\n", changed, total);
    return g_failures?2:0;
}
