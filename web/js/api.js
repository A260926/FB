// Thin offline API client.  Every call goes to the local Go server; nothing
// leaves the machine.

async function post(url, payload) {
  const res = await fetch(url, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(payload),
  });
  if (!res.ok) {
    throw new Error(`请求失败 ${res.status}`);
  }
  return res.json();
}

export async function fetchFixtures() {
  const res = await fetch('/api/fixtures');
  if (!res.ok) throw new Error('无法读取示例列表');
  return res.json();
}

export async function fetchFixture(path) {
  const res = await fetch(path);
  if (!res.ok) throw new Error('无法读取示例');
  return res.json();
}

export function validateScenario(scenario) {
  return post('/api/validate', { scenario });
}

export function enumerateRoutes(scenario) {
  return post('/api/routes', { scenario });
}

export function solveScenario(scenario) {
  return post('/api/solve', { scenario });
}
