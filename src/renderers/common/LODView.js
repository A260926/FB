import { Vector3 } from '../../math/Vector3.js';
import { Matrix4 } from '../../math/Matrix4.js';

const _center = /*@__PURE__*/ new Vector3();
const _matrix = /*@__PURE__*/ new Matrix4();

/**
 * A per-camera view used for screen-space error (pixel error) LOD selection.
 *
 * Each `LODView` retains its own hysteresis history, so multiple cameras can
 * inspect the same scene without interfering with each other. Selection is
 * computed from each LOD's local geometric errors and reference sphere,
 * projected through the view's camera, rather than from object view distance.
 *
 * `LODView` never writes `object.visible` and never clones the scene. A
 * capture ({@link LODView#begin}) freezes the selection and the resources it
 * refers to; later resource changes only affect subsequent frames.
 */
class LODView {

	/**
	 * Constructs a new LOD view.
	 *
	 * @param {Camera} camera - The perspective or orthographic camera.
	 * @param {Object} [options] - Selection options.
	 * @param {number} [options.pixelError=2] - The pixel error budget, greater than zero.
	 * @param {number} [options.hysteresis=0.1] - The hysteresis fraction in `[0, 1)`.
	 */
	constructor( camera, { pixelError = 2, hysteresis = 0.1 } = {} ) {

		if ( camera === null || typeof camera !== 'object' || camera.isCamera !== true ||
			( camera.isPerspectiveCamera !== true && camera.isOrthographicCamera !== true ) ||
			camera.isArrayCamera === true ) {

			throw new RangeError( 'LODView: camera must be a perspective or orthographic camera.' );

		}

		if ( typeof pixelError !== 'number' || ! Number.isFinite( pixelError ) || pixelError <= 0 ) {

			throw new RangeError( 'LODView: pixelError must be a finite number greater than zero.' );

		}

		if ( typeof hysteresis !== 'number' || ! Number.isFinite( hysteresis ) || hysteresis < 0 || hysteresis >= 1 ) {

			throw new RangeError( 'LODView: hysteresis must be a finite number in [0, 1).' );

		}

		this.camera = camera;
		this.pixelError = pixelError;
		this.hysteresis = hysteresis;

		/**
		 * Per-LOD prior desired level history for this view.
		 *
		 * @private
		 * @type {Map<LOD, number>}
		 */
		this._history = new Map();

		/**
		 * The most recently published frame.
		 *
		 * @private
		 * @type {?Object}
		 */
		this._frame = null;

	}

	/**
	 * Captures the current selection for all visible opted-in LODs in the scene
	 * (including nested LODs below unselected levels).
	 *
	 * @param {Scene} scene - The scene (or root object) to capture.
	 * @param {number} viewportHeight - The positive physical viewport height in pixels.
	 * @return {Object} The captured frame.
	 */
	begin( scene, viewportHeight ) {

		if ( scene === null || typeof scene !== 'object' || scene.isObject3D !== true ) {

			throw new RangeError( 'LODView.begin: scene must be an Object3D.' );

		}

		if ( typeof viewportHeight !== 'number' || ! Number.isFinite( viewportHeight ) || viewportHeight <= 0 ) {

			throw new RangeError( 'LODView.begin: viewportHeight must be a finite positive number.' );

		}

		const camera = this.camera;

		scene.updateMatrixWorld( true );
		camera.updateMatrixWorld( true );

		if ( typeof camera.matrixWorldInverse === 'undefined' || camera.matrixWorldInverse === null ) {

			throw new RangeError( 'LODView.begin: camera has no inverse world matrix.' );

		}

		// Validate all opted-in LOD metadata before publishing any history.

		const traverse = ( object ) => {

			if ( object.visible === false ) return;

			if ( object.isLOD === true && object.screenSpaceError === true ) {

				validateLOD( object );

			}

			const children = object.children;

			for ( let i = 0, l = children.length; i < l; i ++ ) {

				traverse( children[ i ] );

			}

		};

		traverse( scene );

		// Compute the ideal (history) and ready selection for each opted-in LOD.

		const nextHistory = new Map( this._history );

		const entries = [];

		const collectLOD = ( object ) => {

			if ( object.visible === false ) return;

			if ( object.isLOD === true && object.screenSpaceError === true ) {

				entries.push( computeEntry( this, object, camera, viewportHeight, nextHistory ) );

			}

			const children = object.children;

			for ( let i = 0, l = children.length; i < l; i ++ ) {

				collectLOD( children[ i ] );

			}

		};

		collectLOD( scene );

		// Commit history only after all computations succeeded.

		this._history = nextHistory;

		const frame = createFrame( this, entries, camera, viewportHeight );
		this._frame = frame;

		return frame;

	}

