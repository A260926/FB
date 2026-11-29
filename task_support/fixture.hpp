#ifndef TASK_FIXTURE_HPP
#define TASK_FIXTURE_HPP
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>
namespace fixture {
using Bytes = std::vector<uint8_t>;
inline void put(Bytes& b, size_t at, uint64_t v, size_t n) {
    for (size_t i=0;i<n;++i) b.at(at+i)=uint8_t(v>>(8*i));
}
// Synthetic PE32+ with two ordinary stack-frame byte sequences, never executed.
inline Bytes image() {
    Bytes b(0xa00,0);
    put(b,0,0x5a4d,2); put(b,0x3c,0x80,4); put(b,0x80,0x4550,4);
    put(b,0x84,0x8664,2); put(b,0x86,3,2); put(b,0x94,240,2); put(b,0x96,0x22,2);
    const size_t o=0x98;
    put(b,o,0x20b,2); put(b,o+16,0x1000,4); put(b,o+20,0x1000,4);
    put(b,o+24,0x140000000ULL,8); put(b,o+32,0x1000,4); put(b,o+36,0x200,4);
    put(b,o+56,0x4000,4); put(b,o+60,0x400,4); put(b,o+68,3,2);
    put(b,o+108,16,4); put(b,o+112+3*8,0x2000,4); put(b,o+116+3*8,24,4);
    const char* names[]={".text",".pdata",".xdata"};
    for(size_t i=0;i<3;++i) {
        size_t h=0x188+40*i;
        for(size_t j=0;names[i][j];++j)b[h+j]=uint8_t(names[i][j]);
        put(b,h+8,0x200,4); put(b,h+12,0x1000*(i+1),4);
        put(b,h+16,0x200,4); put(b,h+20,0x400+0x200*i,4);
        put(b,h+36,i==0?0x60000020:0x40000040,4);
    }
    for(size_t i=0x400;i<0x600;++i)b[i]=0x90;
    for(size_t base : {size_t(0x400),size_t(0x440)}) {
        const uint8_t prolog[]={0x53,0x48,0x83,0xec,0x20};
        const uint8_t epilog[]={0x48,0x83,0xc4,0x20,0x5b,0xc3};
        for(size_t i=0;i<5;++i)b[base+i]=prolog[i];
        for(size_t i=0;i<6;++i)b[base+26+i]=epilog[i];
    }
    put(b,0x600,0x1000,4); put(b,0x604,0x1020,4); put(b,0x608,0x3000,4);
    put(b,0x60c,0x1040,4); put(b,0x610,0x1060,4); put(b,0x614,0x3000,4);
    // v1 flags=0, prolog=5, count=2: ALLOC_SMALL(32), PUSH_NONVOL(RBX).
    b[0x800]=1; b[0x801]=5; b[0x802]=2;
    b[0x804]=5; b[0x805]=0x32; b[0x806]=1; b[0x807]=0x30;
    return b;
}
inline std::istringstream stream(const Bytes& b) {
    return std::istringstream(std::string(reinterpret_cast<const char*>(b.data()),b.size()),std::ios::binary);
}
}
#endif
