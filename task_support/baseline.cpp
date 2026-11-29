#include "audio_fixture.h"
int main(){
 ALACEncoder e; if(e.InitializeEncoder(alac_format()))return 1;
 unsigned sizes[]={4096,4096,137};unsigned long total=0;
 for(unsigned j=0;j<3;++j){auto in=sound(sizes[j],j*31);auto original=in;
  std::vector<unsigned char> p(65536,0);int32_t bytes=(int32_t)(in.size()*2);
  if(e.Encode(pcm_format(),alac_format(),(unsigned char*)in.data(),p.data(),&bytes)||bytes<=0)return 2;
  std::vector<int16_t> out;if(decode_packet(e,p,bytes,in.size(),out)||out!=original||in!=original)return 3;
  total+=bytes;printf("ALAC_PACKET index=%u frames=%u bytes=%d exact=1\n",j,sizes[j],bytes);
 }
 if(!total)return 4;printf("ALAC_BASELINE_OK packets=3 samples=8329 exact=1\n");return 0;
}
