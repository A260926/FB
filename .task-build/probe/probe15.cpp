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
 CGFloat asc=CTFontGetAscent(base),desc=CTFontGetDescent(base);
 printf("font asc=%.2f desc=%.2f\n",asc,desc);
 uint32_t cps[]={0x3001,0x3002,0x300C,0x300D};
 int W=300,H=300;
 for(int i=0;i<4;i++){
  uint32_t cp=cps[i];UniChar c=(UniChar)cp;CFStringRef s=CFStringCreateWithCharacters(nullptr,&c,1);
  CFMutableDictionaryRef at=CFDictionaryCreateMutable(nullptr,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
  CFDictionaryAddValue(at,kCTFontAttributeName,base);CFDictionaryAddValue(at,kCTVerticalFormsAttributeName,kCFBooleanTrue);
  CFAttributedStringRef as=CFAttributedStringCreate(nullptr,s,at);CTLineRef ln=CTLineCreateWithAttributedString(as);
  // cell 36x36 at top-left (50,100); use existing baseline formula
  int tx=50,ty=100; CGFloat em=asc+desc; CGFloat emadj=(36.0-em)/2.0; CGFloat cb=H-(ty+36); CGFloat base_y=std::round(cb+desc+emadj);
  {std::vector<uint8_t> pix(W*H*4,0);auto cc=mk(pix,W,H);CGContextSetRGBFillColor(cc,1,1,1,1);CGContextSetTextPosition(cc,tx,base_y);CTLineDraw(ln,cc);CGContextRelease(cc);int a,b,c2,d;bb(pix,W,H,a,b,c2,d);printf("cp=%04X baseline_y=%.2f glyph screen x[%d,%d] y[%d,%d]  cell x[50,85] y[100,135]\n",cp,base_y,a,b,c2,d);}
  // also text position at box left, box bottom (CG): 50, H-(ty+36)=H-136
  {std::vector<uint8_t> pix(W*H*4,0);auto cc=mk(pix,W,H);CGContextSetRGBFillColor(cc,1,1,1,1);CGContextSetTextPosition(cc,tx,H-(ty+36));CTLineDraw(ln,cc);CGContextRelease(cc);int a,b,c2,d;bb(pix,W,H,a,b,c2,d);printf("   pos=(boxleft,boxbottom) glyph screen x[%d,%d] y[%d,%d]\n",a,b,c2,d);}
  CFRelease(ln);CFRelease(as);CFRelease(at);CFRelease(s);
 }
 CFRelease(base);CFRelease(u);return 0;
}
