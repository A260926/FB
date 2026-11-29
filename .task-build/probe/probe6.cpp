#include <CoreText/CoreText.h>
#include <CoreFoundation/CoreFoundation.h>
#include <cstdio>
#include <vector>
#include <cmath>
static void bbox(const char* tag,const std::vector<uint8_t>& p,int W,int H){int a=W,b=-1,c=H,d=-1;unsigned long long s=0;for(int y=0;y<H;y++)for(int x=0;x<W;x++){uint8_t al=p[(y*W+x)*4+3];if(al){if(x<a)a=x;if(x>b)b=x;if(y<c)c=y;if(y>d)d=y;s+=al;}}printf("%s x[%d,%d] y[%d,%d] a=%llu\n",tag,a,b,c,d,s);}
static CGContextRef mk(std::vector<uint8_t>& p,int W,int H){CGColorSpaceRef sp=CGColorSpaceCreateDeviceRGB();CGContextRef c=CGBitmapContextCreate(p.data(),W,H,8,W*4,sp,kCGImageAlphaPremultipliedLast|kCGBitmapByteOrder32Big);CGColorSpaceRelease(sp);CGContextSetShouldAntialias(c,true);CGContextSetRGBFillColor(c,1,1,1,1);return c;}
int main(){
 const char p[]="task_support/fonts/NotoSansCJKjp-Regular.otf";CFURLRef u=CFURLCreateFromFileSystemRepresentation(nullptr,(const UInt8*)p,sizeof(p)-1,false);CFErrorRef e=nullptr;CTFontManagerRegisterFontsForURL(u,kCTFontManagerScopeProcess,&e);if(e)CFRelease(e);
 CTFontRef base=CTFontCreateWithName(CFSTR("Noto Sans CJK JP"),36,nullptr);
 uint32_t cps[]={0x3001,0x3002,0x300C,0x300D,0x0041,0x3042};
 for(int i=0;i<6;i++){
  uint32_t cp=cps[i];UniChar c=(UniChar)cp;CFStringRef s=CFStringCreateWithCharacters(nullptr,&c,1);
  CFMutableDictionaryRef at=CFDictionaryCreateMutable(nullptr,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
  CFDictionaryAddValue(at,kCTFontAttributeName,base);CFDictionaryAddValue(at,kCTVerticalFormsAttributeName,kCFBooleanTrue);
  CFAttributedStringRef as=CFAttributedStringCreate(nullptr,s,at);CTLineRef ln=CTLineCreateWithAttributedString(as);
  CFArrayRef runs=CTLineGetGlyphRuns(ln);CTRunRef run=(CTRunRef)CFArrayGetValueAtIndex(runs,0);
  CGGlyph g;CGPoint pos;CTRunGetGlyphs(run,CFRangeMake(0,1),&g);CTRunGetPositions(run,CFRangeMake(0,1),&pos);
  CTFontRef rf=(CTFontRef)CFDictionaryGetValue(CTRunGetAttributes(run),kCTFontAttributeName);
  CGAffineTransform tm=CTRunGetTextMatrix(run);
  double asc,desc,lead;CTLineGetTypographicBounds(ln,&asc,&desc,&lead);
  CGFloat size=CTFontGetSize(rf);
  CGSize adv;CTFontGetAdvancesForGlyphs(rf,kCTFontHorizontalOrientation,&g,&adv,1);
  CGSize vadv;CTFontGetAdvancesForGlyphs(rf,kCTFontOrientationVertical,&g,&vadv,1);
  CGRect hb;CTFontGetBoundingRectsForGlyphs(rf,kCTFontHorizontalOrientation,&g,&hb,1);
  printf("\ncp=%04X rf=%p size=%.2f same=%d glyph=%u pos=(%.2f,%.2f) tm=(%.2f %.2f %.2f %.2f %.2f %.2f) asc=%.2f desc=%.2f adv=(%.2f,%.2f) vadv=(%.2f,%.2f) hb=(%.2f,%.2f %.2fx%.2f)\n",
   cp,(void*)rf,size,rf==base,g,pos.x,pos.y,tm.a,tm.b,tm.c,tm.d,tm.tx,tm.ty,asc,desc,adv.width,adv.height,vadv.width,vadv.height,hb.origin.x,hb.origin.y,hb.size.width,hb.size.height);
  int W=240,H=240;
  {auto pix=std::vector<uint8_t>(W*H*4,0);auto cc=mk(pix,W,H);CGContextSetTextPosition(cc,50,50);CTLineDraw(ln,cc);CGContextRelease(cc);bbox(" CTLineDraw(50,50)",pix,W,H);}
  {auto pix=std::vector<uint8_t>(W*H*4,0);auto cc=mk(pix,W,H);CGPoint o={50+pos.x,50+pos.y};CTFontDrawGlyphs(rf,&g,&o,1,cc);CGContextRelease(cc);bbox(" direct rf 50+pos",pix,W,H);}
  {auto pix=std::vector<uint8_t>(W*H*4,0);auto cc=mk(pix,W,H);CGPoint o={50,50};CTFontDrawGlyphs(rf,&g,&o,1,cc);CGContextRelease(cc);bbox(" direct rf 50,50",pix,W,H);}
  CFRelease(ln);CFRelease(as);CFRelease(at);CFRelease(s);
 }
 CFRelease(base);CFRelease(u);return 0;
}
