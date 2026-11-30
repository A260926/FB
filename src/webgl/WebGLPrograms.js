import { WebGLProgram } from './WebGLProgram.js';
import { MATERIAL_TYPE, TEXEL_ENCODING_TYPE, SHADOW_TYPE, SHADING_TYPE, VERTEX_COLOR, DRAW_SIDE } from '../const.js';
import { ShaderChunkTable, parseShaderIncludes, collectShaderChunkDependencies } from '../shaders/ShaderChunkTable.js';
import { ShaderLib } from '../shaders/ShaderLib.js';

class WebGLPrograms {

	constructor(gl, state, capabilities, gpuMemory) {
		this._gl = gl;
		this._state = state;
		this._capabilities = capabilities;
		this._gpuMemory = gpuMemory;

		this._programs = [];

		// Chunk overrides owned by this renderer. Shared exported ShaderChunk is never modified.
		this._chunkTable = new ShaderChunkTable();
	}

	getProgram(material, props, programCode, compileOptions) {
		const programs = this._programs;

		let program;

		for (let p = 0, pl = programs.length; p < pl; p++) {
			const programInfo = programs[p];
			if (programInfo.code === programCode) {
				program = programInfo;
				++program.usedTimes;
				break;
			}
		}

		if (program === undefined) {
			const customDefines = generateDefines(material.defines);

			const vertexShader = ShaderLib[material.type + '_vert'] || material.vertexShader || ShaderLib.basic_vert;
			const fragmentShader = ShaderLib[material.type + '_frag'] || material.fragmentShader || ShaderLib.basic_frag;

			program = createProgram(this._gl, customDefines, props, vertexShader, fragmentShader, this._chunkTable);
			program.name = props.shaderName;
			program.compile(compileOptions);
			program.code = programCode;

			programs.push(program);
			this._gpuMemory._updateProgram(1);
		}

		return program;
	}

	/**
	 * Return the resident programs whose expanded sources reach at least one of the given
	 * chunk names. Dependency sets are recorded when a program's full source is generated,
	 * so a chunk that was rewired by a previous replacement propagates through its new
	 * relationship.
	 * @param {Set<string>|string[]} chunkNames
	 * @returns {WebGLProgram[]}
	 */
	getAffectedPrograms(chunkNames) {
		const names = chunkNames instanceof Set ? chunkNames : new Set(chunkNames);
		const affected = [];

		for (let i = 0, l = this._programs.length; i < l; i++) {
			const program = this._programs[i];
			const dependencies = program.chunkDependencies;

			if (!dependencies) continue;

			for (const name of names) {
				if (dependencies.has(name)) {
					affected.push(program);
					break;
				}
			}
		}

		return affected;
	}

	/**
	 * Expand a set of chunk names with the chunks they include.
	 *
	 * Replacing a chunk that itself contains `#include <x>` affects every program that
	 * reaches the replaced chunk, even though those programs only recorded the names they
	 * expanded. Resolve the updated chunks against the new table and add every name they
	 * reach. Unknown or malformed names are left alone; the candidate build reports them.
	 * @param {Set<string>} names
	 * @param {ShaderChunkTable} chunkTable
	 * @returns {Set<string>}
	 */
	expandAffectedNames(names, chunkTable) {
		const expanded = new Set(names);

		for (const name of names) {
			const source = chunkTable.get(name);
			if (typeof source !== 'string') continue;

			let dependencies;
			try {
				dependencies = collectShaderChunkDependencies(source, chunkTable, 'chunk <' + name + '>');
			} catch (error) {
				// Report the resolution failure when the candidate is built so it carries
				// the offending program's context.
				continue;
			}

			for (const dependency of dependencies) {
				expanded.add(dependency);
			}
		}

		return expanded;
	}

