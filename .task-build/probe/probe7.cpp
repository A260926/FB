#include <CoreText/CoreText.h>
#include <CoreFoundation/CoreFoundation.h>
#include <cstdio>
#include <vector>
static void bbox(const char* tag,const std::vector<uint8_t>& p,int W,int H){int a=W,b=-1,c=H,d=-1;unsigned long long s=0;for(int y=0;y<H;y++)for(int x=0;x<W;x++){uint8_t al=p[(y*W+x)*4+3];if(al){if(x<a)a=x;if(x>b)b=x;if(y<c)c=y;if(y>d)d=y;s+=al;}}printf("%s x[%d,%d] y[%d,%d] a=%llu\n",tag,a,b,c,d,s);}
static CGContextRef mk(std::vector<uint8_t>& p,int W,int H){CGColorSpaceRef sp=CGColorSpaceCreateDeviceRGB();CGContextRef c=CGBitmapContextCreate(p.data(),W,H,8,W*4,sp,kCGImageAlphaPremultipliedLast|kCGBitmapByteOrder32Big);CGColorSpaceRelease(sp);CGContextSetShouldAntialias(c,true);CGContextSetRGBFillColor(c,1,1,1,1);return c;}
int main(){
 const char p[]="task_support/fonts/NotoSansCJKjp-Regular.otf";CFURLRef u=CFURLCreateFromFileSystemRepresentation(nullptr,(const UInt8*)p,sizeof(p)-1,false);CFErrorRef e=nullptr;CTFontManagerRegisterFontsForURL(u,kCTFontManagerScopeProcess,&e);if(e)CFRelease(e);
 CTFontRef base=CTFontCreateWithName(CFSTR("Noto Sans CJK JP"),36,nullptr);
 uint32_t cps[]={0x3001,0x300C,0x300D,0x0041,0x3042};
 for(int i=0;i<5;i++){
  uint32_t cp=cps[i];
  // rotation approach: horizontal glyph from base font, rotate 90 clockwise about box center in screen space
  UniChar c=(UniChar)cp;CGGlyph g=0;CTFontGetGlyphsForCharacters(base,&c,&g,1);
  CGRect hb;CTFontGetBoundingRectsForGlyphs(base,kCTFontHorizontalOrientation,&g,&hb,1);
  double asc,desc,lead; // from single line horizontal
  CFStringRef s=CFStringCreateWithCharacters(nullptr,&c,1);
  CFMutableDictionaryRef at=CFDictionaryCreateMutable(nullptr,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
  CFDictionaryAddValue(at,kCTFontAttributeName,base);
  CFAttributedStringRef as=CFAttributedStringCreate(nullptr,s,at);CTLineRef ln=CTLineCreateWithAttributedString(as);CTLineGetTypographicBounds(ln,&asc,&desc,&lead);
  int W=240,H=240;
  // box 36x36 at (50, 150) (screen top-left). baseline as horizontal backend: charbox_bottom = H-(y+36) => 240-186=54; baseline_y=round(54+desc+emadj)
  int target_x=50,target_y=100;
  CGFloat em=asc+desc; CGFloat emadj=(36.0-em)/2.0; CGFloat cb=H-(target_y+36); CGFloat base_y=std::round(cb+desc+emadj);
  // horizontal baseline, glyph draw at (target_x,base_y)
  {auto pix=std::vector<uint8_t>(W*H*4,0);auto cc=mk(pix,W,H);CGPoint o={(CGFloat)target_x,(CGFloat)base_y};CTFontDrawGlyphs(base,&g,&o,1,cc);CGContextRelease(cc);char t[64];snprintf(t,sizeof(t),"h-glyph");bbox(t,pix,W,H);}
  // rotate 90 clockwise about box center: screen center (target_x+18, target_y+18) -> CG (cx, H-cy)
  {auto pix=std::vector<uint8_t>(W*H*4,0);auto cc=mk(pix,W,H);
   CGFloat cx=target_x+18.0, cy_cg=H-(target_y+18.0);
   CGContextTranslateCTM(cc,cx,cy_cg); CGContextRotateCTM(cc,-M_PI/2); CGContextTranslateCTM(cc,-cx,-cy_cg);
   CGPoint o={(CGFloat)target_x,(CGFloat)base_y};CTFontDrawGlyphs(base,&g,&o,1,cc);CGContextRelease(cc);char t[64];snprintf(t,sizeof(t),"rot about boxcenter");bbox(t,pix,W,H);}
  CFRelease(ln);CFRelease(as);CFRelease(at);CFRelease(s);
 }
 CFRelease(base);CFRelease(u);return 0;
}
