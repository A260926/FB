#include "check.h"

#include <rapidcheck/cooperative.h>
#include <rapidcheck/Assertions.h>
#include <rapidcheck/detail/Results.h>
#include <rapidcheck/shrinkable/Operations.h>
#include <rapidcheck/seq/Create.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

namespace co = rc::cooperative;

namespace {

// ---------------------------------------------------------------------------
// Shared helpers

bool samePlan(const co::Plan &lhs, const co::Plan &rhs) {
  if (lhs.size() != rhs.size()) {
    return false;
  }
  for (std::size_t i = 0; i < lhs.size(); ++i) {
    if (lhs[i].id != rhs[i].id || lhs[i].lane != rhs[i].lane ||
        lhs[i].argument != rhs[i].argument) {
      return false;
    }
  }
  return true;
}

bool sameStep(const co::Step &lhs, const co::Step &rhs) {
  return lhs.lane == rhs.lane && lhs.command == rhs.command &&
         lhs.index == rhs.index;
}

std::size_t activeLanes(const co::Plan &plan) {
  std::set<std::size_t> lanes;
  for (std::size_t i = 0; i < plan.size(); ++i) {
    lanes.insert(plan[i].lane);
  }
  return lanes.size();
}

rc::Gen<co::Plan> constantGen(const co::Plan &plan) {
  return rc::Gen<co::Plan>(
      [plan](const rc::Random &, int) { return rc::shrinkable::just(plan); });
}

// ---------------------------------------------------------------------------
// A finite counter client.  Split commands are a non-atomic read/modify/write:
// step 0 reads the shared cell into a per-lane save slot, step 1 writes
// save + argument.  Atomic commands do a single read/write step.  ReadOnly
// commands only read.  Throw commands raise an ordinary exception.

class TestCounter : public co::System {
public:
  enum Kind { Split, Atomic, ReadOnly, Throw };
  enum Check { CheckExpected, CheckTarget, CheckNone };
  enum Res { ResUnified, ResPerLane, ResPerCommand };

  TestCounter(const co::Plan &plan, Kind kind, Check check, int target, Res res)
      : m_plan(plan),
        m_kind(kind),
        m_check(check),
        m_target(target),
        m_res(res),
        m_lanes(2),
        m_position(4, 0),
        m_phase(4, 0),
        m_saved(4, 0),
        m_value(0),
        m_expected(0) {
    for (std::size_t i = 0; i < m_plan.size(); ++i) {
      if (m_plan[i].lane > 3) {
        throw std::invalid_argument("bad lane");
      }
      if (m_plan[i].lane + 1 > m_lanes) {
        m_lanes = m_plan[i].lane + 1;
      }
      m_expected += m_plan[i].argument;
    }
  }

  std::size_t lanes() const override { return m_lanes; }

  bool next(std::size_t lane, co::Action &out) override {
    if (lane >= m_lanes) {
      return false;
    }
    const co::Command *command = nullptr;
    std::size_t seen = 0;
    for (std::size_t i = 0; i < m_plan.size(); ++i) {
      if (m_plan[i].lane != lane) {
        continue;
      }
      if (seen == m_position[lane]) {
        command = &m_plan[i];
        break;
      }
      ++seen;
    }
    if (!command) {
      return false;
    }

    const std::uint64_t id = command->id;
    const int argument = command->argument;
    const std::uint64_t resource = this->resource(lane, id);
    out = co::Action();

    if (m_kind == ReadOnly) {
      out.identity.lane = lane;
      out.identity.command = id;
      out.identity.index = 0;
      out.reads.push_back(resource);
      out.execute = [this, lane, id]() {
        m_order.push_back(std::make_pair(lane, id));
        ++m_position[lane];
      };
      return true;
    }

    if (m_kind == Atomic || m_kind == Throw) {
      out.identity.lane = lane;
      out.identity.command = id;
      out.identity.index = 0;
      out.reads.push_back(resource);
      out.writes.push_back(resource);
      out.execute = [this, lane, id, argument]() {
        if (m_kind == Throw) {
          throw std::runtime_error("counter runtime error");
        }
        m_order.push_back(std::make_pair(lane, id));
        m_value += argument;
        ++m_position[lane];
      };
      return true;
    }

    // Split: two steps per command.
    const std::size_t phase = m_phase[lane];
    out.identity.lane = lane;
    out.identity.command = id;
    out.identity.index = phase;
    out.reads.push_back(resource);
    if (phase == 1) {
      out.writes.push_back(resource);
    }
    out.execute = [this, lane, id, argument, phase]() {
      if (phase == 0) {
        m_saved[lane] = m_value;
        m_phase[lane] = 1;
      } else {
        m_order.push_back(std::make_pair(lane, id));
        m_value = m_saved[lane] + argument;
        m_phase[lane] = 0;
        ++m_position[lane];
      }
    };
    return true;
  }

  void finish() override {
    RC_ASSERT(orderMatchesPlan());
    if (m_check == CheckExpected) {
      RC_ASSERT(m_value == m_expected);
    } else if (m_check == CheckTarget) {
      RC_ASSERT(m_value != m_target);
    }
  }

  int terminal() const { return m_value; }

private:
  std::uint64_t resource(std::size_t lane, std::uint64_t id) const {
    switch (m_res) {
    case ResPerLane:
      return 10 + lane;
    case ResPerCommand:
      return 100 + id;
    default:
      return 1;
    }
  }

  bool orderMatchesPlan() const {
    for (std::size_t lane = 0; lane < m_lanes; ++lane) {
      std::size_t index = 0;
      for (std::size_t i = 0; i < m_order.size(); ++i) {
        if (m_order[i].first != lane) {
          continue;
        }
        const std::uint64_t expected = laneCommand(lane, index);
        if (expected == 0 || m_order[i].second != expected) {
          return false;
        }
        ++index;
      }
      if (index != laneCommandCount(lane)) {
        return false;
      }
    }
    return true;
  }

