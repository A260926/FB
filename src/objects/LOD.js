import { Vector3 } from '../math/Vector3.js';
import { Object3D } from '../core/Object3D.js';

const _v1 = /*@__PURE__*/ new Vector3();
const _v2 = /*@__PURE__*/ new Vector3();
const _addedEvent = { type: 'added' };
const _removedEvent = { type: 'removed' };
const _childaddedEvent = { type: 'childadded', child: null };
const _childremovedEvent = { type: 'childremoved', child: null };

function isReplacementObject( object ) {

	return object !== null && typeof object === 'object' &&
		( object.isMesh === true || object.isGroup === true ) &&
		object.isObject3D === true;

}

/**
 * A component for providing a basic Level of Detail (LOD) mechanism.
 *
 * Every LOD level is associated with an object, and rendering can be switched
 * between them at the distances specified. Typically you would create, say,
 * three meshes, one for far away (low detail), one for mid range (medium
 * detail) and one for close up (high detail).
 *
 * ```js
 * const lod = new THREE.LOD();
 * const material = new THREE.MeshBasicMaterial( { color: 0xffff00 } );
 *
 * //Create spheres with 3 levels of detail and create new LOD levels for them
 * for( let i = 0; i < 3; i++ ) {
 *
 * 	const geometry = new THREE.IcosahedronGeometry( 10, 3 - i );
 * 	const mesh = new THREE.Mesh( geometry, material );
 * 	lod.addLevel( mesh, i * 75 );
 *
 * }
 *
 * scene.add( lod );
 * ```
 *
 * @augments Object3D
 */
class LOD extends Object3D {

	/**
	 * Constructs a new LOD.
	 */
	constructor() {

		super();

		/**
		 * This flag can be used for type testing.
		 *
		 * @type {boolean}
		 * @readonly
		 * @default true
		 */
		this.isLOD = true;

		/**
		 * The current LOD index.
		 *
		 * @private
		 * @type {number}
		 * @default 0
		 */
		this._currentLevel = 0;

		this.type = 'LOD';

		Object.defineProperties( this, {
			/**
			 * This array holds the LOD levels.
			 *
			 * @name LOD#levels
			 * @type {Array<{object:Object3D,distance:number,hysteresis:number}>}
			 */
			levels: {
				enumerable: true,
				value: []
			}
		} );

		/**
		 * Whether the LOD object is updated automatically by the renderer per frame
		 * or not. If set to `false`, you have to call {@link LOD#update} in the
		 * render loop by yourself.
		 *
		 * @type {boolean}
		 * @default true
		 */
		this.autoUpdate = true;

		/**
		 * Enables the screen-space error selection mode. When enabled, levels
		 * are selected per camera view by projected pixel error instead of by
		 * view distance, and this object's `visible` flags are left untouched.
		 * Requires `referenceSphere` and per-level errors configured with
		 * {@link LOD#setLevelError}.
		 *
		 * @type {boolean}
		 * @default false
		 */
		this.screenSpaceError = false;

		/**
		 * The local-space bounding sphere enclosing all level resources. Only
		 * used when `screenSpaceError` is `true`.
		 *
		 * @type {?Sphere}
		 * @default null
		 */
		this.referenceSphere = null;

		/**
		 * Monotonically increasing resource generation, advanced whenever a
		 * level resource or its metadata changes.
		 *
		 * @private
		 * @type {number}
		 * @default 0
		 */
		this._lodGeneration = 0;

	}