	/**
	 * Build and synchronously validate candidate programs for the given resident programs.
	 *
	 * Nothing is published here. If any candidate fails, every candidate prepared so far is
	 * disposed and an Error with a locatable diagnostic is thrown.
	 *
	 * @param {WebGLProgram[]} oldPrograms
	 * @param {ShaderChunkTable} chunkTable
	 * @returns {Map<WebGLProgram, WebGLProgram>}
	 */
	buildProgramCandidates(oldPrograms, chunkTable) {
		const gl = this._gl;
		const candidates = new Map();
		let current = null;

		const disposeAll = function() {
			if (current !== null) {
				current.dispose();
				current = null;
			}

			for (const candidate of candidates.values()) {
				candidate.dispose();
			}
		};

		try {
			for (let i = 0; i < oldPrograms.length; i++) {
				const oldProgram = oldPrograms[i];
				const source = oldProgram.source;

				if (!source) {
					throw new Error(
						'WebGLRenderer.replaceShaderChunks: program "' + oldProgram.name + '" (id ' + oldProgram.id + ') ' +
						'has no recorded source and cannot be rebuilt.'
					);
				}

				// Create the candidate before touching `current`, so a failure while
				// resolving includes leaves no GL object behind.
				current = null;

				let candidate;
				try {
					candidate = createProgram(gl, source.defines, source.props, source.vertex, source.fragment, chunkTable);
				} catch (error) {
					error.message = 'WebGLRenderer.replaceShaderChunks: failed to rebuild program "' +
						oldProgram.name + '" (id ' + oldProgram.id + '):\n' + error.message;
					throw error;
				}

				current = candidate;
				current.name = oldProgram.name;
				current.code = oldProgram.code;

				// Force synchronous, silent error checking: replaceShaderChunks is a
				// synchronous transaction and must not depend on async compilation.
				current.compile({
					checkErrors: true,
					compileAsynchronously: false,
					silent: true
				});

				const ready = current.isReady(this._capabilities.parallelShaderCompileExt);

				if (!ready || current.compileError) {
					throw new Error(
						'WebGLRenderer.replaceShaderChunks: failed to rebuild program "' + oldProgram.name + '"' +
						(current.compileError ? '\n\n' + current.compileError.message : '.')
					);
				}

				candidates.set(oldProgram, current);
				current = null;
			}
		} catch (error) {
			disposeAll();
			throw error;
		}

		return candidates;
	}

	/**
	 * Publish a batch of candidate programs, swapping them into the resident program list.
	 * The candidate inherits the old program's reference count, so the number of material
	 * references does not change. GPU program accounting is transferred as a whole: the
	 * replacement takes over the old program's slot. The caller releases the old program
	 * with releaseReplacedProgram once no material references it.
	 * @param {Map<WebGLProgram, WebGLProgram>} candidates
	 * @returns {number} The number of replaced programs.
	 */
	commitProgramCandidates(candidates) {
		let updated = 0;

		for (const [oldProgram, newProgram] of candidates) {
			const index = this._programs.indexOf(oldProgram);

			if (index === -1) {
				throw new Error(
					'WebGLRenderer.replaceShaderChunks: program "' + oldProgram.name + '" (id ' + oldProgram.id + ') ' +
					'is no longer resident.'
				);
			}

			newProgram.usedTimes = oldProgram.usedTimes;

			// Deliberately do not inherit camera/scene/light version tracking: the new
			// program has empty uniform caches, so the next draw must re-upload them.

			this._programs[index] = newProgram;
			updated++;
		}

		return updated;
	}

	/**
	 * Apply a new chunk table after a successful transaction.
	 * @param {ShaderChunkTable} chunkTable
	 */
	setChunkTable(chunkTable) {
		this._chunkTable = chunkTable;
	}

	/**
	 * Dispose a program that was already swapped out of the resident list by
	 * commitProgramCandidates. Its GPU program slot was handed over to the replacement,
	 * so the GPU program count is not changed here; the replacement carries the count
	 * and will release it once its own reference count drops to zero.
	 * @param {WebGLProgram} program
	 */
	releaseReplacedProgram(program) {
		program.usedTimes = 0;
		program.dispose();
	}

	releaseProgram(program) {
		if (--program.usedTimes === 0) {
			const programs = this._programs;

			// Remove from unordered set
			const index = programs.indexOf(program);
			programs[index] = programs[programs.length - 1];
			programs.pop();

			// Free WebGL resources
			program.dispose(this._gl);
			this._gpuMemory._updateProgram(-1);
		}
	}

