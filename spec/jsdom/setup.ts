import { vi } from "vitest";

// https://vitest.dev/api/vi.html#vi-usefaketimers
vi.useFakeTimers({ toFake: ["queueMicrotask"] });

// Shim jsdom's timer based requestAnimationFrame with microtask like the mocked ResizeObserver
global.requestAnimationFrame = (cb) => {
  queueMicrotask(() => cb(performance.now()));
  return 0;
};

// jsdom does not implement scrollTo on elements
if (!HTMLElement.prototype.scrollTo) {
  HTMLElement.prototype.scrollTo = function (
    this: HTMLElement,
    optionsOrX?: ScrollToOptions | number,
    y?: number,
  ) {
    if (typeof optionsOrX === "object" && optionsOrX) {
      if (optionsOrX.left != null) {
        this.scrollLeft = optionsOrX.left;
      }
      if (optionsOrX.top != null) {
        this.scrollTop = optionsOrX.top;
      }
    } else {
      if (optionsOrX != null) {
        this.scrollLeft = optionsOrX as number;
      }
      if (y != null) {
        this.scrollTop = y;
      }
    }
  } as typeof HTMLElement.prototype.scrollTo;
}
