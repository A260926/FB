function valueEnumerable(value) {
  return { enumerable: true, value };
}

function valueEnumerableWritable(value) {
  return { enumerable: true, writable: true, value };
}

export let d = {};
let truthy = () => true;
let empty = () => ({});
let identity = a => a;
let callBoth = (par, fn, self, args) => par.apply(self, args) && fn.apply(self, args);
let callForward = (par, fn, self, [a, b]) => fn.call(self, par.call(self, a, b), b);
let create = (a, b) => Object.freeze(Object.create(a, b));

function stack(fns, def, caller) {
  return fns.reduce((par, fn) => {
    return function(...args) {
      return caller(par, fn, this, args);
    };
  }, def);
}

function fnType(fn) {
  return create(this, { fn: valueEnumerable(fn) });
}

let reduceType = {};
export let reduce = fnType.bind(reduceType);
export let action = fn => reduce((ctx, ev) => (fn(ctx, ev), ctx));

let guardType = {};
export let guard = fnType.bind(guardType);

function filter(Type, arr) {
  return arr.filter(value => Type.isPrototypeOf(value));
}

function makeTransition(from, to, ...args) {
  let guards = stack(filter(guardType, args).map(t => t.fn), truthy, callBoth);
  let reducers = stack(filter(reduceType, args).map(t => t.fn), identity, callForward);
  return create(this, {
    from: valueEnumerable(from),
    to: valueEnumerable(to),
    guards: valueEnumerable(guards),
    reducers: valueEnumerable(reducers)
  });
}

let transitionType = {};
let immediateType = {};
export let transition = makeTransition.bind(transitionType);
export let immediate = makeTransition.bind(immediateType, null);

function enterImmediate(machine, service, event) {
  return transitionTo(service, machine, event, this.immediates) || machine;
}

function enterState(machine, service, event, from) {
  if(from !== machine.current)
    service.context = this.reducers.call(service, service.context, event);
  return this.immediates ? enterImmediate.call(this, machine, service, event) : machine;
}

function transitionsToMap(transitions) {
  let m = new Map();
  for(let t of transitions) {
    if(!m.has(t.from)) m.set(t.from, []);
    m.get(t.from).push(t);
  }
  return m;
}

let stateType = { enter: identity };
export function state(...args) {
  let transitions = filter(transitionType, args);
  let immediates = filter(immediateType, args);
  let reducers = filter(reduceType, args);
  let desc = {
    final: valueEnumerable(!transitions.length && !immediates.length),
    transitions: valueEnumerable(transitionsToMap(transitions))
  };
  if(immediates.length) {
    desc.immediates = valueEnumerable(immediates);
    desc.enter = valueEnumerable(enterImmediate);
  }
  if(reducers.length) {
    desc.reducers = valueEnumerable(stack(reducers.map(t => t.fn), identity, callForward));
    desc.enter = valueEnumerable(enterState);
  }
  return create(stateType, desc);
}

let invokeFnType = {
  enter(machine2, service, event) {
    let rn = this.fn.call(service, service.context, event)
    if(machine.isPrototypeOf(rn))
      return create(invokeMachineType, {
        machine: valueEnumerable(rn),
        transitions: valueEnumerable(this.transitions)
      }).enter(machine2, service, event)
    rn
      .then(data => { 
        if (machine2 === service.machine) 
          return service.send({ type: 'done', data });
      })
      .catch(error => { 
        if (machine2 === service.machine) 
          return service.send({ type: 'error', error });
      });
    return machine2;
  }
};
let invokeMachineType = {
  enter(machine, service, event) {
    service.child = interpret(this.machine, s => {
      service.onChange(s);
      if(service.child == s && s.machine.state.value.final) {
        delete service.child;
        service.send({ type: 'done', data: s.context });
      }
    }, service.context, event);
    if(service.child.machine.state.value.final) {
      let data = service.child.context;
      delete service.child;
      return transitionTo(service, machine, { type: 'done', data }, this.transitions.get('done'));
    }
    return machine;
  }
};
export function invoke(fn, ...transitions) {
  let t = valueEnumerable(transitionsToMap(transitions));
  return machine.isPrototypeOf(fn) ?
    create(invokeMachineType, {
      machine: valueEnumerable(fn),
      transitions: t
    }) :
    create(invokeFnType, {
      fn: valueEnumerable(fn),
      transitions: t
    });
}

