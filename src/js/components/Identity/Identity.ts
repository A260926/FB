import { CLASS_CLONE, CLASS_SLIDE } from '../../constants/classes';
import { EventInterface } from '../../constructors';
import { Splide } from '../../core/Splide/Splide';
import { BaseComponent, Components } from '../../types';
import { children, focus, isHTMLElement } from '../../utils';


/**
 * The kind of focus that should be returned to after a remount.
 * The target is always resolved to an original element never a clone.
 *
 * @since 4.1.5
 */
export type IdentityFocus =
  | { kind: 'slide'; node: HTMLElement; slide: HTMLElement }
  | { kind: 'pagination'; page: number }
  | { kind: 'arrow'; direction: 'prev' | 'next' }
  | { kind: 'element'; node: HTMLElement };

/**
 * The immutable-ish snapshot of the position and focus of a Splide root
 * taken right before the slider is destroyed.
 *
 * The position is represented by the original slide *element* and its ordinal
 * among the original (non-clone) slides. Physical indices that include clones
 * are deliberately never stored.
 *
 * @since 4.1.5
 */
export interface IdentitySnapshot {
  /**
   * The active original slide element at capture time.
   */
  activeEl: HTMLElement | null;

  /**
   * The ordinal of `activeEl` in the original slide order at capture time.
   */
  activeOrdinal: number;

  /**
   * The ordered list of original slide elements at capture time.
   */
  order: HTMLElement[];

  /**
   * The focus target that should be restored after remount, if any.
   */
  focus: IdentityFocus | null;
}

/**
 * The interface for the Identity component.
 *
 * @since 4.1.5
 */
export interface IdentityComponent extends BaseComponent {
  /**
   * Captures the current identity snapshot.
   *
   * @internal
   */
  capture(): void;

  /**
   * Resolves and applies the stored identity after a mount.
   *
   * @internal
   */
  restore(): void;
}

/**
 * Stores the latest snapshot per root element.
 *
 * A WeakMap is used so the state survives a full `destroy()` plus the creation
 * of a brand new Splide instance on the same root (the application-level
 * destroy / remount pattern used by responsive product pages), while never
 * leaking across unrelated roots.
 */
const snapshots = new WeakMap<HTMLElement, IdentitySnapshot>();

/**
 * Saves an identity snapshot for the given root.
 *
 * @param root     - The Splide root element.
 * @param snapshot - The snapshot to store.
 *
 * @since 4.1.5
 */
export function saveIdentity( root: HTMLElement, snapshot: IdentitySnapshot ): void {
  snapshots.set( root, snapshot );
}

/**
 * Reads the stored identity snapshot for the given root.
 *
 * @param root - The Splide root element.
 *
 * @return The snapshot if one was captured.
 *
 * @since 4.1.5
 */
export function readIdentity( root: HTMLElement ): IdentitySnapshot | undefined {
  return snapshots.get( root );
}

/**
 * Resolves the original slide that should be shown after a remount.
 *
 * The rules are:
 * 1. If the captured element still exists among the current original slides,
 *    follow it (this also covers reordering).
 * 2. Otherwise pick the first surviving element that came after the captured
 *    position in the old order.
 * 3. If there is no such successor, pick the nearest surviving predecessor.
 * 4. With no captured order, fall back to the element at the captured ordinal.
 * 5. An empty list resolves to `null`; the caller must not start autoplay.
 *
 * Clone nodes are never part of `current`, so they can never be returned.
 *
 * @param snapshot - The captured snapshot (optional).
 * @param current  - The current original slide elements in DOM order.
 *
 * @return The target original slide element, or `null` when the list is empty.
 *
 * @since 4.1.5
 */
export function resolveIdentityTarget(
  snapshot: IdentitySnapshot | undefined,
  current: HTMLElement[]
): HTMLElement | null {
  if ( ! current.length ) {
    return null;
  }

  if ( ! snapshot ) {
    return current[ 0 ] || null;
  }

  // 1. The same original element was retained (even if it was reordered).
  const active = snapshot.activeEl;
  if ( active && current.indexOf( active ) > -1 ) {
    return active;
  }

  const order = snapshot.order && snapshot.order.length ? snapshot.order : [];
  let k = Number.isInteger( snapshot.activeOrdinal ) ? snapshot.activeOrdinal : order.indexOf( active as HTMLElement );

  if ( k < 0 ) {
    k = 0;
  }

  const alive = ( el: HTMLElement | null | undefined ): el is HTMLElement =>
    !! el && current.indexOf( el ) > -1;

  // 2. First remaining element after the original position.
  for ( let j = k + 1; j < order.length; j++ ) {
    if ( alive( order[ j ] ) ) {
      return order[ j ];
    }
  }

  // 3. Otherwise the nearest remaining element before the original position.
  for ( let j = k - 1; j >= 0; j-- ) {
    if ( alive( order[ j ] ) ) {
      return order[ j ];
    }
  }

  // 4. Ordinal fallback (e.g. the captured order is unavailable).
  const index = Math.min( Math.max( k, 0 ), current.length - 1 );
  return current[ index ] || current[ 0 ] || null;
}

/**
 * The component that restores the active slide by its original element
 * identity across the destroy / remount cycle driven by responsive
 * breakpoints (or by the application itself).
 *
 * @since 4.1.5
 *
 * @param Splide     - A Splide instance.
 * @param Components - A collection of components.
 * @param options    - Options.
 *
 * @return An Identity component object.
 */
