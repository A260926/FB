import * as is from '../is.mjs';
import * as util from '../util/index.mjs';

/**
 * Compound node split command (graph editor operation).
 *
 * Splits a compound parent `shell`: its *direct* children are promoted to the
 * shell's own parent (or to the root level when the shell is a top-level
 * compound), and the now-empty shell is deleted.
 *
 * Coordinate note: in Cytoscape.js a node's stored position is its absolute
 * model position regardless of its compound parent. Reparenting therefore keeps
 * every promoted child at exactly the same model (and screen) position; no
 * position conversion is needed and the graph does not jump.
 *
 * Edges incident to the shell are never silently attached to an arbitrary
 * child. The caller supplies `mapShellEdge(edge, info)` which maps each
 * shell-connected endpoint to one of the shell's direct children. Every mapping,
 * hierarchy relation and self-loop policy is validated up front; only after the
 * plan is fully validated is the mutation committed in a single batch.
 *
 * The returned record is a plain, JSON-safe structural snapshot plus
 * `undo()` / `redo()` handles. `undoCompoundSplit(cy, record)` restores parent
 * relations, edge endpoints, order, positions and selection. Objects that were
 * touched by other edits in the meantime are left untouched and reported as
 * conflicts instead of being overwritten.
 */

export const COMMAND_TYPE = 'compound-split';
export const RECORD_VERSION = 1;

// Cytoscape core event names use a single lowercase token (no hyphens), e.g.
// `layoutstart`; the record `type` above is a separate kebab-case identifier.
export const COMMAND_EVENT = 'compoundsplit';
export const UNDO_EVENT = 'compoundsplitundo';
export const REDO_EVENT = 'compoundsplitredo';

export const UNMAPPED_REJECT = 'reject';
export const UNMAPPED_DELETE = 'delete';

export const LOOP_REJECT = 'reject';
export const LOOP_ALLOW = 'allow';
export const LOOP_DELETE = 'delete';

export const SELECT_CHILDREN = 'children';
export const SELECT_KEEP = 'keep';
export const SELECT_NONE = 'none';

const POSITION_EPSILON = 1e-6;

/**
 * Thrown when a split cannot be performed because pre-commit validation failed.
 * `issues` is an array of `{ code, message, ...details }`; no mutation has been
 * made when this error is thrown.
 */
export class CompoundSplitValidationError extends Error {
  constructor( issues ){
    super( 'Compound split validation failed:\n  - ' + issues.map( i => '[' + i.code + '] ' + i.message ).join( '\n  - ' ) );
    this.name = 'CompoundSplitValidationError';
    this.issues = issues;
  }
}

const makeIssue = ( code, message, details ) => util.extend( { code, message }, details || {} );

const deepJsonClone = value => JSON.parse( JSON.stringify( value ) );

const samePosition = ( a, b ) =>
  Math.abs( a.x - b.x ) <= POSITION_EPSILON && Math.abs( a.y - b.y ) <= POSITION_EPSILON;

/* ---------------------------------------------------------------------------
 * Layout coordination
 *
 * Layout instances created through `cy.layout()` / `eles.layout()` are tracked
 * (see `installCompoundSplitLayoutTracking` in `src/core/commands.mjs`). A
 * split stops the layouts that are still active so that their late frames cannot
 * keep moving the promoted nodes. The per-core epoch is bumped on every commit
 * and can be used by cooperative async layouts/callbacks to recognise that the
 * graph generation they captured is stale.
 * ------------------------------------------------------------------------- */

const layoutStates = new WeakMap();

function getLayoutState( cy ){
  let state = layoutStates.get( cy );

  if( !state ){
    state = { active: new Set(), bound: false, epoch: 0 };
    layoutStates.set( cy, state );
  }

  return state;
}

/**
 * Registers a layout instance with the split command's layout tracker.
 * Called by the wrapped `cy.layout` core method; also safe to call directly.
 */
export function trackLayout( cy, layout ){
  if( cy == null || layout == null ){ return layout; }

  const state = getLayoutState( cy );

  if( !state.bound ){
    state.bound = true;

    const layoutFromEvent = evt => ( evt && ( evt.layout || evt.target ) ) || null;

    cy.on( 'layoutstart', evt => {
      const layout = layoutFromEvent( evt );
      if( layout ){ state.active.add( layout ); }
    } );

    cy.on( 'layoutstop', evt => {
      const layout = layoutFromEvent( evt );
      if( layout ){ state.active.delete( layout ); }
    } );

    cy.on( 'destroy', () => {
      state.active.clear();
    } );
  }

  state.active.add( layout );

  return layout;
}

/** Current structural generation for a core (incremented by each split commit). */
export function compoundSplitEpoch( cy ){
  return getLayoutState( cy ).epoch;
}

function stopActiveLayouts( cy ){
  const state = getLayoutState( cy );
  const layouts = Array.from( state.active );
  let stoppedCount = 0;

  for( let i = 0; i < layouts.length; i++ ){
    const layout = layouts[ i ];

    try {
      if( typeof layout.stop === 'function' ){
        layout.stop();
        stoppedCount++;
      }
    } catch( err ){
      // A misbehaving layout must not prevent the validated command from running.
      util.warn( 'Compound split: error while stopping layout: ' + ( err && err.message ? err.message : err ) );
    }

    state.active.delete( layout );
  }

  state.epoch++;

  return { stoppedCount, epoch: state.epoch };
}

