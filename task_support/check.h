#pragma once
#include <stdexcept>
#include <string>
#include <cstddef>
inline size_t task_assertions=0;
#define TASK_CHECK(expr) do{++task_assertions;if(!(expr))throw std::runtime_error(std::string("check failed: ")+ #expr);}while(0)
struct TaskCase {const char* group;const char* name;int (*run)();};
extern TaskCase task_cases[];
extern size_t task_case_count;
