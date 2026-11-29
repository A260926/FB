#include <CoreText/CoreText.h>
#include <CoreFoundation/CoreFoundation.h>
#include <cstdio>
#include <vector>
#include <cmath>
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
  double asc,desc,lead;double w=CTLineGetTypographicBounds(ln,&asc,&desc,&lead);
  int W=200,H=200;std::vector<uint8_t> pix(W*H*4,0);auto cc=mk(pix,W,H);
  CGAffineTransform tm=CTRunGetTextMatrix((CTRunRef)CFArrayGetValueAtIndex(CTLineGetGlyphRuns(ln),0));
  CGContextSetTextMatrix(cc,tm);CGContextSetTextPosition(cc,100,100);CGContextSetRGBFillColor(cc,1,1,1,1);
  CTLineDraw(ln,cc);
  CGRect ib=CTLineGetImageBounds(ln,cc);
  int a=W,b=-1,c2=H,d=-1,am=W,bm=-1,cm=H,dm=-1;
  for(int y=0;y<H;y++)for(int x=0;x<W;x++){if(pix[(y*W+x)*4+3]){if(x<a)a=x;if(x>b)b=x;if(y<c2)c2=y;if(y>d)d=y;}}
  // CG coords bbox: x same, y = H-1-y
  CGContextRelease(cc);
  printf("cp=%04X w=%.2f asc=%.2f desc=%.2f imageBounds=(%.2f,%.2f %.2fx%.2f) pixelCG x[%d,%d] y[%d,%d]\n",
    cp,w,asc,desc,ib.origin.x,ib.origin.y,ib.size.width,ib.size.height,a,b,H-1-d,H-1-c2);
  CFRelease(ln);CFRelease(as);CFRelease(at);CFRelease(s);
 }
 CFRelease(base);CFRelease(u);return 0;
}
