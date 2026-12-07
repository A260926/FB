#pragma once
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
namespace task {
inline std::map<std::string, int> counts;
inline std::string current;
inline void Check(bool condition, const std::string& message) {
  if (current.empty()) throw std::runtime_error("Check must run in a group");
  ++counts[current];
  if (!condition) throw std::runtime_error(current + ": " + message);
}
inline void Group(const std::string& name, const std::function<void()>& run) {
  current = name;
  run();
  current.clear();
  if (counts[name] == 0) throw std::runtime_error("Empty group: " + name);
}
}