let parallelType = {};

function isRealMachine(value) {
  return value !== null && typeof value === 'object' && machine.isPrototypeOf(value);
}

function validateParallelBranches(branches) {
  if(!branches || typeof branches !== 'object')
    throw new TypeError('parallel() expects a branches object mapping branch names to machines');
  let names = Object.keys(branches);
  if(names.length === 0)
    throw new TypeError('parallel() branch table must not be empty');
  for(let name of names) {
    if(!isRealMachine(branches[name]))
      throw new TypeError(`parallel() branch "${name}" must be a real machine created with createMachine`);
  }
  return branches;
}

function notifyParent(group) {
  if(typeof group.service.onChange === 'function')
    group.service.onChange(group.service);
}

function enterParallel(machine, service, event) {
  let descriptor = this;
  let group = {
    descriptor,
    service,
    names: Object.keys(descriptor.branches),
    records: {},
    children: {},
    detached: false,
    started: false,
    joined: false
  };
  service._parallelGroup = group;
  service.children = group.children;

  for(let name of group.names)
    startParallelBranch(group, name, event);
  group.started = true;

  // Every branch may have reached a terminal state synchronously while the
  // group was starting; settle once after the whole table is alive so a
  // synchronously completing branch can never converge the group early.
  if(allParallelBranchesSucceeded(group))
    joinParallelGroup(group);

  return service.machine;
}

function exitParallel(machine, service) {
  let group = service._parallelGroup;
  if(!group || group.descriptor !== this)
    return;
  // Detach this generation's callback ownership. Child services may still
  // emit late notifications (resolved Promises, saved child.send handles);
  // their records no longer match the active group and are ignored.
  group.detached = true;
  service._parallelGroup = null;
  delete service.children;
}

function startParallelBranch(group, name, entryEvent, initialContext = group.service.context) {
  let branchMachine = group.descriptor.branches[name];
  let record = { name, machine: branchMachine, service: null, status: 'running' };
  group.records[name] = record;
  let child = interpret(branchMachine, changed => {
    onParallelBranchChange(group, record, changed);
  }, initialContext, entryEvent);
  record.service = child;
  group.children[name] = child;
  refreshParallelBranchStatus(record);
  return child;
}

function restartParallelBranch(group, record, retryEvent) {
  let failedService = record.service;
  let newRecord = { name: record.name, machine: record.machine, service: null, status: 'running' };
  // Replacing the record invalidates the previous service's callback closure.
  group.records[record.name] = newRecord;
  let child = interpret(record.machine, changed => {
    onParallelBranchChange(group, newRecord, changed);
  }, failedService.context, retryEvent);
  newRecord.service = child;
  group.children[record.name] = child;
  refreshParallelBranchStatus(newRecord);
  notifyParent(group);
  return child;
}

function refreshParallelBranchStatus(record) {
  let child = record.service;
  if(!child) {
    record.status = 'running';
    return;
  }
  let state = child.machine.state;
  record.status = state.value.final
    ? (state.name === 'failed' ? 'failed' : 'success')
    : 'running';
}

function onParallelBranchChange(group, record, changed) {
  if(group.detached || group.records[record.name] !== record)
    return;
  if(!record.service && changed && typeof changed === 'object' && changed.machine) {
    // The branch's initial enter cascade (e.g. an immediate chain to final)
    // can notify before interpret returns the service; register the emitting
    // branch service so parent observers can already read it via children.
    record.service = changed;
    group.children[record.name] = changed;
  }
  refreshParallelBranchStatus(record);
  // Branch progress is still reported through the parent's onChange so the
  // panel can read service.children and render every branch.
  notifyParent(group);
  if(group.started)
    maybeJoinParallelGroup(group);
}

function allParallelBranchesSucceeded(group) {
  return group.names.every(name => group.records[name] && group.records[name].status === 'success');
}

function maybeJoinParallelGroup(group) {
  if(group.joined || group.detached)
    return;
  if(!allParallelBranchesSucceeded(group))
    return;
  joinParallelGroup(group);
}