/* ---------------------------------------------------------------------------
 * Options / target resolution / validation planning
 * ------------------------------------------------------------------------- */

function normalizeOptions( options ){
  const opts = options || {};

  const unmappedEdges = opts.unmappedEdges != null ? opts.unmappedEdges : UNMAPPED_REJECT;
  const selfLoops = opts.selfLoops != null ? opts.selfLoops : LOOP_REJECT;
  const selectAfter = opts.selectAfter != null ? opts.selectAfter : SELECT_CHILDREN;
  const stopLayouts = opts.stopLayouts !== false;

  const issues = [];

  if( unmappedEdges !== UNMAPPED_REJECT && unmappedEdges !== UNMAPPED_DELETE ){
    issues.push( makeIssue( 'INVALID_OPTION', '`unmappedEdges` must be "' + UNMAPPED_REJECT + '" or "' + UNMAPPED_DELETE + '".', { value: unmappedEdges } ) );
  }

  if( selfLoops !== LOOP_REJECT && selfLoops !== LOOP_ALLOW && selfLoops !== LOOP_DELETE ){
    issues.push( makeIssue( 'INVALID_OPTION', '`selfLoops` must be "' + LOOP_REJECT + '", "' + LOOP_ALLOW + '" or "' + LOOP_DELETE + '".', { value: selfLoops } ) );
  }

  if( selectAfter !== SELECT_CHILDREN && selectAfter !== SELECT_KEEP && selectAfter !== SELECT_NONE ){
    issues.push( makeIssue( 'INVALID_OPTION', '`selectAfter` must be "' + SELECT_CHILDREN + '", "' + SELECT_KEEP + '" or "' + SELECT_NONE + '".', { value: selectAfter } ) );
  }

  if( opts.mapShellEdge != null && !is.fn( opts.mapShellEdge ) ){
    issues.push( makeIssue( 'INVALID_OPTION', '`mapShellEdge` must be a function.' ) );
  }

  if( issues.length > 0 ){
    throw new CompoundSplitValidationError( issues );
  }

  return {
    mapShellEdge: is.fn( opts.mapShellEdge ) ? opts.mapShellEdge : null,
    unmappedEdges,
    selfLoops,
    selectAfter,
    stopLayouts
  };
}

function resolveShell( cy, target, issues ){
  let shell = null;

  if( target == null ){
    // Editor convention: the user has selected exactly one compound parent.
    const selectedParents = cy.$( ':selected' ).nodes().filter( ':parent' );

    if( selectedParents.length === 1 ){
      shell = selectedParents[ 0 ];
    } else if( selectedParents.length === 0 ){
      issues.push( makeIssue( 'NO_TARGET', 'No compound parent was specified and no compound parent is selected. Select one compound node or pass `target`.' ) );
    } else {
      issues.push( makeIssue( 'MULTIPLE_TARGETS', 'Exactly one compound parent must be selected; ' + selectedParents.length + ' compound parents are selected.', { count: selectedParents.length } ) );
    }

    return shell;
  }

  if( is.string( target ) ){
    if( cy.hasElementWithId( target ) ){
      shell = cy.getElementById( target )[ 0 ] || null;
    } else {
      const matched = cy.$( target );

      if( matched.length === 1 ){
        shell = matched[ 0 ];
      } else if( matched.length === 0 ){
        issues.push( makeIssue( 'TARGET_NOT_FOUND', 'No element matches the split target `' + target + '`.', { target } ) );
      } else {
        issues.push( makeIssue( 'TARGET_AMBIGUOUS', 'The split target selector `' + target + '` matches ' + matched.length + ' elements; exactly one compound parent is required.', { target, count: matched.length } ) );
      }
    }
  } else if( is.elementOrCollection( target ) ){
    shell = target[ 0 ] || ( is.element( target ) ? target : null );
  } else if( is.plainObject( target ) && target.id != null ){
    shell = cy.getElementById( '' + target.id )[ 0 ] || null;

    if( shell == null ){
      issues.push( makeIssue( 'TARGET_NOT_FOUND', 'No element with id `' + target.id + '` exists.', { targetId: '' + target.id } ) );
    }
  } else {
    issues.push( makeIssue( 'INVALID_TARGET', '`target` must be a node, a node id, a selector, or an element/collection.' ) );
  }

  if( shell != null ){
    if( shell.removed() || !shell.inside() ){
      issues.push( makeIssue( 'SHELL_REMOVED', 'The split target `' + shell.id() + '` is not in the graph (it has been removed).', { shellId: shell.id() } ) );
      shell = null;
    } else if( !shell.isNode() ){
      issues.push( makeIssue( 'TARGET_NOT_NODE', 'The split target `' + shell.id() + '` is an edge; only compound nodes can be split.', { shellId: shell.id() } ) );
      shell = null;
    } else if( shell._private.children.length === 0 ){
      issues.push( makeIssue( 'TARGET_NOT_COMPOUND', 'The split target `' + shell.id() + '` is not a compound parent (it has no direct children).', { shellId: shell.id() } ) );
      shell = null;
    }
  }

  return shell;
}

