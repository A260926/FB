#include <CoreText/CoreText.h>
#include <CoreFoundation/CoreFoundation.h>
#include <cstdio>
#include <vector>
#include <cmath>
static void bb(const std::vector<uint8_t>&p,int W,int H,int&a,int&b,int&c,int&d){a=W;b=-1;c=H;d=-1;for(int y=0;y<H;y++)for(int x=0;x<W;x++){if(p[(y*W+x)*4+3]){if(x<a)a=x;if(x>b)b=x;if(y<c)c=y;if(y>d)d=y;}}}
static CGContextRef mk(std::vector<uint8_t>& p,int W,int H){CGColorSpaceRef sp=CGColorSpaceCreateDeviceRGB();CGContextRef c=CGBitmapContextCreate(p.data(),W,H,8,W*4,sp,kCGImageAlphaPremultipliedLast|kCGBitmapByteOrder32Big);CGColorSpaceRelease(sp);CGContextSetShouldAntialias(c,true);return c;}
int main(){
 const char p[]="task_support/fonts/NotoSansCJKjp-Regular.otf";CFURLRef u=CFURLCreateFromFileSystemRepresentation(nullptr,(const UInt8*)p,sizeof(p)-1,false);CFErrorRef e=nullptr;CTFontManagerRegisterFontsForURL(u,kCTFontManagerScopeProcess,&e);if(e)CFRelease(e);
 CTFontRef base=CTFontCreateWithName(CFSTR("Noto Sans CJK JP"),36,nullptr);
 uint32_t cps[]={0x3001,0x3002,0x300C,0x300D,0x3042};
 for(int i=0;i<5;i++){
  uint32_t cp=cps[i];UniChar c=(UniChar)cp;CFStringRef s=CFStringCreateWithCharacters(nullptr,&c,1);
  CFMutableDictionaryRef at=CFDictionaryCreateMutable(nullptr,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
  CFDictionaryAddValue(at,kCTFontAttributeName,base);CFDictionaryAddValue(at,kCTVerticalFormsAttributeName,kCFBooleanTrue);
  CFAttributedStringRef as=CFAttributedStringCreate(nullptr,s,at);CTLineRef ln=CTLineCreateWithAttributedString(as);
  CFArrayRef runs=CTLineGetGlyphRuns(ln);CTRunRef run=(CTRunRef)CFArrayGetValueAtIndex(runs,0);
  CGGlyph g;CGPoint pos;CTRunGetGlyphs(run,CFRangeMake(0,1),&g);CTRunGetPositions(run,CFRangeMake(0,1),&pos);
  CTFontRef rf=(CTFontRef)CFDictionaryGetValue(CTRunGetAttributes(run),kCTFontAttributeName);
  int W=240,H=240; CGFloat O=50;
  std::vector<uint8_t> refp(W*H*4,0);{auto cc=mk(refp,W,H);CGContextSetRGBFillColor(cc,1,1,1,1);CGContextSetTextPosition(cc,O,O);CTLineDraw(ln,cc);CGContextRelease(cc);}
  int ra,rb,rc,rd;bb(refp,W,H,ra,rb,rc,rd);
  int bestdx=999,bestdy=999,found=0;
  for(int dx=-60;dx<=60&& !found;dx++)for(int dy=-60;dy<=60;dy++){
    std::vector<uint8_t> pix(W*H*4,0);auto cc=mk(pix,W,H);CGContextSetRGBFillColor(cc,1,1,1,1);
    CGAffineTransform m=CGAffineTransformMakeTranslation(O+pos.x+dx, O+pos.y+dy);
    CGPathRef path=CTFontCreatePathForGlyph(rf,g,&m); if(path){CGContextAddPath(cc,path);CGContextFillPath(cc);CFRelease(path);} CGContextRelease(cc);
    int a,b,c2,d;bb(pix,W,H,a,b,c2,d);
    if(a==ra&&b==rb&&c2==rc&&d==rd){bestdx=dx;bestdy=dy;found=1;break;}
  }
  printf("cp=%04X ref x[%d,%d] y[%d,%d] pos=(%.2f,%.2f) found=%d dx=%d dy=%d\n",cp,ra,rb,rc,rd,pos.x,pos.y,found,bestdx,bestdy);
  CFRelease(ln);CFRelease(as);CFRelease(at);CFRelease(s);
 }
 CFRelease(base);CFRelease(u);return 0;
}
