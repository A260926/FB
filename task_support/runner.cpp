#include "check.h"
#include <set>
#include <iostream>
int main(){
 std::set<std::string> names;size_t used=0;
 for(auto group:{"filtering","framebuffer","resolve"}){size_t found=0;
  for(size_t i=0;i<task_case_count;++i){auto &c=task_cases[i];if(std::string(c.group)!=group)continue;
   if(!names.insert(c.name).second)throw std::runtime_error("duplicate case");
   size_t before=task_assertions;if(c.run()!=0||task_assertions-before<4)throw std::runtime_error("failed/short case");++found;++used;
  }if(found<2)throw std::runtime_error("missing group");
 }if(used!=task_case_count)throw std::runtime_error("unexpected group");
 std::cout<<"TARGET_OK cases="<<used<<" assertions="<<task_assertions<<"\n";
}
