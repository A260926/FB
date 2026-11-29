#include <CoreText/CoreText.h>
#include <CoreFoundation/CoreFoundation.h>
#include <cstdio>
#include <vector>

int main(){
    const char p[]="task_support/fonts/NotoSansCJKjp-Regular.otf";
    CFURLRef u=CFURLCreateFromFileSystemRepresentation(nullptr,(const UInt8*)p,sizeof(p)-1,false);
    CFErrorRef e=nullptr; CTFontManagerRegisterFontsForURL(u,kCTFontManagerScopeProcess,&e);
    if(e)CFRelease(e);
    CTFontRef f=CTFontCreateWithName(CFSTR("Noto Sans CJK JP"),36,nullptr);
    uint32_t cps[]={0x3001,0x3002,0x300C,0x300D,0x0041,0xFF01,0xFF1F};
    for(int i=0;i<7;i++){
        UniChar c=(UniChar)cps[i];
        CFStringRef s=CFStringCreateWithCharacters(nullptr,&c,1);
        CFDictionaryRef attrs=nullptr;
        CFBooleanRef b=nullptr;
        if(i<6){ // vertical forms for all
            CFTypeRef k[1]={kCTVerticalFormsAttributeName}; CFTypeRef v[1]={kCFBooleanTrue};
            attrs=CFDictionaryCreate(nullptr,k,v,1,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
        }
        CTLineRef line=nullptr;
        (void)line;
        CFAttributedStringRef astr=CFAttributedStringCreate(nullptr,s,attrs);
        CTLineRef ln=CTLineCreateWithAttributedString(astr);
        CFArrayRef runs=CTLineGetGlyphRuns(ln);
        printf("U+%04X runs=%ld:",cps[i],(long)CFArrayGetCount(runs));
        for(CFIndex r=0;r<CFArrayGetCount(runs);r++){
            CTRunRef run=(CTRunRef)CFArrayGetValueAtIndex(runs,r);
            CFIndex gc=CTRunGetGlyphCount(run);
            CGGlyph gl[8]; CGPoint pos[8];
            CTRunGetGlyphs(run,CFRangeMake(0,gc),gl);
            CTRunGetPositions(run,CFRangeMake(0,gc),pos);
            printf(" [run font=%p count=%ld", (void*)CTRunGetAttributes(run), (long)gc);
            for(CFIndex j=0;j<gc;j++) printf(" glyph=%u pos=(%.1f,%.1f)",gl[j],pos[j].x,pos[j].y);
            printf("]");
        }
        printf("\n");
        CFRelease(ln); CFRelease(astr); if(attrs)CFRelease(attrs); CFRelease(s);
    }
    CFRelease(f); CFRelease(u);
    return 0;
}
