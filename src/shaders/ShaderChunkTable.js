import { ShaderChunk } from './ShaderChunk.js';

const includePattern = /#include +<([\w\d.]+)>/g;

/**
 * Error thrown when a shader chunk include cannot be resolved.
 * Keeps the chunk name, the origin text and the line so that callers can build a locatable diagnostic.
 */
class ShaderChunkError extends Error {

	constructor(message, details = {}) {
		super(message);

		this.name = 'ShaderChunkError';

		this.chunk = details.chunk;
		this.origin = details.origin;
		this.line = details.line;
		this.chain = details.chain;
		this.errorType = details.errorType;
	}

}

/**
 * A renderer owned view over the exported {@link ShaderChunk} table.
 *
 * The exported ShaderChunk object is never modified. Overrides live in this table only,
 * so each renderer (and each WebGLPrograms instance) can resolve includes differently
 * without affecting another renderer.
 */
class ShaderChunkTable {

	/**
	 * @param {Map<string, string>|object} [overrides] - Initial overrides.
	 */
	constructor(overrides) {
		this._overrides = new Map();

		if (overrides instanceof Map) {
			for (const [name, source] of overrides) {
				this._overrides.set(name, source);
			}
		} else if (overrides) {
			for (const name in overrides) {
				this._overrides.set(name, overrides[name]);
			}
		}
	}

	/**
	 * Whether the name can be resolved (either overridden or exported).
	 * @param {string} name
	 * @returns {boolean}
	 */
	has(name) {
		return this._overrides.has(name) || Object.prototype.hasOwnProperty.call(ShaderChunk, name);
	}

	/**
	 * Resolve the chunk source. Overrides win; otherwise the exported ShaderChunk is used.
	 * @param {string} name
	 * @returns {string|undefined}
	 */
	get(name) {
		if (this._overrides.has(name)) {
			return this._overrides.get(name);
		}

		return ShaderChunk[name];
	}

	/**
	 * Return a copy of the override map.
	 * @returns {Map<string, string>}
	 */
	cloneOverrides() {
		return new Map(this._overrides);
	}

	/**
	 * Return a new table with the same overrides.
	 * @returns {ShaderChunkTable}
	 */
	clone() {
		return new ShaderChunkTable(this._overrides);
	}

}

function getLine(source, index) {
	let line = 1;

	for (let i = 0; i < index; i++) {
		if (source.charCodeAt(i) === 10) line++;
	}

	return line;
}

/**
 * Resolve all #include <name> directives of a source with a given table.
 *
 * Direct and nested includes are resolved, cycles and missing names are reported with
 * the origin chunk (or shader stage) and the line inside that origin.
 *
 * @param {string} source - The GLSL source (shader stage or chunk).
 * @param {ShaderChunkTable} table - The chunk table to resolve with.
 * @param {string} [origin='shader source'] - Human readable origin of the source.
 * @returns {{code: string, dependencies: Set<string>}} The expanded code and every chunk name reached.
 */
function parseShaderIncludes(source, table, origin = 'shader source') {
	const dependencies = new Set();

	function walk(text, stack, currentOrigin) {
		// Use a fresh RegExp for every level: a shared global regex would have its
		// lastIndex mutated by the nested replaces performed below.
		const pattern = new RegExp(includePattern.source, 'g');

		return text.replace(pattern, function(match, name, offset) {
			const line = getLine(text, offset);

			const stackIndex = stack.indexOf(name);
			if (stackIndex !== -1) {
				const chain = stack.slice(stackIndex).concat(name);
				throw new ShaderChunkError(
					`Circular shader chunk include detected: ${chain.join(' -> ')} ` +
					`(origin: ${currentOrigin}, line ${line})`,
					{ chunk: name, origin: currentOrigin, line, chain, errorType: 'cycle' }
				);
			}

			const chunk = table.get(name);
			if (chunk === undefined) {
				throw new ShaderChunkError(
					`Missing shader chunk <${name}> (origin: ${currentOrigin}, line ${line})`,
					{ chunk: name, origin: currentOrigin, line, errorType: 'missing' }
				);
			}

			dependencies.add(name);

			return walk(chunk, stack.concat(name), `chunk <${name}>`);
		});
	}

	const code = walk(source, [], origin);

	return { code, dependencies };
}

/**
 * Collect the chunk names reached by a source without expanding it.
 * Used for dependency tracking, where the caller only needs the names.
 * @param {string} source
 * @param {ShaderChunkTable} table
 * @param {string} [origin='shader source']
 * @returns {Set<string>}
 */
function collectShaderChunkDependencies(source, table, origin = 'shader source') {
	return parseShaderIncludes(source, table, origin).dependencies;
}

function getShippedShaderChunk(name) {
	return Object.prototype.hasOwnProperty.call(ShaderChunk, name) ? ShaderChunk[name] : undefined;
}

export { ShaderChunkTable, ShaderChunkError, getShippedShaderChunk, parseShaderIncludes, collectShaderChunkDependencies };
