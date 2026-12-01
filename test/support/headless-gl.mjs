// A minimal headless WebGL2 stand-in. Numeric constants are handed out lazily
// and recorded so getParameter() can return sensible values. Terminal draw and
// upload calls are recording no-ops; only construction-time and collection-time
// paths are exercised by the tests.

let nextConstant = 1;
const nameByValue = new Map();

function constantValue( name ) {

	const value = nextConstant ++;
	nameByValue.set( value, name );
	return value;

}

export function createHeadlessGL( width = 16, height = 16 ) {

	const calls = [];

	const gl = new Proxy( {}, {
		get( target, prop ) {

			if ( typeof prop === 'symbol' ) return undefined;

			if ( prop in target ) return target[ prop ];

			if ( prop === 'getParameter' ) {

				return ( p ) => {

					const name = nameByValue.get( p );
					if ( name === 'VERSION' ) return 'WebGL 2';
					if ( name === 'SCISSOR_BOX' || name === 'VIEWPORT' ) return new Int32Array( [ 0, 0, width, height ] );
					if ( name === 'SAMPLES' ) return 4;
					return 16;

				};

			}

			if ( prop === 'getContextAttributes' ) return () => ( { alpha: false, depth: true, stencil: false, antialias: false, premultipliedAlpha: true } );
			if ( prop === 'getExtension' ) return ( name ) => ( calls.push( [ 'getExtension', name ] ), null );
			if ( prop === 'getSupportedExtensions' ) return () => [];
			if ( prop === 'getShaderPrecisionFormat' ) return () => ( { precision: 1, rangeMin: 1, rangeMax: 1 } );
			if ( prop === 'checkFramebufferStatus' ) return () => 36053;
			if ( prop === 'getError' ) return () => 0;
			if ( prop === 'getProgramParameter' ) return ( program, pname ) => {

				const name = nameByValue.get( pname );
				if ( name === 'ACTIVE_UNIFORMS' || name === 'ACTIVE_ATTRIBUTES' || name === 'ACTIVE_UNIFORM_BLOCKS' ) return 0;
				return true;

			};
			if ( prop === 'getShaderParameter' ) return () => true;
			if ( prop === 'getProgramInfoLog' || prop === 'getShaderInfoLog' ) return () => '';
			if ( prop === 'getActiveAttrib' || prop === 'getActiveUniform' ) return () => null;
			if ( prop === 'getAttribLocation' ) return () => - 1;
			if ( prop === 'getUniformLocation' ) return () => null;
			if ( prop === 'getUniformBlockIndex' ) return () => 0;
			if ( prop === 'getActiveUniformBlockParameter' ) return () => 0;

			if ( prop === 'createTexture' || prop === 'createBuffer' || prop === 'createFramebuffer' ||
				prop === 'createRenderbuffer' || prop === 'createVertexArray' ||
				prop === 'createProgram' || prop === 'createShader' || prop === 'createQuery' ) {

				return () => ( { __headless: prop, id: nextConstant ++ } );

			}

			if ( prop === 'canvas' ) return { width, height, style: {} };
			if ( prop === 'drawingBufferWidth' ) return width;
			if ( prop === 'drawingBufferHeight' ) return height;

			if ( typeof prop === 'string' && /^[A-Z][A-Z0-9_]*$/.test( prop ) ) {

				const value = constantValue( prop );
				target[ prop ] = value;
				return value;

			}

			return ( ... args ) => {

				calls.push( [ prop, ... args ] );
				return undefined;

			};

		},

		set( target, prop, value ) { target[ prop ] = value; return true; }

	} );

	Object.defineProperty( gl, '__calls', { value: calls } );

	return gl;

}