	generateProps(material, object, lightingState, renderStates) {
		const state = this._state;
		const capabilities = this._capabilities;

		const fog = material.fog ? renderStates.scene.fog : null;
		const envMap = material.envMap !== undefined ? (material.envMap || renderStates.scene.environment) : null;
		const logarithmicDepthBuffer = renderStates.scene.logarithmicDepthBuffer;
		const disableShadowSampler = renderStates.scene.disableShadowSampler;
		const numClippingPlanes = (material.clippingPlanes && material.clippingPlanes.length > 0) ? material.clippingPlanes.length : renderStates.scene.numClippingPlanes;

		const HAS_CLEARCOAT = material.clearcoat > 0;

		const HAS_DIFFUSEMAP = !!material.diffuseMap;
		const HAS_ALPHAMAP = !!material.alphaMap;
		const HAS_EMISSIVEMAP = !!material.emissiveMap;
		const HAS_AOMAP = !!material.aoMap;
		const HAS_NORMALMAP = !!material.normalMap;
		const HAS_BUMPMAP = !!material.bumpMap;
		const HAS_SPECULARMAP = !!material.specularMap;
		const HAS_ROUGHNESSMAP = !!material.roughnessMap;
		const HAS_METALNESSMAP = !!material.metalnessMap;
		const HAS_GLOSSINESSMAP = !!material.glossinessMap;

		const HAS_ENVMAP = !!envMap;

		const HAS_CLEARCOATMAP = HAS_CLEARCOAT && !!material.clearcoatMap;
		const HAS_CLEARCOAT_ROUGHNESSMAP = HAS_CLEARCOAT && !!material.clearcoatRoughnessMap;
		const HAS_CLEARCOAT_NORMALMAP = HAS_CLEARCOAT && !!material.clearcoatNormalMap;

		_activeMapCoords = material.extUvCoordMask; // reset

		const props = {}; // cache this props?

		props.shaderName = (material.type === MATERIAL_TYPE.SHADER && material.shaderName) ? material.shaderName : material.type;

		// capabilities

		props.version = capabilities.version;
		props.precision = material.precision || capabilities.maxPrecision;
		props.useStandardDerivatives = capabilities.version >= 2 || !!capabilities.getExtension('OES_standard_derivatives') || !!capabilities.getExtension('GL_OES_standard_derivatives');
		props.useShaderTextureLOD = capabilities.version >= 2 || !!capabilities.getExtension('EXT_shader_texture_lod');

		// maps

		props.useDiffuseMap = HAS_DIFFUSEMAP;
		props.useAlphaMap = HAS_ALPHAMAP;
		props.useEmissiveMap = HAS_EMISSIVEMAP;
		props.useAOMap = HAS_AOMAP;
		props.useNormalMap = HAS_NORMALMAP;
		props.useBumpMap = HAS_BUMPMAP;
		props.useSpecularMap = HAS_SPECULARMAP;
		props.useRoughnessMap = HAS_ROUGHNESSMAP;
		props.useMetalnessMap = HAS_METALNESSMAP;
		props.useGlossinessMap = HAS_GLOSSINESSMAP;

		props.useEnvMap = HAS_ENVMAP;
		props.envMapCombine = HAS_ENVMAP && material.envMapCombine;

		props.useClearcoat = HAS_CLEARCOAT;
		props.useClearcoatMap = HAS_CLEARCOATMAP;
		props.useClearcoatRoughnessMap = HAS_CLEARCOAT_ROUGHNESSMAP;
		props.useClearcoatNormalMap = HAS_CLEARCOAT_NORMALMAP;

		props.diffuseMapUv = HAS_DIFFUSEMAP && getUVChannel(material.diffuseMapCoord);
		props.alphaMapUv = HAS_ALPHAMAP && getUVChannel(material.alphaMapCoord);
		props.emissiveMapUv = HAS_EMISSIVEMAP && getUVChannel(material.emissiveMapCoord);
		props.aoMapUv = HAS_AOMAP && getUVChannel(material.aoMapCoord);
		props.normalMapUv = HAS_NORMALMAP && getUVChannel(material.normalMapCoord);

		if (HAS_BUMPMAP || HAS_SPECULARMAP || HAS_ROUGHNESSMAP || HAS_METALNESSMAP || HAS_GLOSSINESSMAP || HAS_CLEARCOATMAP || HAS_CLEARCOAT_ROUGHNESSMAP || HAS_CLEARCOAT_NORMALMAP) {
			_activeMapCoords |= 1 << 0; // these maps use uv coord 0 by default
		}

		props.activeMapCoords = _activeMapCoords;

		// lights

		lightingState.setProgramProps(props, object.receiveShadow);

		props.useShadowSampler = capabilities.version >= 2 && !disableShadowSampler;
		props.shadowType = object.shadowType;
		if (!props.useShadowSampler &&
			(
				props.shadowType == SHADOW_TYPE.PCF3_SOFT ||
				props.shadowType == SHADOW_TYPE.PCF5_SOFT ||
				props.shadowType == SHADOW_TYPE.PCSS16_SOFT ||
				props.shadowType == SHADOW_TYPE.PCSS32_SOFT ||
				props.shadowType == SHADOW_TYPE.PCSS64_SOFT
			)
		) {
			props.shadowType = SHADOW_TYPE.VOGEL5_SOFT;

			if (props.useShadow) {
				console.warn('WebGLPrograms: PCF and PCSS shadow type need shadow sampler support, falling back to VOGEL5_SOFT.');
			}
		}

		props.dithering = material.dithering;

		// encoding

		const currentRenderTarget = state.currentRenderTarget;
		props.gammaFactor = renderStates.gammaFactor;
		props.outputEncoding = currentRenderTarget.texture ? getTextureEncodingFromMap(currentRenderTarget.texture) : renderStates.outputEncoding;
		props.diffuseMapEncoding = getTextureEncodingFromMap(material.diffuseMap || material.cubeMap);
		props.envMapEncoding = getTextureEncodingFromMap(envMap);
		props.emissiveMapEncoding = getTextureEncodingFromMap(material.emissiveMap);

		// other

		props.alphaTest = material.alphaTest > 0;
		props.premultipliedAlpha = material.premultipliedAlpha;
		props.useVertexColors = material.vertexColors;
		props.useVertexTangents = !!material.normalMap && material.vertexTangents;
		props.numClippingPlanes = numClippingPlanes;
		props.flatShading = material.shading === SHADING_TYPE.FLAT_SHADING;
		props.fog = !!fog;
		props.fogExp2 = !!fog && fog.isFogExp2;
		props.sizeAttenuation = material.sizeAttenuation;
		props.doubleSided = material.side === DRAW_SIDE.DOUBLE;
		props.flipSided = material.side === DRAW_SIDE.BACK;
		props.packDepthToRGBA = material.packToRGBA;
		props.logarithmicDepthBuffer = !!logarithmicDepthBuffer;
		props.rendererExtensionFragDepth = capabilities.version >= 2 || !!capabilities.getExtension('EXT_frag_depth');

		// morph targets

		props.morphTargets = !!object.morphTargetInfluences;
		props.morphNormals = !!object.morphTargetInfluences && object.geometry.morphAttributes.normal;

		// skinned mesh

		const useSkinning = object.isSkinnedMesh && object.skeleton;
		const maxVertexUniformVectors = capabilities.maxVertexUniformVectors;
		const useVertexTexture = capabilities.maxVertexTextures > 0 && (!!capabilities.getExtension('OES_texture_float') || capabilities.version >= 2);
		let maxBones = 0;
		if (useVertexTexture) {
			maxBones = 1024;
		} else {
			maxBones = object.skeleton ? object.skeleton.bones.length : 0;
			if (maxBones * 16 > maxVertexUniformVectors) {
				console.warn('Program: too many bones (' + maxBones + '), current cpu only support ' + Math.floor(maxVertexUniformVectors / 16) + ' bones!!');
				maxBones = Math.floor(maxVertexUniformVectors / 16);
			}
		}
		props.useSkinning = useSkinning;
		props.bonesNum = maxBones;
		props.useVertexTexture = useVertexTexture;

		return props;
	}

