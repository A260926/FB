import { PropertyMap } from '../render/PropertyMap.js';

class WebGLMaterials extends PropertyMap {

	constructor(prefix, programs, vertexArrayBindings) {
		super(prefix);

		const that = this;

		function onMaterialDispose(event) {
			const material = event.target;
			const materialProperties = that.get(material);

			material.removeEventListener('dispose', onMaterialDispose);

			const programList = materialProperties.programList;

			if (programList !== undefined) {
				for (let i = 0, l = programList.length; i < l; i++) {
					const program = programList[i];

					vertexArrayBindings.releaseByProgram(program);
					programs.releaseProgram(program);
				}
			}

			that._materialSet.delete(material);

			that.delete(material);
		}

		this._onMaterialDispose = onMaterialDispose;

		this._programs = programs;
		this._vertexArrayBindings = vertexArrayBindings;

		// Materials that currently own GPU properties. Used by replaceShaderChunks
		// to find every cached variant, including ones not drawn in the current frame.
		this._materialSet = new Set();
	}

	setMaterial(material) {
		const materialProperties = this.get(material);

		if (materialProperties.programList === undefined) {
			material.addEventListener('dispose', this._onMaterialDispose);

			materialProperties.programList = [];
			this._materialSet.add(material);
		}

		// Set other material properties in renderer

		return materialProperties;
	}

	/**
	 * Return every material that currently holds renderer properties.
	 * @returns {Set<object>}
	 */
	getMaterials() {
		return this._materialSet;
	}

	/**
	 * Rewrite every material cache entry that references an old program to the
	 * corresponding replacement program, preserving list order and the current program.
	 * This does not touch reference counts or GL resources; callers publish those atomically.
	 * @param {Map<object, object>} replacements - Old program to new program.
	 * @returns {Set<object>} The old programs that were detached.
	 */
	remapPrograms(replacements) {
		const detached = new Set();

		for (const material of this._materialSet) {
			const materialProperties = material[this._key];
			if (!materialProperties || !materialProperties.programList) continue;

			const programList = materialProperties.programList;
			let changed = false;

			for (let i = 0, l = programList.length; i < l; i++) {
				const oldProgram = programList[i];
				const newProgram = replacements.get(oldProgram);
				if (newProgram !== undefined) {
					detached.add(oldProgram);
					programList[i] = newProgram;
					changed = true;
				}
			}

			const currentProgram = materialProperties.currentProgram;
			if (currentProgram !== undefined) {
				const newProgram = replacements.get(currentProgram);
				if (newProgram !== undefined) {
					detached.add(currentProgram);
					materialProperties.currentProgram = newProgram;
					changed = true;
				}
			}

			if (changed) {
				// Uniform and attribute caches belong to the program objects and are
				// rebuilt lazily; force the next draw to re-evaluate the material.
				materialProperties.pass = -1;
			}
		}

		return detached;
	}

	updateProgram(material, object, lightingState, renderStates, shaderCompileOptions) {
		const programs = this._programs;
		const vertexArrayBindings = this._vertexArrayBindings;

		const materialProperties = this.get(material);

		const props = programs.generateProps(material, object, lightingState, renderStates);
		const programCode = programs.generateProgramCode(props, material);

		const programList = materialProperties.programList;

		let targetProgram = findProgram(programList, programCode);

		if (targetProgram === null) {
			targetProgram = programs.getProgram(material, props, programCode, shaderCompileOptions);
			programList.unshift(targetProgram);

			if (programList.length > shaderCompileOptions.maxMaterialPrograms) {
				// release the last program
				const lastProgram = programList.pop();
				vertexArrayBindings.releaseByProgram(lastProgram);
				programs.releaseProgram(lastProgram);
			}
		}

		materialProperties.currentProgram = targetProgram;
	}

}

function findProgram(list, code) {
	let index = 0, target = null;

	for (let l = list.length; index < l; index++) {
		const program = list[index];

		if (program.code === code) {
			target = program;
			break;
		}
	}

	// move to the first
	if (target !== null && index > 0) {
		for (let i = index; i > 0; i--) {
			list[i] = list[i - 1];
		}
		list[0] = target;
	}

	return target;
}

export { WebGLMaterials };