#include <CoreText/CoreText.h>
#include <CoreFoundation/CoreFoundation.h>
#include <cstdio>
#include <vector>
#include <cmath>
static void bbox(const char* tag,const std::vector<uint8_t>& p,int W,int H){int a=W,b=-1,c=H,d=-1;unsigned long long s=0;for(int y=0;y<H;y++)for(int x=0;x<W;x++){uint8_t al=p[(y*W+x)*4+3];if(al){if(x<a)a=x;if(x>b)b=x;if(y<c)c=y;if(y>d)d=y;s+=al;}}printf("%-28s x[%d,%d] y[%d,%d] a=%llu\n",tag,a,b,c,d,s);}
static CGContextRef mk(std::vector<uint8_t>& p,int W,int H){CGColorSpaceRef sp=CGColorSpaceCreateDeviceRGB();CGContextRef c=CGBitmapContextCreate(p.data(),W,H,8,W*4,sp,kCGImageAlphaPremultipliedLast|kCGBitmapByteOrder32Big);CGColorSpaceRelease(sp);CGContextSetShouldAntialias(c,true);return c;}
static void pathdraw(const char* tag,CTFontRef f,CGGlyph g,CGAffineTransform m,int W,int H){
 auto pix=std::vector<uint8_t>(W*H*4,0);auto cc=mk(pix,W,H);CGContextSetRGBFillColor(cc,1,1,1,1);
 CGPathRef path=CTFontCreatePathForGlyph(f,g,&m);
 if(path){CGContextAddPath(cc,path);CGContextFillPath(cc);CFRelease(path);} CGContextRelease(cc);bbox(tag,pix,W,H);
}
int main(){
 const char p[]="task_support/fonts/NotoSansCJKjp-Regular.otf";CFURLRef u=CFURLCreateFromFileSystemRepresentation(nullptr,(const UInt8*)p,sizeof(p)-1,false);CFErrorRef e=nullptr;CTFontManagerRegisterFontsForURL(u,kCTFontManagerScopeProcess,&e);if(e)CFRelease(e);
 CTFontRef base=CTFontCreateWithName(CFSTR("Noto Sans CJK JP"),36,nullptr);
 uint32_t cps[]={0x3001,0x300C};
 for(int i=0;i<2;i++){
  uint32_t cp=cps[i];UniChar c=(UniChar)cp;CFStringRef s=CFStringCreateWithCharacters(nullptr,&c,1);
  CFMutableDictionaryRef at=CFDictionaryCreateMutable(nullptr,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
  CFDictionaryAddValue(at,kCTFontAttributeName,base);CFDictionaryAddValue(at,kCTVerticalFormsAttributeName,kCFBooleanTrue);
  CFAttributedStringRef as=CFAttributedStringCreate(nullptr,s,at);CTLineRef ln=CTLineCreateWithAttributedString(as);
  CFArrayRef runs=CTLineGetGlyphRuns(ln);CTRunRef run=(CTRunRef)CFArrayGetValueAtIndex(runs,0);
  CGGlyph g;CGPoint pos;CTRunGetGlyphs(run,CFRangeMake(0,1),&g);CTRunGetPositions(run,CFRangeMake(0,1),&pos);
  CTFontRef rf=(CTFontRef)CFDictionaryGetValue(CTRunGetAttributes(run),kCTFontAttributeName);
  printf("== cp=%04X g=%u pos=(%.2f,%.2f)\n",cp,g,pos.x,pos.y);
  int W=240,H=240; CGFloat O=50;
  {auto pix=std::vector<uint8_t>(W*H*4,0);auto cc=mk(pix,W,H);CGContextSetRGBFillColor(cc,1,1,1,1);CGContextSetTextPosition(cc,O,O);CTLineDraw(ln,cc);CGContextRelease(cc);bbox("CTLineDraw ref",pix,W,H);}
  CGAffineTransform R=CGAffineTransformMake(0,1,-1,0,0,0);
  CGAffineTransform T=CGAffineTransformMakeTranslation(O,O);
  CGAffineTransform P=CGAffineTransformMakeTranslation(pos.x,pos.y);
  CGAffineTransform V=CGAffineTransformMakeTranslation(0,0);
  // Try orderings
  pathdraw("T*R*P",rf,g,CGAffineTransformConcat(CGAffineTransformConcat(T,R),P),W,H);
  pathdraw("T*P*R",rf,g,CGAffineTransformConcat(CGAffineTransformConcat(T,P),R),W,H);
  pathdraw("R*P*T",rf,g,CGAffineTransformConcat(CGAffineTransformConcat(R,P),T),W,H);
  pathdraw("T*R",rf,g,CGAffineTransformConcat(T,R),W,H);
  pathdraw("T only",rf,g,T,W,H);
  pathdraw("T*R*V",rf,g,CGAffineTransformConcat(T,R),W,H);
  CGAffineTransform Rc=CGAffineTransformMake(0,-1,1,0,0,0);
  pathdraw("T*Rc*P",rf,g,CGAffineTransformConcat(CGAffineTransformConcat(T,Rc),P),W,H);
  CFRelease(ln);CFRelease(as);CFRelease(at);CFRelease(s);
 }
 CFRelease(base);CFRelease(u);return 0;
}
