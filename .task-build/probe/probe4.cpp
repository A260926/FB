#include <CoreText/CoreText.h>
#include <CoreFoundation/CoreFoundation.h>
#include <cstdio>
#include <vector>
#include <cmath>
#include <cstring>

static void report(const char* tag, const std::vector<uint8_t>& pix, int W,int H){
    int minx=W,maxx=-1,miny=H,maxy=-1; unsigned long long sum=0;
    for(int y=0;y<H;y++)for(int x=0;x<W;x++){uint8_t a=pix[(y*W+x)*4+3]; if(a){if(x<minx)minx=x;if(x>maxx)maxx=x;if(y<miny)miny=y;if(y>maxy)maxy=y;sum+=a;}}
    printf("%s: screen bbox x[%d,%d] y[%d,%d] alpha=%llu\n",tag,minx,maxx,miny,maxy,sum);
}
static std::vector<uint8_t> newpix(int W,int H){return std::vector<uint8_t>(W*H*4,0);}
static CGContextRef mk(std::vector<uint8_t>& p,int W,int H){
    CGColorSpaceRef sp=CGColorSpaceCreateDeviceRGB();
    CGContextRef c=CGBitmapContextCreate(p.data(),W,H,8,W*4,sp,kCGImageAlphaPremultipliedLast|kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(sp); CGContextSetShouldAntialias(c,true); CGContextSetRGBFillColor(c,1,1,1,1); return c;
}

int main(){
    const char p[]="task_support/fonts/NotoSansCJKjp-Regular.otf";
    CFURLRef u=CFURLCreateFromFileSystemRepresentation(nullptr,(const UInt8*)p,sizeof(p)-1,false);
    CFErrorRef e=nullptr; CTFontManagerRegisterFontsForURL(u,kCTFontManagerScopeProcess,&e); if(e)CFRelease(e);
    CTFontRef base=CTFontCreateWithName(CFSTR("Noto Sans CJK JP"),36,nullptr);
    uint32_t cps[]={0x3001,0x3002,0x300C,0x300D,0x0041};
    for(int i=0;i<5;i++){
        uint32_t cp=cps[i];
        UniChar c=(UniChar)cp; CFStringRef s=CFStringCreateWithCharacters(nullptr,&c,1);
        CFMutableDictionaryRef attrs=CFDictionaryCreateMutable(nullptr,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
        CFDictionaryAddValue(attrs,kCTFontAttributeName,base);
        CFDictionaryAddValue(attrs,kCTVerticalFormsAttributeName,kCFBooleanTrue);
        CFAttributedStringRef as=CFAttributedStringCreate(nullptr,s,attrs);
        CTLineRef ln=CTLineCreateWithAttributedString(as);
        double asc=0,desc=0,lead=0; double w=CTLineGetTypographicBounds(ln,&asc,&desc,&lead);
        CGRect ib=CTLineGetImageBounds(ln,nullptr);
        CFArrayRef runs=CTLineGetGlyphRuns(ln); CTRunRef run=(CTRunRef)CFArrayGetValueAtIndex(runs,0);
        CGGlyph gl; CGPoint pos; CTRunGetGlyphs(run,CFRangeMake(0,1),&gl); CTRunGetPositions(run,CFRangeMake(0,1),&pos);
        CFDictionaryRef runattrs=CTRunGetAttributes(run);
        CTFontRef runfont=(CTFontRef)CFDictionaryGetValue(runattrs,kCTFontAttributeName);
        CGSize adv; CTFontGetAdvancesForGlyphs(runfont,kCTFontOrientationHorizontal,&gl,&adv,1);
        CGSize vadv; CTFontGetAdvancesForGlyphs(runfont,kCTFontVerticalOrientation,&gl,&vadv,1);
        CGSize vtr; CTFontGetVerticalTranslationsForGlyphs(runfont,&gl,&vtr,1);
        printf("U+%04X glyph=%u runfont=%p same=%d lineW=%.2f asc=%.2f desc=%.2f lead=%.2f imageBounds=(%.2f,%.2f,%.2f,%.2f) pos=(%.2f,%.2f) hAdv=%.2f vAdv=(%.2f,%.2f) vTr=(%.2f,%.2f)\n",
            cp,gl,(void*)runfont,runfont==base,w,asc,desc,lead,ib.origin.x,ib.origin.y,ib.size.width,ib.size.height,pos.x,pos.y,adv.width,vadv.width,vadv.height,vtr.width,vtr.height);
        int W=120,H=120;
        // a) CTLineDraw at (10,10)
        { auto pix=newpix(W,H); auto ctx=mk(pix,W,H); CGContextSetTextPosition(ctx,10,10); CTLineDraw(ln,ctx); CGContextRelease(ctx); char t[64]; snprintf(t,sizeof(t),"  CTLineDraw(10,10)"); report(t,pix,W,H); }
        // b) draw glyph directly at origin + pos
        { auto pix=newpix(W,H); auto ctx=mk(pix,W,H); CGPoint o={10+pos.x,10+pos.y};
          CGContextSetFillColorWithColor(ctx,CGColorCreateGenericRGB(1,1,1,1)); CTFontDrawGlyphs(runfont,&gl,&o,1,ctx); CGContextRelease(ctx); char t[64]; snprintf(t,sizeof(t),"  DrawGlyph@origin+pos"); report(t,pix,W,H); }
        // c) draw glyph directly at origin + pos + vertical translation
        { auto pix=newpix(W,H); auto ctx=mk(pix,W,H); CGPoint o={10+pos.x+vtr.width,10+pos.y+vtr.height};
          CTFontDrawGlyphs(runfont,&gl,&o,1,ctx); CGContextRelease(ctx); char t[64]; snprintf(t,sizeof(t),"  DrawGlyph@origin+pos+vTr"); report(t,pix,W,H); }
        CFRelease(ln); CFRelease(as); CFRelease(attrs); CFRelease(s);
    }
    CFRelease(base); CFRelease(u);
    return 0;
}
