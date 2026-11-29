#include "ALACPullDecoder.h"
// Compile and link a real caller of the public contract; no replacement decoder.
int task_api_probe(const void *cookie, uint32_t cookieBytes, const uint8_t *packet,
                   uint32_t packetBytes, uint8_t *pcm) {
    ALACPullDecoder decoder;
    uint32_t frames=0;
    int32_t status=decoder.Init(cookie,cookieBytes);
    if(status) return status;
    status=decoder.BeginPacket(packet,packetBytes,&frames);
    if(status) return status;
    return decoder.ReadFrames(pcm,1,&frames);
}
