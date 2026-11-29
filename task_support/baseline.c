#include "fixture.h"
int main(void){
 h261_context_t*c=make_context(H261_SOURCE_FORMAT_QCIF);if(!c)return 1;prepare_picture(c,0);
 h261_write_picture_header(c);h261_encode_gobs(c);
 int bits=h261_bitstream_bits(&c->s_bitstream);unsigned char*b;unsigned int bytes;
 h261_bitstream_flush(&c->s_bitstream,&b,&bytes);
 uint64_t sum=0;for(int i=0;i<176*144;i++)sum+=c->s_reconstructed_frame.pui8_Y[i];
 if(bits<1000||bytes!=(unsigned)(bits+7)/8||!sum||b[0]!=0||b[1]!=1)return 2;
 printf("H261_BASELINE format=QCIF bits=%d bytes=%u luma_sum=%llu\n",bits,bytes,(unsigned long long)sum);
 free_context(c);return 0;
}