/**
 * Coerces a mapper return value into a direct-child id.
 * Returns `{ status: 'mapped', id }`, `{ status: 'unmapped' }` or
 * `{ status: 'invalid', reason }`.
 */
function coerceMappedChild( value, childIds, cy, edgeId, issues ){
  if( value == null ){
    return { status: 'unmapped' };
  }

  let child = null;

  if( is.elementOrCollection( value ) ){
    child = value[ 0 ] || null;
  } else if( is.string( value ) ){
    child = cy.getElementById( value )[ 0 ] || null;

    if( child == null && childIds.has( value ) ){
      // Defensive: getElementById only indexes live pool elements; the set is
      // built from live refs anyway, so this branch is normally unreachable.
      child = null;
    }
  } else {
    issues.push( makeIssue( 'MAPPER_INVALID_RETURN', 'mapShellEdge for edge `' + edgeId + '` must return a child node, child id, null/undefined, or a `{ source, target }` map.', { edgeId } ) );
    return { status: 'invalid' };
  }

  if( child == null ){
    issues.push( makeIssue( 'MAPPER_TARGET_MISSING', 'mapShellEdge for edge `' + edgeId + '` returned a node that does not exist in the graph.', { edgeId } ) );
    return { status: 'invalid' };
  }

  const id = child.id();

  if( child.removed() || !childIds.has( id ) ){
    issues.push( makeIssue( 'MAPPER_NOT_DIRECT_CHILD', 'mapShellEdge for edge `' + edgeId + '` mapped the shell endpoint to `' + id + '`, which is not a direct child of the split shell. The mapping must point at one of the promoted direct children; arbitrary attachment to the first child is not allowed.', { edgeId, mappedId: id } ) );
    return { status: 'invalid' };
  }

  return { status: 'mapped', id };
}

function resolveEdgeMapping( mapping, shellSides, childIds, cy, edge, issues ){
  const edgeId = edge.id();
  const result = { source: null, target: null };

  if( mapping == null ){
    return result; // every shell side is unmapped
  }

  if( is.plainObject( mapping ) && !is.elementOrCollection( mapping ) ){
    for( let i = 0; i < shellSides.length; i++ ){
      const side = shellSides[ i ];
      const value = mapping[ side ];

      if( value === undefined || value === null ){
        continue; // this side stays unmapped
      }

      const coerced = coerceMappedChild( value, childIds, cy, edgeId, issues );

      if( coerced.status === 'mapped' ){
        result[ side ] = coerced.id;
      }
    }

    return result;
  }

  const coerced = coerceMappedChild( mapping, childIds, cy, edgeId, issues );

  if( coerced.status === 'mapped' ){
    // A single child maps every shell endpoint of the edge (the common case:
    // an edge with exactly one shell-connected endpoint).
    for( let i = 0; i < shellSides.length; i++ ){
      result[ shellSides[ i ] ] = coerced.id;
    }
  }

  return result;
}

/**
 * Builds the validated split plan (a JSON-safe record). Performs no mutation.
 * Throws `CompoundSplitValidationError` with the full list of problems.
 */