	copy( source ) {

		super.copy( source, false );

		const levels = source.levels;

		for ( let i = 0, l = levels.length; i < l; i ++ ) {

			const level = levels[ i ];

			const clone = level.object.clone();
			this.addLevel( clone, level.distance, level.hysteresis );

			// addLevel inserts by distance, so look up the copied entry by the
			// cloned child identity rather than by position.
			const copied = this.levels.find( ( candidate ) => candidate.object === clone );

			if ( level.error !== undefined ) copied.error = level.error;
			if ( level.ready !== undefined ) copied.ready = level.ready;

		}

		this.autoUpdate = source.autoUpdate;
		this.screenSpaceError = source.screenSpaceError;

		if ( source.referenceSphere !== null && source.referenceSphere !== undefined ) {

			this.referenceSphere = source.referenceSphere.clone();

		}

		this._lodGeneration = source._lodGeneration;

		return this;

	}
	/**
	 * Adds a mesh that will display at a certain distance and greater. Typically
	 * the further away the distance, the lower the detail on the mesh.
	 *
	 * @param {Object3D} object - The 3D object to display at this level.
	 * @param {number} [distance=0] - The distance at which to display this level of detail.
	 * @param {number} [hysteresis=0] - Threshold used to avoid flickering at LOD boundaries, as a fraction of distance.
	 * @return {LOD} A reference to this instance.
	 */
	addLevel( object, distance = 0, hysteresis = 0 ) {

		distance = Math.abs( distance );

		const levels = this.levels;

		let l;

		for ( l = 0; l < levels.length; l ++ ) {

			if ( distance < levels[ l ].distance ) {

				break;

			}

		}

		levels.splice( l, 0, { distance: distance, hysteresis: hysteresis, object: object, error: 0, ready: true } );

		this.add( object );

		return this;

	}

	/**
	 * Removes the level whose distance value equals the given distance.
	 * Returns `true` when the level has been removed. Otherwise `false`.
	 *
	 * @param {number} distance - Distance of the level to remove.
	 * @return {boolean} Whether the level has been removed or not.
	 */
	removeLevel( distance ) {

		const levels = this.levels;

		for ( let i = 0; i < levels.length; i ++ ) {

			if ( levels[ i ].distance === distance ) {

				const removedElements = levels.splice( i, 1 );
				this.remove( removedElements[ 0 ].object );

				return true;

			}

		}

		return false;

	}

	/**
	 * Sets the geometric error associated with the given level index.
	 *
	 * Errors are expressed in local space units and must be finite, nonnegative
	 * and nondecreasing with increasing (coarser) level index. Level `0` must
	 * have an error of `0`. Invalid input throws a `RangeError` before anything
	 * is changed.
	 *
	 * @param {number} index - The level index.
	 * @param {number} error - The geometric error.
	 * @return {LOD} A reference to this instance.
	 */
	setLevelError( index, error ) {

		this._assertLevelIndex( index );

		if ( typeof error !== 'number' || ! Number.isFinite( error ) || error < 0 ) {

			throw new RangeError( 'LOD.setLevelError: error must be a finite nonnegative number.' );

		}

		const levels = this.levels;

		if ( index === 0 && error !== 0 ) {

			throw new RangeError( 'LOD.setLevelError: level 0 must have an error of 0.' );

		}

		const previous = index > 0 ? this._getLevelError( index - 1 ) : null;
		const next = index + 1 < levels.length ? this._getLevelError( index + 1 ) : null;

		if ( previous !== null && previous !== undefined && error < previous ) {

			throw new RangeError( 'LOD.setLevelError: errors must be nondecreasing from level 0.' );

		}

		if ( next !== null && next !== undefined && error > next ) {

			throw new RangeError( 'LOD.setLevelError: errors must be nondecreasing from level 0.' );

		}

		const level = levels[ index ];

		if ( level.error === error ) return this;

		level.error = error;
		this._lodGeneration ++;

		return this;

	}

