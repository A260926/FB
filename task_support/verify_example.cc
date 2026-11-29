#define main task_smoke_main
#include "smoke.cc"
#undef main
int main(int argc,char **argv){
 need(argc==3,"example bitstream/raw paths");Result r;
 std::ifstream bit(argv[1],std::ios::binary),raw(argv[2],std::ios::binary);need(bit.good()&&raw.good(),"example exists");
 for(;;){uint32_t n=0;bit.read(reinterpret_cast<char*>(&n),4);if(bit.gcount()==0&&bit.eof())break;
 need(bit.gcount()==4&&n>0&&n<1000000,"example record length");r.nals.emplace_back(n);bit.read(reinterpret_cast<char*>(r.nals.back().data()),n);need(bit.gcount()==n,"example nal bytes");}
 for(int i=0;i<5;i++){r.rec.emplace_back(6144);raw.read(reinterpret_cast<char*>(r.rec.back().data()),6144);need(raw.gcount()==6144,"example raw frames");}
 char extra;need(!raw.get(extra),"example no stale tail");decode(r);std::puts("JOINT_EXAMPLE_COMPLETE");}
