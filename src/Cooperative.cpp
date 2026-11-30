// Cooperative schedule exploration for rc::cooperative.
//
// The client system is a finite state object that yields at explicit
// boundaries.  The scheduler executes one action at a time, always rebuilding
// an independent system from the caller's factory for every explored prefix so
// that no state leaks between branches.
//
// Reduction is conflict driven.  Within a lane, program order is fixed.  Two
// actions from different lanes may commute only when neither one's write set
// intersects the other's read or write set.  The search is a deterministic
// depth-first enumeration of every enabled lane combined with sleep sets: an
// action goes to sleep when a sibling that commutes with it has already been
// explored at the same prefix, so schedules that differ only by commuting
// independent actions are not repeated, while no conflicting order is dropped.
// Sleep sets are rebuilt from the footprints announced at each prefix (never
// from a footprint cached by an earlier execution), so dynamic next actions and
// changing footprints participate directly.

#include "rapidcheck/cooperative.h"

#include <rapidcheck/Assertions.h>
#include <rapidcheck/detail/Results.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace rc {
namespace cooperative {
namespace {

typedef std::vector<std::uint64_t> Footprint;

// ---------------------------------------------------------------------------
// Footprint helpers

bool intersects(const Footprint &lhs, const Footprint &rhs) {
  std::size_t i = 0;
  std::size_t j = 0;
  while (i < lhs.size() && j < rhs.size()) {
    if (lhs[i] == rhs[j]) {
      return true;
    }
    if (lhs[i] < rhs[j]) {
      ++i;
    } else {
      ++j;
    }
  }
  return false;
}

bool sameStep(const Step &lhs, const Step &rhs) {
  return lhs.lane == rhs.lane && lhs.command == rhs.command &&
         lhs.index == rhs.index;
}

bool inSteps(const std::vector<Step> &steps, const Step &step) {
  for (std::size_t i = 0; i < steps.size(); ++i) {
    if (sameStep(steps[i], step)) {
      return true;
    }
  }
  return false;
}

std::string describeException(const std::exception &error) {
  return std::string(error.what());
}

// ---------------------------------------------------------------------------
// Plan shape validation (before a system is available)

bool validPlanBasic(const Plan &plan, std::string &why) {
  std::set<std::uint64_t> ids;
  for (std::size_t i = 0; i < plan.size(); ++i) {
    if (plan[i].lane > 3) {
      why = "plan command lane is outside 0..3";
      return false;
    }
    if (!ids.insert(plan[i].id).second) {
      why = "plan command IDs are not unique";
      return false;
    }
  }
  return true;
}

// ---------------------------------------------------------------------------
// Per-lane plan tracking
//
// The plan fixes in-lane command order, but each command's step count is only
// learned by asking the system.  This tracker validates that an announced
// action continues the expected command/step, or starts the immediately
// following command at step zero.

class LaneTracker {
public:
  struct Classification {
    Classification() : ok(false), advancesCommand(false) {}
    bool ok;
    bool advancesCommand;
  };

  LaneTracker() {}

  void reset(const Plan &plan, std::size_t lanes) {
    m_lanes.assign(lanes, Lane());
    for (std::size_t i = 0; i < plan.size(); ++i) {
      if (plan[i].lane < lanes) {
        m_lanes[plan[i].lane].commands.push_back(&plan[i]);
      }
    }
  }

  Classification classify(std::size_t lane, const Step &identity) const {
    Classification result;
    if (lane >= m_lanes.size() || identity.lane != lane) {
      return result;
    }
    const Lane &state = m_lanes[lane];
    if (state.position >= state.commands.size()) {
      return result;
    }
    if (identity.command == state.commands[state.position]->id) {
      if (identity.index == state.step) {
        result.ok = true;
      }
      return result;
    }
    if (state.position + 1 < state.commands.size() &&
        identity.command == state.commands[state.position + 1]->id &&
        identity.index == 0) {
      result.ok = true;
      result.advancesCommand = true;
    }
    return result;
  }