  std::uint64_t laneCommand(std::size_t lane, std::size_t index) const {
    std::size_t seen = 0;
    for (std::size_t i = 0; i < m_plan.size(); ++i) {
      if (m_plan[i].lane != lane) {
        continue;
      }
      if (seen == index) {
        return m_plan[i].id;
      }
      ++seen;
    }
    return 0;
  }

  std::size_t laneCommandCount(std::size_t lane) const {
    std::size_t count = 0;
    for (std::size_t i = 0; i < m_plan.size(); ++i) {
      if (m_plan[i].lane == lane) {
        ++count;
      }
    }
    return count;
  }

  co::Plan m_plan;
  Kind m_kind;
  Check m_check;
  int m_target;
  Res m_res;
  std::size_t m_lanes;
  std::vector<std::size_t> m_position;
  std::vector<std::size_t> m_phase;
  std::vector<int> m_saved;
  int m_value;
  int m_expected;
  std::vector<std::pair<std::size_t, std::uint64_t> > m_order;
};

co::Factory counterFactory(TestCounter::Kind kind,
                           TestCounter::Check check,
                           int target,
                           TestCounter::Res res) {
  return [kind, check, target, res](const co::Plan &plan) {
    return std::unique_ptr<co::System>(
        new TestCounter(plan, kind, check, target, res));
  };
}

// ---------------------------------------------------------------------------
// A client whose next action and footprint change after another lane runs.
//
// lane 0 (command A): step 0 sets `mode`, step 1 reads x, step 2 writes x+1.
// lane 1 (command B): while mode == 0 it is a single atomic `y += 1` action
// that only reads `mode` and writes `y`.  Once mode == 1 it becomes a two step
// non-atomic `x += 1` (read x, then write x), reading `mode` and `x`.
//
// The lost update (x == 1, y == 0) is reachable only when the scheduler sees
// B's *post-branch* footprint; a scheduler that caches the first footprint of
// B would consider it independent of A's x write and miss the interleaving.

const std::uint64_t kMode = 1000;
const std::uint64_t kX = 1001;
const std::uint64_t kY = 1002;

class DynamicSystem : public co::System {
public:
  DynamicSystem(const co::Plan &plan, int targetX, int targetY)
      : m_plan(plan),
        m_lanes(2),
        m_phase(0),
        m_mode(0),
        m_x(0),
        m_y(0),
        m_saved0(0),
        m_saved1(0),
        m_bStep(0),
        m_bDone(false),
        m_targetX(targetX),
        m_targetY(targetY) {
    for (std::size_t i = 0; i < m_plan.size(); ++i) {
      if (m_plan[i].lane >= 2) {
        throw std::invalid_argument("dynamic lane");
      }
    }
  }

  std::size_t lanes() const override { return m_lanes; }

  bool next(std::size_t lane, co::Action &out) override {
    if (lane == 0) {
      return nextLane0(out);
    }
    if (lane == 1) {
      return nextLane1(out);
    }
    return false;
  }

  void finish() override { RC_ASSERT(!(m_x == m_targetX && m_y == m_targetY)); }

  int terminal() const { return m_x * 1000 + m_y; }

private:
  const co::Command *command(std::size_t lane) const {
    for (std::size_t i = 0; i < m_plan.size(); ++i) {
      if (m_plan[i].lane == lane) {
        return &m_plan[i];
      }
    }
    return nullptr;
  }

  bool nextLane0(co::Action &out) {
    const co::Command *a = command(0);
    if (!a || m_phase >= 3) {
      return false;
    }
    out = co::Action();
    out.identity.lane = 0;
    out.identity.command = a->id;
    out.identity.index = m_phase;
    if (m_phase == 0) {
      out.writes.push_back(kMode);
      out.execute = [this]() { m_mode = 1; m_phase = 1; };
    } else if (m_phase == 1) {
      out.reads.push_back(kX);
      out.execute = [this]() { m_saved0 = m_x; m_phase = 2; };
    } else {
      out.reads.push_back(kX);
      out.writes.push_back(kX);
      out.execute = [this]() { m_x = m_saved0 + 1; m_phase = 3; };
    }
    return true;
  }

  bool nextLane1(co::Action &out) {
    const co::Command *b = command(1);
    if (!b || m_bDone) {
      return false;
    }
    out = co::Action();
    out.identity.lane = 1;
    out.identity.command = b->id;
    if (m_mode == 0) {
      if (m_bStep != 0) {
        return false;
      }
      out.identity.index = 0;
      out.reads.push_back(kMode);
      out.writes.push_back(kY);
      out.execute = [this]() {
        ++m_y;
        m_bStep = 2;
        m_bDone = true;
      };
      return true;
    }
    if (m_bStep == 0) {
      out.identity.index = 0;
      out.reads.push_back(kMode);
      out.reads.push_back(kX);
      out.execute = [this]() { m_saved1 = m_x; m_bStep = 1; };
      return true;
    }
    if (m_bStep == 1) {
      out.identity.index = 1;
      out.reads.push_back(kX);
      out.writes.push_back(kX);
      out.execute = [this]() {
        m_x = m_saved1 + 1;
        m_bStep = 2;
        m_bDone = true;
      };
      return true;
    }
    return false;
  }

