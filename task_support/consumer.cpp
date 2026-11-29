#include "task_support/fixture.h"
#include "mutators/grammar/linked_ids.h"
#include <fstream>
#include <iostream>
int RunLinkedExample(const char*);
#define REQUIRE(x) do { if(!(x)){std::cerr<<"consumer failure line "<<__LINE__<<"\n";return 1;} }while(0)
int main(int argc,char**argv){
 REQUIRE(argc==2);Grammar g;g.SetLinkedIDs(true);REQUIRE(g.Read("fixtures/linked.grammar"));
 Sample linked=make_sample(g,{0,0});Sample loose=make_sample(g,{1,0,0});Sample donor=make_sample(g,{0,1});std::string error;
 REQUIRE(text(g,linked)=="a|a" && text(g,loose)=="a|a" && text(g,donor)=="b|b");
 REQUIRE(ValidateLinkedSample(g,linked,&error));
 REQUIRE(LinkedSplice(g,&linked,{2},donor,{0},&error));REQUIRE(text(g,linked)=="b|b");
 REQUIRE(LinkedSplice(g,&loose,{2},donor,{0},&error));REQUIRE(text(g,loose)=="a|b");
 REQUIRE(ValidateLinkedSample(g,linked,&error) && ValidateLinkedSample(g,loose,&error));
 std::string original(donor.bytes,donor.size);REQUIRE(!LinkedSplice(g,&linked,{999},donor,{0},&error));REQUIRE(!error.empty());REQUIRE(text(g,linked)=="b|b" && std::string(donor.bytes,donor.size)==original);
 GrammarMutator m(&g,1.1);std::unique_ptr<MutatorSampleContext> ctx(m.CreateSampleContext(&linked));m.InitRound(&linked,ctx.get());ScriptPRNG rng({});std::vector<Sample*> corpus;int changed=0;
 for(int i=0;i<128;i++){Sample out=linked;if(m.Mutate(&out,&rng,corpus)){REQUIRE(ValidateLinkedSample(g,out,&error));if(text(g,out)!="b|b")changed++;}}
 REQUIRE(changed>0);REQUIRE(RunLinkedExample(argv[1])==0);
 Sample before,after;REQUIRE(before.Load((std::string(argv[1])+"/before.sample").c_str()));REQUIRE(after.Load((std::string(argv[1])+"/after.sample").c_str()));
 std::ifstream f(std::string(argv[1])+"/after.txt",std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(f)),std::istreambuf_iterator<char>());
 REQUIRE(text(g,before)=="a|a" && text(g,after)=="b|b" && delivered(after)=="b|b" && bytes=="b|b");
 std::cout<<"LINKED_PRODUCTION_COMPLETE random=128 changed="<<changed<<" example=b|b\n";
}