  void commit(std::size_t lane, const Classification &classification) {
    Lane &state = m_lanes[lane];
    if (classification.advancesCommand) {
      state.position += 1;
      state.step = 1;
    } else {
      state.step += 1;
    }
  }

private:
  struct Lane {
    Lane() : position(0), step(0) {}
    std::vector<const Command *> commands;
    std::size_t position;
    std::size_t step;
  };
  std::vector<Lane> m_lanes;
};

// ---------------------------------------------------------------------------
// Observable snapshot at a prefix

struct Observation {
  Observation() : enabled(false) {}
  bool enabled;
  Step identity;
  Footprint reads;
  Footprint writes;
};

typedef std::vector<Observation> Snapshot;

// Two enabled observations from different lanes commute when no write of one
// touches anything read or written by the other.  Same-lane actions never
// commute.
bool independent(const Observation &lhs, const Observation &rhs) {
  if (!lhs.enabled || !rhs.enabled || lhs.identity.lane == rhs.identity.lane) {
    return false;
  }
  return !intersects(lhs.writes, rhs.reads) &&
         !intersects(rhs.writes, lhs.reads) &&
         !intersects(lhs.writes, rhs.writes);
}

// A sleep-set entry is valid at the current prefix only while the same action
// instance is still enabled there.
bool sleepMatches(const Snapshot &snapshot, const Step &step) {
  if (step.lane >= snapshot.size()) {
    return false;
  }
  const Observation &observation = snapshot[step.lane];
  return observation.enabled && sameStep(observation.identity, step);
}

// ---------------------------------------------------------------------------
// Exploration

struct Attempt {
  Attempt()
      : status(Status::pass), failurePosition(0), budgetExhausted(false) {}
  Status status;
  std::vector<Step> schedule;
  std::size_t failurePosition;
  std::string diagnostic;
  bool budgetExhausted;
};

class Explorer {
public:
  Explorer(const Factory &factory,
           const Plan &plan,
           const Limits &limits,
           std::uint64_t &actions,
           std::uint64_t *completed)
      : m_factory(factory),
        m_plan(plan),
        m_limits(limits),
        m_actions(actions),
        m_completed(completed),
        m_lanesKnown(false),
        m_lanes(0),
        m_exhausted(false),
        m_truncated(false),
        m_failed(false),
        m_errored(false),
        m_failurePosition(0) {}

  Attempt run() {
    std::vector<Step> sleep;
    std::vector<bool> finished;
    dfs(std::vector<Step>(), sleep, finished);

    Attempt attempt;
    attempt.budgetExhausted = m_exhausted;
    if (m_failed) {
      attempt.status = Status::failure;
      attempt.schedule = m_failureSchedule;
      attempt.failurePosition = m_failurePosition;
    } else if (m_errored) {
      attempt.status = Status::error;
      attempt.diagnostic = m_diagnostic;
    } else if (m_exhausted || m_truncated) {
      attempt.status = Status::incomplete;
      attempt.schedule = m_lastPrefix;
      attempt.failurePosition = m_lastPrefix.size();
    } else {
      attempt.status = Status::pass;
    }
    return attempt;
  }

private:
  struct NodeState {
    NodeState() : lanes(0) {}
    std::unique_ptr<System> system;
    LaneTracker tracker;
    std::size_t lanes;
  };

  enum class BuildOutcome { ok, error, exhausted, failure };
  struct BuildResult {
    BuildResult() : outcome(BuildOutcome::ok), failurePosition(0) {}
    BuildOutcome outcome;
    std::string diagnostic;
    std::size_t failurePosition;
  };

  enum class Visit { ok, truncated, exhausted, failed, errored };

  static BuildResult errorResult(const std::string &diagnostic) {
    BuildResult result;
    result.outcome = BuildOutcome::error;
    result.diagnostic = diagnostic;
    return result;
  }