	generateProgramCode(props, material) {
		let code = '';

		for (const key in props) {
			code += props[key] + '_';
		}

		for (const name in material.defines) {
			code += name + '_' + material.defines[name] + '_';
		}

		// If the material type is SHADER and there is no shader Name,
		// use the entire shader code as part of the signature
		if (material.type === MATERIAL_TYPE.SHADER && !material.shaderName) {
			code += material.vertexShader;
			code += material.fragmentShader;
		}

		return code;
	}

}

// Helper functions

function generateDefines(defines) {
	const chunks = [];

	for (const name in defines) {
		const value = defines[name];
		if (value === false) continue;
		chunks.push('#define ' + name + ' ' + value);
	}

	return chunks.join('\n');
}

let _activeMapCoords = 0; // bit mask

function getUVChannel(coord) {
	_activeMapCoords |= (1 << coord);

	if (coord === 0) return 'a_Uv';

	return `a_Uv${coord + 1}`; // a_Uv2, a_Uv3, a_Uv4, ...
}

function getTextureEncodingFromMap(map) {
	let encoding;

	if (!map) {
		encoding = TEXEL_ENCODING_TYPE.LINEAR;
	} else if (map.encoding) {
		encoding = map.encoding;
	}

	return encoding;
}

function getEncodingComponents(encoding) {
	switch (encoding) {
		case TEXEL_ENCODING_TYPE.LINEAR:
			return ['Linear', '(value)'];
		case TEXEL_ENCODING_TYPE.SRGB:
			return ['sRGB', '(value)'];
		case TEXEL_ENCODING_TYPE.GAMMA:
			return ['Gamma', '(value, float(GAMMA_FACTOR))'];
		default:
			console.error('unsupported encoding: ' + encoding);
	}
}