  co::Plan m_plan;
  std::size_t m_lanes;
  std::size_t m_phase;
  int m_mode;
  int m_x;
  int m_y;
  int m_saved0;
  int m_saved1;
  std::size_t m_bStep;
  bool m_bDone;
  int m_targetX;
  int m_targetY;
};

co::Factory dynamicFactory(int targetX, int targetY) {
  return [targetX, targetY](const co::Plan &plan) {
    return std::unique_ptr<co::System>(new DynamicSystem(plan, targetX, targetY));
  };
}

// ---------------------------------------------------------------------------
// A client whose action itself fails a RapidCheck assertion.  lane 0's single
// step sets `flag`; lane 1's single step asserts that `flag` is still 0.  The
// assertion fails only in the interleaving where lane 1 runs after lane 0.

class ActionAssertSystem : public co::System {
public:
  explicit ActionAssertSystem(const co::Plan &plan, bool fail)
      : m_plan(plan), m_flag(0), m_pos(2, 0), m_fail(fail) {}

  std::size_t lanes() const override { return 2; }

  bool next(std::size_t lane, co::Action &out) override {
    if (lane >= 2) {
      return false;
    }
    const co::Command *c = command(lane);
    if (!c || m_pos[lane] != 0) {
      return false;
    }
    out = co::Action();
    out.identity.lane = lane;
    out.identity.command = c->id;
    out.identity.index = 0;
    out.reads.push_back(1);
    out.writes.push_back(1);
    if (lane == 0) {
      out.execute = [this]() { m_flag = 1; ++m_pos[0]; };
    } else {
      out.execute = [this]() {
        if (m_fail) {
          RC_ASSERT(m_flag == 0);
        }
        ++m_pos[1];
      };
    }
    return true;
  }

  void finish() override {}

private:
  const co::Command *command(std::size_t lane) const {
    for (std::size_t i = 0; i < m_plan.size(); ++i) {
      if (m_plan[i].lane == lane) {
        return &m_plan[i];
      }
    }
    return nullptr;
  }

  co::Plan m_plan;
  int m_flag;
  std::vector<std::size_t> m_pos;
  bool m_fail;
};

co::Factory actionAssertFactory(bool fail) {
  return [fail](const co::Plan &plan) {
    return std::unique_ptr<co::System>(new ActionAssertSystem(plan, fail));
  };
}

// ---------------------------------------------------------------------------
// Exhaustive (non-reducing) oracle: enumerates every interleaving of a plan,
// collecting terminal values and whether any terminal triggers finish().

struct OracleReport {
  OracleReport() : anyFailure(false) {}
  std::set<int> finals;
  bool anyFailure;
};

int terminalOf(const co::System &system) {
  if (const TestCounter *counter = dynamic_cast<const TestCounter *>(&system)) {
    return counter->terminal();
  }
  if (const DynamicSystem *dynamic = dynamic_cast<const DynamicSystem *>(&system)) {
    return dynamic->terminal();
  }
  return 0;
}

void oracleRec(const co::Plan &plan,
               const co::Factory &factory,
               const std::vector<co::Step> &prefix,
               OracleReport &report) {
  std::unique_ptr<co::System> system = factory(plan);
  for (std::size_t i = 0; i < prefix.size(); ++i) {
    co::Action action;
    if (!system->next(prefix[i].lane, action)) {
      return;
    }
    if (!sameStep(action.identity, prefix[i])) {
      return;
    }
    try {
      action.execute();
    } catch (...) {
      report.anyFailure = true;
      return;
    }
  }

  std::vector<co::Step> enabled;
  for (std::size_t lane = 0; lane < system->lanes(); ++lane) {
    co::Action action;
    if (system->next(lane, action)) {
      enabled.push_back(action.identity);
    }
  }

  if (enabled.empty()) {
    report.finals.insert(terminalOf(*system));
    try {
      system->finish();
    } catch (...) {
      report.anyFailure = true;
    }
    return;
  }

  for (std::size_t i = 0; i < enabled.size(); ++i) {
    std::vector<co::Step> next = prefix;
    next.push_back(enabled[i]);
    oracleRec(plan, factory, next, report);
  }
}

OracleReport oracle(const co::Plan &plan, const co::Factory &factory) {
  OracleReport report;
  oracleRec(plan, factory, std::vector<co::Step>(), report);
  return report;
}

// ---------------------------------------------------------------------------
// Limit presets

const co::Limits kGenerous = {64, 1000000};
const rc::Random kRandom(4242);

co::Result runCheck(const rc::Gen<co::Plan> &gen,
                    const co::Factory &factory,
                    const co::Limits &limits) {
  return co::check(gen, kRandom, 10, factory, limits);
}

// ---------------------------------------------------------------------------
// Random plan generation with a native shrink tree that removes commands and
// reduces arguments.

rc::Seq<co::Plan> shrinkCounterPlan(co::Plan plan) {
  std::vector<co::Plan> candidates;
  if (plan.size() > 1) {
    for (std::size_t i = 0; i < plan.size(); ++i) {
      co::Plan next = plan;
      next.erase(next.begin() + static_cast<std::ptrdiff_t>(i));
      candidates.push_back(next);
    }
  }
  for (std::size_t i = 0; i < plan.size(); ++i) {
    if (plan[i].argument > 0) {
      co::Plan next = plan;
      next[i].argument -= 1;
      candidates.push_back(next);
    }
  }
  return rc::seq::fromContainer(std::move(candidates));
}

rc::Gen<co::Plan> randomCounterPlan() {
  return rc::Gen<co::Plan>([](const rc::Random &source, int) {
    rc::Random random = source;
    const unsigned laneCount = 2u + static_cast<unsigned>(random.next() % 2u);
    co::Plan plan;
    std::uint64_t id = 1;
    for (unsigned lane = 0; lane < laneCount; ++lane) {
      const unsigned commands = 2u; // enough for deletion shrinking
      for (unsigned i = 0; i < commands; ++i) {
        const int argument = 1 + static_cast<int>(random.next() % 3u);
        co::Command command;
        command.id = id++;
        command.lane = lane;
        command.argument = argument;
        plan.push_back(command);
      }
    }
    return rc::shrinkable::shrinkRecur(co::Plan(plan), &shrinkCounterPlan);
  });
}

} // namespace

