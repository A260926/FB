#include "host.h"
V4 frag_TEXCOORD0;
V4 frag_TEXCOORD1;
V4 rast_FragData[1];
int main() {
    V4 localCopy(1.0f, 2.0f, 3.0f, 4.0f);
    interpolateAtSample(localCopy, 0); // must be rejected: not an original global
    std::printf("GUARD_DID_NOT_FIRE\n");
    return 0;
}
