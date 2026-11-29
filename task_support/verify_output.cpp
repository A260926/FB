#include <cstdio>
#include <cstdlib>
int main(int argc,char** argv){if(argc!=3)return 1;FILE* f=std::fopen(argv[1],"rb");if(!f)return 2;long n=0;int first=-1,v;bool different=false;while((v=std::fgetc(f))!=EOF){if(first<0)first=v;else if(first!=v)different=true;++n;}bool bad=std::ferror(f);std::fclose(f);if(bad||n!=std::strtol(argv[2],nullptr,10)||!different)return 3;std::printf("DEMO_OUTPUT bytes=%ld nonconstant=1 PASS\n",n);return 0;}
