import { d, invoke } from './machine.js';

const invokePromiseType = Object.getPrototypeOf(invoke(Promise.resolve()));

function unknownState(from, state) {
  throw new Error(`Cannot transition from ${from} to unknown state: ${state}`);
}

function isMachineLike(value) {
  return value !== null && typeof value === 'object' &&
    typeof value.current === 'string' &&
    value.states !== null && typeof value.states === 'object';
}

function validateStates(current, states, owner) {
  if(!(current in states)) {
    throw new Error(`Initial state [${current}] is not a known state.`);
  }
  for(let p in states) {
    let state = states[p];
    if(!state || typeof state !== 'object') continue;

    // A parallel descriptor carries a named table of real child machines.
    // Validate each branch machine itself, so a bad transition target inside
    // a branch created before debug was loaded cannot be hidden in the group.
    if(state.branches && typeof state.branches === 'object') {
      let branchNames = Object.keys(state.branches);
      if(branchNames.length === 0) {
        throw new TypeError(`parallel state [${p}] requires a non-empty branch table`);
      }
      for(let name of branchNames) {
        let branch = state.branches[name];
        if(!isMachineLike(branch)) {
          throw new TypeError(`parallel branch "${name}" of state [${p}] must be a real machine`);
        }
        validateStates(branch.current, branch.states, `${owner}.${p}.${name}`);
      }
    }

    // An invoke(machine) descriptor wraps another machine whose targets also
    // belong to the wrapped machine.
    if(state.machine && isMachineLike(state.machine) && state.transitions) {
      validateStates(state.machine.current, state.machine.states, `${owner}.${p}.invoke`);
    }

    for(let [, candidates] of state.transitions || []) {
      for(let {to} of candidates) {
        if(!(to in states)) {
          unknownState(p, to);
        }
      }
    }
    if (invokePromiseType.isPrototypeOf(state)) {
      let hasErrorFrom = false;
      for(let [, candidates] of state.transitions) {
        for(let {from} of candidates) {
          if (from === 'error') hasErrorFrom = true;
        }
      }
      if(!hasErrorFrom) {
        console.warn(
          `When using invoke [current state: ${p}] with Promise-returning function, you need to add 'error' state. Otherwise, robot will hide errors in Promise-returning function`
        );
      }
    }
  }
}

d._create = function(current, states) {
  validateStates(current, states, 'machine');
};

d._send = function(eventName, currentStateName) {
  throw new Error(`No transitions for event ${eventName} from the current state [${currentStateName}]`);
};
