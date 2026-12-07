import fs from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {createService} from '../src/server.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(here, '..');

async function reply(response) {
  if (!response.ok) {
    throw new Error('HTTP ' + response.status + ': ' + await response.text());
  }
  return response.json();
}

/**
 * Exercises the real HTTP service end to end:
 *   - creates the service from src/server.mjs
 *   - subscribes every fixture via POST /subscribe
 *   - publishes the shared "result" event once with POST /publish?value=ready
 *   - writes the observed synchronous and microtask rows to .out/requests.json
 *   - reads that file back and returns its parsed content
 */
export async function runRequestExample() {
  const fixture = JSON.parse(await fs.readFile(path.join(root, 'fixtures', 'requests.json'), 'utf8'));
  const {server, hub} = createService();
  await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));

  try {
    const base = 'http://127.0.0.1:' + server.address().port;

    for (const request of fixture) {
      const query = new URLSearchParams({id: request.requestId, tenant: request.tenant});
      await reply(await fetch(base + '/subscribe?' + query, {method: 'POST'}));
    }

    const rows = await reply(await fetch(base + '/publish?' + new URLSearchParams({value: 'ready'}), {method: 'POST'}));
    const sync = rows.filter(row => !row.phase).map(row => [row.requestId, row.tenant]);
    const async = rows.filter(row => row.phase === 'microtask').map(row => [row.requestId, row.tenant]);

    const result = {sync, async};
    const outDir = path.join(process.cwd(), '.out');
    await fs.mkdir(outDir, {recursive: true});
    const outFile = path.join(outDir, 'requests.json');
    await fs.writeFile(outFile, JSON.stringify(result, null, 2) + '\n');

    // Re-read from disk so the returned value is what was actually persisted.
    return JSON.parse(await fs.readFile(outFile, 'utf8'));
  } finally {
    await new Promise(resolve => server.close(resolve));
    hub.close();
  }
}