	/**
	 * Returns the captured selection entry for the given LOD in the most recent
	 * frame, or `null` if the LOD was not captured. This is the frame returned
	 * by the last successful {@link LODView#begin}.
	 *
	 * @param {LOD} lod - The LOD.
	 * @return {?Object} The frozen entry.
	 */
	get( lod ) {

		if ( this._frame === null ) return null;

		return this._frame.get( lod );

	}

}

function validateLOD( lod ) {

	const levels = lod.levels;
	const sphere = lod.referenceSphere;

	if ( sphere === null || typeof sphere !== 'object' || sphere.isSphere !== true ) {

		throw new RangeError( 'LODView.begin: referenceSphere must be a Sphere.' );

	}

	if ( typeof sphere.radius !== 'number' || ! Number.isFinite( sphere.radius ) || sphere.radius < 0 ) {

		throw new RangeError( 'LODView.begin: referenceSphere radius must be finite and nonnegative.' );

	}

	const center = sphere.center;

	if ( center === null || typeof center !== 'object' ||
		[ center.x, center.y, center.z ].some( ( v ) => typeof v !== 'number' || ! Number.isFinite( v ) ) ) {

		throw new RangeError( 'LODView.begin: referenceSphere center must be finite.' );

	}

	if ( levels.length === 0 ) {

		throw new RangeError( 'LODView.begin: LOD has no levels.' );

	}

	let lastError = - 1;

	for ( let i = 0; i < levels.length; i ++ ) {

		const level = levels[ i ];
		const error = level.error;

		if ( typeof error !== 'number' || ! Number.isFinite( error ) || error < 0 ) {

			throw new RangeError( 'LODView.begin: level error must be finite and nonnegative.' );

		}

		if ( i === 0 && error !== 0 ) {

			throw new RangeError( 'LODView.begin: level 0 error must be 0.' );

		}

		if ( error < lastError ) {

			throw new RangeError( 'LODView.begin: level errors must be nondecreasing.' );

		}

		lastError = error;

		if ( level.ready !== undefined && typeof level.ready !== 'boolean' ) {

			throw new RangeError( 'LODView.begin: level ready must be a boolean.' );

		}

		const object = level.object;

		if ( object === null || typeof object !== 'object' || object.isObject3D !== true ) {

			throw new RangeError( 'LODView.begin: level object must be an Object3D.' );

		}

		if ( object.parent !== lod ) {

			throw new RangeError( 'LODView.begin: level object must be a direct child of the LOD.' );

		}

	}

	// Level objects must be distinct.

	if ( new Set( levels.map( ( level ) => level.object ) ).size !== levels.length ) {

		throw new RangeError( 'LODView.begin: level objects must be distinct.' );

	}

}

/**
 * Computes the selection entry for one LOD, updating `nextHistory` in place.
 *
 * @private
 */
