#include "check.h"
#include <iostream>
int main(){try{for(auto g:{"continuation","events","isolation"}){int n=0;for(auto c:task::cases())if(std::string(c.group)==g){int before=task::assertions;static std::string caseName;caseName=std::string(c.group)+"/"+c.name;task::currentCase=caseName.c_str();c.fn();if(task::assertions==before)throw std::runtime_error("case without checks");++n;}if(n<2)throw std::runtime_error("missing cases");std::cout<<g<<"_OK cases="<<n<<"\n";}std::cout<<"ANIMATION_CHECKPOINT_OK\n";}catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}}
