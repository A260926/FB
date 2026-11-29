#pragma once
#include <vector>
#include <cstdint>
#include <CoreText/CoreText.h>
#include "aribcaption/aribcaption.hpp"
inline bool register_fixture_font(){const char p[]="task_support/fonts/NotoSansCJKjp-Regular.otf";CFURLRef u=CFURLCreateFromFileSystemRepresentation(nullptr,(const UInt8*)p,sizeof(p)-1,false);if(!u)return false;CFErrorRef e=nullptr;bool ok=CTFontManagerRegisterFontsForURL(u,kCTFontManagerScopeProcess,&e);if(e)CFRelease(e);CFRelease(u);return ok;}
inline std::vector<uint8_t> vertical_pes(){const std::vector<uint8_t> t={0x9b,0x38,0x20,0x53,0x1c,0x40,0x40,0x0e,0x41,0x42};std::vector<uint8_t> u={0x1f,0x20,0,0,(uint8_t)t.size()};u.insert(u.end(),t.begin(),t.end());std::vector<uint8_t>b={0,0,0,(uint8_t)u.size()};b.insert(b.end(),u.begin(),u.end());std::vector<uint8_t> p={0x80,0xff,0xf0,0x04,0,0,0,(uint8_t)b.size()};p.insert(p.end(),b.begin(),b.end());return p;}
inline void solid_drcs(aribcaption::Caption&c){aribcaption::DRCS d;d.width=2;d.height=2;d.depth=2;d.depth_bits=1;d.pixels={0xf0};c.drcs_map[1]=d;for(auto&r:c.regions)for(auto&ch:r.chars){ch.type=aribcaption::CaptionCharType::kDRCS;ch.drcs_code=1;}}
inline uint64_t alpha_sum(const aribcaption::RenderResult&r){uint64_t s=0;for(const auto&i:r.images)for(int y=0;y<i.height;y++)for(int x=0;x<i.width;x++)s+=i.bitmap[y*i.stride+4*x+3];return s;}
