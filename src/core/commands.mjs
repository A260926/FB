import * as is from '../is.mjs';
import {
  splitCompound,
  planCompoundSplit,
  undoCompoundSplit,
  redoCompoundSplit,
  trackLayout
} from '../commands/compound-split.mjs';

/**
 * Resolves the two calling conventions used by the core command methods:
 *   cy.splitCompound(target, options)
 *   cy.splitCompound({ target, ...options })
 */
function resolveArgs( target, options ){
  if( target != null && is.plainObject( target ) && !is.elementOrCollection( target ) ){
    return { target: target.target, options: target };
  }

  return { target, options: options || {} };
}

/**
 * Core API for graph-editor commands.
 *
 * `cy.splitCompound(target, options)` splits a compound parent: its direct
 * children are promoted to the parent's parent and the empty shell is removed.
 * See `src/commands/compound-split.mjs` for the full contract, validation
 * rules and the undoable record shape.
 */
let corefn = {
  /**
   * Plan (without mutating) a compound-node split. Returns the same structural
   * record that `splitCompound` would commit, and throws
   * `CompoundSplitValidationError` with `issues` when validation fails.
   */
  planCompoundSplit: function( target, options ){
    const args = resolveArgs( target, options );

    return planCompoundSplit( this, args.target, args.options );
  },

  /**
   * Validate and commit a compound-node split in one batch.
   *
   * `target` may be a node id, a selector, a node/collection, or omitted to
   * use the single selected compound parent. Alternatively call
   * `cy.splitCompound({ target, ...options })`.
   *
   * Returns the command record (a plain JSON-safe structure with `undo()` and
   * `redo()` methods).
   */
  splitCompound: function( target, options ){
    const args = resolveArgs( target, options );

    return splitCompound( this, args.target, args.options );
  },

  /**
   * Conflict-aware undo of a previously committed compound-split record (or
   * command handle). Returns `{ restored, conflicts }`.
   */
  undoCompoundSplit: function( record, options ){
    return undoCompoundSplit( this, record, options );
  },

  /**
   * Conflict-aware redo of an undone compound-split record.
   */
  redoCompoundSplit: function( record, options ){
    return redoCompoundSplit( this, record, options );
  }
};

/**
 * Wraps the core layout factory so every layout created through
 * `cy.layout()` / `cy.makeLayout()` / `eles.layout()` is registered with the
 * compound-split layout tracker. The tracker lets a split stop active layouts
 * and keeps stale layout callbacks from corrupting the post-split graph.
 *
 * Called once from `src/core/index.mjs` after the core prototype methods have
 * been assembled.
 */
export function installCompoundSplitLayoutTracking( corePrototype ){
  const originalLayout = corePrototype.layout;

  if( typeof originalLayout !== 'function' || originalLayout.__compoundSplitTracked ){
    return;
  }

  const wrappedLayout = function( options ){
    const layout = originalLayout.call( this, options );

    if( layout != null ){
      trackLayout( this, layout );
    }

    return layout;
  };

  wrappedLayout.__compoundSplitTracked = true;

  // `core/layout.mjs` aliases the same function to makeLayout/createLayout;
  // replace all entry points so `eles.layout()` is tracked too.
  corePrototype.layout = wrappedLayout;
  corePrototype.makeLayout = wrappedLayout;
  corePrototype.createLayout = wrappedLayout;
}

export default corefn;