// ===========================================================================
// Exploration

static int caseLostUpdateRandom() {
  const co::Result result =
      runCheck(randomCounterPlan(), counterFactory(TestCounter::Split,
                                                   TestCounter::CheckExpected, 0,
                                                   TestCounter::ResUnified),
               kGenerous);

  TASK_CHECK(result.status == co::Status::failure);
  TASK_CHECK(result.witness.plan.size() >= 2);
  TASK_CHECK(activeLanes(result.witness.plan) >= 2);
  TASK_CHECK(!result.witness.shrinkPath.empty());
  TASK_CHECK(result.actions > 0);
  TASK_CHECK(result.actions <= kGenerous.maxActions);

  const co::ReplayResult replay = co::replay(
      counterFactory(TestCounter::Split, TestCounter::CheckExpected, 0,
                     TestCounter::ResUnified),
      result.witness, kGenerous);
  TASK_CHECK(replay.status == co::ReplayStatus::matched);
  return 0;
}

static int caseAtomicControl() {
  const co::Plan plan = {{1, 0, 1}, {2, 1, 1}};
  const co::Result result =
      runCheck(constantGen(plan), counterFactory(TestCounter::Atomic,
                                                 TestCounter::CheckExpected, 0,
                                                 TestCounter::ResUnified),
               kGenerous);
  TASK_CHECK(result.status == co::Status::pass);
  TASK_CHECK(result.completedExecutions == 2);
  TASK_CHECK(result.actions > 0);
  return 0;
}

static int caseIndependentOneClass() {
  const co::Plan plan = {{1, 0, 3}, {2, 1, 4}};
  const co::Result result =
      runCheck(constantGen(plan), counterFactory(TestCounter::Atomic,
                                                 TestCounter::CheckExpected, 0,
                                                 TestCounter::ResPerLane),
               kGenerous);
  TASK_CHECK(result.status == co::Status::pass);
  TASK_CHECK(result.completedExecutions == 1);
  return 0;
}

static int casePureReadsCommute() {
  const co::Plan plan = {{1, 0, 1}, {2, 1, 1}};
  // Pure reads on the same resource commute: one equivalence class only.  The
  // counter value is irrelevant here, so only the per-lane order is asserted.
  const co::Result result =
      runCheck(constantGen(plan), counterFactory(TestCounter::ReadOnly,
                                                 TestCounter::CheckNone, 0,
                                                 TestCounter::ResUnified),
               kGenerous);
  TASK_CHECK(result.status == co::Status::pass);
  TASK_CHECK(result.completedExecutions == 1);
  return 0;
}

static int caseSameLaneOrderKept() {
  // Two commands in lane 0 with disjoint resources plus one lane 1 command.
  // Same lane order must be kept even though the resources do not conflict;
  // the client's finish() validates the per-lane execution order.
  const co::Plan plan = {{1, 0, 1}, {2, 0, 2}, {3, 1, 3}};
  const co::Result result =
      runCheck(constantGen(plan), counterFactory(TestCounter::Atomic,
                                                 TestCounter::CheckExpected, 0,
                                                 TestCounter::ResPerCommand),
               kGenerous);
  TASK_CHECK(result.status == co::Status::pass);
  TASK_CHECK(result.completedExecutions == 1);
  return 0;
}

static int caseDynamicFootprint() {
  const co::Plan plan = {{1, 0, 1}, {2, 1, 1}};
  // Target (x == 1, y == 0) is only reachable through the lost update that
  // requires B's post-branch footprint.
  const co::Result result =
      runCheck(constantGen(plan), dynamicFactory(1, 0), kGenerous);
  TASK_CHECK(result.status == co::Status::failure);
  TASK_CHECK(!result.witness.schedule.empty());
  TASK_CHECK(result.witness.failurePosition == result.witness.schedule.size());

  const co::ReplayResult replay =
      co::replay(dynamicFactory(1, 0), result.witness, kGenerous);
  TASK_CHECK(replay.status == co::ReplayStatus::matched);

  // The same system with a target that is not reachable must pass.
  const co::Result none =
      runCheck(constantGen(plan), dynamicFactory(9, 9), kGenerous);
  TASK_CHECK(none.status == co::Status::pass);
  return 0;
}

static int caseExhaustiveSplitOracle() {
  const co::Plan plan = {{1, 0, 1}, {2, 1, 1}};
  const co::Factory expected = counterFactory(
      TestCounter::Split, TestCounter::CheckExpected, 0, TestCounter::ResUnified);
  const OracleReport report = oracle(plan, expected);

  TASK_CHECK(report.finals.count(1) == 1);
  TASK_CHECK(report.finals.count(2) == 1);
  TASK_CHECK(report.anyFailure);

  // For every possible target in a small range, a target-selecting client
  // must fail exactly when the terminal value is reachable at all.
  for (int target = 0; target <= 3; ++target) {
    const bool reachable = report.finals.count(target) == 1;
    const co::Result result = runCheck(
        constantGen(plan),
        counterFactory(TestCounter::Split, TestCounter::CheckTarget, target,
                       TestCounter::ResUnified),
        kGenerous);
    TASK_CHECK((result.status == co::Status::failure) == reachable);
    if (!reachable) {
      TASK_CHECK(result.status == co::Status::pass);
    }
  }
  return 0;
}

