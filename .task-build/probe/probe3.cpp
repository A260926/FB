#include <CoreText/CoreText.h>
#include <CoreFoundation/CoreFoundation.h>
#include <cstdio>
#include <vector>
#include <cstring>

static std::vector<uint8_t> render(uint32_t cp, bool vertForms, float size, CGPoint origin, int W,int H){
    std::vector<uint8_t> pix(W*H*4,0);
    CGColorSpaceRef sp=CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx=CGBitmapContextCreate(pix.data(),W,H,8,W*4,sp,kCGImageAlphaPremultipliedLast|kCGBitmapByteOrder32Big);
    CGContextSetShouldAntialias(ctx,true);
    CGContextSetRGBFillColor(ctx,1,1,1,1);
    UniChar c=(UniChar)cp;
    CFStringRef s=CFStringCreateWithCharacters(nullptr,&c,1);
    CTFontRef f=CTFontCreateWithName(CFSTR("Noto Sans CJK JP"),size,nullptr);
    CFMutableDictionaryRef attrs=CFDictionaryCreateMutable(nullptr,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
    CFDictionaryAddValue(attrs,kCTFontAttributeName,f);
    if(vertForms) CFDictionaryAddValue(attrs,kCTVerticalFormsAttributeName,kCFBooleanTrue);
    CFAttributedStringRef as=CFAttributedStringCreate(nullptr,s,attrs);
    CTLineRef line=CTLineCreateWithAttributedString(as);
    // report position
    CFArrayRef runs=CTLineGetGlyphRuns(line);
    CTRunRef run=(CTRunRef)CFArrayGetValueAtIndex(runs,0);
    CGGlyph gl; CGPoint pos;
    CTRunGetGlyphs(run,CFRangeMake(0,1),&gl);
    CTRunGetPositions(run,CFRangeMake(0,1),&pos);
    double asc=0,desc=0,lead=0; double width=CTLineGetTypographicBounds(line,&asc,&desc,&lead);
    printf("  cp=%04X vert=%d glyph=%u pos=(%.2f,%.2f) typo w=%.2f asc=%.2f desc=%.2f lead=%.2f\n",cp,vertForms,gl,pos.x,pos.y,width,asc,desc,lead);
    CGContextSetTextPosition(ctx,origin.x,origin.y);
    CTLineDraw(line,ctx);
    CGContextRelease(ctx);CGColorSpaceRelease(sp);
    CFRelease(line);CFRelease(as);CFRelease(attrs);CFRelease(f);CFRelease(s);
    // bbox in top-down coords
    int minx=W,maxx=-1,miny=H,maxy=-1; unsigned long long sum=0;
    for(int y=0;y<H;y++)for(int x=0;x<W;x++){uint8_t a=pix[(y*W+x)*4+3]; if(a){if(x<minx)minx=x;if(x>maxx)maxx=x;if(y<miny)miny=y;if(y>maxy)maxy=y;sum+=a;}}
    printf("  bbox screen(top-down) x[%d,%d] y[%d,%d] alpha=%llu\n",minx,maxx,miny,maxy,sum);
    return pix;
}

int main(){
    const char p[]="task_support/fonts/NotoSansCJKjp-Regular.otf";
    CFURLRef u=CFURLCreateFromFileSystemRepresentation(nullptr,(const UInt8*)p,sizeof(p)-1,false);
    CFErrorRef e=nullptr; CTFontManagerRegisterFontsForURL(u,kCTFontManagerScopeProcess,&e); if(e)CFRelease(e);
    printf("U+3001 at origin(10,10) size36:\n");
    render(0x3001,false,36,{10,10},100,100);
    render(0x3001,true,36,{10,10},100,100);
    printf("U+0041:\n");
    render(0x0041,false,36,{10,10},100,100);
    render(0x0041,true,36,{10,10},100,100);
    printf("U+3002 vertical at origin(10,100):\n");
    render(0x3002,true,36,{10,100},100,100);
    CFRelease(u);
    return 0;
}
