/**
 * Local bundle builder for the grid-mode work.
 *
 * The repository's npm build scripts invoke rollup through `npm run` with
 * Windows-style `set NODE_ENV=...` prefixes; this driver runs the same
 * rollup pipeline directly with an explicit NODE_ENV and resolves the
 * toolchain from `.buildtools/node_modules` (so it works without a full
 * `npm install` of the testcafe devDependencies).
 *
 * Usage: node scripts/build-grid-bundle.cjs
 */
const path = require('path');
const fs = require('fs');
const { createRequire } = require('module');

const repoRoot = path.resolve(__dirname, '..');
process.chdir(repoRoot);

const toolRequire = createRequire(path.join(repoRoot, '.buildtools', 'node_modules', 'noop.js'));
const rollup = toolRequire('rollup');
const babel = toolRequire('rollup-plugin-babel');
const json = toolRequire('rollup-plugin-json');
const resolve = toolRequire('rollup-plugin-node-resolve');

// Resolve Babel presets/plugins from the complete isolated toolchain so the
// partially-populated root node_modules (interrupted `npm install`) cannot
// break config resolution.
const presetEnv = toolRequire('@babel/preset-env');
const objectAssignPlugin = toolRequire('@babel/plugin-transform-object-assign');

const pkg = JSON.parse(fs.readFileSync(path.join(repoRoot, 'package.json'), 'utf8'));
const banner = `/**!
 * Sortable ${pkg.version}
 * @author	RubaXa   <trash@rubaxa.org>
 * @author	owenm    <owen23355@gmail.com>
 * @license MIT
 */`;

function commonPlugins(nodeEnv) {
	process.env.NODE_ENV = nodeEnv;
	const presets = nodeEnv === 'es'
		? [[presetEnv, { modules: false }]]
		: [presetEnv];

	return [
		json(),
		babel({
			babelrc: false,
			configFile: false,
			presets,
			plugins: [objectAssignPlugin],
			exclude: 'node_modules/**'
		}),
		resolve()
	];
}

const builds = [
	{
		input: 'entry/entry-complete.js',
		output: { file: 'Sortable.js', format: 'umd', name: 'Sortable', banner, exports: 'default' },
		nodeEnv: 'umd'
	},
	{
		input: 'entry/entry-core.js',
		output: { file: 'modular/sortable.core.esm.js', format: 'esm', banner },
		nodeEnv: 'es'
	},
	{
		input: 'entry/entry-defaults.js',
		output: { file: 'modular/sortable.esm.js', format: 'esm', banner },
		nodeEnv: 'es'
	},
	{
		input: 'entry/entry-complete.js',
		output: { file: 'modular/sortable.complete.esm.js', format: 'esm', banner },
		nodeEnv: 'es'
	}
];

(async function run() {
	for (const cfg of builds) {
		console.log(`\n[build] ${cfg.input} -> ${cfg.output.file} (${cfg.output.format}, NODE_ENV=${cfg.nodeEnv})`);
		const bundle = await rollup.rollup({
			input: path.join(repoRoot, cfg.input),
			plugins: commonPlugins(cfg.nodeEnv)
		});
		await bundle.write(Object.assign({ sourcemap: false }, cfg.output));
		if (typeof bundle.close === 'function') await bundle.close();
		console.log(`[build] wrote ${cfg.output.file}`);
	}
	console.log('\n[build] all bundles built.');
})().catch(err => {
	console.error('[build] FAILED:', err);
	process.exit(1);
});
