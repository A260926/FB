#include <stdio.h>
#include <stdlib.h>
int main(int argc,char**argv){if(argc!=4)return 1;long n=strtol(argv[3],NULL,10);if(n<=0)return 1;FILE*a=fopen(argv[1],"rb"),*b=fopen(argv[2],"rb");if(!a||!b)return 1;long sum=0;for(long i=0;i<n;i++){int x=fgetc(a),y=fgetc(b);if(x==EOF||x!=y)return 1;sum+=x;}if(fgetc(a)!=EOF||fgetc(b)!=EOF||sum<=0)return 1;fclose(a);fclose(b);printf("EXAMPLE_YUV bytes=%ld equal=1 sum=%ld\n",n,sum);return 0;}
