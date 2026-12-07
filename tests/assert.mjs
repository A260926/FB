export function check(value, message) { if (!value) throw new Error(message); }
export function equal(actual, expected, message) { check(JSON.stringify(actual) === JSON.stringify(expected), `${message}: ${JSON.stringify(actual)} != ${JSON.stringify(expected)}`); }
export async function until(fn) {
  const end = performance.now() + 5000;
  while (!fn()) { if (performance.now() > end) throw new Error('condition timed out'); await new Promise(r=>setTimeout(r,10)); }
}
export function deferred() { let resolve, reject; const promise = new Promise((a,b)=>{resolve=a;reject=b}); return {promise,resolve,reject}; }
export async function tick() { await Promise.resolve(); await new Promise(r=>setTimeout(r,0)); }
