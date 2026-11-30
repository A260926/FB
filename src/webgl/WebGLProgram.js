import { WebGLUniforms } from './WebGLUniforms.js';
import { WebGLAttribute } from './WebGLAttribute.js';

let programIdCount = 0;

class WebGLProgram {

	constructor(gl, vshader, fshader) {
		this.gl = gl;
		this.vshaderSource = vshader;
		this.fshaderSource = fshader;

		this.id = programIdCount++;
		this.usedTimes = 1;

		this.code = '';
		this.name = '';

		this.lightId = -1;
		this.lightVersion = -1;
		this.cameraId = -1;
		this.cameraVersion = -1;
		this.sceneId = -1;
		this.sceneVersion = -1;

		// Metadata used by replaceShaderChunks to rebuild this program with another chunk table.
		// `source` keeps the inputs used to generate the full source, so a rebuild is identical
		// except for the chunk table.
		this.source = null;
		this.chunkDependencies = null;

		// Filled when a compile or link failure is detected.
		this.compileError = null;

		this.program;

		this._checkErrors = true;
		this._compileAsynchronously = false;
		this._silent = false;
		this._status = 0;
		this._shaderStatus = null;

		let program, vertexShader, fragmentShader;

		const vshaderSource = vshader;
		const fshaderSource = fshader;

		// compile program
		this.compile = function(options) {
			// create shaders

			vertexShader = loadShader(gl, gl.VERTEX_SHADER, vshaderSource);
			fragmentShader = loadShader(gl, gl.FRAGMENT_SHADER, fshaderSource);

			// create a program object

			program = gl.createProgram();
			gl.attachShader(program, vertexShader);
			gl.attachShader(program, fragmentShader);
			gl.linkProgram(program);

			this.program = program;

			// set properties

			this._checkErrors = options.checkErrors;
			this._compileAsynchronously = options.compileAsynchronously;
			this._silent = options.silent === true;
			this._status = 1;
			this.compileError = null;

			// Capture shader compile results before the shaders are deleted.
			// According to the WebGL spec a shader that is still attached to a program
			// can be queried after deleteShader(), but keeping the status here makes
			// the diagnostic independent from driver behaviour.

			if (this._checkErrors) {
				const vertexOk = gl.getShaderParameter(vertexShader, gl.COMPILE_STATUS) !== false;
				const fragmentOk = gl.getShaderParameter(fragmentShader, gl.COMPILE_STATUS) !== false;

				this._shaderStatus = {
					vertexOk: vertexOk,
					fragmentOk: fragmentOk,
					vertexLog: vertexOk ? '' : (gl.getShaderInfoLog(vertexShader) || '').trim(),
					fragmentLog: fragmentOk ? '' : (gl.getShaderInfoLog(fragmentShader) || '').trim()
				};
			} else {
				this._shaderStatus = null;
			}

			// here we can delete shaders,
			// according to the documentation: https://www.opengl.org/sdk/docs/man/html/glLinkProgram.xhtml

			gl.deleteShader(vertexShader);
			gl.deleteShader(fragmentShader);
		};

		// check if program is ready to be used
		this.isReady = function(parallelShaderCompileExt) {
			if (this._status === 1) {
				if (this._compileAsynchronously && parallelShaderCompileExt) {
					if (gl.getProgramParameter(program, parallelShaderCompileExt.COMPLETION_STATUS_KHR)) {
						this._status = 2;
						this._tryCheckErrors();
					}
				} else {
					this._status = 2;
					this._tryCheckErrors();
				}
			}

			return this._status === 2;
		};

		this._tryCheckErrors = function() {
			if (!this._checkErrors) return;

			const linkOk = gl.getProgramParameter(program, gl.LINK_STATUS) !== false;
			const shaderStatus = this._shaderStatus;

			const vertexOk = shaderStatus ? shaderStatus.vertexOk : true;
			const fragmentOk = shaderStatus ? shaderStatus.fragmentOk : true;

			if (!linkOk || !vertexOk || !fragmentOk) {
				const programLog = linkOk ? '' : (gl.getProgramInfoLog(program) || '').trim();

				const diagnostic = buildDiagnostic(
					program,
					this.name,
					programLog,
					vertexOk,
					vertexOk ? '' : shaderStatus.vertexLog,
					fragmentOk,
					fragmentOk ? '' : shaderStatus.fragmentLog,
					vshaderSource,
					fshaderSource
				);

				this.compileError = diagnostic;
				this.program = undefined;
				this._status = 0;

				if (!this._silent) {
					console.error(
						'Shader Error ' + gl.getError() + ' - ' +
						'VALIDATE_STATUS ' + gl.getProgramParameter(program, gl.VALIDATE_STATUS) + '\n\n' +
						diagnostic.message
					);
				}
			}
		};

		// set up caching for uniforms

		let cachedUniforms;

		this.getUniforms = function() {
			if (cachedUniforms === undefined) {
				cachedUniforms = new WebGLUniforms(gl, program);
			}
			return cachedUniforms;
		};

		// set up caching for attributes

		let cachedAttributes;

		this.getAttributes = function() {
			if (cachedAttributes === undefined) {
				cachedAttributes = extractAttributes(gl, program);
			}
			return cachedAttributes;
		};

		// free program

		this.dispose = function() {
			if (this._disposed) return;
			this._disposed = true;

			// `program` is the closure handle. It survives this.program being cleared
			// on a link error, so failed candidates can still release their GL object.
			if (program !== undefined && program !== null) {
				gl.deleteProgram(program);
			}

			this.program = undefined;
			this._status = 0;
		};
	}

}

