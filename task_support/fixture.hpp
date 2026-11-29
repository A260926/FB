#pragma once
#include <array>
#include <cstdint>
#include <fstream>
#include <vector>
namespace fixture {
constexpr uint64_t image_va=0x400000, object_va=0x90000000;
constexpr uint64_t root=0x400200, left=0x400240, right=0x400280, leaf=0x4002c0;
constexpr uint64_t leaf_kind=0x700001, si_kind=0x700002, vmi_kind=0x700003;
inline void word(std::vector<uint8_t>& b,size_t at,uint64_t x,size_t n=8) {
 for(size_t i=0;i<n;++i)b.at(at+i)=uint8_t(x>>(8*i));
}
inline std::vector<uint8_t> object() {
 std::vector<uint8_t> b(64,0);word(b,0,0x400418);word(b,16,0x400458);word(b,48,0x400498);return b;
}
inline void write(const char* name) {
 std::vector<uint8_t> b(4096,0); b[0]=0x7f;b[1]='E';b[2]='L';b[3]='F';b[4]=2;b[5]=1;b[6]=1;
 word(b,16,2,2);word(b,18,62,2);word(b,20,1,4);word(b,24,0x400100);word(b,32,64);
 word(b,52,64,2);word(b,54,56,2);word(b,56,1,2);word(b,58,64,2);
 word(b,64,1,4);word(b,68,4,4);word(b,72,0);word(b,80,image_va);word(b,88,image_va);
 word(b,96,b.size());word(b,104,b.size());word(b,112,4096);
 // LP64 Itanium ABI: D : B,C; B and C each publicly virtually inherit A.
 word(b,0x200,vmi_kind);word(b,0x208,0x400600);word(b,0x210,2,4);word(b,0x214,2,4);
 word(b,0x218,left);word(b,0x220,2);word(b,0x228,right);word(b,0x230,16*256+2);
 for(auto at: {size_t(0x240),size_t(0x280)}) {
  word(b,at,vmi_kind);word(b,at+8,at==0x240?0x400608:0x400610);
  word(b,at+16,0,4);word(b,at+20,1,4);word(b,at+24,leaf);
  word(b,at+32,uint64_t(-24)*256+3);
 }
 word(b,0x2c0,leaf_kind);word(b,0x2c8,0x400618);
 const char* names[]={"1D","1B","1C","1A"};
 for(size_t n=0;n<4;++n)for(size_t i=0;i<3;++i)b[0x600+n*8+i]=names[n][i];
 word(b,0x400,48);word(b,0x408,0);word(b,0x410,root);
 word(b,0x440,32);word(b,0x448,uint64_t(-16));word(b,0x450,root);
 word(b,0x480,0);word(b,0x488,uint64_t(-48));word(b,0x490,root);
 std::ofstream f(name,std::ios::binary|std::ios::trunc);f.write((const char*)b.data(),b.size());
 if(!f)throw std::runtime_error("fixture write failed");
}
}
