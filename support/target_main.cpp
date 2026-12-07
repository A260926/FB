#include <iostream>
#include "support/check.hpp"
void RunUnicodeParagraphChecks();
int main() {
  try {
    RunUnicodeParagraphChecks();
    for (const char* group : {"rules", "layout", "reflow", "compatibility"}) {
      if (task::counts[group] == 0) throw std::runtime_error(std::string("Missing group: ") + group);
      std::cout << "GROUP " << group << " checks=" << task::counts[group] << '\n';
    }
    std::cout << "CHECK_TARGET_OK\n";
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