function joinParallelGroup(group) {
  group.joined = true;
  let data = {};
  for(let name of group.names)
    data[name] = group.records[name].service.context;
  let doneEvent = { type: 'done', data };
  let candidates = group.descriptor.transitions.get('done');
  if(candidates && candidates.length)
    return transitionTo(group.service, group.service.machine, doneEvent, candidates);
  return group.service.send(doneEvent);
}

function sendParallelControl(service, event, kind) {
  let group = service._parallelGroup;
  let name = event ? event.branch : undefined;
  let branches = group && group.descriptor.branches;
  if(!group || group.detached || !branches || !Object.prototype.hasOwnProperty.call(branches, name))
    throw new TypeError(`Unknown parallel branch: ${String(name)}`);
  let record = group.records[name];
  if(!record || !record.service)
    throw new TypeError(`Unknown parallel branch: ${String(name)}`);

  if(kind === 'parallel.send') {
    let child = record.service;
    // Events into an already-final branch are a no-op (this also keeps the
    // debug "no transitions" hook from firing for terminal branches).
    if(child.machine.state.value.final)
      return child.machine;
    return child.send(event.event);
  }

  let terminal = record.service.machine.state;
  // Only a branch that ended in the final state named "failed" can be retried;
  // retrying a running or successfully-final branch is a no-op.
  if(!(terminal.value.final && terminal.name === 'failed'))
    return record.service.machine;

  restartParallelBranch(group, record, event);
  return record.service.machine;
}

/**
 * A `parallel` state runs every named child machine independently while the
 * parent stays in this state. All branches reaching a final state whose name
 * is not `failed` joins them with a single `{ type: 'done', data }` event;
 * branches ending in final `failed` stay put until `parallel.retry`.
 */
export function parallel(branches, ...transitions) {
  validateParallelBranches(branches);
  return create(parallelType, {
    branches: valueEnumerable(branches),
    transitions: valueEnumerable(transitionsToMap(transitions)),
    final: valueEnumerable(transitions.length === 0),
    enter: valueEnumerable(enterParallel),
    exit: valueEnumerable(exitParallel)
  });
}

let machine = {
  get state() {
    return {
      name: this.current,
      value: this.states[this.current]
    };
  }
};

export function createMachine(current, states, contextFn = empty) {
  if(typeof current !== 'string') {
    contextFn = states || empty;
    states = current;
    current = Object.keys(states)[0];
  }
  if(d._create) d._create(current, states);
  return create(machine, {
    context: valueEnumerable(contextFn),
    current: valueEnumerable(current),
    states: valueEnumerable(states)
  });
}

function transitionTo(service, machine, fromEvent, candidates) {
  let { context } = service;
  for(let { to, guards, reducers } of candidates) {  
    if(guards(context, fromEvent)) {
      service.context = reducers.call(service, context, fromEvent);

      let original = machine.original || machine;
      let newMachine = create(original, {
        current: valueEnumerable(to),
        original: { value: original }
      });

      let oldState = machine.state.value;
      if(oldState && typeof oldState.exit === 'function') {
        oldState.exit.call(oldState, machine, service, fromEvent);
      }

      if (d._onEnter) d._onEnter(machine, to, service.context, context, fromEvent);
      let state = newMachine.state.value;
      service.machine = newMachine;
      let ret = state.enter(newMachine, service, fromEvent, machine.current);
      service.onChange(service);
      return ret;
    }
  }
}

function send(service, event) {
  let eventName = event.type || event;
  if(eventName === 'parallel.send' || eventName === 'parallel.retry') {
    return sendParallelControl(service, event, eventName);
  }
  let { machine } = service;
  let { value: state, name: currentStateName } = machine.state;
  
  if(state.transitions.has(eventName)) {
    return transitionTo(service, machine, event, state.transitions.get(eventName)) || machine;
  } else {
    if(d._send) d._send(eventName, currentStateName);
  }
  return machine;
}

let service = {
  send(event) {
    send(this, event);
  }
};

export function interpret(machine, onChange, initialContext, event) {
  let s = Object.create(service, {
    machine: valueEnumerableWritable(machine),
    context: valueEnumerableWritable(machine.context(initialContext, event)),
    onChange: valueEnumerable(onChange)
  });
  s.send = s.send.bind(s);
  s.machine = s.machine.state.value.enter(s.machine, s, event);
  return s;
} 
