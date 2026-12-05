// Application state and mutation helpers.  State is deliberately a plain
// object so the whole editor can be exported/imported as JSON, and so the
// scenario submitted to the Go solver is exactly what the coach sees.

export const LIMITS = { teams: 8, legs: 4, edges: 30 };

export function emptyScenario() {
  return {
    name: '新训练课程',
    description: '',
    course: {
      schemaVersion: 1,
      name: 'untitled',
      teams: 2,
      legs: [
        { number: 1, name: '第1棒', start: 'S', finish: 'F' },
        { number: 2, name: '第2棒', start: 'S', finish: 'F' },
      ],
      checkpoints: [
        { id: 'S', name: '起点', x: 90, y: 300 },
        { id: 'A', name: '北分叉', x: 340, y: 150 },
        { id: 'B', name: '南分叉', x: 340, y: 450 },
        { id: 'F', name: '终点', x: 650, y: 300 },
      ],
      edges: [
        { id: 'E1', from: 'S', to: 'A', length: 200, directions: ['forward'] },
        { id: 'E2', from: 'A', to: 'F', length: 200, directions: ['forward'] },
        { id: 'E3', from: 'S', to: 'B', length: 210, directions: ['forward'] },
        { id: 'E4', from: 'B', to: 'F', length: 190, directions: ['forward'] },
      ],
      forbiddenPairs: [],
    },
    locks: [],
    notes: [],
  };
}

export function cloneScenario(s) {
  return JSON.parse(JSON.stringify(s));
}

export function uniqueCheckpointId(course, seed) {
  const used = new Set((course.checkpoints || []).map((c) => c.id));
  let base = seed || 'CP';
  let i = 1;
  while (used.has(`${base}${i}`)) i++;
  return `${base}${i}`;
}

export function uniqueEdgeId(course, seed) {
  const used = new Set((course.edges || []).map((e) => e.id));
  let base = seed || 'E';
  let i = 1;
  while (used.has(`${base}${i}`)) i++;
  return `${base}${i}`;
}

export function ensureLegs(course) {
  for (const leg of course.legs) {
    if (!course.checkpoints.some((c) => c.id === leg.start)) {
      const first = course.checkpoints[0];
      if (first) leg.start = first.id;
    }
    if (!course.checkpoints.some((c) => c.id === leg.finish)) {
      const last = course.checkpoints[course.checkpoints.length - 1];
      if (last) leg.finish = last.id;
    }
  }
}

export function addCheckpoint(course, x, y) {
  const id = uniqueCheckpointId(course, 'C');
  course.checkpoints.push({ id, name: `检查点 ${id}`, x: Math.round(x), y: Math.round(y) });
  return id;
}

export function removeCheckpoint(course, id) {
  course.checkpoints = course.checkpoints.filter((c) => c.id !== id);
  course.edges = course.edges.filter((e) => e.from !== id && e.to !== id);
  for (const leg of course.legs) {
    if (leg.start === id) leg.start = course.checkpoints[0]?.id || '';
    if (leg.finish === id) leg.finish = course.checkpoints[course.checkpoints.length - 1]?.id || '';
  }
  course.forbiddenPairs = (course.forbiddenPairs || []).filter((p) => {
    const alive = (eid) => course.edges.some((e) => e.id === eid);
    return alive(p.before) && alive(p.after);
  });
}

export function addEdge(course, from, to) {
  if (from === to) return null;
  if (course.edges.length >= LIMITS.edges) return null;
  const id = uniqueEdgeId(course, 'E');
  const a = course.checkpoints.find((c) => c.id === from);
  const b = course.checkpoints.find((c) => c.id === to);
  const length = a && b ? Math.round(Math.hypot(b.x - a.x, b.y - a.y) * 1.5) : 100;
  course.edges.push({ id, from, to, length, directions: ['forward'] });
  return id;
}

export function removeEdge(course, id) {
  course.edges = course.edges.filter((e) => e.id !== id);
  course.forbiddenPairs = (course.forbiddenPairs || []).filter((p) => p.before !== id && p.after !== id);
}



export function setDirections(course, edgeId, mode) {
  const edge = course.edges.find((e) => e.id === edgeId);
  if (!edge) return;
  if (mode === 'forward') edge.directions = ['forward'];
  else if (mode === 'reverse') edge.directions = ['reverse'];
  else if (mode === 'both') edge.directions = ['forward', 'reverse'];
  else edge.directions = [];
}

export function addForbiddenPair(course, before, after) {
  if (before === after) return false;
  course.forbiddenPairs = course.forbiddenPairs || [];
  if (course.forbiddenPairs.some((p) => p.before === before && p.after === after)) return false;
  course.forbiddenPairs.push({ before, after });
  return true;
}

export function removeForbiddenPair(course, index) {
  course.forbiddenPairs.splice(index, 1);
}

export function setTeams(course, teams) {
  course.teams = Math.max(1, Math.min(LIMITS.teams, Math.round(teams)));
  course.locks = (course.locks || []).filter((l) => l.team <= course.teams);
}

export function lockKey(lock) {
  return `${lock.team}/${lock.leg}/${lock.routeId}`;
}

export function upsertLock(locks, lock) {
  locks = locks.filter((l) => !(l.team === lock.team && l.leg === lock.leg));
  if (lock.routeId) locks.push(lock);
  return locks;
}

export function clearLock(locks, team, leg) {
  return locks.filter((l) => !(l.team === team && l.leg === leg));
}

export function findLock(locks, team, leg) {
  return (locks || []).find((l) => l.team === team && l.leg === leg) || null;
}

// nextLegNumber and addLeg/removeLeg keep leg numbers contiguous, because the
// Go solver keys legs by number.
export function addLeg(course) {
  if (course.legs.length >= LIMITS.legs) return false;
  const n = course.legs.length + 1;
  const start = course.checkpoints[0]?.id || '';
  const finish = course.checkpoints[course.checkpoints.length - 1]?.id || '';
  course.legs.push({ number: n, name: `第${n}棒`, start, finish });
  return true;
}

export function removeLeg(course) {
  if (course.legs.length <= 1) return false;
  const removed = course.legs.pop();
  course.locks = (course.locks || []).filter((l) => l.leg !== removed.number && l.leg <= course.legs.length);
  return true;
}


