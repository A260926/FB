# Cooperative client contract

`include/rapidcheck/cooperative.h` fixes the C++11 client ABI; its declarations are supplied without an implementation. Add the non-inline definitions of `rc::cooperative::check` and `replay` in `src/Cooperative.cpp`. You may add private production files. Keep the supplied declarations and fixed files in `task_support/` compatible. `Plan` is a value snapshot: unique command IDs, lane 0..3, in-lane order follows vector order. `argument` is opaque client data. `System::lanes()` returns 2..4; `next(lane,out)` is a read-only description query returning false for a permanently completed lane. An action's identity is its lane, command ID, and zero-based step within the command. Its callable is valid until that system's next execution. Resource IDs and footprints have the semantics in the task description. `finish()` is called only when all lanes have finished. A factory returns a fresh independent system for each prefix/branch/candidate; it must not share mutable client state across instances.

`check(gen,random,size,factory,limits)` generates one native Shrinkable plan, explores its schedules in deterministic lane order, and shrinks failures along the original tree with fresh exploration for each candidate. `Witness.random` and `size` preserve generation arguments; `shrinkPath` is the zero-based path of accepted children in that tree. `Witness.plan` is the final value and `schedule` contains each attempted action through an action failure, or all completed actions before a failing `finish()`. `failurePosition` is the zero-based index of the throwing action, or `schedule.size()` when `finish()` failed. A RapidCheck `CaseResult` of type Failure is a real failure; Success/Discard exceptions, other exceptions and invalid structure are errors, never counterexamples. Only an actually failing candidate can replace the current failure.

`Result.actions` counts every attempted execute callback, including throwing callbacks and callbacks used to reconstruct/replay prefixes or investigate shrink candidates. The single `maxActions` budget spans the entire check. `maxPrefix` bounds schedule length in each branch; reaching a bound with outstanding work is incomplete. A discovered failure remains a failure if shrinking later runs out of budget; preserve its verified witness. An incomplete result's witness holds the last explored (possibly empty) prefix. `completedExecutions` counts completed representative schedules of the original generated plan, once per representative, excluding reconstruction/replay and shrink candidates; it is not the action counter. For two independent one-step actions it is 1; for two conflicting atomic increments it is 2. Fully exploring and finding no failure is pass. Stop on an ordinary exception with error and diagnostic.

`replay(factory,witness,limits)` makes a fresh system, verifies every enabled action identity, the exact failure position, and absence of trailing steps; it never searches or silently repairs a schedule. It uses `witness.plan` directly. It returns matched only after a real failure at the recorded point, mismatch for changed identity, success, early failure, missing/extra steps or a different failure position, incomplete on its own execution/prefix budget, and error for ordinary exceptions or malformed client structure. The replay action counter follows the same rules. A zero action budget executes nothing. A single-action replay budget on a four-step witness executes exactly one action and returns incomplete.

Add `examples/cooperative_demo.cpp` with `int cooperative_demo()` (no main). This local example must build a finite client, call the public check and replay entries, assert the returned results, and return 0 on normal completion. The supplied example main links this file separately and records return only after the function returns. Document how to run it through `bash task_support/run.sh target`; footprint declarations must cover shared data used to describe the next action as well as its execution. Do not replace the fixed consumers or baseline with model-provided checks. Add your broader tests in `test/cooperative_contract.cpp` as described in the prompt.

The fixed consumer tests a two-phase lost update and strict replay/tampering, atomic update pass, one independent equivalence class, incomplete budgets, ordinary exceptions, and a native shrink tree removing an irrelevant command. These small client fixtures contain no search implementation. The broader dynamic-footprint and exhaustive-oracle tests remain required from the implementation author.

## Reduction and the footprint precondition

The scheduler is deterministic and reduces by conflict-driven partial order. Same-lane actions are always ordered. Two actions from different lanes commute exactly when neither write set intersects the other action's read set or write set; the implementation explores one representative per Mazurkiewicz trace using a persistent set computed from the actions and footprints announced at the current prefix, plus sleep sets carried down the DFS. Because the persistent set and sleep set are recomputed from `next()` at every visited prefix, actions that appear only later and footprints that change after an execution participate directly; no first-execution footprint is cached for static pruning.

This is correct **only if every action's declared `reads`/`writes` honestly cover all shared state it touches**. Footprints must include the shared resources read or written while *describing* the next action (for example, a `mode` flag that changes which step is returned), not just the resources touched inside `execute`. An under-declared footprint may let the scheduler commute two actions that actually conflict, which can hide a real interleaving; an over-declared footprint is safe but explores more. Resource IDs are opaque client-defined `std::uint64_t` values.

Small exhaustive oracles in `test/cooperative_contract.cpp` enumerate every interleaving without reduction and compare the set of reachable terminal states and failures against the reduced scheduler, so the reduction is validated by reachability rather than by counting nodes.

## Example

`examples/cooperative_demo.cpp` builds a local two-lane counter with a non-atomic read/modify/write, calls `rc::cooperative::check` to find the lost update, then calls `rc::cooperative::replay` on the returned witness, and finally checks that an atomic variant passes:

```cpp
namespace co = rc::cooperative;

const rc::Random random(20261201);
const co::Limits limits = {64, 1000000};
const co::Result result =
    co::check(planGenerator(), random, 10,
              [](const co::Plan &plan) {
                return std::unique_ptr<co::System>(new SharedCounter(plan));
              },
              limits);
if (result.status != co::Status::failure) return 1;
if (co::replay(factory(), result.witness, limits).status !=
    co::ReplayStatus::matched)
  return 1;
```

The demo has no `main`; `task_support/example_main.cpp` supplies it. Run the whole target suite (contract tests, demo, fixed consumer, and the original serial generation/shrinking baseline) with:

```sh
bash task_support/run.sh target
```

Each run rebuilds from the current production sources under `src/`, including the non-inline `src/Cooperative.cpp`.
