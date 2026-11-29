#include <fstream>
#include <string>
int main(int argc,char**argv){if(argc!=2)return 1;std::ifstream f(argv[1]);std::string s;unsigned n,v,t,p,x,y,tex,source;unsigned total=0;if(!(f>>s>>n)||s!="TEXTURE_MESHLETS"||n<2||n>1024)return 2;for(unsigned i=0;i<n;i++){if(!(f>>s>>v>>t>>p)||s!="M"||!v||!t||!p||p>2||v>256||t>512)return 3;for(unsigned j=0;j<p;j++)if(!(f>>s>>tex>>x>>y)||s!="P"||x>3||y>3)return 4;for(unsigned j=0;j<t;j++)if(!(f>>s>>source)||s!="F")return 5;total+=t;}if(total<4||!(f>>s)||s!="END")return 6;if(f>>s)return 7;}
