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
 uint32_t cps[]={0x3001,0x3002,0x300C,0x300D};
 for(int i=0;i<4;i++){
  uint32_t cp=cps[i];UniChar c=(UniChar)cp;CFStringRef s=CFStringCreateWithCharacters(nullptr,&c,1);
  CFMutableDictionaryRef at=CFDictionaryCreateMutable(nullptr,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
  CFDictionaryAddValue(at,kCTFontAttributeName,base);CFDictionaryAddValue(at,kCTVerticalFormsAttributeName,kCFBooleanTrue);
  CFAttributedStringRef as=CFAttributedStringCreate(nullptr,s,at);CTLineRef ln=CTLineCreateWithAttributedString(as);
  CFArrayRef runs=CTLineGetGlyphRuns(ln);CTRunRef run=(CTRunRef)CFArrayGetValueAtIndex(runs,0);
  CGGlyph g;CGPoint pos;CTRunGetGlyphs(run,CFRangeMake(0,1),&g);CTRunGetPositions(run,CFRangeMake(0,1),&pos);
  CTFontRef rf=(CTFontRef)CFDictionaryGetValue(CTRunGetAttributes(run),kCTFontAttributeName);
  CGSize vtr;CTFontGetVerticalTranslationsForGlyphs(rf,&g,&vtr,1);
  CGSize va;CTFontGetAdvancesForGlyphs(rf,kCTFontVerticalOrientation,&g,&va,1);
  CGAffineTransform tm=CTRunGetTextMatrix(run);
  printf("cp=%04X g=%u pos=(%.2f,%.2f) vTr=(%.2f,%.2f) vAdv=(%.2f,%.2f) tm=(%.2f %.2f %.2f %.2f %.2f %.2f)\n",cp,g,pos.x,pos.y,vtr.width,vtr.height,va.width,va.height,tm.a,tm.b,tm.c,tm.d,tm.tx,tm.ty);
  int W=240,H=240; CGFloat O=50;
  {auto pix=std::vector<uint8_t>(W*H*4,0);auto cc=mk(pix,W,H);CGContextSetTextPosition(cc,O,O);CTLineDraw(ln,cc);CGContextRelease(cc);bbox(" CTLineDraw(50,50)",pix,W,H);}
  {auto pix=std::vector<uint8_t>(W*H*4,0);auto cc=mk(pix,W,H);CGPoint o={O+pos.x+vtr.width,O+pos.y+vtr.height};CTFontDrawGlyphs(rf,&g,&o,1,cc);CGContextRelease(cc);bbox(" direct rf O+pos+vTr",pix,W,H);}
  {auto pix=std::vector<uint8_t>(W*H*4,0);auto cc=mk(pix,W,H);CGAffineTransform m=CGAffineTransformMakeTranslation(O+pos.x+vtr.width,O+pos.y+vtr.height);CGAffineTransform tm2=tm; m=CGAffineTransformConcat(m,tm); CGPathRef path=CTFontCreatePathForGlyph(rf,g,&m); if(path){CGContextAddPath(cc,path);CGContextFillPath(cc);CFRelease(path);} CGContextRelease(cc);bbox(" path tm*translate",pix,W,H);}
  {auto pix=std::vector<uint8_t>(W*H*4,0);auto cc=mk(pix,W,H);CGAffineTransform m=CGAffineTransformMakeTranslation(O+pos.x+vtr.width,O+pos.y+vtr.height);CGPathRef path=CTFontCreatePathForGlyph(rf,g,&m); if(path){CGContextAddPath(cc,path);CGContextFillPath(cc);CFRelease(path);} CGContextRelease(cc);bbox(" path translate only",pix,W,H);}
  CFRelease(ln);CFRelease(as);CFRelease(at);CFRelease(s);
 }
 CFRelease(base);CFRelease(u);return 0;
}