export function planCompoundSplit( cy, target, options ){
  if( cy == null || !is.core( cy ) ){
    throw new Error( 'planCompoundSplit(cy, target, options) requires a Cytoscape core instance.' );
  }

  const opts = normalizeOptions( options );
  const issues = [];
  const shell = resolveShell( cy, target, issues );

  if( shell == null ){
    throw new CompoundSplitValidationError( issues );
  }

  const shellId = shell.id();
  const shellPrivate = shell._private;

  // Direct children, in the maintained children-array order (this is the
  // order restored on undo and used while promoting).
  const children = shellPrivate.children.slice();
  const childIds = new Set();

  children.forEach( ( child, index ) => {
    if( child.removed() ){
      issues.push( makeIssue( 'CHILD_REMOVED', 'Direct child `' + child.id() + '` of shell `' + shellId + '` is marked removed.', { shellId, childId: child.id(), index } ) );
    }

    if( child._private.parent !== shell ){
      issues.push( makeIssue( 'CHILD_PARENT_MISMATCH', 'The children list of shell `' + shellId + '` contains `' + child.id() + '` whose parent reference is inconsistent.', { shellId, childId: child.id() } ) );
    }

    childIds.add( child.id() );
  } );

  const oldParent = shellPrivate.parent || null;
  const newParentId = oldParent ? oldParent.id() : null;

  if( oldParent && oldParent.removed() ){
    issues.push( makeIssue( 'ANCESTOR_MISSING', 'The former parent `' + newParentId + '` of shell `' + shellId + '` is removed; cannot validate the ancestor chain.', { shellId, parentId: newParentId } ) );
  }

  // Ancestor-relation sanity: the shell's parent must not be one of its own
  // descendants (the hierarchy is normally a tree, but validate explicitly).
  if( oldParent ){
    let ancestor = oldParent;
    let guard = 0;

    while( ancestor && guard++ < 100000 ){
      if( ancestor === shell ){
        issues.push( makeIssue( 'ANCESTOR_CYCLE', 'Compound hierarchy cycle detected around shell `' + shellId + '`.', { shellId } ) );
        break;
      }

      ancestor = ancestor._private.parent || null;
    }
  }

  // Selection / pool order snapshots for undo.
  const selectionBefore = cy.$( ':selected' ).map( ele => ele.id() );
  const poolOrderBefore = cy.mutableElements().map( ele => ele.id() );

  const shellSnapshot = shell.json();
  const shellPosition = { x: shellPrivate.position.x, y: shellPrivate.position.y };
  const siblingsOrder = oldParent ? oldParent._private.children.map( child => child.id() ) : [];
  const shellPoolIndex = shell.poolIndex();

  const childRecords = children.map( ( child, index ) => ( {
    id: child.id(),
    index,
    parentId: shellId,
    position: { x: child._private.position.x, y: child._private.position.y }
  } ) );

  const edgeOps = [];
  const shellEdges = shellPrivate.edges.slice();

  shellEdges.forEach( edge => {
    const edgeId = edge.id();
    const sourceRef = edge._private.source;
    const targetRef = edge._private.target;
    const oldSource = edge._private.data.source;
    const oldTarget = edge._private.data.target;

    const shellSides = [];

    if( sourceRef === shell ){ shellSides.push( 'source' ); }
    if( targetRef === shell ){ shellSides.push( 'target' ); }

    if( shellSides.length === 0 ){
      // The edge reference list and endpoint refs disagree; refuse rather than
      // guess. This indicates internal state corruption or a stale ref.
      issues.push( makeIssue( 'EDGE_REF_MISMATCH', 'Edge `' + edgeId + '` is listed as connected to shell `' + shellId + '` but neither endpoint resolves to it.', { edgeId, shellId } ) );
      return;
    }

    let mapping = null;

    if( opts.mapShellEdge ){
      const info = {
        shell,
        shellId,
        children: shell.spawn( children, true ),
        childIds: Array.from( childIds ),
        shellSides: shellSides.slice(),
        side: shellSides.length === 1 ? shellSides[ 0 ] : 'both',
        index: edgeOps.length
      };

      try {
        mapping = opts.mapShellEdge( edge, info );
      } catch( err ){
        issues.push( makeIssue( 'MAPPER_THREW', 'mapShellEdge threw while mapping edge `' + edgeId + '`: ' + ( err && err.message ? err.message : String( err ) ), { edgeId, cause: err && err.message ? err.message : String( err ) } ) );
        return;
      }
    }

    const resolved = resolveEdgeMapping( mapping, shellSides, childIds, cy, edge, issues );

    const unmappedSides = shellSides.filter( side => resolved[ side ] == null );

    if( unmappedSides.length > 0 ){
      if( opts.unmappedEdges === UNMAPPED_DELETE ){
        edgeOps.push( {
          op: 'delete',
          id: edgeId,
          reason: 'unmapped',
          unmappedSides,
          snapshot: edge.json()
        } );
      } else {
        issues.push( makeIssue( 'EDGE_UNMAPPED', 'Edge `' + edgeId + '` connected to shell `' + shellId + '` has no valid child mapping for the ' + unmappedSides.join( ' and ' ) + ' endpoint. Provide a mapShellEdge mapping, or set `unmappedEdges: "' + UNMAPPED_DELETE + '"` to delete unmapped edges explicitly. The command never attaches shell edges to the first child automatically.', { edgeId, shellId, unmappedSides } ) );
      }

      return;
    }

    const newSource = shellSides.indexOf( 'source' ) !== -1 ? resolved.source : oldSource;
    const newTarget = shellSides.indexOf( 'target' ) !== -1 ? resolved.target : oldTarget;
    const becomesLoop = newSource === newTarget;

    if( becomesLoop && opts.selfLoops === LOOP_REJECT ){
      issues.push( makeIssue( 'SELF_LOOP_FORBIDDEN', 'Redirecting edge `' + edgeId + '` would create a self-loop on `' + newSource + '`; the `selfLoops` policy is "' + LOOP_REJECT + '". Choose `selfLoops: "' + LOOP_ALLOW + '"` to keep it or `selfLoops: "' + LOOP_DELETE + '"` to delete the edge.', { edgeId, nodeId: newSource } ) );
      return;
    }

    if( becomesLoop && opts.selfLoops === LOOP_DELETE ){
      edgeOps.push( {
        op: 'delete',
        id: edgeId,
        reason: 'self-loop',
        snapshot: edge.json()
      } );
      return;
    }

    edgeOps.push( {
      op: 'redirect',
      id: edgeId,
      oldSource,
      oldTarget,
      newSource,
      newTarget,
      becomesLoop
    } );
  } );

  if( issues.length > 0 ){
    throw new CompoundSplitValidationError( issues );
  }

  const record = {
    type: COMMAND_TYPE,
    version: RECORD_VERSION,
    id: 'compound-split-' + util.uuid(),
    createdAt: Date.now(),
    status: 'planned',
    shellId,
    newParentId,
    shell: {
      id: shellId,
      parentId: newParentId,
      position: shellPosition,
      poolIndex: shellPoolIndex,
      siblingsOrder,
      snapshot: shellSnapshot
    },
    children: childRecords,
    edges: edgeOps,
    selection: {
      before: selectionBefore,
      after: []
    },
    poolOrderBefore,
    policies: {
      mapShellEdge: opts.mapShellEdge ? 'provided' : null,
      unmappedEdges: opts.unmappedEdges,
      selfLoops: opts.selfLoops,
      selectAfter: opts.selectAfter,
      stopLayouts: opts.stopLayouts
    },
    layout: null
  };

  return record;
}

