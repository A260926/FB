#include "audio_fixture.h"
int main(){
 ALACEncoder e;if(e.SetNearLossless(1,8)!=0)return 1;
 if(e.InitializeEncoder(alac_format()))return 2;
 auto in=sound(137);auto original=in;std::vector<unsigned char> p(65536,0);
 int32_t bytes=(int32_t)(in.size()*2);if(e.Encode(pcm_format(),alac_format(),(unsigned char*)in.data(),p.data(),&bytes)||bytes<=0)return 3;
 std::vector<int16_t> out;if(decode_packet(e,p,bytes,in.size(),out)||in!=original)return 4;
 for(unsigned i=0;i<in.size();++i)if(abs((int)out[i]-in[i])>1)return 5;
 printf("ALAC_NEAR_API_OK samples=137 max_error_le=1 bytes=%d\n",bytes);return 0;
}