function getTexelDecodingFunction(functionName, encoding) {
	const components = getEncodingComponents(encoding);
	return 'vec4 ' + functionName + '(vec4 value) { return ' + components[0] + 'ToLinear' + components[1] + '; }';
}

function getTexelEncodingFunction(functionName, encoding) {
	const components = getEncodingComponents(encoding);
	return 'vec4 ' + functionName + '(vec4 value) { return LinearTo' + components[0] + components[1] + '; }';
}

function uvAttributes(activeMapCoords) {
	let str = '';
	for (let i = 1; i < 8; i++) { // skip uv0
		if (activeMapCoords & (1 << i)) {
			str += 'attribute vec2 a_Uv' + (i + 1) + ';';
			if (i !== 7) str += '\n';
		}
	}
	return str;
}

const shadowDefines = {
	[SHADOW_TYPE.HARD]: '#define USE_HARD_SHADOW',
	[SHADOW_TYPE.POISSON_SOFT]: '#define USE_POISSON_SOFT_SHADOW',
	[SHADOW_TYPE.VOGEL5_SOFT]: '#define USE_VOGEL5_SOFT_SHADOW',
	[SHADOW_TYPE.PCF3_SOFT]: '#define USE_PCF3_SOFT_SHADOW',
	[SHADOW_TYPE.PCF5_SOFT]: '#define USE_PCF5_SOFT_SHADOW',
	[SHADOW_TYPE.PCSS16_SOFT]: [
		'#define USE_PCSS16_SOFT_SHADOW',
		'#define USE_PCSS_SOFT_SHADOW'
	].join('\n'),
	[SHADOW_TYPE.PCSS32_SOFT]: [
		'#define USE_PCSS32_SOFT_SHADOW',
		'#define USE_PCSS_SOFT_SHADOW'
	].join('\n'),
	[SHADOW_TYPE.PCSS64_SOFT]: [
		'#define USE_PCSS64_SOFT_SHADOW',
		'#define USE_PCSS_SOFT_SHADOW'
	].join('\n')
};

function getShadowTypeDefines(shadowType) {
	if (shadowDefines[shadowType]) {
		return shadowDefines[shadowType];
	} else {
		console.warn('unsupported shadow type: ' + shadowType);
		return shadowDefines[SHADOW_TYPE.HARD];
	}
}