/* ---------------------------------------------------------------------------
 * Commit
 * ------------------------------------------------------------------------- */

function applySelectionAfterCommit( cy, record ){
  const policy = record.policies.selectAfter;

  if( policy === SELECT_KEEP ){
    // Surviving selection is untouched; the deleted shell simply leaves the
    // graph and therefore the selected set.
    return;
  }

  cy.$( ':selected' ).unselect();

  if( policy === SELECT_CHILDREN && record.children.length > 0 ){
    const childEles = [];

    for( let i = 0; i < record.children.length; i++ ){
      const ele = cy.getElementById( record.children[ i ].id )[ 0 ];

      if( ele ){ childEles.push( ele ); }
    }

    if( childEles.length > 0 ){
      cy.collection( childEles ).select();
    }
  }
}

/**
 * Performs the validated plan as a single batched submission. Assumes the
 * record was produced by `planCompoundSplit` in the same synchronous turn.
 */
function executeRecord( cy, record ){
  if( record.layout == null ){
    record.layout = record.policies.stopLayouts
      ? stopActiveLayouts( cy )
      : { stoppedCount: 0, epoch: compoundSplitEpoch( cy ) };
  }

  cy.batch( () => {
    // 1) Explicitly deleted shell edges (unmapped or self-loop policy).
    for( let i = 0; i < record.edges.length; i++ ){
      const op = record.edges[ i ];

      if( op.op !== 'delete' ){ continue; }

      const edge = cy.getElementById( op.id );

      if( edge.length > 0 ){
        edge.remove();
      }
    }

    // 2) Redirect shell endpoints to the validated child mappings.
    for( let i = 0; i < record.edges.length; i++ ){
      const op = record.edges[ i ];

      if( op.op !== 'redirect' ){ continue; }

      const edge = cy.getElementById( op.id );

      if( edge.length > 0 ){
        edge.move( { source: op.newSource, target: op.newTarget } );
      }
    }

    // 3) Promote direct children to the shell's former parent, in recorded
    //    order. Stored positions are absolute and are left untouched, so the
    //    children stay exactly where they were on screen.
    const targetParentId = record.shell.parentId; // null => root level

    for( let i = 0; i < record.children.length; i++ ){
      const child = cy.getElementById( record.children[ i ].id );

      if( child.length > 0 ){
        child.move( { parent: targetParentId } );
      }
    }

    // 4) Remove the empty shell. By now all of its edges have been redirected
    //    or deleted and all of its direct children have been promoted, so this
    //    removes exactly the shell.
    const shell = cy.getElementById( record.shell.id );

    if( shell.length > 0 ){
      shell.remove();
    }

    // 5) Selection state for the resulting graph.
    applySelectionAfterCommit( cy, record );
  } );

  record.selection.after = cy.$( ':selected' ).map( ele => ele.id() );
  record.status = 'committed';
  record.committedAt = Date.now();

  return record;
}

/**
 * Validates, commits and returns the command record. The record carries
 * `undo()` / `redo()` convenience methods and is also accepted by
 * `undoCompoundSplit`.
 */
export function splitCompound( cy, target, options ){
  const record = planCompoundSplit( cy, target, options );

  executeRecord( cy, record );

  record.undo = function( undoOptions ){
    return undoCompoundSplit( cy, record, undoOptions );
  };

  record.redo = function( redoOptions ){
    return redoCompoundSplit( cy, record, redoOptions );
  };

  cy.emit( COMMAND_EVENT, { record, command: record } );

  return record;
}

/* ---------------------------------------------------------------------------
 * Conflict-aware undo / redo
 * ------------------------------------------------------------------------- */

function normalizeRecord( record ){
  if( record == null ){
    throw new Error( 'A compound-split record is required to undo the command.' );
  }

  // Accept a Command handle ({ record }) as well as the plain record.
  const rec = record.record && record.record.type === COMMAND_TYPE ? record.record : record;

  if( rec.type !== COMMAND_TYPE ){
    throw new Error( 'The provided record is not a ' + COMMAND_TYPE + ' record.' );
  }

  return rec;
}

const conflict = ( code, message, details ) => makeIssue( code, message, details || {} );

