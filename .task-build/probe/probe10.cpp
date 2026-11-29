#include <CoreText/CoreText.h>
#include <CoreFoundation/CoreFoundation.h>
#include <cstdio>
#include <vector>
#include <cmath>
static void bbox(const char* tag,const std::vector<uint8_t>& p,int W,int H){int a=W,b=-1,c=H,d=-1;unsigned long long s=0;for(int y=0;y<H;y++)for(int x=0;x<W;x++){uint8_t al=p[(y*W+x)*4+3];if(al){if(x<a)a=x;if(x>b)b=x;if(y<c)c=y;if(y>d)d=y;s+=al;}}printf("%-34s x[%d,%d] y[%d,%d] a=%llu\n",tag,a,b,c,d,s);}
static CGContextRef mk(std::vector<uint8_t>& p,int W,int H){CGColorSpaceRef sp=CGColorSpaceCreateDeviceRGB();CGContextRef c=CGBitmapContextCreate(p.data(),W,H,8,W*4,sp,kCGImageAlphaPremultipliedLast|kCGBitmapByteOrder32Big);CGColorSpaceRelease(sp);CGContextSetShouldAntialias(c,true);return c;}
int main(){
 const char p[]="task_support/fonts/NotoSansCJKjp-Regular.otf";CFURLRef u=CFURLCreateFromFileSystemRepresentation(nullptr,(const UInt8*)p,sizeof(p)-1,false);CFErrorRef e=nullptr;CTFontManagerRegisterFontsForURL(u,kCTFontManagerScopeProcess,&e);if(e)CFRelease(e);
 CTFontRef base=CTFontCreateWithName(CFSTR("Noto Sans CJK JP"),36,nullptr);
 struct C {uint32_t cp; int bx,by,bw,bh;} cs[]={{0x3001,51,173,11,12},{0x3002,51,173,12,12},{0x300C,72,172,13,27},{0x300D,50,181,13,27}};
 for(int i=0;i<4;i++){
  uint32_t cp=cs[i].cp;UniChar c=(UniChar)cp;CFStringRef s=CFStringCreateWithCharacters(nullptr,&c,1);
  CFMutableDictionaryRef at=CFDictionaryCreateMutable(nullptr,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
  CFDictionaryAddValue(at,kCTFontAttributeName,base);CFDictionaryAddValue(at,kCTVerticalFormsAttributeName,kCFBooleanTrue);
  CFAttributedStringRef as=CFAttributedStringCreate(nullptr,s,at);CTLineRef ln=CTLineCreateWithAttributedString(as);
  CFArrayRef runs=CTLineGetGlyphRuns(ln);CTRunRef run=(CTRunRef)CFArrayGetValueAtIndex(runs,0);
  CGGlyph g;CGPoint pos;CTRunGetGlyphs(run,CFRangeMake(0,1),&g);CTRunGetPositions(run,CFRangeMake(0,1),&pos);
  CTFontRef rf=(CTFontRef)CFDictionaryGetValue(CTRunGetAttributes(run),kCTFontAttributeName);
  int W=240,H=240; CGFloat O=50;
  printf("== cp=%04X ref x[%d,%d] y[%d,%d]\n",cp,cs[i].bx,cs[i].bx+cs[i].bw-1,cs[i].by,cs[i].by+cs[i].bh-1);
  // method: build path with transform mapping screen->cg vertical, draw, then rotate target image pixels about box center
  // Actually: draw at translation T (like horizontal backend) -> bbox B. Rotate B about box center (18,18) clockwise by 90 in screen space:
  //   mid=(O+18,H-(O+18)); x'=mid.x-(y-mid.y); y'=mid.y+(x-mid.x)
  {auto pix=std::vector<uint8_t>(W*H*4,0);auto cc=mk(pix,W,H);CGContextSetRGBFillColor(cc,1,1,1,1);CGPoint o={O,O};CTFontDrawGlyphs(rf,&g,&o,1,cc);CGContextRelease(cc);
   // find bbox then rotate pixel plane
   int a=W,b=-1,c=H,d=-1;for(int y=0;y<H;y++)for(int x=0;x<W;x++){if(pix[(y*W+x)*4+3]){if(x<a)a=x;if(x>b)b=x;if(y<c)c=y;if(y>d)d=y;}}
   std::vector<uint8_t> out(W*H*4,0);
   CGFloat mx=O+18.0,my=H-(O+18.0);
   for(int y=0;y<H;y++)for(int x=0;x<W;x++){uint8_t v=pix[(y*W+x)*4+3];if(!v)continue;
     int nx=(int)std::floor(mx-( (H-1-y) - my )); int ny=(int)std::floor(H-1-(my+((double)x-mx)));
     if(nx>=0&&nx<W&&ny>=0&&ny<H) for(int k=0;k<4;k++) out[(ny*W+nx)*4+k]=pix[(y*W+x)*4+k];
   }
   bbox("drawT + rotate pixels",out,W,H);
  }
  // compare also pure rotation about box centre of horizontal glyph path using CTM before translate
  CFRelease(ln);CFRelease(as);CFRelease(at);CFRelease(s);
 }
 CFRelease(base);CFRelease(u);return 0;
}
