#include <iostream>
// examples/cooperative_demo.cpp supplies this entry, not main().
int cooperative_demo();
int main() {
  const int result=cooperative_demo();
  if(result) return result;
  std::cout<<"COOPERATIVE_EXAMPLE_RETURNED\n";
}