function reorderChildren( parent, desiredIds ){
  const current = parent._private.children;
  const byId = new Map();

  for( let i = 0; i < current.length; i++ ){
    byId.set( current[ i ].id(), current[ i ] );
  }

  const ordered = [];
  const seen = new Set();

  for( let i = 0; i < desiredIds.length; i++ ){
    const id = desiredIds[ i ];
    const child = byId.get( id );

    if( child && !seen.has( id ) ){
      ordered.push( child );
      seen.add( id );
    }
  }

  // Children added by other edits are preserved (appended) rather than dropped.
  for( let i = 0; i < current.length; i++ ){
    const child = current[ i ];

    if( !seen.has( child.id() ) ){
      ordered.push( child );
      seen.add( child.id() );
    }
  }

  parent._private.children = ordered;

  if( typeof parent.clearTraversalCache === 'function' ){
    parent.clearTraversalCache();
  }
}

function restorePoolOrder( cy, orderedIds ){
  const pool = cy.mutableElements();
  const liveRecorded = [];
  const recordedSet = new Set();

  for( let i = 0; i < orderedIds.length; i++ ){
    const id = orderedIds[ i ];

    if( cy.hasElementWithId( id ) && !recordedSet.has( id ) ){
      recordedSet.add( id );
      liveRecorded.push( cy.getElementById( id )[ 0 ] );
    }
  }

  const others = [];

  for( let i = 0; i < pool.length; i++ ){
    const ele = pool[ i ];

    if( ele && !recordedSet.has( ele.id() ) ){
      others.push( ele );
    }
  }

  const next = liveRecorded.concat( others );

  pool.length = 0;

  for( let i = 0; i < next.length; i++ ){
    pool.push( next[ i ] );
  }

  if( pool._private && typeof pool._private.rebuildMap === 'function' ){
    pool._private.rebuildMap();
  }
}

function restoreSelection( cy, ids, conflicts ){
  cy.$( ':selected' ).unselect();

  const live = [];

  for( let i = 0; i < ids.length; i++ ){
    const id = ids[ i ];
    const ele = cy.getElementById( id )[ 0 ];

    if( ele ){
      live.push( ele );
    } else {
      conflicts.push( conflict( 'SELECTION_OBJECT_MISSING', 'Selection restore skipped id `' + id + '` because the element no longer exists.', { id } ) );
    }
  }

  if( live.length > 0 ){
    cy.collection( live ).select();
  }
}

/**
 * Restores the structural state captured by a split record.
 *
 * Every owned object is checked against the post-commit state before it is
 * touched. Objects that another edit changed (reparented, moved, reconnected,
 * removed or re-added) are left as they are and reported in `conflicts`; the
 * rest of the command is still restored.
 *
 * Returns `{ restored: string[], conflicts: Array<{code,message,...}> }`.
 * An optional `options.onConflict(conflict)` callback is invoked for every
 * reported conflict (in addition to the returned array).
 */