	/**
	 * Sets the readiness of the resource associated with the given level index.
	 *
	 * Unready levels are skipped during screen-space error selection. Readiness
	 * never alters the ideal (history) level selection.
	 *
	 * @param {number} index - The level index.
	 * @param {boolean} ready - Whether the level resource is ready.
	 * @return {LOD} A reference to this instance.
	 */
	setLevelReady( index, ready ) {

		this._assertLevelIndex( index );

		if ( typeof ready !== 'boolean' ) {

			throw new RangeError( 'LOD.setLevelReady: ready must be a boolean.' );

		}

		const level = this.levels[ index ];

		if ( level.ready === ready ) return this;

		level.ready = ready;
		this._lodGeneration ++;

		return this;

	}

	/**
	 * Replaces the level resource at the given index with a new object together
	 * with optional error and readiness metadata.
	 *
	 * The replacement is placed at the same position as the old level child,
	 * keeping all unrelated children untouched. The new object must be a
	 * detached ordinary `Mesh` or `Group` (with no parent). On success the
	 * resource generation is advanced. Any invalid input throws a `RangeError`
	 * before any child, field or generation is changed.
	 *
	 * @param {number} index - The level index.
	 * @param {Object3D} object - The replacement object.
	 * @param {Object} [options] - Optional `{error, ready}` metadata.
	 * @return {LOD} A reference to this instance.
	 */
	replaceLevel( index, object, options = {} ) {

		this._assertLevelIndex( index );

		if ( ! isReplacementObject( object ) ) {

			throw new RangeError( 'LOD.replaceLevel: replacement must be a detached Mesh or Group.' );

		}

		if ( options === null || typeof options !== 'object' ) {

			throw new RangeError( 'LOD.replaceLevel: options must be an object.' );

		}

		const levels = this.levels;
		const current = levels[ index ];

		const hasError = options.error !== undefined;
		const hasReady = options.ready !== undefined;

		if ( hasError ) {

			const error = options.error;

			if ( typeof error !== 'number' || ! Number.isFinite( error ) || error < 0 ) {

				throw new RangeError( 'LOD.replaceLevel: error must be a finite nonnegative number.' );

			}

			if ( index === 0 && error !== 0 ) {

				throw new RangeError( 'LOD.replaceLevel: level 0 must have an error of 0.' );

			}

			const previous = index > 0 ? this._getLevelError( index - 1 ) : null;
			const next = index + 1 < levels.length ? this._getLevelError( index + 1 ) : null;

			if ( previous !== null && previous !== undefined && error < previous ) {

				throw new RangeError( 'LOD.replaceLevel: errors must be nondecreasing from level 0.' );

			}

			if ( next !== null && next !== undefined && error > next ) {

				throw new RangeError( 'LOD.replaceLevel: errors must be nondecreasing from level 0.' );

			}

		}

		if ( hasReady && typeof options.ready !== 'boolean' ) {

			throw new RangeError( 'LOD.replaceLevel: ready must be a boolean.' );

		}

		if ( ! current ) {

			throw new RangeError( 'LOD.replaceLevel: invalid level index.' );

		}

		const oldObject = current.object;

		// Detach caller-owned replacement: verify it is not parented anywhere.

		if ( object.parent !== null ) {

			throw new RangeError( 'LOD.replaceLevel: replacement must not have a parent.' );

		}

		// Find the child position of the old level object.

		const childIndex = this.children.indexOf( oldObject );

		if ( childIndex === - 1 ) {

			throw new RangeError( 'LOD.replaceLevel: level object is not a direct child.' );

		}

		// Apply all metadata changes now that validation succeeded.

		current.object = object;
		if ( hasError ) current.error = options.error;
		if ( hasReady ) current.ready = options.ready;

		this.children[ childIndex ] = object;
		object.parent = this;

		oldObject.parent = null;

		this._lodGeneration ++;

		// Mirror Object3D.remove()/add() events for the swap, without taking
		// ownership of the replacement's transform.

		oldObject.dispatchEvent( _removedEvent );

		_childremovedEvent.child = oldObject;
		this.dispatchEvent( _childremovedEvent );
		_childremovedEvent.child = null;

		object.dispatchEvent( _addedEvent );

		_childaddedEvent.child = object;
		this.dispatchEvent( _childaddedEvent );
		_childaddedEvent.child = null;

		return this;

	}

