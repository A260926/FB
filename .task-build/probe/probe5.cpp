#include <CoreText/CoreText.h>
#include <CoreFoundation/CoreFoundation.h>
#include <cstdio>
#include <vector>
#include <cmath>

static void bbox(const char* tag, const std::vector<uint8_t>& pix,int W,int H){
    int minx=W,maxx=-1,miny=H,maxy=-1; unsigned long long s=0;
    for(int y=0;y<H;y++)for(int x=0;x<W;x++){uint8_t a=pix[(y*W+x)*4+3];if(a){if(x<minx)minx=x;if(x>maxx)maxx=x;if(y<miny)miny=y;if(y>maxy)maxy=y;s+=a;}}
    printf("%s bbox screen x[%d,%d] y[%d,%d] a=%llu\n",tag,minx,maxx,miny,maxy,s);
}
static CGContextRef mk(std::vector<uint8_t>& p,int W,int H){CGColorSpaceRef sp=CGColorSpaceCreateDeviceRGB();CGContextRef c=CGBitmapContextCreate(p.data(),W,H,8,W*4,sp,kCGImageAlphaPremultipliedLast|kCGBitmapByteOrder32Big);CGColorSpaceRelease(sp);CGContextSetShouldAntialias(c,true);CGContextSetRGBFillColor(c,1,1,1,1);return c;}

int main(){
    const char p[]="task_support/fonts/NotoSansCJKjp-Regular.otf";
    CFURLRef u=CFURLCreateFromFileSystemRepresentation(nullptr,(const UInt8*)p,sizeof(p)-1,false);
    CFErrorRef e=nullptr;CTFontManagerRegisterFontsForURL(u,kCTFontManagerScopeProcess,&e);if(e)CFRelease(e);
    CTFontRef f=CTFontCreateWithName(CFSTR("Noto Sans CJK JP"),36,nullptr);
    CGGlyph glyphs[]={58980,58981,59006,59007,34};
    for(int i=0;i<5;i++){
        CGGlyph g=glyphs[i];
        CGRect hb, vb; CTFontGetBoundingRectsForGlyphs(f,kCTFontHorizontalOrientation,&g,&hb,1);
        CTFontGetBoundingRectsForGlyphs(f,kCTFontVerticalOrientation,&g,&vb,1);
        CGSize ha,va,vtr; CTFontGetAdvancesForGlyphs(f,kCTFontHorizontalOrientation,&g,&ha,1);
        CTFontGetAdvancesForGlyphs(f,kCTFontVerticalOrientation,&g,&va,1);
        CTFontGetVerticalTranslationsForGlyphs(f,&g,&vtr,1);
        printf("g=%u hBBox=(%.2f,%.2f %.2fx%.2f) vBBox=(%.2f,%.2f %.2fx%.2f) hAdv=(%.2f,%.2f) vAdv=(%.2f,%.2f) vTr=(%.2f,%.2f)\n",
            g,hb.origin.x,hb.origin.y,hb.size.width,hb.size.height, vb.origin.x,vb.origin.y,vb.size.width,vb.size.height,ha.width,ha.height,va.width,va.height,vtr.width,vtr.height);
        int W=140,H=140;
        // draw horizontal glyph at (30,30)
        {auto pix=std::vector<uint8_t>(W*H*4,0);auto c=mk(pix,W,H);CGPoint o={30,30};CTFontDrawGlyphs(f,&g,&o,1,c);CGContextRelease(c);char t[80];snprintf(t,sizeof(t),"  direct(30,30)");bbox(t,pix,W,H);}
        // draw with vertical orientation? CTFontDrawGlyphs has no orientation param. Use CTLine vertical and also derive.
    }
    // detailed vertical line: draw at origin (30,30) and direct at origin+pos, plus with CTM translate by pos
    uint32_t cps[]={0x3001,0x300C,0x0041};
    for(int i=0;i<3;i++){
        uint32_t cp=cps[i];UniChar c=(UniChar)cp;CFStringRef s=CFStringCreateWithCharacters(nullptr,&c,1);
        CFMutableDictionaryRef at=CFDictionaryCreateMutable(nullptr,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
        CFDictionaryAddValue(at,kCTFontAttributeName,f);CFDictionaryAddValue(at,kCTVerticalFormsAttributeName,kCFBooleanTrue);
        CFAttributedStringRef as=CFAttributedStringCreate(nullptr,s,at);CTLineRef ln=CTLineCreateWithAttributedString(as);
        CFArrayRef runs=CTLineGetGlyphRuns(ln);CTRunRef run=(CTRunRef)CFArrayGetValueAtIndex(runs,0);
        CGGlyph g;CGPoint pos;CTRunGetGlyphs(run,CFRangeMake(0,1),&g);CTRunGetPositions(run,CFRangeMake(0,1),&pos);
        double asc,desc,lead;CTLineGetTypographicBounds(ln,&asc,&desc,&lead);
        printf("cp=%04X g=%u pos=(%.2f,%.2f) asc=%.2f desc=%.2f\n",cp,g,pos.x,pos.y,asc,desc);
        int W=200,H=200;
        {auto pix=std::vector<uint8_t>(W*H*4,0);auto cc=mk(pix,W,H);CGContextSetTextPosition(cc,30,30);CTLineDraw(ln,cc);CGContextRelease(cc);char t[80];snprintf(t,sizeof(t),"  CTLineDraw");bbox("  CTLineDraw",pix,W,H);}
        // direct glyph at (30,30) horizontal
        {auto pix=std::vector<uint8_t>(W*H*4,0);auto cc=mk(pix,W,H);CGPoint o={30,30};CTFontDrawGlyphs(f,&g,&o,1,cc);CGContextRelease(cc);bbox("  direct(30,30)",pix,W,H);}
        // direct at (30+pos.x, 30+pos.y)
        {auto pix=std::vector<uint8_t>(W*H*4,0);auto cc=mk(pix,W,H);CGPoint o={30+pos.x,30+pos.y};CTFontDrawGlyphs(f,&g,&o,1,cc);CGContextRelease(cc);bbox("  direct(30+pos)",pix,W,H);}
        // direct at (30+pos.x, 30+pos.y - asc?) 
        {auto pix=std::vector<uint8_t>(W*H*4,0);auto cc=mk(pix,W,H);CGPoint o={30+pos.x+asc,30+pos.y+asc};CTFontDrawGlyphs(f,&g,&o,1,cc);CGContextRelease(cc);bbox("  direct(30+pos+asc,30+pos+asc)",pix,W,H);}
        CFRelease(ln);CFRelease(as);CFRelease(at);CFRelease(s);
    }
    CFRelease(f);CFRelease(u);return 0;
}