export function undoCompoundSplit( cy, record, options ){
  if( cy == null || !is.core( cy ) ){
    throw new Error( 'undoCompoundSplit(cy, record) requires a Cytoscape core instance.' );
  }

  const onConflict = options && is.fn( options.onConflict ) ? options.onConflict : null;
  const notifyConflict = c => { if( onConflict ){ onConflict( c ); } };

  const rec = normalizeRecord( record );
  const conflicts = [];
  const restored = [];

  const shellId = rec.shell.id;
  const gId = rec.shell.parentId; // shell's former parent (the promotion target)
  const shellLive = cy.hasElementWithId( shellId );

  // ---- Conflict detection against the committed (post-split) state --------

  if( shellLive ){
    conflicts.push( conflict( 'SHELL_EXISTS', 'Shell `' + shellId + '` already exists again (another edit re-added it). Its node is not overwritten and children/edges are not attached to it.', { id: shellId } ) );
  }

  if( gId != null && !cy.hasElementWithId( gId ) ){
    conflicts.push( conflict( 'ANCESTOR_MISSING', 'The shell\'s former parent `' + gId + '` no longer exists; the shell is restored at root level.', { id: gId } ) );
  }

  const childPlans = rec.children.map( ch => {
    const ele = cy.getElementById( ch.id )[ 0 ] || null;

    if( ele == null ){
      conflicts.push( conflict( 'CHILD_MISSING', 'Promoted child `' + ch.id + '` was removed by another edit; its parent and position are not restored.', { id: ch.id } ) );
      return { ch, ele: null, parentOk: false, positionOk: false };
    }

    const currentParentId = ele._private.parent ? ele._private.parent.id() : null;
    const parentOk = currentParentId === rec.newParentId;

    if( !parentOk ){
      conflicts.push( conflict( 'CHILD_PARENT_CHANGED', 'Child `' + ch.id + '` was reparented by another edit (now under `' + ( currentParentId || 'root' ) + '`); that parent relation is preserved.', { id: ch.id, expected: rec.newParentId || null, actual: currentParentId } ) );
    }

    const pos = ele._private.position;
    const positionOk = samePosition( pos, ch.position );

    if( !positionOk ){
      conflicts.push( conflict( 'CHILD_POSITION_CHANGED', 'Child `' + ch.id + '` was moved by another edit; its current position is preserved.', { id: ch.id, expected: ch.position, actual: { x: pos.x, y: pos.y } } ) );
    }

    return { ch, ele, parentOk, positionOk };
  } );

  const edgePlans = rec.edges.map( op => {
    if( op.op === 'redirect' ){
      const ele = cy.getElementById( op.id )[ 0 ] || null;

      if( ele == null ){
        conflicts.push( conflict( 'EDGE_MISSING', 'Redirected edge `' + op.id + '` was removed by another edit; its endpoints are not restored.', { id: op.id } ) );
        return { op, ele: null, status: 'missing' };
      }

      const data = ele._private.data;
      const endpointsOk = data.source === op.newSource && data.target === op.newTarget;

      if( !endpointsOk ){
        conflicts.push( conflict( 'EDGE_ENDPOINTS_CHANGED', 'Edge `' + op.id + '` endpoints were changed by another edit; they are left as-is.', { id: op.id, expected: { source: op.newSource, target: op.newTarget }, actual: { source: data.source, target: data.target } } ) );
      }

      return { op, ele, status: endpointsOk ? 'ready' : 'conflict' };
    }

    // Deleted-edge record. Its original endpoints always include the shell;
    // that id is restored by this same undo (or already occupied by a foreign
    // node reported as SHELL_EXISTS), so only *other* missing endpoints are
    // conflicts at plan time. A final liveness check runs after the shell is
    // re-created inside the batch.
    if( cy.hasElementWithId( op.id ) ){
      conflicts.push( conflict( 'EDGE_EXISTS', 'Deleted edge `' + op.id + '` was re-added by another edit; the snapshot is not duplicated.', { id: op.id } ) );
      return { op, ele: null, status: 'exists' };
    }

    const snapData = op.snapshot.data || {};
    const missingEndpoint = [ snapData.source, snapData.target ].find( id =>
      id != null && id !== rec.shell.id && !cy.hasElementWithId( id )
    );

    if( missingEndpoint ){
      conflicts.push( conflict( 'EDGE_ENDPOINT_MISSING', 'Deleted edge `' + op.id + '` cannot be restored because endpoint `' + missingEndpoint + '` is absent.', { id: op.id, missingEndpoint } ) );
      return { op, ele: null, status: 'endpoint-missing' };
    }

    return { op, ele: null, status: 'ready' };
  } );

  // ---- Restoration (one batch) --------------------------------------------

  let shellRestored = false;

  cy.batch( () => {
    // A) Re-create the shell from its full snapshot unless a foreign shell with
    //    the same id exists (conflict reported above).
    if( !shellLive ){
      cy.add( deepJsonClone( rec.shell.snapshot ) );

      const shellEle = cy.getElementById( shellId )[ 0 ] || null;

      if( shellEle != null ){
        shellRestored = true;
        restored.push( 'shell:' + shellId );
      } else {
        conflicts.push( conflict( 'SHELL_RESTORE_FAILED', 'Shell `' + shellId + '` could not be re-added from its snapshot.', { id: shellId } ) );
      }
    }

    // B) Re-add edges that this command deleted (only when our shell is back
    //    and every endpoint exists).
    edgePlans.forEach( plan => {
      if( plan.op.op !== 'delete' || plan.status !== 'ready' || !shellRestored ){ return; }

      const snap = plan.op.snapshot;
      const snapData = snap.data || {};
      const missingEndpoint = [ snapData.source, snapData.target ].find( id => id != null && !cy.hasElementWithId( id ) );

      if( missingEndpoint ){
        conflicts.push( conflict( 'EDGE_ENDPOINT_MISSING', 'Deleted edge `' + plan.op.id + '` cannot be restored because endpoint `' + missingEndpoint + '` is absent.', { id: plan.op.id, missingEndpoint } ) );
        return;
      }

      cy.add( deepJsonClone( snap ) );
      restored.push( 'edge-readd:' + plan.op.id );
    } );

    // C) Restore redirected edge endpoints. Every redirect's original endpoints
    //    reference the shell, so only do this when *our* shell was restored;
    //    otherwise the id belongs to a foreign re-added node (SHELL_EXISTS).
    edgePlans.forEach( plan => {
      if( plan.op.op !== 'redirect' || plan.status !== 'ready' || !shellRestored ){ return; }

      plan.ele.move( { source: plan.op.oldSource, target: plan.op.oldTarget } );
      restored.push( 'edge-endpoints:' + plan.op.id );
    } );

    // D) Restore promoted children to the shell and their recorded positions.
    //    Parent restoration requires our shell to be back; if a foreign shell
    //    occupies the id we never attach the children to it.
    childPlans.forEach( plan => {
      if( plan.ele == null ){ return; }

      if( shellRestored && plan.parentOk ){
        plan.ele.move( { parent: shellId } );
        restored.push( 'child-parent:' + plan.ch.id );
      }

      // Positions were not changed by the split itself; only write the
      // recorded position when no other edit moved the child.
      if( plan.positionOk ){
        const pos = plan.ele._private.position;

        if( !samePosition( pos, plan.ch.position ) ){
          plan.ele.position( { x: plan.ch.position.x, y: plan.ch.position.y } );
          restored.push( 'child-position:' + plan.ch.id );
        }
      }
    } );

    // E) Restore compound child ordering (recorded direct-child order).
    if( shellRestored ){
      const shellEle = cy.getElementById( shellId )[ 0 ];

      if( shellEle ){
        reorderChildren( shellEle, rec.children.map( ch => ch.id ) );
        restored.push( 'child-order:' + shellId );
      }
    }

    // Restore the shell's position among its former parent's children.
    if( shellRestored && gId != null && cy.hasElementWithId( gId ) ){
      const parentEle = cy.getElementById( gId )[ 0 ];

      if( parentEle ){
        reorderChildren( parentEle, rec.shell.siblingsOrder );
        restored.push( 'sibling-order:' + gId );
      }
    }

    // F) Restore global pool (draw/iteration tie-break) order, keeping any
    //    elements added later at the tail.
    restorePoolOrder( cy, rec.poolOrderBefore );
    restored.push( 'pool-order' );

    // G) Restore the selection snapshot.
    restoreSelection( cy, rec.selection.before, conflicts );
    restored.push( 'selection' );
  } );

  rec.status = conflicts.length > 0 ? 'undone-with-conflicts' : 'undone';
  rec.undoneAt = Date.now();
  rec.lastUndo = { restored: restored.slice(), conflicts: conflicts.slice() };

  conflicts.forEach( notifyConflict );

  cy.emit( UNDO_EVENT, { record: rec, restored, conflicts } );

  return { restored, conflicts };
}