  // Rebuild a fresh system and re-execute the recorded prefix.  Every execute
  // callback, including those used only to reconstruct the prefix, is counted
  // against the shared action budget.
  BuildResult build(const std::vector<Step> &prefix,
                    std::vector<bool> &finished,
                    NodeState &state) {
    BuildResult result;
    try {
      state.system = m_factory(m_plan);
    } catch (const std::exception &error) {
      return errorResult("factory threw: " + describeException(error));
    } catch (...) {
      return errorResult("factory threw an unknown exception");
    }
    if (!state.system) {
      return errorResult("factory returned a null system");
    }

    try {
      state.lanes = state.system->lanes();
    } catch (const std::exception &error) {
      return errorResult("lanes() threw: " + describeException(error));
    } catch (...) {
      return errorResult("lanes() threw an unknown exception");
    }
    if (state.lanes < 2 || state.lanes > 4) {
      return errorResult("system exposes a lane count outside 2..4");
    }
    if (m_lanesKnown && state.lanes != m_lanes) {
      return errorResult("system lane count changed between rebuilds");
    }
    m_lanesKnown = true;
    m_lanes = state.lanes;

    for (std::size_t i = 0; i < m_plan.size(); ++i) {
      if (m_plan[i].lane >= state.lanes) {
        return errorResult("plan references a lane the system does not expose");
      }
    }

    state.tracker.reset(m_plan, state.lanes);
    if (finished.empty()) {
      finished.assign(state.lanes, false);
    } else if (finished.size() != state.lanes) {
      return errorResult("lane count changed between rebuilds");
    }

    for (std::size_t k = 0; k < prefix.size(); ++k) {
      const Step &recorded = prefix[k];
      if (recorded.lane >= state.lanes) {
        return errorResult("recorded action references an unknown lane");
      }
      Action action;
      bool enabled = false;
      try {
        enabled = state.system->next(recorded.lane, action);
      } catch (const std::exception &error) {
        return errorResult("next() threw during rebuild: " +
                           describeException(error));
      } catch (...) {
        return errorResult("next() threw during rebuild");
      }
      if (!enabled) {
        return errorResult("a recorded action is no longer enabled");
      }
      if (!sameStep(action.identity, recorded)) {
        return errorResult("action identity changed while rebuilding a prefix");
      }
      LaneTracker::Classification classification =
          state.tracker.classify(recorded.lane, action.identity);
      if (!classification.ok) {
        return errorResult(
            "action identity does not follow the plan for its lane");
      }
      if (!action.execute) {
        return errorResult("action has no execute callback");
      }
      if (m_actions >= m_limits.maxActions) {
        result.outcome = BuildOutcome::exhausted;
        return result;
      }
      ++m_actions;
      const bool isLast = (k + 1 == prefix.size());
      try {
        action.execute();
      } catch (const rc::detail::CaseResult &caseResult) {
        if (caseResult.type == rc::detail::CaseResult::Type::Failure) {
          if (isLast) {
            result.outcome = BuildOutcome::failure;
            result.failurePosition = k;
            return result;
          }
          return errorResult(
              "a recorded action failed before its recorded position");
        }
        return errorResult("an action threw a non-failure RapidCheck result");
      } catch (const std::exception &error) {
        return errorResult("an action threw: " + describeException(error));
      } catch (...) {
        return errorResult("an action threw an unknown exception");
      }
      state.tracker.commit(recorded.lane, classification);
    }

    result.outcome = BuildOutcome::ok;
    return result;
  }

  bool snapshot(NodeState &state,
                std::vector<bool> &finished,
                Snapshot &out,
                std::string &diagnostic) {
    out.assign(state.lanes, Observation());
    for (std::size_t lane = 0; lane < state.lanes; ++lane) {
      Action action;
      bool enabled = false;
      try {
        enabled = state.system->next(lane, action);
      } catch (const std::exception &error) {
        diagnostic = "next() threw: " + describeException(error);
        return false;
      } catch (...) {
        diagnostic = "next() threw an unknown exception";
        return false;
      }
      if (!enabled) {
        finished[lane] = true;
        continue;
      }
      if (finished[lane]) {
        diagnostic = "a lane announced an action after completing";
        return false;
      }
      if (!action.execute) {
        diagnostic = "action has no execute callback";
        return false;
      }
      if (action.identity.lane != lane) {
        diagnostic = "action identity lane does not match its lane";
        return false;
      }
      LaneTracker::Classification classification =
          state.tracker.classify(lane, action.identity);
      if (!classification.ok) {
        diagnostic = "action identity does not follow the plan for its lane";
        return false;
      }
      Footprint reads = action.reads;
      Footprint writes = action.writes;
      std::sort(reads.begin(), reads.end());
      reads.erase(std::unique(reads.begin(), reads.end()), reads.end());
      std::sort(writes.begin(), writes.end());
      writes.erase(std::unique(writes.begin(), writes.end()), writes.end());
      out[lane].enabled = true;
      out[lane].identity = action.identity;
      out[lane].reads = reads;
      out[lane].writes = writes;
    }
    return true;
  }