function computeEntry( view, lod, camera, viewportHeight, nextHistory ) {

	const levels = lod.levels;
	const sphere = lod.referenceSphere;

	const matrixWorld = lod.matrixWorld;

	// world linear transform A = matrixWorld (affine). Max stretch s.

	_matrix.copy( matrixWorld );
	const s = _matrix.getMaxStretch();

	// Reference sphere in world space, then camera space.

	_center.copy( sphere.center ).applyMatrix4( matrixWorld );

	const centerCamera = _center.applyMatrix4( camera.matrixWorldInverse );

	const d = - centerCamera.z;
	const r = sphere.radius * s;

	const projection = camera.projectionMatrix;
	const p = Math.abs( projection.elements[ 5 ] ) * viewportHeight / 2;

	const isPerspective = camera.isPerspectiveCamera === true;
	const near = camera.near;

	// Compute errorPixels per level.

	const errorPixels = levels.map( ( level ) => {

		const e = level.error * s;

		if ( isPerspective ) {

			const denom = d - r;

			if ( denom <= near ) {

				return e > 0 ? Infinity : 0;

			}

			return e * p / denom;

		}

		return e * p;

	} );

	// Ideal level with hysteresis.

	const previous = nextHistory.has( lod ) ? nextHistory.get( lod ) : null;

	let desired;

	if ( previous === null ) {

		desired = coarsestAtMost( errorPixels, view.pixelError );

	} else {

		const j = Math.max( 0, Math.min( previous, levels.length - 1 ) );

		if ( errorPixels[ j ] > view.pixelError * ( 1 + view.hysteresis ) ) {

			// refine

			let found = 0;

			for ( let i = j - 1; i >= 0; i -- ) {

				if ( errorPixels[ i ] <= view.pixelError ) {

					found = i;

					break;

				}

			}

			desired = found;

		} else {

			// coarsen

			let found = j;

			for ( let i = j + 1; i < levels.length; i ++ ) {

				if ( errorPixels[ i ] <= view.pixelError * ( 1 - view.hysteresis ) ) {

					found = i;

				}

			}

			desired = found;

		}

	}

	nextHistory.set( lod, desired );

	// Ready selection: desired, then finer, then coarser.

	let level = - 1;

	for ( let i = desired; i >= 0; i -- ) {

		if ( isReady( levels[ i ] ) ) {

			level = i;

			break;

		}

	}

	if ( level === - 1 ) {

		for ( let i = desired + 1; i < levels.length; i ++ ) {

			if ( isReady( levels[ i ] ) ) {

				level = i;

				break;

			}

		}

	}

	const object = level === - 1 ? null : levels[ level ].object;
	const selectedError = level === - 1 ? Infinity : errorPixels[ level ];

	const entry = Object.freeze( {
		desiredLevel: desired,
		level: level,
		object: object,
		errorPixels: selectedError,
		generation: lod._lodGeneration === undefined ? 0 : lod._lodGeneration
	} );

	return {
		lod,
		entry,
		levelObject: object,
		levelObjects: new Set( levels.map( ( level ) => level.object ) ),
		children: lod.children.slice()
	};

}

/**
 * @private
 */
function isReady( level ) {

	return level.ready === undefined ? true : level.ready === true;

}

function coarsestAtMost( errorPixels, budget ) {

	let result = 0;

	for ( let i = 0; i < errorPixels.length; i ++ ) {

		if ( errorPixels[ i ] <= budget ) {

			result = i;

		}

	}

	return result;

}

function createFrame( view, entries, camera, viewportHeight ) {

	const byLOD = new Map();

	for ( const record of entries ) {

		byLOD.set( record.lod, record );

	}

	const frame = {

		camera,

		viewportHeight,

		get( lod ) {

			const record = byLOD.get( lod );

			return record === undefined ? null : record.entry;

		},

		has( lod ) {

			return byLOD.has( lod );

		},

		getChildren( object ) {

			const record = byLOD.get( object );

			if ( record === undefined ) {

				// Not a captured opted-in LOD: use the native children.

				return Object.freeze( object.children.slice() );

			}

			// Captured opted-in LOD: captured selected level object (if any)
			// plus the captured non-level children in original child order.

			const parts = [];

			if ( record.levelObject !== null ) {

				parts.push( record.levelObject );

			}

			for ( const child of record.children ) {

				if ( child === record.levelObject ) continue;

				if ( record.levelObjects.has( child ) ) continue;

				parts.push( child );

			}

			return Object.freeze( parts );

		}

	};

	return Object.freeze( frame );

}

export { LODView };