/**
 * Build a locatable diagnostic out of a failed program.
 * @param {WebGLProgram} program - The underlying GL program object.
 * @param {string} name - The shader name (SHADER_NAME).
 * @param {string} programLog - The program info log.
 * @param {boolean} vertexOk - Whether the vertex shader compiled.
 * @param {string} vertexLog - The vertex shader info log.
 * @param {boolean} fragmentOk - Whether the fragment shader compiled.
 * @param {string} fragmentLog - The fragment shader info log.
 * @param {string} vertexSource - The full vertex source.
 * @param {string} fragmentSource - The full fragment source.
 * @returns {object} The diagnostic.
 */
function buildDiagnostic(program, name, programLog, vertexOk, vertexLog, fragmentOk, fragmentLog, vertexSource, fragmentSource) {
	const parts = ['Shader program "' + (name || '') + '" (id ' + (program ? program.id : -1) + ') failed to link.'];

	if (programLog) parts.push('Program info log:\n' + programLog);

	const vertexErrors = vertexOk ? '' : formatShaderErrors('VERTEX', vertexLog, vertexSource);
	const fragmentErrors = fragmentOk ? '' : formatShaderErrors('FRAGMENT', fragmentLog, fragmentSource);

	if (vertexErrors) parts.push(vertexErrors);
	if (fragmentErrors) parts.push(fragmentErrors);

	return {
		type: 'program',
		name: name,
		programLog: programLog,
		vertexOk: vertexOk,
		fragmentOk: fragmentOk,
		vertexLog: vertexLog,
		fragmentLog: fragmentLog,
		vertexSource: vertexSource,
		fragmentSource: fragmentSource,
		message: parts.join('\n\n')
	};
}

function formatShaderErrors(type, errors, source) {
	const errorMatches = /ERROR: 0:(\d+)/.exec(errors);

	if (errorMatches) {
		const errorLine = parseInt(errorMatches[1]);
		return type + ' shader\n\n' + errors + '\n\n' + handleSource(source, errorLine);
	}

	return type + ' shader\n\n' + errors;
}

function handleSource(string, errorLine) {
	const lines = string.split('\n');
	const lines2 = [];

	const from = Math.max(errorLine - 6, 0);
	const to = Math.min(errorLine + 6, lines.length);

	for (let i = from; i < to; i++) {
		const line = i + 1;
		lines2.push(`${line === errorLine ? '>' : ' '} ${line}: ${lines[i]}`);
	}

	return lines2.join('\n');
}

function loadShader(gl, type, source) {
	const shader = gl.createShader(type);
	gl.shaderSource(shader, source);
	gl.compileShader(shader);
	return shader;
}

// extract attributes
function extractAttributes(gl, program) {
	const attributes = {};

	const totalAttributes = gl.getProgramParameter(program, gl.ACTIVE_ATTRIBUTES);

	for (let i = 0; i < totalAttributes; i++) {
		const attribData = gl.getActiveAttrib(program, i);
		attributes[attribData.name] = new WebGLAttribute(gl, program, attribData);
	}

	return attributes;
}

export { WebGLProgram };