	/**
	 * Internal: validates a level index, throwing a `RangeError` otherwise.
	 *
	 * @private
	 */
	_assertLevelIndex( index ) {

		if ( ! Number.isInteger( index ) || index < 0 || index >= this.levels.length ) {

			throw new RangeError( 'LOD: invalid level index.' );

		}

	}

	/**
	 * Internal: returns the configured error for a level, defaulting to 0.
	 *
	 * @private
	 */
	_getLevelError( index ) {

		return this.levels[ index ].error;

	}

	/**
	 * Returns the currently active LOD level index.
	 *
	 * @return {number} The current active LOD level index.
	 */
	getCurrentLevel() {

		return this._currentLevel;

	}

	/**
	 * Returns a reference to the 3D object of the level that is active at the
	 * given distance, i.e. the last level whose distance (reduced by `distance * hysteresis`
	 * if its object is visible) is less than or equal to the given distance, or the
	 * first level if there is none.
	 *
	 * @param {number} distance - The LOD distance.
	 * @return {?Object3D} The found 3D object. `null` if no levels are defined.
	 */
	getObjectForDistance( distance ) {

		const levels = this.levels;

		if ( levels.length > 0 ) {

			let i, l;

			for ( i = 1, l = levels.length; i < l; i ++ ) {

				let levelDistance = levels[ i ].distance;

				if ( levels[ i ].object.visible ) {

					levelDistance -= levelDistance * levels[ i ].hysteresis;

				}

				if ( distance < levelDistance ) {

					break;

				}

			}

			return levels[ i - 1 ].object;

		}

		return null;

	}

	/**
	 * Computes intersection points between a casted ray and this LOD.
	 *
	 * @param {Raycaster} raycaster - The raycaster.
	 * @param {Array<Object>} intersects - The target array that holds the intersection points.
	 */
	raycast( raycaster, intersects ) {

		const levels = this.levels;

		if ( levels.length > 0 ) {

			_v1.setFromMatrixPosition( this.matrixWorld );

			const distance = raycaster.ray.origin.distanceTo( _v1 );

			this.getObjectForDistance( distance ).raycast( raycaster, intersects );

		}

	}

	/**
	 * Updates the LOD by computing which LOD level should be visible according
	 * to the current distance of the given camera.
	 *
	 * @param {Camera} camera - The camera the scene is rendered with.
	 */
	update( camera ) {

		const levels = this.levels;

		if ( levels.length > 1 ) {

			_v1.setFromMatrixPosition( camera.matrixWorld );
			_v2.setFromMatrixPosition( this.matrixWorld );

			const distance = _v1.distanceTo( _v2 ) / camera.zoom;

			levels[ 0 ].object.visible = true;

			let i, l;

			for ( i = 1, l = levels.length; i < l; i ++ ) {

				let levelDistance = levels[ i ].distance;

				if ( levels[ i ].object.visible ) {

					levelDistance -= levelDistance * levels[ i ].hysteresis;

				}

				if ( distance >= levelDistance ) {

					levels[ i - 1 ].object.visible = false;
					levels[ i ].object.visible = true;

				} else {

					break;

				}

			}

			this._currentLevel = i - 1;

			for ( ; i < l; i ++ ) {

				levels[ i ].object.visible = false;

			}

		}

	}

	toJSON( meta ) {

		const data = super.toJSON( meta );

		data.object.autoUpdate = this.autoUpdate;

		data.object.levels = [];

		const levels = this.levels;

		for ( let i = 0, l = levels.length; i < l; i ++ ) {

			const level = levels[ i ];

			data.object.levels.push( {
				object: level.object.uuid,
				distance: level.distance,
				hysteresis: level.hysteresis
			} );

		}

		return data;

	}

}


export { LOD };
