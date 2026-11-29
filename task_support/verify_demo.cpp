#include "audio_fixture.h"
#include <fstream>
#include <iterator>
int main(int argc,char **argv){
 if(argc!=2)return 1;std::ifstream f(argv[1],std::ios::binary);
 std::vector<unsigned char> packet((std::istreambuf_iterator<char>(f)),std::istreambuf_iterator<char>());
 if(packet.empty()||packet.size()>65536)return 2;unsigned bytes=packet.size();packet.resize(bytes+64,0);
 std::vector<int16_t> in(4096);for(unsigned i=0;i<4096;++i)in[i]=(i%3)-1;
 ALACEncoder old;if(old.InitializeEncoder(alac_format()))return 3;
 std::vector<int16_t> decoded;if(decode_packet(old,packet,bytes,4096,decoded))return 4;
 for(unsigned i=0;i<4096;++i)if(abs((int)decoded[i]-in[i])>1)return 5;
 std::vector<unsigned char> ref(65536,0);int32_t oldbytes=in.size()*2;
 if(old.Encode(pcm_format(),alac_format(),(unsigned char*)in.data(),ref.data(),&oldbytes)||bytes>=(unsigned)oldbytes)return 6;
 printf("ALAC_DEMO_VERIFIED frames=4096 bytes=%u old_bytes=%d max_error_le=1\n",bytes,oldbytes);return 0;
}