static int caseExhaustiveAtomicOracle() {
  const co::Plan plan = {{1, 0, 1}, {2, 1, 2}};
  const co::Factory factory = counterFactory(
      TestCounter::Atomic, TestCounter::CheckExpected, 0, TestCounter::ResUnified);
  const OracleReport report = oracle(plan, factory);

  TASK_CHECK(report.finals.size() == 1);
  TASK_CHECK(report.finals.count(3) == 1);
  TASK_CHECK(!report.anyFailure);

  for (int target = 0; target <= 4; ++target) {
    const bool reachable = report.finals.count(target) == 1;
    const co::Result result = runCheck(
        constantGen(plan),
        counterFactory(TestCounter::Atomic, TestCounter::CheckTarget, target,
                       TestCounter::ResUnified),
        kGenerous);
    TASK_CHECK((result.status == co::Status::failure) == reachable);
  }
  return 0;
}

static int caseExhaustiveDynamicOracle() {
  const co::Plan plan = {{1, 0, 1}, {2, 1, 1}};
  const co::Factory factory = dynamicFactory(1, 0);
  const OracleReport report = oracle(plan, factory);

  TASK_CHECK(report.finals.count(1000) == 1); // x=1,y=0 lost update (dynamic)
  TASK_CHECK(report.finals.count(1001) == 1); // x=1,y=1 mode 0 branch
  TASK_CHECK(report.finals.count(2000) == 1); // x=2,y=0 sequential

  const int targets[] = {0, 1000, 1001, 2000, 999};
  for (std::size_t i = 0; i < sizeof(targets) / sizeof(targets[0]); ++i) {
    const int terminal = targets[i];
    const int x = terminal / 1000;
    const int y = terminal % 1000;
    const bool reachable = report.finals.count(terminal) == 1;
    const co::Result result =
        runCheck(constantGen(plan), dynamicFactory(x, y), kGenerous);
    TASK_CHECK((result.status == co::Status::failure) == reachable);
  }
  return 0;
}

static int caseIncompleteBudget() {
  const co::Plan plan = {{1, 0, 1}, {2, 1, 1}};
  const co::Result result = runCheck(
      constantGen(plan),
      counterFactory(TestCounter::Split, TestCounter::CheckExpected, 0,
                     TestCounter::ResUnified),
      co::Limits{64, 1});
  TASK_CHECK(result.status == co::Status::incomplete);
  TASK_CHECK(result.status != co::Status::pass);
  TASK_CHECK(result.actions == 1);

  const co::Result zero = runCheck(
      constantGen(plan),
      counterFactory(TestCounter::Split, TestCounter::CheckExpected, 0,
                     TestCounter::ResUnified),
      co::Limits{64, 0});
  TASK_CHECK(zero.status == co::Status::incomplete);
  TASK_CHECK(zero.actions == 0);
  return 0;
}

static int caseIncompletePrefix() {
  const co::Plan plan = {{1, 0, 1}, {2, 1, 1}};
  const co::Result result = runCheck(
      constantGen(plan),
      counterFactory(TestCounter::Split, TestCounter::CheckExpected, 0,
                     TestCounter::ResUnified),
      co::Limits{2, 1000000});
  TASK_CHECK(result.status == co::Status::incomplete);
  TASK_CHECK(result.status != co::Status::failure);
  TASK_CHECK(!result.witness.schedule.empty());
  TASK_CHECK(result.witness.schedule.size() <= 2);
  return 0;
}

static int caseRuntimeError() {
  const co::Plan plan = {{1, 0, 1}, {2, 1, 1}};
  const co::Result result = runCheck(
      constantGen(plan),
      counterFactory(TestCounter::Throw, TestCounter::CheckNone, 0,
                     TestCounter::ResUnified),
      kGenerous);
  TASK_CHECK(result.status == co::Status::error);
  TASK_CHECK(result.witness.schedule.empty());
  return 0;
}

static int caseSiblingIsolation() {
  // A passing atomic plan must not be affected by a previous failing run and
  // must produce byte-identical results every time it is rebuilt.
  const co::Plan plan = {{1, 0, 1}, {2, 1, 1}};
  const co::Factory atomic = counterFactory(
      TestCounter::Atomic, TestCounter::CheckExpected, 0, TestCounter::ResUnified);

  const co::Result first = runCheck(constantGen(plan), atomic, kGenerous);
  const co::Result second = runCheck(constantGen(plan), atomic, kGenerous);
  TASK_CHECK(first.status == co::Status::pass);
  TASK_CHECK(second.status == co::Status::pass);
  TASK_CHECK(first.completedExecutions == second.completedExecutions);
  TASK_CHECK(first.actions == second.actions);

  // A failing split run must also be deterministic and independent per branch.
  const co::Factory split = counterFactory(
      TestCounter::Split, TestCounter::CheckExpected, 0, TestCounter::ResUnified);
  const co::Result failA = runCheck(constantGen(plan), split, kGenerous);
  const co::Result failB = runCheck(constantGen(plan), split, kGenerous);
  TASK_CHECK(failA.status == co::Status::failure);
  TASK_CHECK(failB.status == co::Status::failure);
  TASK_CHECK(samePlan(failA.witness.plan, failB.witness.plan));
  TASK_CHECK(failA.witness.schedule.size() == failB.witness.schedule.size());
  for (std::size_t i = 0; i < failA.witness.schedule.size(); ++i) {
    TASK_CHECK(sameStep(failA.witness.schedule[i], failB.witness.schedule[i]));
  }
  return 0;
}

static int caseFourLanes() {
  const co::Plan plan = {{1, 0, 1}, {2, 1, 1}, {3, 2, 1}, {4, 3, 1}};
  const co::Result result =
      runCheck(constantGen(plan), counterFactory(TestCounter::Atomic,
                                                 TestCounter::CheckExpected, 0,
                                                 TestCounter::ResPerLane),
               kGenerous);
  TASK_CHECK(result.status == co::Status::pass);
  TASK_CHECK(result.completedExecutions == 1);
  return 0;
}

