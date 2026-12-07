#include "check.hpp"
unsigned task_checks=0;
int main(){
  struct Test{const char*name;void(*run)();};
  const Test tests[]={{"test_schedule",test_schedule},{"test_ownership",test_ownership},{"test_http",test_http}};
  for(auto &test:tests){task_checks=0;test.run();if(task_checks<3)return 3;std::printf("GROUP %s COMPLETE checks=%u\n",test.name,task_checks);}
  std::puts("TARGET_COMPLETE groups=3");return 0;
}
