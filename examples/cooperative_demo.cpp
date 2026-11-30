// A small, self-contained demonstration of rc::cooperative::check/replay.
//
// The client is a local finite object with two lanes that each perform a
// non-atomic read/modify/write of one shared counter:
//
//     lane 0: read cell -> (yield) -> write cell + 1
//     lane 1: read cell -> (yield) -> write cell + 1
//
// The sequential, atomic expectation is that the counter ends at 2.  A lost
// update is possible, so exploration must find a failing interleaving and
// replay must reproduce it exactly.

#include <rapidcheck/cooperative.h>

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <vector>

namespace {

namespace co = rc::cooperative;

class SharedCounter : public co::System {
public:
  explicit SharedCounter(const co::Plan &plan)
      : m_plan(plan), m_position(2, 0), m_phase(2, 0), m_saved(2, 0) {
    if (m_plan.size() != 2) {
      throw std::invalid_argument("demo expects exactly two commands");
    }
    for (std::size_t i = 0; i < m_plan.size(); ++i) {
      if (m_plan[i].lane >= 2) {
        throw std::invalid_argument("demo expects lanes 0 and 1");
      }
    }
  }

  std::size_t lanes() const override { return 2; }

  bool next(std::size_t lane, co::Action &out) override {
    if (lane >= 2) {
      return false;
    }
    const co::Command *command = nullptr;
    for (std::size_t i = 0; i < m_plan.size(); ++i) {
      if (m_plan[i].lane == lane) {
        command = &m_plan[i];
        break;
      }
    }
    if (!command || m_position[lane] != 0) {
      return false;
    }

    out = co::Action();
    out.identity.lane = lane;
    out.identity.command = command->id;
    out.identity.index = m_phase[lane];
    out.reads.push_back(1);
    if (m_phase[lane] == 1) {
      out.writes.push_back(1);
    }
    const int argument = command->argument;
    out.execute = [this, lane, argument]() {
      if (m_phase[lane] == 0) {
        m_saved[lane] = m_value;
        m_phase[lane] = 1;
      } else {
        m_value = m_saved[lane] + argument;
        m_phase[lane] = 0;
        ++m_position[lane];
      }
    };
    return true;
  }

  void finish() override {
    // The two increments should both be visible.
    RC_ASSERT(m_value == 2);
  }

private:
  co::Plan m_plan;
  std::vector<std::size_t> m_position;
  std::vector<std::size_t> m_phase;
  std::vector<int> m_saved;
  int m_value = 0;
};

co::Factory counterFactory() {
  return [](const co::Plan &plan) {
    return std::unique_ptr<co::System>(new SharedCounter(plan));
  };
}

rc::Gen<co::Plan> counterPlanGenerator() {
  return rc::Gen<co::Plan>([](const rc::Random &, int) {
    co::Plan plan;
    co::Command first;
    first.id = 1;
    first.lane = 0;
    first.argument = 1;
    co::Command second;
    second.id = 2;
    second.lane = 1;
    second.argument = 1;
    plan.push_back(first);
    plan.push_back(second);
    return rc::shrinkable::just(plan);
  });
}

int fail() { return 1; }

} // namespace

int cooperative_demo() {
  const rc::Random random(20261201);
  const co::Limits limits = {64, 1000000};

  const co::Result checked =
      co::check(counterPlanGenerator(), random, 10, counterFactory(), limits);
  if (checked.status != co::Status::failure) {
    std::cerr << "demo: expected a lost-update failure, status="
              << static_cast<int>(checked.status) << "\n";
    return fail();
  }
  if (checked.witness.plan.size() != 2) {
    std::cerr << "demo: unexpected shrunk plan size\n";
    return fail();
  }

  const co::ReplayResult replayed =
      co::replay(counterFactory(), checked.witness, limits);
  if (replayed.status != co::ReplayStatus::matched) {
    std::cerr << "demo: replay did not match\n";
    return fail();
  }

  // An atomic client, in which each lane updates the counter in one step, must
  // pass: the two increments are still independent increments.
  class AtomicCounter : public co::System {
  public:
    explicit AtomicCounter(const co::Plan &plan) : m_plan(plan), m_done(2, false) {}
    std::size_t lanes() const override { return 2; }
    bool next(std::size_t lane, co::Action &out) override {
      if (lane >= 2 || m_done[lane]) {
        return false;
      }
      const co::Command *command = nullptr;
      for (std::size_t i = 0; i < m_plan.size(); ++i) {
        if (m_plan[i].lane == lane) {
          command = &m_plan[i];
          break;
        }
      }
      if (!command) {
        return false;
      }
      out = co::Action();
      out.identity.lane = lane;
      out.identity.command = command->id;
      out.identity.index = 0;
      out.reads.push_back(1);
      out.writes.push_back(1);
      const int argument = command->argument;
      out.execute = [this, lane, argument]() {
        m_value += argument;
        m_done[lane] = true;
      };
      return true;
    }
    void finish() override { RC_ASSERT(m_value == 2); }

  private:
    co::Plan m_plan;
    std::vector<bool> m_done;
    int m_value = 0;
  };

  const co::Factory atomic = [](const co::Plan &plan) {
    return std::unique_ptr<co::System>(new AtomicCounter(plan));
  };
  const co::Result atomicResult =
      co::check(counterPlanGenerator(), random, 10, atomic, limits);
  if (atomicResult.status != co::Status::pass) {
    std::cerr << "demo: atomic counter should pass\n";
    return fail();
  }

  std::cout << "cooperative demo: found a lost update in "
            << checked.witness.schedule.size() << " steps and replayed it\n";
  return 0;
}