static int caseEmptyPlanCompletes() {
  // An empty plan still builds a system and calls finish(); for this client
  // the expected total is 0, so it passes with one completed execution.
  const co::Result result =
      runCheck(constantGen(co::Plan()),
               counterFactory(TestCounter::Atomic, TestCounter::CheckExpected, 0,
                              TestCounter::ResUnified),
               kGenerous);
  TASK_CHECK(result.status == co::Status::pass);
  TASK_CHECK(result.completedExecutions == 1);
  TASK_CHECK(result.actions == 0);
  return 0;
}

static int caseFactoryNull() {
  const co::Plan plan = {{1, 0, 1}};
  const co::Factory nullFactory = [](const co::Plan &)
      -> std::unique_ptr<co::System> { return std::unique_ptr<co::System>(); };
  TASK_CHECK(runCheck(constantGen(plan), nullFactory, kGenerous).status ==
             co::Status::error);
  return 0;
}

static int caseLaneCountOutOfRange() {
  class OneLane : public co::System {
  public:
    std::size_t lanes() const override { return 1; }
    bool next(std::size_t, co::Action &) override { return false; }
    void finish() override {}
  };
  const co::Plan plan = {{1, 0, 1}};
  const co::Factory factory = [](const co::Plan &) {
    return std::unique_ptr<co::System>(new OneLane());
  };
  TASK_CHECK(runCheck(constantGen(plan), factory, kGenerous).status ==
             co::Status::error);
  return 0;
}

// ===========================================================================
// Reduction

static int caseIrrelevantCommandShrunk() {
  const co::Plan full = {{1, 0, 1}, {2, 1, 1}, {99, 2, 1}};
  const co::Plan minimal = {{1, 0, 1}, {2, 1, 1}};
  auto child = rc::shrinkable::just(minimal);
  auto root = rc::shrinkable::just<co::Plan>(full, rc::seq::just(child));
  const rc::Gen<co::Plan> gen(
      [root](const rc::Random &, int) { return root; });

  const co::Result result = runCheck(
      gen,
      counterFactory(TestCounter::Split, TestCounter::CheckExpected, 0,
                     TestCounter::ResUnified),
      kGenerous);
  TASK_CHECK(result.status == co::Status::failure);
  TASK_CHECK(samePlan(result.witness.plan, minimal));
  TASK_CHECK(result.witness.shrinkPath == std::vector<std::size_t>(1, 0));
  TASK_CHECK(result.witness.failurePosition == result.witness.schedule.size());
  return 0;
}

static int caseRerunAfterShrink() {
  // The root plan has three split commands (six steps); the shrunk plan has
  // two (four steps).  The witness schedule must be re-explored for the new
  // plan: four steps, none of which reference the removed command.
  const co::Plan full = {{1, 0, 1}, {2, 1, 1}, {99, 2, 1}};
  const co::Plan minimal = {{1, 0, 1}, {2, 1, 1}};
  auto child = rc::shrinkable::just(minimal);
  auto root = rc::shrinkable::just<co::Plan>(full, rc::seq::just(child));
  const rc::Gen<co::Plan> gen(
      [root](const rc::Random &, int) { return root; });

  const co::Result result = runCheck(
      gen,
      counterFactory(TestCounter::Split, TestCounter::CheckExpected, 0,
                     TestCounter::ResUnified),
      kGenerous);
  TASK_CHECK(result.status == co::Status::failure);
  TASK_CHECK(result.witness.schedule.size() == 4);
  for (std::size_t i = 0; i < result.witness.schedule.size(); ++i) {
    TASK_CHECK(result.witness.schedule[i].command != 99);
  }
  TASK_CHECK(co::replay(counterFactory(TestCounter::Split,
                                       TestCounter::CheckExpected, 0,
                                       TestCounter::ResUnified),
                        result.witness, kGenerous)
                 .status == co::ReplayStatus::matched);
  return 0;
}

static int caseBudgetExhaustedNotPass() {
  const co::Plan plan = {{1, 0, 1}, {2, 1, 1}};
  // The plan needs four actions to reach finish; three cannot complete.
  const co::Result result = runCheck(
      constantGen(plan),
      counterFactory(TestCounter::Split, TestCounter::CheckExpected, 0,
                     TestCounter::ResUnified),
      co::Limits{64, 3});
  TASK_CHECK(result.status == co::Status::incomplete);
  TASK_CHECK(result.status != co::Status::pass);
  TASK_CHECK(result.status != co::Status::failure);
  TASK_CHECK(result.actions == 3);
  TASK_CHECK(result.witness.schedule.size() <= 3);
  return 0;
}

static int caseOnlyRealFailuresAccepted() {
  // Root fails.  Its first shrink passes (single command) and must be
  // rejected; the second shrink still fails and must be accepted.
  const co::Plan rootPlan = {{1, 0, 1}, {2, 1, 1}, {3, 2, 1}};
  const co::Plan passing = {{7, 0, 1}};
  const co::Plan smaller = {{1, 0, 1}, {2, 1, 1}};
  auto passChild = rc::shrinkable::just(passing);
  auto failChild = rc::shrinkable::just(smaller);
  auto root =
      rc::shrinkable::just<co::Plan>(rootPlan,
                                     rc::seq::just(passChild, failChild));
  const rc::Gen<co::Plan> gen(
      [root](const rc::Random &, int) { return root; });

  const co::Result result = runCheck(
      gen,
      counterFactory(TestCounter::Split, TestCounter::CheckExpected, 0,
                     TestCounter::ResUnified),
      kGenerous);

  TASK_CHECK(result.status == co::Status::failure);
  TASK_CHECK(samePlan(result.witness.plan, smaller));
  TASK_CHECK(result.witness.shrinkPath == std::vector<std::size_t>(1, 1));
  return 0;
}

