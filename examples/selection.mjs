import fs from 'node:fs/promises';
import {Profiles} from '../src/profiles.mjs';

// Load the bundled recursive fixture through Profiles, attribute the documented
// 35 μs focus window, persist the report to .out/selection.json, and return
// the parsed file contents.
export async function runSelectionExample() {
  const profiles = new Profiles();
  const id = await profiles.loadFixture();
  const report = await profiles.analyze(id, {from: 25, to: 110, focus: [1, 2, 3]});

  await fs.mkdir('.out', {recursive: true});
  const target = '.out/selection.json';
  await fs.writeFile(target, JSON.stringify(report, null, 2));
  return JSON.parse(await fs.readFile(target, 'utf8'));
}
