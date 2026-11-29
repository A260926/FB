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
 uint32_t cps[]={0x3001,0x3002,0x300C,0x300D};
 for(int i=0;i<4;i++){
  uint32_t cp=cps[i];UniChar c=(UniChar)cp;CFStringRef s=CFStringCreateWithCharacters(nullptr,&c,1);
  CFMutableDictionaryRef at=CFDictionaryCreateMutable(nullptr,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
  CFDictionaryAddValue(at,kCTFontAttributeName,base);CFDictionaryAddValue(at,kCTVerticalFormsAttributeName,kCFBooleanTrue);
  CFAttributedStringRef as=CFAttributedStringCreate(nullptr,s,at);CTLineRef ln=CTLineCreateWithAttributedString(as);
  CFArrayRef runs=CTLineGetGlyphRuns(ln);CTRunRef run=(CTRunRef)CFArrayGetValueAtIndex(runs,0);
  CGGlyph g;CGPoint pos;CTRunGetGlyphs(run,CFRangeMake(0,1),&g);CTRunGetPositions(run,CFRangeMake(0,1),&pos);
  CTFontRef rf=(CTFontRef)CFDictionaryGetValue(CTRunGetAttributes(run),kCTFontAttributeName);
  CGAffineTransform tm=CTRunGetTextMatrix(run);
  double asc,desc,lead;CTLineGetTypographicBounds(ln,&asc,&desc,&lead);
  int W=240,H=240; CGFloat O=50;
  std::vector<uint8_t> ref(W*H*4,0);{auto cc=mk(ref,W,H);CGContextSetRGBFillColor(cc,1,1,1,1);CGContextSetTextPosition(cc,O,O);CTLineDraw(ln,cc);CGContextRelease(cc);}
  int ra,rb,rc,rd;unsigned long long rs;bb(ref,W,H,ra,rb,rc,rd,rs);
  // try drawing path with CTM in context: set text matrix and position, then CTFontDrawGlyphs
  // candidate: CGContextSetTextMatrix(ctx, tm); CGContextSetTextPosition(ctx, O, O); then draw glyph at pos
  struct Cand{const char*name;int mode;};
  auto trym=[&](const char* name, CGAffineTransform m){
    std::vector<uint8_t> pix(W*H*4,0);auto cc=mk(pix,W,H);CGContextSetRGBFillColor(cc,1,1,1,1);
    CGPathRef path=CTFontCreatePathForGlyph(rf,g,&m);
    if(path){CGContextAddPath(cc,path);CGContextFillPath(cc);CFRelease(path);}CGContextRelease(cc);
    int a,b,c2,d;unsigned long long ss;bb(pix,W,H,a,b,c2,d,ss);
    bool ok=(a==ra&&b==rb&&c2==rc&&d==rd);
    printf("   %-22s x[%d,%d] y[%d,%d] a=%llu %s\n",name,a,b,c2,d,ss,ok?"MATCH":"");
  };
  printf("== cp=%04X ref x[%d,%d] y[%d,%d] a=%llu pos=(%.2f,%.2f) tm=(%.2f %.2f %.2f %.2f %.2f %.2f) asc=%.2f desc=%.2f\n",cp,ra,rb,rc,rd,rs,pos.x,pos.y,tm.a,tm.b,tm.c,tm.d,tm.tx,tm.ty,asc,desc);
  CGAffineTransform T=CGAffineTransformMakeTranslation(O,O);
  CGAffineTransform P=CGAffineTransformMakeTranslation(pos.x,pos.y);
  CGAffineTransform R=tm;
  trym("T*R*P", CGAffineTransformConcat(CGAffineTransformConcat(T,R),P));
  trym("T*P*R", CGAffineTransformConcat(CGAffineTransformConcat(T,P),R));
  trym("R*T*P", CGAffineTransformConcat(CGAffineTransformConcat(R,T),P));
  trym("R*P*T", CGAffineTransformConcat(CGAffineTransformConcat(R,P),T));
  trym("P*R*T", CGAffineTransformConcat(CGAffineTransformConcat(P,R),T));
  trym("P*T*R", CGAffineTransformConcat(CGAffineTransformConcat(P,T),R));
  // with baseline shift: CoreText CTLineDraw uses text pos as baseline; vertical run ascent?
  CGAffineTransform Tb=CGAffineTransformMakeTranslation(O,O+desc); // baseline + descent?
  trym("Tb*R*P", CGAffineTransformConcat(CGAffineTransformConcat(Tb,R),P));
  CGAffineTransform Tb2=CGAffineTransformMakeTranslation(O,O-asc);
  trym("Tb2*R*P", CGAffineTransformConcat(CGAffineTransformConcat(Tb2,R),P));
  // context-based
  {std::vector<uint8_t> pix(W*H*4,0);auto cc=mk(pix,W,H);CGContextSetRGBFillColor(cc,1,1,1,1);CGContextSetTextMatrix(cc,tm);CGContextSetTextPosition(cc,O,O);CGPoint o={pos.x,pos.y};CTFontDrawGlyphs(rf,&g,&o,1,cc);CGContextRelease(cc);int a,b,c2,d;unsigned long long ss;bb(pix,W,H,a,b,c2,d,ss);printf("   %-22s x[%d,%d] y[%d,%d] a=%llu %s\n","ctx tm + pos",a,b,c2,d,ss,(a==ra&&b==rb&&c2==rc&&d==rd)?"MATCH":"");}
  CFRelease(ln);CFRelease(as);CFRelease(at);CFRelease(s);
 }
 CFRelease(base);CFRelease(u);return 0;
}