static int caseErrorChildNotAccepted() {
  // The root fails.  The only shrink candidate makes the factory throw, which
  // is a runtime error, not a counterexample, so the root failure is kept.
  const co::Plan rootPlan = {{1, 0, 1}, {2, 1, 1}};
  const co::Plan errorPlan = {{1, 0, 1}, {999, 1, 1}};
  auto child = rc::shrinkable::just(errorPlan);
  auto root = rc::shrinkable::just<co::Plan>(rootPlan, rc::seq::just(child));
  const rc::Gen<co::Plan> gen(
      [root](const rc::Random &, int) { return root; });

  const co::Factory split = counterFactory(
      TestCounter::Split, TestCounter::CheckExpected, 0, TestCounter::ResUnified);
  const co::Factory guarded = [split](const co::Plan &plan) {
    for (std::size_t i = 0; i < plan.size(); ++i) {
      if (plan[i].id == 999) {
        throw std::runtime_error("guarded factory rejection");
      }
    }
    return split(plan);
  };

  const co::Result result = runCheck(gen, guarded, kGenerous);
  TASK_CHECK(result.status == co::Status::failure);
  TASK_CHECK(samePlan(result.witness.plan, rootPlan));
  TASK_CHECK(result.witness.shrinkPath.empty());
  return 0;
}

// ===========================================================================
// Replay

static co::Witness splitWitness() {
  const co::Plan plan = {{1, 0, 1}, {2, 1, 1}};
  const co::Result result = runCheck(
      constantGen(plan),
      counterFactory(TestCounter::Split, TestCounter::CheckExpected, 0,
                     TestCounter::ResUnified),
      kGenerous);
  return result.witness;
}

static int caseReplayMatched() {
  const co::Witness witness = splitWitness();
  const co::Factory factory = counterFactory(
      TestCounter::Split, TestCounter::CheckExpected, 0, TestCounter::ResUnified);
  const co::ReplayResult result = co::replay(factory, witness, kGenerous);
  TASK_CHECK(result.status == co::ReplayStatus::matched);
  TASK_CHECK(result.actions == witness.schedule.size());
  TASK_CHECK(witness.failurePosition == witness.schedule.size());
  return 0;
}

static int caseReplayTamperedIdentity() {
  const co::Factory factory = counterFactory(
      TestCounter::Split, TestCounter::CheckExpected, 0, TestCounter::ResUnified);
  co::Witness witness = splitWitness();
  witness.schedule[0].command = 99999;
  TASK_CHECK(co::replay(factory, witness, kGenerous).status ==
             co::ReplayStatus::mismatch);
  return 0;
}

static int caseReplayMissingStep() {
  const co::Factory factory = counterFactory(
      TestCounter::Split, TestCounter::CheckExpected, 0, TestCounter::ResUnified);
  co::Witness witness = splitWitness();
  witness.schedule.pop_back();
  TASK_CHECK(co::replay(factory, witness, kGenerous).status ==
             co::ReplayStatus::mismatch);
  return 0;
}

static int caseReplayExtraSuffix() {
  const co::Factory factory = counterFactory(
      TestCounter::Split, TestCounter::CheckExpected, 0, TestCounter::ResUnified);
  co::Witness witness = splitWitness();
  co::Step bogus;
  bogus.lane = 0;
  bogus.command = 424242;
  bogus.index = 0;
  witness.schedule.push_back(bogus);
  TASK_CHECK(co::replay(factory, witness, kGenerous).status ==
             co::ReplayStatus::mismatch);
  return 0;
}

static int caseReplayWrongPosition() {
  const co::Factory factory = counterFactory(
      TestCounter::Split, TestCounter::CheckExpected, 0, TestCounter::ResUnified);
  co::Witness witness = splitWitness();
  witness.failurePosition = 2;
  TASK_CHECK(co::replay(factory, witness, kGenerous).status ==
             co::ReplayStatus::mismatch);
  return 0;
}

static int caseReplayDifferentSystem() {
  const co::Witness witness = splitWitness();
  const co::Factory atomic = counterFactory(
      TestCounter::Atomic, TestCounter::CheckExpected, 0, TestCounter::ResUnified);
  TASK_CHECK(co::replay(atomic, witness, kGenerous).status ==
             co::ReplayStatus::mismatch);
  return 0;
}

static int caseReplayActionBudget() {
  const co::Witness witness = splitWitness();
  const co::Factory factory = counterFactory(
      TestCounter::Split, TestCounter::CheckExpected, 0, TestCounter::ResUnified);
  const co::ReplayResult result = co::replay(factory, witness, co::Limits{64, 1});
  TASK_CHECK(result.status == co::ReplayStatus::incomplete);
  TASK_CHECK(result.actions == 1);

  const co::ReplayResult zero = co::replay(factory, witness, co::Limits{64, 0});
  TASK_CHECK(zero.status == co::ReplayStatus::incomplete);
  TASK_CHECK(zero.actions == 0);
  return 0;
}

static int caseReplayPrefixBudget() {
  const co::Witness witness = splitWitness();
  const co::Factory factory = counterFactory(
      TestCounter::Split, TestCounter::CheckExpected, 0, TestCounter::ResUnified);
  const co::ReplayResult result = co::replay(factory, witness, co::Limits{2, 1000000});
  TASK_CHECK(result.status == co::ReplayStatus::incomplete);
  TASK_CHECK(result.actions == 2);
  return 0;
}