function createProgram(gl, defines, props, vertex, fragment, chunkTable) {
	if (!chunkTable) {
		throw new Error('WebGLPrograms: a ShaderChunkTable is required to build a program.');
	}

	let prefixVertex = [
		'precision ' + props.precision + ' float;',
		'precision ' + props.precision + ' int;',
		// depth texture may have precision problem on iOS device.
		'precision ' + props.precision + ' sampler2D;',
		(props.version >= 2) ? 'precision ' + props.precision + ' isampler2D;' : '',
		(props.version >= 2) ? 'precision ' + props.precision + ' usampler2D;' : '',

		'#define SHADER_NAME ' + props.shaderName,

		defines,

		(props.version >= 2) ? '#define WEBGL2' : '',

		// maps

		props.useDiffuseMap ? '#define USE_DIFFUSE_MAP' : '',
		props.useAlphaMap ? '#define USE_ALPHA_MAP' : '',
		props.useEmissiveMap ? '#define USE_EMISSIVEMAP' : '',
		props.useAOMap ? '#define USE_AOMAP' : '',
		props.useNormalMap ? '#define USE_NORMAL_MAP' : '',
		props.useBumpMap ? '#define USE_BUMPMAP' : '',
		props.useSpecularMap ? '#define USE_SPECULARMAP' : '',
		props.useRoughnessMap ? '#define USE_ROUGHNESSMAP' : '',
		props.useMetalnessMap ? '#define USE_METALNESSMAP' : '',
		props.useGlossinessMap ? '#define USE_GLOSSINESSMAP' : '',

		props.useEnvMap ? '#define USE_ENV_MAP' : '',

		props.diffuseMapUv ? '#define DIFFUSEMAP_UV ' + props.diffuseMapUv : '',
		props.alphaMapUv ? '#define ALPHAMAP_UV ' + props.alphaMapUv : '',
		props.emissiveMapUv ? '#define EMISSIVEMAP_UV ' + props.emissiveMapUv : '',
		props.aoMapUv ? '#define AOMAP_UV ' + props.aoMapUv : '',
		props.normalMapUv ? '#define NORMALMAP_UV ' + props.normalMapUv : '',

		props.activeMapCoords > 0 ? '#define USE_UV' : '',
		props.activeMapCoords & 1 ? '#define USE_UV1' : '',

		uvAttributes(props.activeMapCoords),

		// lights

		props.useAmbientLight ? '#define USE_AMBIENT_LIGHT' : '',
		props.useSphericalHarmonicsLight ? '#define USE_SPHERICALHARMONICS_LIGHT' : '',
		props.useShadow ? '#define USE_SHADOW' : '',

		// other

		props.useVertexColors == VERTEX_COLOR.RGB ? '#define USE_VCOLOR_RGB' : '',
		props.useVertexColors == VERTEX_COLOR.RGBA ? '#define USE_VCOLOR_RGBA' : '',
		props.useVertexTangents ? '#define USE_TANGENT' : '',
		props.flatShading ? '#define FLAT_SHADED' : '',
		props.fog ? '#define USE_FOG' : '',
		props.sizeAttenuation ? '#define USE_SIZEATTENUATION' : '',
		props.flipSided ? '#define FLIP_SIDED' : '',
		props.logarithmicDepthBuffer ? '#define USE_LOGDEPTHBUF' : '',
		(props.logarithmicDepthBuffer && props.rendererExtensionFragDepth) ? '#define USE_LOGDEPTHBUF_EXT' : '',

		// morph targets

		props.morphTargets ? '#define USE_MORPHTARGETS' : '',
		props.morphNormals && props.flatShading === false ? '#define USE_MORPHNORMALS' : '',

		// skinned mesh

		props.useSkinning ? '#define USE_SKINNING' : '',
		(props.bonesNum > 0) ? ('#define MAX_BONES ' + props.bonesNum) : '',
		props.useVertexTexture ? '#define BONE_TEXTURE' : '',
		'\n'
	].filter(filterEmptyLine).join('\n');

	let prefixFragment = [
		// use dfdx and dfdy must enable OES_standard_derivatives
		(props.useStandardDerivatives && props.version < 2) ? '#extension GL_OES_standard_derivatives : enable' : '',
		(props.useShaderTextureLOD && props.version < 2) ? '#extension GL_EXT_shader_texture_lod : enable' : '',
		(props.logarithmicDepthBuffer && props.rendererExtensionFragDepth && props.version < 2) ? '#extension GL_EXT_frag_depth : enable' : '',

		'precision ' + props.precision + ' float;',
		'precision ' + props.precision + ' int;',
		// depth texture may have precision problem on iOS device.
		'precision ' + props.precision + ' sampler2D;',
		(props.version >= 2) ? 'precision ' + props.precision + ' isampler2D;' : '',
		(props.version >= 2) ? 'precision ' + props.precision + ' usampler2D;' : '',
		(props.version >= 2) ? 'precision ' + props.precision + ' sampler2DShadow;' : '',
		(props.version >= 2) ? 'precision ' + props.precision + ' samplerCubeShadow;' : '',

		'#define SHADER_NAME ' + props.shaderName,

		'#define PI 3.14159265359',
		'#define EPSILON 1e-6',
		'float pow2(const in float x) { return x * x; }',
		'#define LOG2 1.442695',
		'#define RECIPROCAL_PI 0.31830988618',
		'#define saturate(a) clamp(a, 0.0, 1.0)',
		'#define whiteCompliment(a) (1.0 - saturate(a))',

		// expects values in the range of [0,1] x [0,1], returns values in the [0,1] range.
		// do not collapse into a single function per: http://byteblacksmith.com/improvements-to-the-canonical-one-liner-glsl-rand-for-opengl-es-2-0/
		'highp float rand(const in vec2 uv) {',
		'	const highp float a = 12.9898, b = 78.233, c = 43758.5453;',
		'	highp float dt = dot(uv.xy, vec2(a, b)), sn = mod(dt, PI);',
		'	return fract(sin(sn) * c);',
		'}',

		defines,

		(props.version >= 2) ? '#define WEBGL2' : '',
		props.useShadowSampler ? '#define USE_SHADOW_SAMPLER' : '#define sampler2DShadow sampler2D',
		props.useShaderTextureLOD ? '#define TEXTURE_LOD_EXT' : '',

		// maps

		props.useDiffuseMap ? '#define USE_DIFFUSE_MAP' : '',
		props.useAlphaMap ? '#define USE_ALPHA_MAP' : '',
		props.useEmissiveMap ? '#define USE_EMISSIVEMAP' : '',
		props.useAOMap ? '#define USE_AOMAP' : '',
		props.useNormalMap ? '#define USE_NORMAL_MAP' : '',
		props.useBumpMap ? '#define USE_BUMPMAP' : '',
		props.useSpecularMap ? '#define USE_SPECULARMAP' : '',
		props.useRoughnessMap ? '#define USE_ROUGHNESSMAP' : '',
		props.useMetalnessMap ? '#define USE_METALNESSMAP' : '',
		props.useGlossinessMap ? '#define USE_GLOSSINESSMAP' : '',

		props.useEnvMap ? '#define USE_ENV_MAP' : '',
		props.envMapCombine ? '#define ' + props.envMapCombine : '',

		props.useClearcoat ? '#define USE_CLEARCOAT' : '',
		props.useClearcoatMap ? '#define USE_CLEARCOATMAP' : '',
		props.useClearcoatRoughnessMap ? '#define USE_CLEARCOAT_ROUGHNESSMAP' : '',
		props.useClearcoatNormalMap ? '#define USE_CLEARCOAT_NORMALMAP' : '',

		props.activeMapCoords & 1 ? '#define USE_UV1' : '',

		// lights

		props.useAmbientLight ? '#define USE_AMBIENT_LIGHT' : '',
		props.useSphericalHarmonicsLight ? '#define USE_SPHERICALHARMONICS_LIGHT' : '',
		props.useClusteredLights ? '#define USE_CLUSTERED_LIGHTS' : '',
		props.useShadow ? '#define USE_SHADOW' : '',
		getShadowTypeDefines(props.shadowType),

		props.dithering ? '#define DITHERING' : '',

		// encoding

		chunkTable ? chunkTable.get('encodings_pars_frag') : '',
		'#define GAMMA_FACTOR ' + props.gammaFactor,
		getTexelEncodingFunction('linearToOutputTexel', props.outputEncoding),
		getTexelDecodingFunction('mapTexelToLinear', props.diffuseMapEncoding),
		props.useEnvMap ? getTexelDecodingFunction('envMapTexelToLinear', props.envMapEncoding) : '',
		props.useEmissiveMap ? getTexelDecodingFunction('emissiveMapTexelToLinear', props.emissiveMapEncoding) : '',

		// other

		props.alphaTest ? '#define ALPHATEST' : '',
		props.premultipliedAlpha ? '#define USE_PREMULTIPLIED_ALPHA' : '',
		props.useVertexColors == VERTEX_COLOR.RGB ? '#define USE_VCOLOR_RGB' : '',
		props.useVertexColors == VERTEX_COLOR.RGBA ? '#define USE_VCOLOR_RGBA' : '',
		props.useVertexTangents ? '#define USE_TANGENT' : '',
		props.flatShading ? '#define FLAT_SHADED' : '',
		props.fog ? '#define USE_FOG' : '',
		props.fogExp2 ? '#define USE_EXP2_FOG' : '',
		props.doubleSided ? '#define DOUBLE_SIDED' : '',
		props.packDepthToRGBA ? '#define DEPTH_PACKING_RGBA' : '',
		props.logarithmicDepthBuffer ? '#define USE_LOGDEPTHBUF' : '',
		(props.logarithmicDepthBuffer && props.rendererExtensionFragDepth) ? '#define USE_LOGDEPTHBUF_EXT' : '',
		'\n'
	].filter(filterEmptyLine).join('\n');

	let vshader = vertex;
	let fshader = fragment;

	let vertexIncludes = null;
	let fragmentIncludes = null;

	const vertexResult = parseShaderIncludes(vertex, chunkTable, 'vertex shader');
	const fragmentResult = parseShaderIncludes(fragment, chunkTable, 'fragment shader');

	vshader = vertexResult.code;
	fshader = fragmentResult.code;

	vertexIncludes = vertexResult.dependencies;
	fragmentIncludes = fragmentResult.dependencies;

	vshader = replaceLightNums(vshader, props);
	fshader = replaceLightNums(fshader, props);

	vshader = replaceClippingPlaneNums(vshader, props);
	fshader = replaceClippingPlaneNums(fshader, props);

	vshader = unrollLoops(vshader);
	fshader = unrollLoops(fshader);

	// enable glsl version 300 es for webgl ^2.0
	if (props.version > 1) {
		// extract vertex extensions and insert after version strings later
		// because it must be at the top of the shader
		const vertexExtensions = vshader.match(extensionPattern);
		if (vertexExtensions) {
			vshader = vshader.replace(extensionPattern, '');
		}

		prefixVertex = [
			'#version 300 es',
			vertexExtensions ? vertexExtensions.join('\n') : '',
			'#define attribute in',
			'#define varying out',
			'#define texture2D texture'
		].join('\n') + '\n' + prefixVertex;

		fshader = fshader.replace('#extension GL_EXT_draw_buffers : require', '');

		// replace gl_FragData by layout
		let i = 0;
		const layout = [];
		while (fshader.indexOf('gl_FragData[' + i + ']') > -1) {
			fshader = fshader.replace('gl_FragData[' + i + ']', 'pc_fragData' + i);
			layout.push('layout(location = ' + i + ') out highp vec4 pc_fragData' + i + ';');
			i++;
		}

		prefixFragment = [
			'#version 300 es',
			'#define varying in',
			(fshader.indexOf('layout') > -1 || layout.length > 0) ? '' : 'out highp vec4 pc_fragColor;',
			'#define gl_FragColor pc_fragColor',
			'#define gl_FragDepthEXT gl_FragDepth',
			'#define texture2D texture',
			'#define textureCube texture',
			'#define texture2DProj textureProj',
			'#define texture2DLodEXT textureLod',
			'#define texture2DProjLodEXT textureProjLod',
			'#define textureCubeLodEXT textureLod',
			'#define texture2DGradEXT textureGrad',
			'#define texture2DProjGradEXT textureProjGrad',
			'#define textureCubeGradEXT textureGrad',
			layout.join('\n')
		].join('\n') + '\n' + prefixFragment;
	}

	vshader = prefixVertex + vshader;
	fshader = prefixFragment + fshader;

	const program = new WebGLProgram(gl, vshader, fshader);

	program.source = {
		defines: defines,
		props: props,
		vertex: vertex,
		fragment: fragment
	};

	const dependencies = new Set(vertexIncludes);
	for (const name of fragmentIncludes) {
		dependencies.add(name);
	}

	// encodings_pars_frag is inlined directly into the fragment prefix rather than through
	// an #include directive, but it is still a chunk owned by the table.
	dependencies.add('encodings_pars_frag');

	program.chunkDependencies = dependencies;

	return program;
}

