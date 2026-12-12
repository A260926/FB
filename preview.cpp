#include "renderer.h"
#include <cstdio>
int main() {
    auto *gradient = CreateLinearGradient(.5f, .5f, 128.5f, .5f, SPREAD_REFLECT, 3);
    gradient->AddColorStop(0, 0xffffd100);
    gradient->AddColorStop(.5f, 0xffede9e2);
    gradient->AddColorStop(.5f, 0xff403033);
    gradient->AddColorStop(1, 0xff7d7521);
    COLOR first, next, again;
    gradient->FillSpan(64, 0, 1, &first, nullptr);
    gradient->FillSpan(77, 0, 1, &next, nullptr);
    gradient->FillSpan(64, 0, 1, &again, nullptr);
    std::printf("same position: %08x -> %08x\n", unsigned(first), unsigned(again));
    delete gradient;
}