  Visit dfs(const std::vector<Step> &prefix,
            const std::vector<Step> &sleep,
            std::vector<bool> finished) {
    if (m_exhausted) {
      return Visit::exhausted;
    }
    if (m_failed) {
      return Visit::failed;
    }
    if (m_errored) {
      return Visit::errored;
    }

    NodeState state;
    BuildResult buildResult = build(prefix, finished, state);
    if (buildResult.outcome == BuildOutcome::error) {
      m_errored = true;
      m_diagnostic = buildResult.diagnostic;
      return Visit::errored;
    }
    if (buildResult.outcome == BuildOutcome::exhausted) {
      m_exhausted = true;
      return Visit::exhausted;
    }
    if (buildResult.outcome == BuildOutcome::failure) {
      m_failed = true;
      m_failureSchedule = prefix;
      m_failurePosition = buildResult.failurePosition;
      return Visit::failed;
    }

    m_lastPrefix = prefix;

    Snapshot current;
    std::string diagnostic;
    if (!snapshot(state, finished, current, diagnostic)) {
      m_errored = true;
      m_diagnostic = diagnostic;
      return Visit::errored;
    }

    bool anyEnabled = false;
    for (std::size_t lane = 0; lane < current.size(); ++lane) {
      if (current[lane].enabled) {
        anyEnabled = true;
        break;
      }
    }

    if (!anyEnabled) {
      try {
        state.system->finish();
      } catch (const rc::detail::CaseResult &caseResult) {
        if (caseResult.type == rc::detail::CaseResult::Type::Failure) {
          m_failed = true;
          m_failureSchedule = prefix;
          m_failurePosition = prefix.size();
          return Visit::failed;
        }
        m_errored = true;
        m_diagnostic = "finish() threw a non-failure RapidCheck result";
        return Visit::errored;
      } catch (const std::exception &error) {
        m_errored = true;
        m_diagnostic = "finish() threw: " + describeException(error);
        return Visit::errored;
      } catch (...) {
        m_errored = true;
        m_diagnostic = "finish() threw an unknown exception";
        return Visit::errored;
      }
      if (m_completed) {
        ++(*m_completed);
      }
      return Visit::ok;
    }

    if (prefix.size() >= m_limits.maxPrefix) {
      bool outstanding = false;
      for (std::size_t lane = 0; lane < current.size(); ++lane) {
        if (current[lane].enabled &&
            !inSteps(sleep, current[lane].identity)) {
          outstanding = true;
          break;
        }
      }
      if (outstanding) {
        m_truncated = true;
        return Visit::truncated;
      }
      return Visit::ok;
    }

    // Sleep-set exploration.  Every enabled lane is a scheduling candidate at
    // this prefix.  A sibling is skipped only when it is sleeping, and the
    // child's sleep set is this node's sleep set (current footprints, never
    // cached) plus every earlier sibling that is independent of the chosen
    // action *here*.  Because nothing is ever marked independent and dropped
    // without going to sleep, the reduction captures exactly one representative
    // per trace while never excluding a conflicting order.
    std::vector<Step> localSleep = sleep;
    for (std::size_t lane = 0; lane < current.size(); ++lane) {
      if (!current[lane].enabled) {
        continue;
      }
      const Step chosen = current[lane].identity;
      if (inSteps(localSleep, chosen)) {
        continue;
      }

      std::vector<Step> childSleep;
      for (std::size_t k = 0; k < localSleep.size(); ++k) {
        const Step &candidate = localSleep[k];
        if (!sleepMatches(current, candidate)) {
          continue;
        }
        if (independent(current[candidate.lane], current[lane])) {
          childSleep.push_back(candidate);
        }
      }

      std::vector<Step> childPrefix = prefix;
      childPrefix.push_back(chosen);

      Visit visit = dfs(childPrefix, childSleep, finished);
      if (visit == Visit::failed || visit == Visit::errored ||
          visit == Visit::exhausted) {
        return visit;
      }
      localSleep.push_back(chosen);
    }
    return Visit::ok;
  }

