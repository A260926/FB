import { WebGLRenderer } from '../../src/renderers/WebGLRenderer.js';
import { createHeadlessGL } from './headless-gl.mjs';

/**
 * Constructs a WebGLRenderer backed by a headless terminal stand-in.
 *
 * @param {Object} [options] - Options.
 * @param {number} [options.width=16] - Canvas width.
 * @param {number} [options.height=16] - Canvas height.
 * @return {Object} `{ renderer, gl, canvas }`.
 */
export function createHeadlessRenderer( { width = 16, height = 16 } = {} ) {

	const gl = createHeadlessGL( width, height );

	const canvas = {
		width,
		height,
		style: {},
		addEventListener() {},
		removeEventListener() {},
		setAttribute() {},
		getContext() { return gl; }
	};

	const renderer = new WebGLRenderer( { canvas, context: gl } );

	return { renderer, gl, canvas };

}
