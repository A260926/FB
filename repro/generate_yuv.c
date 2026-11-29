#include <stdio.h>
int main(void){
 for(int f=0;f<12;f++){
  for(int y=0;y<64;y++)for(int x=0;x<64;x++)putchar(32+((x/8+y/8+f/3)%6)*25+((x+3*f)%13));
  for(int y=0;y<32;y++)for(int x=0;x<32;x++)putchar(80+(x+f)%32);
  for(int y=0;y<32;y++)for(int x=0;x<32;x++)putchar(160-(y+2*f)%32);
 }
 return ferror(stdout)?1:0;
}