  const Factory &m_factory;
  Plan m_plan;
  Limits m_limits;
  std::uint64_t &m_actions;
  std::uint64_t *m_completed;
  bool m_lanesKnown;
  std::size_t m_lanes;
  bool m_exhausted;
  bool m_truncated;
  bool m_failed;
  bool m_errored;
  std::vector<Step> m_failureSchedule;
  std::size_t m_failurePosition;
  std::string m_diagnostic;
  std::vector<Step> m_lastPrefix;
};

// ---------------------------------------------------------------------------
// Witness construction

Witness makeWitness(const Plan &plan,
                    const rc::Random &random,
                    int size,
                    const std::vector<std::size_t> &shrinkPath,
                    const std::vector<Step> &schedule,
                    std::size_t failurePosition) {
  Witness witness;
  witness.plan = plan;
  witness.random = random;
  witness.size = size;
  witness.shrinkPath = shrinkPath;
  witness.schedule = schedule;
  witness.failurePosition = failurePosition;
  return witness;
}

// A schedule ending in a throwing action has exactly one step past the failure
// position; one ending in a throwing finish() has exactly failurePosition
// steps.
bool witnessShape(const Witness &witness) {
  if (witness.failurePosition == witness.schedule.size()) {
    return true;
  }
  return witness.failurePosition + 1 == witness.schedule.size();
}

ReplayResult replayError(const std::string &diagnostic, std::uint64_t actions) {
  ReplayResult result;
  result.status = ReplayStatus::error;
  result.actions = actions;
  result.diagnostic = diagnostic;
  return result;
}

ReplayResult replayStatus(ReplayStatus status,
                          std::uint64_t actions,
                          const std::string &diagnostic = std::string()) {
  ReplayResult result;
  result.status = status;
  result.actions = actions;
  result.diagnostic = diagnostic;
  return result;
}

} // namespace

// ---------------------------------------------------------------------------
// Public entry points

Result check(const rc::Gen<Plan> &gen,
             const rc::Random &random,
             int size,
             const Factory &factory,
             const Limits &limits) {
  std::uint64_t actions = 0;
  std::uint64_t completed = 0;

  Result result;
  result.status = Status::error;
  result.actions = 0;
  result.completedExecutions = 0;

  rc::Shrinkable<Plan> root = rc::shrinkable::just(Plan());
  try {
    root = gen(random, size);
  } catch (const std::exception &error) {
    result.diagnostic = "generator threw: " + describeException(error);
    return result;
  } catch (...) {
    result.diagnostic = "generator threw an unknown exception";
    return result;
  }

  Plan rootPlan;
  try {
    rootPlan = root.value();
  } catch (const std::exception &error) {
    result.diagnostic = "generated plan threw: " + describeException(error);
    return result;
  } catch (...) {
    result.diagnostic = "generated plan threw an unknown exception";
    return result;
  }

  std::string why;
  if (!validPlanBasic(rootPlan, why)) {
    result.diagnostic = why;
    return result;
  }

  Explorer explorer(factory, rootPlan, limits, actions, &completed);
  Attempt attempt = explorer.run();

  if (attempt.status == Status::error) {
    result.status = Status::error;
    result.diagnostic = attempt.diagnostic;
    result.actions = actions;
    result.completedExecutions = completed;
    return result;
  }
  if (attempt.status == Status::pass) {
    result.status = Status::pass;
    result.witness = makeWitness(rootPlan, random, size,
                                 std::vector<std::size_t>(), std::vector<Step>(),
                                 0);
    result.actions = actions;
    result.completedExecutions = completed;
    return result;
  }
  if (attempt.status == Status::incomplete) {
    result.status = Status::incomplete;
    result.witness = makeWitness(rootPlan, random, size,
                                 std::vector<std::size_t>(), attempt.schedule,
                                 attempt.schedule.size());
    result.actions = actions;
    result.completedExecutions = completed;
    return result;
  }

  // Real failure: shrink along the original native Shrinkable tree.  Every
  // candidate gets a completely fresh bounded exploration; only a candidate
  // that yields a real failure may replace the current failure.  A new
  // schedule may be found for the smaller plan, so the old schedule is never
  // reused.
  Witness best = makeWitness(rootPlan, random, size,
                             std::vector<std::size_t>(), attempt.schedule,
                             attempt.failurePosition);
  std::vector<std::size_t> shrinkPath;
  rc::Shrinkable<Plan> currentShrinkable = root;

  while (true) {
    if (actions >= limits.maxActions) {
      break;
    }
    rc::Seq<rc::Shrinkable<Plan>> shrinks;
    try {
      shrinks = currentShrinkable.shrinks();
    } catch (...) {
      break;
    }

    std::size_t index = 0;
    bool accepted = false;
    bool budgetExhausted = false;
    while (auto child = shrinks.next()) {
      if (actions >= limits.maxActions) {
        budgetExhausted = true;
        break;
      }
      Plan candidatePlan;
      try {
        candidatePlan = child->value();
      } catch (...) {
        ++index;
        continue;
      }
      std::string candidateWhy;
      if (!validPlanBasic(candidatePlan, candidateWhy)) {
        ++index;
        continue;
      }
      Explorer candidateExplorer(factory, candidatePlan, limits, actions,
                                 nullptr);
      Attempt candidateAttempt = candidateExplorer.run();
      if (candidateAttempt.status == Status::failure) {
        best = makeWitness(candidatePlan, random, size,
                           std::vector<std::size_t>(),
                           candidateAttempt.schedule,
                           candidateAttempt.failurePosition);
        shrinkPath.push_back(index);
        currentShrinkable = *child;
        accepted = true;
        break;
      }
      if (candidateAttempt.budgetExhausted) {
        budgetExhausted = true;
        break;
      }
      ++index;
    }

    if (budgetExhausted) {
      break;
    }
    if (!accepted) {
      break;
    }
  }

  best.shrinkPath = shrinkPath;
  result.status = Status::failure;
  result.witness = best;
  result.actions = actions;
  result.completedExecutions = completed;
  return result;
}

ReplayResult replay(const Factory &factory,
                    const Witness &witness,
                    const Limits &limits) {
  std::uint64_t actions = 0;

  std::string why;
  if (!validPlanBasic(witness.plan, why)) {
    return replayError(why, actions);
  }
  if (!witnessShape(witness)) {
    return replayStatus(ReplayStatus::mismatch, actions,
                        "witness schedule does not match its failure position");
  }

  std::unique_ptr<System> system;
  try {
    system = factory(witness.plan);
  } catch (const std::exception &error) {
    return replayError("factory threw: " + describeException(error), actions);
  } catch (...) {
    return replayError("factory threw an unknown exception", actions);
  }
  if (!system) {
    return replayError("factory returned a null system", actions);
  }

  std::size_t lanes = 0;
  try {
    lanes = system->lanes();
  } catch (const std::exception &error) {
    return replayError("lanes() threw: " + describeException(error), actions);
  } catch (...) {
    return replayError("lanes() threw an unknown exception", actions);
  }
  if (lanes < 2 || lanes > 4) {
    return replayError("system exposes a lane count outside 2..4", actions);
  }
  for (std::size_t i = 0; i < witness.plan.size(); ++i) {
    if (witness.plan[i].lane >= lanes) {
      return replayError("plan references a lane the system does not expose",
                         actions);
    }
  }

  LaneTracker tracker;
  tracker.reset(witness.plan, lanes);

  const std::size_t failurePosition = witness.failurePosition;
  const bool actionFailure = failurePosition < witness.schedule.size();

  for (std::size_t i = 0; i < witness.schedule.size(); ++i) {
    const Step &expected = witness.schedule[i];
    const bool isFailureStep = actionFailure && (i == failurePosition);

    if (i >= limits.maxPrefix) {
      return replayStatus(ReplayStatus::incomplete, actions,
                          "prefix budget exhausted before the failure point");
    }
    if (actions >= limits.maxActions) {
      return replayStatus(ReplayStatus::incomplete, actions,
                          "action budget exhausted before the failure point");
    }
    if (expected.lane >= lanes) {
      return replayStatus(ReplayStatus::mismatch, actions,
                          "witness step references an unknown lane");
    }

    Action action;
    bool enabled = false;
    try {
      enabled = system->next(expected.lane, action);
    } catch (const std::exception &error) {
      return replayError("next() threw: " + describeException(error), actions);
    } catch (...) {
      return replayError("next() threw an unknown exception", actions);
    }
    if (!enabled) {
      return replayStatus(ReplayStatus::mismatch, actions,
                          "a recorded step is not enabled");
    }
    if (!sameStep(action.identity, expected)) {
      return replayStatus(ReplayStatus::mismatch, actions,
                          "a recorded step has a different identity");
    }
    LaneTracker::Classification classification =
        tracker.classify(expected.lane, action.identity);
    if (!classification.ok) {
      return replayError(
          "action identity does not follow the plan for its lane", actions);
    }
    if (!action.execute) {
      return replayError("action has no execute callback", actions);
    }

    ++actions;
    try {
      action.execute();
    } catch (const rc::detail::CaseResult &caseResult) {
      if (caseResult.type == rc::detail::CaseResult::Type::Failure) {
        if (isFailureStep) {
          return replayStatus(ReplayStatus::matched, actions);
        }
        return replayStatus(ReplayStatus::mismatch, actions,
                            "an earlier action failed");
      }
      return replayError("an action threw a non-failure RapidCheck result",
                         actions);
    } catch (const std::exception &error) {
      return replayError("an action threw: " + describeException(error),
                         actions);
    } catch (...) {
      return replayError("an action threw an unknown exception", actions);
    }

    if (isFailureStep) {
      return replayStatus(ReplayStatus::mismatch, actions,
                          "the recorded failing action did not fail");
    }
    tracker.commit(expected.lane, classification);
  }

  // Every recorded action completed.  The witness must claim a finish()
  // failure, all lanes must be exhausted, and finish() must really fail.
  if (actionFailure) {
    return replayStatus(ReplayStatus::mismatch, actions,
                        "the recorded failing action was never reached");
  }

  for (std::size_t lane = 0; lane < lanes; ++lane) {
    Action action;
    bool enabled = false;
    try {
      enabled = system->next(lane, action);
    } catch (const std::exception &error) {
      return replayError("next() threw: " + describeException(error), actions);
    } catch (...) {
      return replayError("next() threw an unknown exception", actions);
    }
    if (enabled) {
      return replayStatus(ReplayStatus::mismatch, actions,
                          "the witness is missing trailing steps");
    }
  }

  try {
    system->finish();
  } catch (const rc::detail::CaseResult &caseResult) {
    if (caseResult.type == rc::detail::CaseResult::Type::Failure) {
      return replayStatus(ReplayStatus::matched, actions);
    }
    return replayError("finish() threw a non-failure RapidCheck result",
                       actions);
  } catch (const std::exception &error) {
    return replayError("finish() threw: " + describeException(error), actions);
  } catch (...) {
    return replayError("finish() threw an unknown exception", actions);
  }
  return replayStatus(ReplayStatus::mismatch, actions,
                      "the recorded failure did not occur");
}

} // namespace cooperative
} // namespace rc
