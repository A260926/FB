#include <CoreText/CoreText.h>
#include <CoreFoundation/CoreFoundation.h>
#include <cstdio>
#include <vector>
#include <cmath>
static void bb(const std::vector<uint8_t>&p,int W,int H,int&a,int&b,int&c,int&d,unsigned long long&s){a=W;b=-1;c=H;d=-1;s=0;for(int y=0;y<H;y++)for(int x=0;x<W;x++){uint8_t al=p[(y*W+x)*4+3];if(al){if(x<a)a=x;if(x>b)b=x;if(y<c)c=y;if(y>d)d=y;s+=al;}}}
static CGContextRef mk(std::vector<uint8_t>& p,int W,int H){CGColorSpaceRef sp=CGColorSpaceCreateDeviceRGB();CGContextRef c=CGBitmapContextCreate(p.data(),W,H,8,W*4,sp,kCGImageAlphaPremultipliedLast|kCGBitmapByteOrder32Big);CGColorSpaceRelease(sp);CGContextSetShouldAntialias(c,true);return c;}
int main(){
 const char p[]="task_support/fonts/NotoSansCJKjp-Regular.otf";CFURLRef u=CFURLCreateFromFileSystemRepresentation(nullptr,(const UInt8*)p,sizeof(p)-1,false);CFErrorRef e=nullptr;CTFontManagerRegisterFontsForURL(u,kCTFontManagerScopeProcess,&e);if(e)CFRelease(e);
 CTFontRef base=CTFontCreateWithName(CFSTR("Noto Sans CJK JP"),36,nullptr);
 CGFloat fa=CTFontGetAscent(base),fd=CTFontGetDescent(base);
 int W=300,H=300;int tx=50,ty=100;
 CGFloat em=fa+fd,emadj=(36.0-em)/2.0,base_y=std::round((H-(ty+36))+fd+emadj);
 printf("base_y=%.2f\n",base_y);
 uint32_t cps[]={0x3001,0x300C};
 for(int i=0;i<2;i++){
  uint32_t cp=cps[i];UniChar c=(UniChar)cp;CFStringRef s=CFStringCreateWithCharacters(nullptr,&c,1);
  CFMutableDictionaryRef at=CFDictionaryCreateMutable(nullptr,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
  CFDictionaryAddValue(at,kCTFontAttributeName,base);CFDictionaryAddValue(at,kCTVerticalFormsAttributeName,kCFBooleanTrue);
  CFAttributedStringRef as=CFAttributedStringCreate(nullptr,s,at);CTLineRef ln=CTLineCreateWithAttributedString(as);
  CFArrayRef runs=CTLineGetGlyphRuns(ln);CTRunRef run=(CTRunRef)CFArrayGetValueAtIndex(runs,0);
  CGGlyph g;CGPoint pos;CTRunGetGlyphs(run,CFRangeMake(0,1),&g);CTRunGetPositions(run,CFRangeMake(0,1),&pos);
  CTFontRef rf=(CTFontRef)CFDictionaryGetValue(CTRunGetAttributes(run),kCTFontAttributeName);
  CGAffineTransform tm=CTRunGetTextMatrix(run);
  // ref via ctx method
  std::vector<uint8_t> ref(W*H*4,0);{auto cc=mk(ref,W,H);CGContextSetRGBFillColor(cc,1,1,1,1);CGContextSetTextMatrix(cc,tm);CGContextSetTextPosition(cc,tx,base_y);CGPoint o={pos.x,pos.y};CTFontDrawGlyphs(rf,&g,&o,1,cc);CGContextRelease(cc);}
  int ra,rb,rc,rd;unsigned long long rs;bb(ref,W,H,ra,rb,rc,rd,rs);
  printf("== cp=%04X ctx-method x[%d,%d] y[%d,%d] a=%llu\n",cp,ra,rb,rc,rd,rs);
  struct C{const char*n; CGAffineTransform m;};
  CGAffineTransform T=CGAffineTransformMakeTranslation(tx,base_y);
  CGAffineTransform P=CGAffineTransformMakeTranslation(pos.x,pos.y);
  CGAffineTransform PT=CGAffineTransformMakeTranslation(tx+pos.x,base_y+pos.y);
  auto t=[&](const char*n,CGAffineTransform m){std::vector<uint8_t> pix(W*H*4,0);auto cc=mk(pix,W,H);CGContextSetRGBFillColor(cc,1,1,1,1);CGPathRef path=CTFontCreatePathForGlyph(rf,g,&m);if(path){CGContextAddPath(cc,path);CGContextFillPath(cc);CFRelease(path);}CGContextRelease(cc);int a,b,c2,d;unsigned long long ss;bb(pix,W,H,a,b,c2,d,ss);printf("   %-20s x[%d,%d] y[%d,%d] a=%llu %s\n",n,a,b,c2,d,ss,(a==ra&&b==rb&&c2==rc&&d==rd)?"MATCH":"");};
  C cands[]={
    {"T*P*tm",CGAffineTransformConcat(CGAffineTransformConcat(T,P),tm)},
    {"T*tm*P",CGAffineTransformConcat(CGAffineTransformConcat(T,tm),P)},
    {"P*T*tm",CGAffineTransformConcat(CGAffineTransformConcat(P,T),tm)},
    {"PT*tm",CGAffineTransformConcat(PT,tm)},
    {"tm*PT",CGAffineTransformConcat(tm,PT)},
    {"tm*T*P",CGAffineTransformConcat(CGAffineTransformConcat(tm,T),P)},
    {"P*tm*T",CGAffineTransformConcat(CGAffineTransformConcat(P,tm),T)},
  };
  for(auto&c:cands)t(c.n,c.m);
  CFRelease(ln);CFRelease(as);CFRelease(at);CFRelease(s);
 }
 CFRelease(base);CFRelease(u);return 0;
}
