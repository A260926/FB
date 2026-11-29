#include <CoreText/CoreText.h>
#include <CoreFoundation/CoreFoundation.h>
#include <cstdio>
#include <cstring>
#include <vector>
#include <string>

static uint16_t u16(const uint8_t* d, size_t o){return (uint16_t)((d[o]<<8)|d[o+1]);}
static uint32_t u32(const uint8_t* d, size_t o){return ((uint32_t)d[o]<<24)|((uint32_t)d[o+1]<<16)|((uint32_t)d[o+2]<<8)|d[o+3];}

static void dumpGSUB(CTFontRef f){
    CFDataRef t=(CFDataRef)CTFontCopyTable(f,kCTFontTableGSUB,kCTFontTableOptionNoOptions);
    if(!t){printf("no GSUB\n");return;}
    const uint8_t* g=(const uint8_t*)CFDataGetBytePtr(t);
    CFIndex n=CFDataGetLength(t);
    printf("GSUB len=%ld\n",(long)n);
    size_t scriptList=u16(g,4), featureList=u16(g,6);
    size_t sc=u16(g,scriptList);
    printf("scripts=%zu\n",sc);
    for(size_t i=0;i<sc;i++){
        size_t rec=scriptList+2+i*6;
        printf("  script %.4s off=%u\n",g+rec,u16(g,rec+4));
    }
    size_t fc=u16(g,featureList);
    printf("features=%zu\n",fc);
    for(size_t i=0;i<fc;i++){
        size_t rec=featureList+2+i*6;
        printf("  feature %.4s off=%u\n",g+rec,u16(g,rec+4));
    }
    CFRelease(t);
}

int main(){
    const char p[]="task_support/fonts/NotoSansCJKjp-Regular.otf";
    CFURLRef u=CFURLCreateFromFileSystemRepresentation(nullptr,(const UInt8*)p,sizeof(p)-1,false);
    CFErrorRef e=nullptr;
    bool ok=CTFontManagerRegisterFontsForURL(u,kCTFontManagerScopeProcess,&e);
    printf("register ok=%d\n",ok);
    if(e){CFRelease(e);}
    CFStringRef name=CFSTR("Noto Sans CJK JP");
    CTFontRef f=CTFontCreateWithName(name, 36, nullptr);
    printf("font=%p ps=", (void*)f);
    CFStringRef ps=CTFontCopyPostScriptName(f);
    char buf[256]; CFStringGetCString(ps,buf,sizeof(buf),kCFStringEncodingUTF8);
    printf("%s\n",buf); CFRelease(ps);
    dumpGSUB(f);

    // glyphs and vertical translations for japanese punctuation and ASCII
    uint32_t cps[]={0x3001,0x3002,0x300C,0x300D,0x0041,0x3042};
    for(int i=0;i<6;i++){
        UniChar u16c=(UniChar)cps[i]; CGGlyph glyph=0;
        CTFontGetGlyphsForCharacters(f,&u16c,&glyph,1);
        CGSize adv; CTFontGetAdvancesForGlyphs(f,kCTFontVerticalOrientation,&glyph,&adv,1);
        CGSize hadv; CTFontGetAdvancesForGlyphs(f,kCTFontHorizontalOrientation,&glyph,&hadv,1);
        CGSize tr; CTFontGetVerticalTranslationsForGlyphs(f,&glyph,&tr,1);
        CGRect bbox; CTFontGetBoundingRectsForGlyphs(f,kCTFontVerticalOrientation,&glyph,&bbox,1);
        printf("U+%04X glyph=%u hAdv=(%.2f,%.2f) vAdv=(%.2f,%.2f) vTr=(%.2f,%.2f) vBBox=(%.2f,%.2f,%.2f,%.2f)\n",
            cps[i],glyph,hadv.width,hadv.height,adv.width,adv.height,tr.width,tr.height,bbox.origin.x,bbox.origin.y,bbox.size.width,bbox.size.height);
    }
    // Feature setting probe: 'vert' via descriptor
    {
        CFTypeRef keys[]={kCTFontOpenTypeFeatureTag,kCTFontOpenTypeFeatureValue};
        CFStringRef tag=CFSTR("vert"); int val=1;
        CFNumberRef num=CFNumberCreate(nullptr,kCFNumberIntType,&val);
        CFTypeRef vals[]={tag,num};
        CFDictionaryRef fd=CFDictionaryCreate(nullptr,keys,vals,2,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
        CFTypeRef arr[]={fd};
        CFArrayRef fa=CFArrayCreate(nullptr,arr,1,&kCFTypeArrayCallBacks);
        CFTypeRef akeys[]={kCTFontFeatureSettingsAttribute};
        CFTypeRef avals[]={fa};
        CFDictionaryRef attrs=CFDictionaryCreate(nullptr,akeys,avals,1,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
        CTFontDescriptorRef desc=CTFontDescriptorCreateWithAttributes(attrs);
        CTFontRef vf=CTFontCreateCopyWithAttributes(f,36,nullptr,desc);
        printf("variant font=%p\n",(void*)vf);
        uint32_t cps2[]={0x3001,0x3002,0x300C,0x300D};
        for(int i=0;i<4;i++){
            UniChar cc=(UniChar)cps2[i]; CGGlyph gg=0;
            CTFontGetGlyphsForCharacters(vf,&cc,&gg,1);
            UniChar cc2=(UniChar)cps2[i]; CGGlyph gg2=0; CTFontGetGlyphsForCharacters(f,&cc2,&gg2,1);
            printf("U+%04X base=%u vertfont=%u\n",cps2[i],gg2,gg);
        }
        CFRelease(vf); CFRelease(desc); CFRelease(attrs); CFRelease(fa); CFRelease(fd); CFRelease(num);
    }
    CFRelease(f); CFRelease(u);
    return 0;
}
