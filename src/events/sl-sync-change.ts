import type SlCarousel from '../components/carousel/carousel.component.js';

export type SlSyncChangeEvent = CustomEvent<{ key: string; source: SlCarousel }>;

declare global {
  interface GlobalEventHandlersEventMap {
    'sl-sync-change': SlSyncChangeEvent;
  }
}