export function Identity( Splide: Splide, Components: Components ): IdentityComponent {
  const event = EventInterface( Splide );
  const { root } = Splide;
  const { Pagination, Arrows, Slides, Controller, Move, Elements } = Components;

  /**
   * Returns the current original (non-clone) slide elements in DOM order.
   */
  function originalSlides(): HTMLElement[] {
    const list = Elements.list || root.querySelector<HTMLElement>( '.splide__list' );
    return list ? children<HTMLElement>( list, `.${ CLASS_SLIDE }:not(.${ CLASS_CLONE })` ) : [];
  }

  /**
   * Captures the current focus intent, mapping clone/pagination/arrow focus
   * back to stable original identities.
   */
  function captureFocus(): IdentityFocus | null {
    const active = document.activeElement;

    if ( ! isHTMLElement( active ) || active === document.body || ! root.contains( active ) ) {
      return null;
    }

    if ( Pagination && Pagination.items ) {
      const item = Pagination.items.find( page => page.button === active );
      if ( item ) {
        return { kind: 'pagination', page: item.page };
      }
    }

    if ( Arrows && Arrows.arrows ) {
      if ( Arrows.arrows.prev === active ) {
        return { kind: 'arrow', direction: 'prev' };
      }
      if ( Arrows.arrows.next === active ) {
        return { kind: 'arrow', direction: 'next' };
      }
    }

    const slide = active.closest<HTMLElement>( `.${ CLASS_SLIDE }:not(.${ CLASS_CLONE })` );
    if ( slide && root.contains( slide ) ) {
      return { kind: 'slide', node: active, slide };
    }

    if ( root.contains( active ) ) {
      return { kind: 'element', node: active };
    }

    return null;
  }

  /**
   * Captures the identity snapshot. Invoked while the old component tree is
   * still alive (the component is destroyed first in reverse order).
   */
  function capture(): void {
    const current = originalSlides();
    const index = Splide.index;

    let activeEl: HTMLElement | null = null;
    const slide = Slides && Slides.getAt ? Slides.getAt( index ) : undefined;

    if ( slide && ! slide.isClone ) {
      activeEl = slide.slide;
    }

    if ( ! activeEl && current.length ) {
      activeEl = current[ Math.min( Math.max( index, 0 ), current.length - 1 ) ];
    }

    const ordinal = activeEl ? current.indexOf( activeEl ) : -1;

    saveIdentity( root, {
      activeEl,
      activeOrdinal: ordinal > -1 ? ordinal : index,
      order: current,
      focus: captureFocus(),
    } );
  }

  /**
   * Restores focus to the element that held it before destruction, resolving
   * recreated pagination/arrow controls to their current replacements and
   * never focusing a clone.
   */
  function restoreFocus( snapshot: IdentitySnapshot ): void {
    const focusTarget = snapshot.focus;

    if ( ! focusTarget ) {
      return;
    }

    if ( focusTarget.kind === 'pagination' && Pagination && Pagination.items ) {
      const item = Pagination.items[ focusTarget.page ];
      if ( item ) {
        focus( item.button );
      }
      return;
    }

    if ( focusTarget.kind === 'arrow' && Arrows && Arrows.arrows ) {
      const button = focusTarget.direction === 'prev' ? Arrows.arrows.prev : Arrows.arrows.next;
      if ( button ) {
        focus( button );
      }
      return;
    }

    if ( focusTarget.kind === 'slide' ) {
      if ( focusTarget.node.isConnected && root.contains( focusTarget.node ) ) {
        focus( focusTarget.node );
        return;
      }

      // The focused node disappeared together with its slide. Return focus to
      // the resolved original slide itself when it is focusable (e.g.
      // `slideFocus`), otherwise to its first focusable descendant. Clones are
      // never considered because `target` is an original slide.
      const target = resolveIdentityTarget( snapshot, originalSlides() );
      if ( target ) {
        focus( target );

        if ( document.activeElement !== target ) {
          const selector = Splide.options.focusableNodes
            || 'a, button, textarea, input, select, iframe';
          const focusable = target.querySelector<HTMLElement>( selector );
          focus( focusable || target );
        }
      }
      return;
    }

    if ( focusTarget.kind === 'element' && focusTarget.node.isConnected ) {
      focus( focusTarget.node );
    }
  }

  /**
   * Applies the stored identity after mounting. The position is jumped to
   * instantly (no transition, no animation callback), then pagination and
   * slide status are synchronized.
   */
  function restore(): void {
    const snapshot = readIdentity( root );
    if ( ! snapshot ) {
      return;
    }

    const current = originalSlides();
    const target = resolveIdentityTarget( snapshot, current );

    // Empty list: keep the default (0 / clamped) state and let Autoplay's
    // `isEnough()` guard prevent autoplay from starting.
    if ( ! target ) {
      return;
    }

    const ordinal = current.indexOf( target );
    if ( ordinal < 0 ) {
      return;
    }

    Controller.setIndex( ordinal );
    Move.jump( ordinal );
    Slides.update();

    if ( Pagination ) {
      Pagination.update();
    }
    if ( Arrows && typeof Arrows.update === 'function' ) {
      Arrows.update();
    }

    restoreFocus( snapshot );
  }

  /**
   * Called when the component is mounted.
   */
  function mount(): void {
    restore();
  }

  /**
   * Called when the component is destroyed. Captures the final identity and
   * focus intent before the rest of the tree is torn down.
   */
  function destroy(): void {
    capture();
    event.destroy();
  }

  return {
    mount,
    destroy,
    capture,
    restore,
  };
}
