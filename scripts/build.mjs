// Build src/**/*.ts into dist/ using only Node built-ins (no TypeScript install needed).
// String enums are lowered to frozen objects, then types are stripped.
import { stripTypeScriptTypes } from 'node:module';
import fs from 'node:fs';
import path from 'node:path';

const root = path.resolve(import.meta.dirname, '..');
const srcDir = path.join(root, 'src');
const outDir = path.join(root, 'dist');

function lowerEnums(code) {
	return code.replace(/export enum (\w+) \{([\s\S]*?)\n\}/g, (_, name, body) => {
		const members = body
			.replace(/\/\*[\s\S]*?\*\//g, '')
			.split(',')
			.map((x) => x.trim())
			.filter(Boolean)
			.map((x) => {
				const m = /^(\w+)\s*=\s*('[^']*'|"[^"]*")$/.exec(x);
				if (!m) {
					throw new Error(`unsupported enum member in ${name}: ${x}`);
				}
				return `\t${m[1]}: ${m[2]},`;
			});
		return `export const ${name} = Object.freeze({\n${members.join('\n')}\n});`;
	});
}

function rewriteImports(code) {
	return code.replace(/(from\s+|import\s+)(['"])(\.{1,2}\/[^'"]+)\2/g, (_, kw, q, spec) => {
		return `${kw}${q}${spec.replace(/\.ts$/, '')}.mjs${q}`;
	});
}

function walk(dir) {
	const out = [];
	for (const ent of fs.readdirSync(dir, { withFileTypes: true })) {
		const p = path.join(dir, ent.name);
		if (ent.isDirectory()) {
			out.push(...walk(p));
		} else if (ent.name.endsWith('.ts') && !ent.name.endsWith('.d.ts')) {
			out.push(p);
		}
	}
	return out;
}

fs.rmSync(outDir, { recursive: true, force: true });
for (const file of walk(srcDir)) {
	const rel = path.relative(srcDir, file).replace(/\.ts$/, '.mjs');
	const target = path.join(outDir, rel);
	fs.mkdirSync(path.dirname(target), { recursive: true });
	const ts = fs.readFileSync(file, 'utf8');
	const js = rewriteImports(stripTypeScriptTypes(lowerEnums(ts)));
	fs.writeFileSync(target, js);
}
