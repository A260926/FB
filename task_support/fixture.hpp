#ifndef TASK_FIXTURE_HPP
#define TASK_FIXTURE_HPP
#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
namespace fixture {
using Bytes=std::vector<unsigned char>;
inline void n(Bytes &v,uint64_t x,unsigned count){for(unsigned i=0;i<count;++i)v.push_back(static_cast<unsigned char>(x>>(8*i)));}
inline void put(Bytes &v,size_t at,uint64_t x,unsigned count){for(unsigned i=0;i<count;++i)v.at(at+i)=static_cast<unsigned char>(x>>(8*i));}
inline void str(Bytes &v,const std::string &s){v.insert(v.end(),s.begin(),s.end());v.push_back(0);}
inline void abbrev(Bytes &v,unsigned code,unsigned tag,unsigned children,std::initializer_list<unsigned> fields){n(v,code,1);n(v,tag,1);n(v,children,1);for(auto x:fields)n(v,x,1);n(v,0,2);}
// A linked ELF64 containing only legal DWARF4 declarations, no machine code.
inline void write(const std::string &path){
 Bytes ab;
 abbrev(ab,1,0x11,1,{}); // compile_unit
 abbrev(ab,2,0x24,0,{0x03,0x08,0x0b,0x0b,0x3e,0x0b});
 abbrev(ab,3,0x13,1,{0x03,0x08,0x0b,0x0b});
 abbrev(ab,4,0x0d,0,{0x03,0x08,0x49,0x13,0x38,0x0b});
 abbrev(ab,5,0x0f,0,{0x49,0x13,0x0b,0x0b});n(ab,0,1);
 Bytes info(4);n(info,4,2);n(info,0,4);n(info,8,1);n(info,1,1);
 if(info.size()!=12)throw std::runtime_error("unit");
 n(info,2,1);str(info,"word");n(info,4,1);n(info,5,1);
 if(info.size()!=20)throw std::runtime_error("base");
 n(info,3,1);str(info,"Node");n(info,16,1);
 n(info,4,1);str(info,"next");size_t patch=info.size();n(info,0,4);n(info,0,1);
 n(info,4,1);str(info,"value");n(info,12,4);n(info,8,1);n(info,0,1);
 size_t pointer=info.size();n(info,5,1);n(info,20,4);n(info,8,1);n(info,0,1);
 put(info,patch,pointer,4);put(info,0,info.size()-4,4);
 Bytes names{0};std::vector<unsigned> nameoff;
 for(auto s:{".shstrtab",".debug_abbrev",".debug_info"}){nameoff.push_back(names.size());str(names,s);}
 Bytes out(64);out[0]=0x7f;out[1]='E';out[2]='L';out[3]='F';out[4]=2;out[5]=1;out[6]=1;
 put(out,16,2,2);put(out,18,62,2);put(out,20,1,4);put(out,52,64,2);put(out,58,64,2);put(out,60,4,2);put(out,62,1,2);
 std::vector<Bytes> sections{names,ab,info};std::vector<size_t> offsets;
 for(auto &b:sections){offsets.push_back(out.size());out.insert(out.end(),b.begin(),b.end());}
 while(out.size()%8)out.push_back(0);size_t sht=out.size();out.resize(sht+4*64);put(out,40,sht,8);
 for(size_t i=0;i<3;++i){size_t h=sht+(i+1)*64;put(out,h,nameoff[i],4);put(out,h+4,i?1:3,4);put(out,h+24,offsets[i],8);put(out,h+32,sections[i].size(),8);put(out,h+48,1,8);}
 std::ofstream f(path,std::ios::binary);f.write(reinterpret_cast<const char*>(out.data()),out.size());if(!f)throw std::runtime_error("write fixture");
}
}
#endif
