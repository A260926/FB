#pragma once
// Public ABI only. Implement the two non-inline entry points in src/Cooperative.cpp.
#include <rapidcheck.h>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
namespace rc { namespace cooperative {
struct Command { std::uint64_t id; std::size_t lane; int argument; };
typedef std::vector<Command> Plan;
struct Step { std::size_t lane; std::uint64_t command; std::size_t index; };
struct Action {
  Step identity;
  std::vector<std::uint64_t> reads, writes;
  std::function<void()> execute;
};
class System {
public:
  virtual ~System() {}
  virtual std::size_t lanes() const = 0;
  virtual bool next(std::size_t lane, Action &out) = 0;
  virtual void finish() = 0;
};
typedef std::function<std::unique_ptr<System>(const Plan &)> Factory;
struct Limits { std::size_t maxPrefix; std::uint64_t maxActions; };
enum class Status { pass, failure, incomplete, error };
struct Witness {
  Plan plan;
  rc::Random random;
  int size;
  std::vector<std::size_t> shrinkPath;
  std::vector<Step> schedule;
  // 0-based throwing action; schedule.size() denotes a throwing finish().
  std::size_t failurePosition;
};
struct Result {
  Status status;
  Witness witness;
  std::uint64_t actions;
  std::uint64_t completedExecutions;
  std::string diagnostic;
};
enum class ReplayStatus { matched, mismatch, incomplete, error };
struct ReplayResult {
  ReplayStatus status;
  std::uint64_t actions;
  std::string diagnostic;
};
Result check(const rc::Gen<Plan> &, const rc::Random &, int size,
             const Factory &, const Limits &);
ReplayResult replay(const Factory &, const Witness &, const Limits &);
} }
