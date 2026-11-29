/* CC0-1.0: raw source for the two finite four-field witnesses. */
#include <stdio.h>
#include <string.h>
int main(int argc,char **argv){
 if(argc!=2)return 2;
 int b=!strcmp(argv[1],"b");if(!b&&strcmp(argv[1],"a"))return 2;
 unsigned width=b?48:32,height=32;
 const unsigned char a[3]={40,88,168},c[3]={96,152,56};
 for(unsigned f=0;f<2;f++)for(unsigned p=0;p<3;p++)
  for(unsigned i=0;i<(p?width*height/4:width*height);i++)
   if(putchar(b?c[p]:a[p])==EOF)return 3;
 return ferror(stdout)?3:0;
}