static int caseReplayActionFailure() {
  // A witness whose *action* fails the assertion rather than finish().
  const co::Plan plan = {{1, 0, 1}, {2, 1, 1}};
  const co::Result result = runCheck(constantGen(plan),
                                     actionAssertFactory(true), kGenerous);
  TASK_CHECK(result.status == co::Status::failure);
  TASK_CHECK(result.witness.failurePosition + 1 ==
             result.witness.schedule.size());

  const co::ReplayResult replay =
      co::replay(actionAssertFactory(true), result.witness, kGenerous);
  TASK_CHECK(replay.status == co::ReplayStatus::matched);
  TASK_CHECK(replay.actions == result.witness.schedule.size());

  // Replaying the same schedule against a client that no longer fails is a
  // mismatch, never a silent repair.
  TASK_CHECK(co::replay(actionAssertFactory(false), result.witness, kGenerous)
                 .status == co::ReplayStatus::mismatch);

  // Moving the claimed failure position is a mismatch.
  co::Witness moved = result.witness;
  moved.failurePosition = 0;
  TASK_CHECK(co::replay(actionAssertFactory(true), moved, kGenerous).status ==
             co::ReplayStatus::mismatch);
  return 0;
}

static int caseReplayEmptyScheduleFinishFailure() {
  // An empty schedule whose failure is claimed at finish() must be a mismatch
  // for a client that neither fails at finish nor has any action left.
  const co::Plan plan = {{1, 0, 1}};
  co::Witness witness;
  witness.plan = plan;
  witness.random = kRandom;
  witness.size = 10;
  witness.failurePosition = 0; // no steps, finish() claimed to fail

  const co::Factory atomic = counterFactory(
      TestCounter::Atomic, TestCounter::CheckExpected, 0, TestCounter::ResUnified);
  TASK_CHECK(co::replay(atomic, witness, kGenerous).status ==
             co::ReplayStatus::mismatch);

  // A genuinely finish()-failing client still matches.
  const co::Plan failPlan = {{1, 0, 1}, {2, 1, 1}};
  const co::Result real = runCheck(
      constantGen(failPlan),
      counterFactory(TestCounter::Split, TestCounter::CheckExpected, 0,
                     TestCounter::ResUnified),
      kGenerous);
  co::Witness finishWitness = real.witness;
  finishWitness.failurePosition = finishWitness.schedule.size();
  TASK_CHECK(co::replay(counterFactory(TestCounter::Split,
                                       TestCounter::CheckExpected, 0,
                                       TestCounter::ResUnified),
                        finishWitness, kGenerous)
                 .status == co::ReplayStatus::matched);
  return 0;
}

static int caseReplayRuntimeError() {
  const co::Plan plan = {{1, 0, 1}, {2, 1, 1}};
  co::Witness witness;
  witness.plan = plan;
  witness.random = kRandom;
  witness.size = 10;
  co::Step step;
  step.lane = 0;
  step.command = 1;
  step.index = 0;
  witness.schedule.push_back(step);
  witness.failurePosition = 1; // shape: all steps executed then finish failed

  const co::ReplayResult result = co::replay(
      counterFactory(TestCounter::Throw, TestCounter::CheckNone, 0,
                     TestCounter::ResUnified),
      witness, kGenerous);
  TASK_CHECK(result.status == co::ReplayStatus::error);
  return 0;
}

// ===========================================================================
// Registration

extern const task_case task_cases[] = {
    {"exploration", "lost_update_random_shrink", &caseLostUpdateRandom},
    {"exploration", "atomic_control", &caseAtomicControl},
    {"exploration", "independent_one_class", &caseIndependentOneClass},
    {"exploration", "pure_reads_commute", &casePureReadsCommute},
    {"exploration", "same_lane_order_kept", &caseSameLaneOrderKept},
    {"exploration", "dynamic_footprint", &caseDynamicFootprint},
    {"exploration", "exhaustive_split_oracle", &caseExhaustiveSplitOracle},
    {"exploration", "exhaustive_atomic_oracle", &caseExhaustiveAtomicOracle},
    {"exploration", "exhaustive_dynamic_oracle", &caseExhaustiveDynamicOracle},
    {"exploration", "incomplete_budget", &caseIncompleteBudget},
    {"exploration", "incomplete_prefix", &caseIncompletePrefix},
    {"exploration", "runtime_error", &caseRuntimeError},
    {"exploration", "sibling_isolation", &caseSiblingIsolation},
    {"exploration", "four_lanes", &caseFourLanes},
    {"exploration", "empty_plan_passes", &caseEmptyPlanCompletes},
    {"exploration", "factory_null_error", &caseFactoryNull},
    {"exploration", "lane_count_error", &caseLaneCountOutOfRange},
    {"reduction", "irrelevant_command_shrunk", &caseIrrelevantCommandShrunk},
    {"reduction", "rerun_after_shrink", &caseRerunAfterShrink},
    {"reduction", "budget_exhausted_not_pass", &caseBudgetExhaustedNotPass},
    {"reduction", "only_real_failures_accepted", &caseOnlyRealFailuresAccepted},
    {"reduction", "error_child_not_accepted", &caseErrorChildNotAccepted},
    {"replay", "matched", &caseReplayMatched},
    {"replay", "tampered_identity", &caseReplayTamperedIdentity},
    {"replay", "missing_step", &caseReplayMissingStep},
    {"replay", "extra_suffix", &caseReplayExtraSuffix},
    {"replay", "wrong_position", &caseReplayWrongPosition},
    {"replay", "different_system", &caseReplayDifferentSystem},
    {"replay", "action_budget", &caseReplayActionBudget},
    {"replay", "prefix_budget", &caseReplayPrefixBudget},
    {"replay", "action_failure", &caseReplayActionFailure},
    {"replay", "empty_finish_failure", &caseReplayEmptyScheduleFinishFailure},
    {"replay", "runtime_error", &caseReplayRuntimeError},
};

extern const std::size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
