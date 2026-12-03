#pragma once
#include <stdexcept>
#include <string>
#include <vector>
namespace task {struct Case{const char* group;const char* name;void(*fn)();};inline std::vector<Case>& cases(){static std::vector<Case> c;return c;}inline int assertions=0;inline const char* currentCase="";struct Reg{Reg(const char*g,const char*n,void(*f)()){cases().push_back({g,n,f});}};}
#define TASK_CHECK(x) do{++task::assertions;if(!(x))throw std::runtime_error(std::string(task::currentCase)+": "+#x);}while(0)
#define TASK_CASE(g,n) static void g##_##n();static task::Reg reg_##g##_##n(#g,#n,g##_##n);static void g##_##n()