/**
 * Re-applies a previously undone split. Like undo, it is conflict-aware: the
 * current graph must still be in the pre-split state for the command's objects.
 */
export function redoCompoundSplit( cy, record, options ){
  if( cy == null || !is.core( cy ) ){
    throw new Error( 'redoCompoundSplit(cy, record) requires a Cytoscape core instance.' );
  }

  const onConflict = options && is.fn( options.onConflict ) ? options.onConflict : null;
  const rec = normalizeRecord( record );
  const conflicts = [];

  // The shell must be live again (undo restored it) unless the record was never
  // undone, in which case redo is a no-op success.
  if( rec.status === 'committed' ){
    return { restored: [], conflicts: [], alreadyCommitted: true };
  }

  if( !cy.hasElementWithId( rec.shell.id ) ){
    conflicts.push( conflict( 'SHELL_MISSING', 'Cannot redo split: shell `' + rec.shell.id + '` is absent.', { id: rec.shell.id } ) );
  }

  rec.children.forEach( ch => {
    const ele = cy.getElementById( ch.id )[ 0 ] || null;

    if( ele == null ){
      conflicts.push( conflict( 'CHILD_MISSING', 'Cannot redo: child `' + ch.id + '` is absent.', { id: ch.id } ) );
      return;
    }

    const parentId = ele._private.parent ? ele._private.parent.id() : null;

    if( parentId !== rec.shell.id ){
      conflicts.push( conflict( 'CHILD_PARENT_CHANGED', 'Cannot redo: child `' + ch.id + '` is not under shell `' + rec.shell.id + '` (now under `' + ( parentId || 'root' ) + '`).', { id: ch.id } ) );
    }
  } );

  rec.edges.forEach( op => {
    if( op.op === 'redirect' ){
      const ele = cy.getElementById( op.id )[ 0 ] || null;

      if( ele == null ){
        conflicts.push( conflict( 'EDGE_MISSING', 'Cannot redo: edge `' + op.id + '` is absent.', { id: op.id } ) );
      } else if( ele._private.data.source !== op.oldSource || ele._private.data.target !== op.oldTarget ){
        conflicts.push( conflict( 'EDGE_ENDPOINTS_CHANGED', 'Cannot redo: edge `' + op.id + '` endpoints are not at the pre-split state.', { id: op.id } ) );
      }
    } else if( cy.hasElementWithId( op.id ) ){
      conflicts.push( conflict( 'EDGE_EXISTS', 'Cannot redo: deleted edge `' + op.id + '` is present.', { id: op.id } ) );
    }
  } );

  if( conflicts.length > 0 ){
    rec.lastRedo = { conflicts: conflicts.slice() };
    conflicts.forEach( c => { if( onConflict ){ onConflict( c ); } } );
    cy.emit( REDO_EVENT, { record: rec, conflicts } );
    return { restored: [], conflicts };
  }

  // Reset the layout bookkeeping so redo stops the layouts active at redo time.
  rec.layout = null;

  executeRecord( cy, rec );

  // Re-attach convenience handles (the record object is stable).
  rec.undo = function( undoOptions ){ return undoCompoundSplit( cy, rec, undoOptions ); };
  rec.redo = function( redoOptions ){ return redoCompoundSplit( cy, rec, redoOptions ); };

  cy.emit( COMMAND_EVENT, { record: rec, command: rec, redo: true } );

  return { restored: rec.children.map( ch => 'child:' + ch.id ), conflicts: [] };
}

export default {
  COMMAND_TYPE,
  CompoundSplitValidationError,
  planCompoundSplit,
  splitCompound,
  undoCompoundSplit,
  redoCompoundSplit,
  trackLayout,
  compoundSplitEpoch
};