function filterEmptyLine(string) {
	return string !== '';
}

function replaceLightNums(string, parameters) {
	return string
		.replace(/NUM_HEMI_LIGHTS/g, parameters.hemisphereLightNum)
		.replace(/NUM_DIR_LIGHTS/g, parameters.directLightNum)
		.replace(/NUM_SPOT_LIGHTS/g, parameters.spotLightNum)
		.replace(/NUM_POINT_LIGHTS/g, parameters.pointLightNum)
		.replace(/NUM_RECT_AREA_LIGHTS/g, parameters.rectAreaLightNum)
		.replace(/NUM_DIR_SHADOWS/g, parameters.directShadowNum)
		.replace(/NUM_SPOT_SHADOWS/g, parameters.spotShadowNum)
		.replace(/NUM_POINT_SHADOWS/g, parameters.pointShadowNum);
}

function replaceClippingPlaneNums(string, parameters) {
	return string
		.replace(/NUM_CLIPPING_PLANES/g, parameters.numClippingPlanes);
}

const unrollLoopPattern = /#pragma unroll_loop_start\s+for\s*\(\s*int\s+i\s*=\s*(\d+)\s*;\s*i\s*<\s*(\d+)\s*;\s*i\s*\+\+\s*\)\s*{([\s\S]+?)}\s+#pragma unroll_loop_end/g;

function loopReplacer(match, start, end, snippet) {
	let string = '';

	for (let i = parseInt(start); i < parseInt(end); i++) {
		string += snippet
			.replace(/\[\s*i\s*\]/g, '[' + i + ']')
			.replace(/UNROLLED_LOOP_INDEX/g, i);
	}

	return string;
}

function unrollLoops(string) {
	return string
		.replace(unrollLoopPattern, loopReplacer);
}

const extensionPattern = /#extension .*/g;

export { WebGLPrograms };
