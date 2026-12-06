import { html } from 'lit';
import { property } from 'lit/decorators.js';
import componentStyles from '../../styles/component.styles.js';
import ShoelaceElement from '../../internal/shoelace-element.js';
import styles from './carousel-item.styles.js';
import type { CSSResultGroup } from 'lit';

/**
 * @summary A carousel item represent a slide within a [carousel](/components/carousel).
 *
 * @since 2.0
 * @status experimental
 *
 * @slot - The carousel item's content..
 *
 * @cssproperty --aspect-ratio - The slide's aspect ratio. Inherited from the carousel by default.
 *
 */
export default class SlCarouselItem extends ShoelaceElement {
  static styles: CSSResultGroup = [componentStyles, styles];

  /**
   * Identifies the item's content so carousels in the same `sync-group` can match slides across different orders.
   * Must be non-empty and unique within the same carousel. Clones created by `loop` don't count as members.
   */
  @property({ attribute: 'slide-key' }) slideKey = '';

  connectedCallback() {
    super.connectedCallback();
  }

  render() {
    return html` <slot></slot> `;
  }
}
