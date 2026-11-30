#include "task_support/transport.hpp"

#include <exception>
#include <iostream>

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: transport_preview OUTPUT.ppm\n";
    return 2;
  }
  try {
    transport::write_transport_preview(argv[1], 0.0);
  } catch (const std::exception& e) {
    std::cerr << "transport_preview: " << e.what() << "\n";
    return 1;
  }
  std::cout << "TRANSPORT_PREVIEW albedo=0 COMPLETE\n";
  return 0;
}
