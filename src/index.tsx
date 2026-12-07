import React, {
  CSSProperties,
  useEffect,
  useLayoutEffect,
  useRef,
  useState,
} from "react";

// ------------------ Types

export type Height = "auto" | number | `${number}%`;
type Timeout = ReturnType<typeof setTimeout>;
type Overflow = "auto" | "visible" | "hidden" | undefined;
type AnimationStateClasses = {
  animating: string;
  animatingUp: string;
  animatingDown: string;
  animatingToHeightZero: string;
  animatingToHeightAuto: string;
  animatingToHeightSpecific: string;
  static: string;
  staticHeightZero: string;
  staticHeightAuto: string;
  staticHeightSpecific: string;
};

type DragSession = {
  pointerId: number;
  handle: HTMLElement;
  startClientY: number;
  startHeight: number;
  naturalHeight: number;
  active: boolean;
  resizeObserver: ResizeObserver | null;
};

type DragRuntime = {
  handlePointerDown: (event: PointerEvent) => void;
  handlePointerMove: (event: PointerEvent) => void;
  handlePointerUp: (event: PointerEvent) => void;
  handlePointerCancel: (event: PointerEvent) => void;
  handleLostPointerCapture: (event: PointerEvent) => void;
};

// ------------------ Helpers

function isNumber(n: string) {
  const number = parseFloat(n);
  return !isNaN(number) && isFinite(number);
}

function isPercentage(height: Height) {
  // Percentage height
  return (
    typeof height === "string" &&
    height[height.length - 1] === "%" &&
    isNumber(height.substring(0, height.length - 1))
  );
}

function clamp(value: number, min: number, max: number) {
  return Math.min(Math.max(value, min), Math.max(min, max));
}

function hideContent(element: HTMLDivElement | null, height: Height, disableDisplayNone: boolean) {
  // Check for element?.style is added cause this would fail in tests (react-test-renderer)
  // Read more here: https://github.com/Stanko/react-animate-height/issues/17
  if (height === 0 && !disableDisplayNone && element?.style && element?.children.length > 0) {
    element.style.display = "none";
  }
}

function showContent(element: HTMLDivElement | null, height: Height) {
  // Check for element?.style is added cause this would fail in tests (react-test-renderer)
  // Read more here: https://github.com/Stanko/react-animate-height/issues/17
  if (height === 0 && element?.style) {
    element.style.display = "";
  }
}

const ANIMATION_STATE_CLASSES: AnimationStateClasses = {
  animating: "rah-animating",
  animatingUp: "rah-animating--up",
  animatingDown: "rah-animating--down",
  animatingToHeightZero: "rah-animating--to-height-zero",
  animatingToHeightAuto: "rah-animating--to-height-auto",
  animatingToHeightSpecific: "rah-animating--to-height-specific",
  static: "rah-static",
  staticHeightZero: "rah-static--height-zero",
  staticHeightAuto: "rah-static--height-auto",
  staticHeightSpecific: "rah-static--height-specific",
};

function getStaticStateClasses(animationStateClasses: AnimationStateClasses, height: Height) {
  return [
    animationStateClasses.static,
    height === 0 && animationStateClasses.staticHeightZero,
    typeof height === "number" && height > 0 ? animationStateClasses.staticHeightSpecific : null,
    height === "auto" && animationStateClasses.staticHeightAuto,
  ]
    .filter((v) => v)
    .join(" ");
}

function getAnimatingStateClasses(
  animationStateClasses: AnimationStateClasses,
  fromHeight: Height,
  targetHeight: Height,
  timeoutHeight: Height,
) {
  return [
    animationStateClasses.animating,
    (fromHeight === "auto" || targetHeight < fromHeight) && animationStateClasses.animatingUp,
    (targetHeight === "auto" || targetHeight > fromHeight) &&
      animationStateClasses.animatingDown,
    timeoutHeight === 0 && animationStateClasses.animatingToHeightZero,
    timeoutHeight === "auto" && animationStateClasses.animatingToHeightAuto,
    typeof timeoutHeight === "number" && timeoutHeight > 0
      ? animationStateClasses.animatingToHeightSpecific
      : null,
  ]
    .filter((v) => v)
    .join(" ");
}

// `useLayoutEffect` is needed to settle a drag before the browser paints (to
// avoid flashing the previous target), but it would warn on the server.
const useIsomorphicLayoutEffect =
  typeof window !== "undefined" ? useLayoutEffect : useEffect;

// ------------------ Component

const propsToOmitFromDiv: (keyof AnimateHeightProps)[] = [
  "animateOpacity",
  "animationStateClasses",
  "applyInlineTransitions",
  "children",
  "className",
  "contentClassName",
  "contentRef",
  "delay",
  "disableDisplayNone",
  "dragHandleRef",
  "duration",
  "easing",
  "height",
  "onHeightAnimationEnd",
  "onHeightAnimationStart",
  "onHeightDragEnd",
  "style",
];

// display and height are set by the component itself, therefore ignored
type OmitCSSProperties = "display" | "height";

export interface AnimateHeightProps extends React.HTMLAttributes<HTMLDivElement> {
  animateOpacity?: boolean;
  animationStateClasses?: Partial<AnimationStateClasses>;
  applyInlineTransitions?: boolean;
  contentClassName?: string;
  contentRef?: React.MutableRefObject<HTMLDivElement | null>;
  delay?: number;
  disableDisplayNone?: boolean;
  /**
   * Element used as a drag handle to preview the height of the panel without
   * committing it. The element is owned by the page and lives outside of the
   * collapsible content.
   */
  dragHandleRef?: React.RefObject<HTMLElement | null>;
  duration?: number;
  easing?: string;
  height: Height;
  onHeightAnimationEnd?: (newHeight: Height) => any;
  onHeightAnimationStart?: (newHeight: Height) => any;
  /**
   * Called once when the drag preview ends, with the previewed height in
   * pixels. Updating the controlled `height` synchronously in this callback
   * commits that value, otherwise the component animates back to the current
   * controlled height.
   */
  onHeightDragEnd?: (height: number) => any;
  style?: Omit<CSSProperties, OmitCSSProperties>;
}

const AnimateHeight = React.forwardRef<HTMLDivElement, AnimateHeightProps>(
  (componentProps, ref) => {
    // const AnimateHeight = forwardRef((componentProps: AnimateHeightProps, ref) => {
    // const AnimateHeight: React.FC<AnimateHeightProps> = (componentProps) => {
    const {
      animateOpacity = false,
      animationStateClasses = {},
      applyInlineTransitions = true,
      children,
      className = "",
      contentClassName,
      delay: userDelay = 0,
      disableDisplayNone = false,
      dragHandleRef,
      duration: userDuration = 500,
      easing = "ease",
      height,
      onHeightAnimationEnd,
      onHeightAnimationStart,
      onHeightDragEnd,
      style,
      contentRef,
    } = componentProps;

    const divProps = { ...componentProps };
    propsToOmitFromDiv.forEach((propKey) => {
      delete divProps[propKey];
    });

    // ------------------ Initialization
    const prevHeight = useRef<Height>(height);
    const rootElement = useRef<HTMLDivElement | null>(null);
    const contentElement = useRef<HTMLDivElement | null>(null);

    const animationClassesTimeoutID = useRef<Timeout>(undefined);
    const timeoutID = useRef<Timeout>(undefined);
    // Identifies the latest height transition. Cleanups belonging to an older
    // transition must not cancel the timers of a newer one (a drag takeover
    // starts its transition before the previous passive effect is cleaned up).
    const animationRunID = useRef<number>(0);

    const stateClasses = useRef<AnimationStateClasses>({
      ...ANIMATION_STATE_CLASSES,
      ...animationStateClasses,
    });

    const isBrowser = typeof window !== "undefined";

    const prefersReducedMotion = useRef<boolean>(
      isBrowser && window.matchMedia
        ? window.matchMedia("(prefers-reduced-motion)").matches
        : false,
    );

    const delay = prefersReducedMotion.current ? 0 : userDelay;
    const duration = prefersReducedMotion.current ? 0 : userDuration;

    let initHeight: Height = height;
    let initOverflow: Overflow = "visible";

    if (typeof height === "number") {
      // Reset negative height to 0
      initHeight = height < 0 ? 0 : height;
      initOverflow = "hidden";
    } else if (isPercentage(initHeight)) {
      // If value is string "0%" make sure we convert it to number 0
      initHeight = height === "0%" ? 0 : height;
      initOverflow = "hidden";
    }

    const [currentHeight, setCurrentHeight] = useState<Height>(initHeight);
    const [overflow, setOverflow] = useState<Overflow>(initOverflow);
    const [useTransitions, setUseTransitions] = useState<boolean>(false);
    const [animationStateClassNames, setAnimationStateClassNames] = useState<string>(
      getStaticStateClasses(stateClasses.current, height),
    );

    // ------------------ Drag preview state
    const [previewHeight, setPreviewHeight] = useState<number | null>(null);
    const previewHeightRef = useRef<number | null>(null);
    const dragSession = useRef<DragSession | null>(null);
    // After a release the page gets the commit that follows the callback to
    // adopt the candidate. A layout effect decides between adopting (already
    // handled by the height-change effect) and restoring.
    const pendingRelease = useRef<{ controlledHeight: Height } | null>(null);
    const [releaseSettleTick, setReleaseSettleTick] = useState<number>(0);
    // Height value whose transition was already started while taking over a
    // preview. The passive height effect must not start it a second time.
    const heightHandledInLayout = useRef<{ value: Height } | null>(null);
    const latestHeight = useRef<Height>(height);
    const onHeightDragEndRef = useRef<typeof onHeightDragEnd>(onHeightDragEnd);

    latestHeight.current = height;
    onHeightDragEndRef.current = onHeightDragEnd;

    const latestRuntime = useRef<DragRuntime>({} as DragRuntime);

    // Native listeners are created once so they can be removed reliably.
    const nativeListeners = useRef<{
      pointerDown: (event: PointerEvent) => void;
      pointerMove: (event: PointerEvent) => void;
      pointerUp: (event: PointerEvent) => void;
      pointerCancel: (event: PointerEvent) => void;
      lostPointerCapture: (event: PointerEvent) => void;
      keyDown: (event: KeyboardEvent) => void;
    } | null>(null);

    if (!nativeListeners.current) {
      nativeListeners.current = {
        pointerDown: (event) => latestRuntime.current.handlePointerDown(event),
        pointerMove: (event) => latestRuntime.current.handlePointerMove(event),
        pointerUp: (event) => latestRuntime.current.handlePointerUp(event),
        pointerCancel: (event) => latestRuntime.current.handlePointerCancel(event),
        lostPointerCapture: (event) =>
          latestRuntime.current.handleLostPointerCapture(event),
        keyDown: (event) => {
          if (event.key === "Escape") {
            latestRuntime.current.handlePointerCancel(event as unknown as PointerEvent);
          }
        },
      };
    }

    // ------------------ Drag helpers
    const setPreview = (nextHeight: number | null) => {
      previewHeightRef.current = nextHeight;
      setPreviewHeight(nextHeight);
    };

    const clearTransitionTimers = () => {
      clearTimeout(timeoutID.current);
      clearTimeout(animationClassesTimeoutID.current);
    };

    const measureNaturalContentHeight = () => {
      const content = contentElement.current;

      if (!content) {
        return 0;
      }

      // Collapsed content is set to `display: none`, which would make it
      // unmeasurable. Preview has to be able to start from height 0.
      if (content.style.display === "none") {
        content.style.display = "";
      }

      const offsetHeight = content.offsetHeight;

      if (offsetHeight > 0) {
        return offsetHeight;
      }

      if (typeof content.getBoundingClientRect === "function") {
        const rectHeight = content.getBoundingClientRect().height;

        if (rectHeight > 0) {
          return rectHeight;
        }
      }

      return 0;
    };

    const measureVisibleFrameHeight = () => {
      const root = rootElement.current;

      if (!root) {
        return 0;
      }

      // `getBoundingClientRect` reports the height that is actually visible
      // during a CSS transition, while `offsetHeight` is rounded.
      if (typeof root.getBoundingClientRect === "function") {
        const rectHeight = root.getBoundingClientRect().height;

        if (rectHeight > 0) {
          return rectHeight;
        }
      }

      return root.offsetHeight || 0;
    };

    const destroyDragSession = (session: DragSession) => {
      if (!session.active) {
        return;
      }

      session.active = false;

      const listeners = nativeListeners.current;

      if (listeners) {
        // Pointer capture retargets the events to the handle, but they still
        // bubble up to the window, so window listeners cover both cases.
        window.removeEventListener("pointermove", listeners.pointerMove);
        window.removeEventListener("pointerup", listeners.pointerUp);
        window.removeEventListener("pointercancel", listeners.pointerCancel);
        window.removeEventListener(
          "lostpointercapture",
          listeners.lostPointerCapture,
          true,
        );
        window.removeEventListener("keydown", listeners.keyDown, true);
      }

      try {
        session.handle.releasePointerCapture(session.pointerId);
      } catch {
        // The pointer might already have been released, or this environment
        // might not support pointer capture.
      }

      session.resizeObserver?.disconnect();
      session.resizeObserver = null;

      if (dragSession.current === session) {
        dragSession.current = null;
      }
    };

    const refreshNaturalHeight = (session: DragSession) => {
      if (!session.active || dragSession.current !== session) {
        return;
      }

      // `offsetHeight` of the content is its natural height - it isn't
      // clipped by the previewing frame.
      session.naturalHeight = measureNaturalContentHeight();

      const currentPreview = previewHeightRef.current;

      if (currentPreview !== null && currentPreview > session.naturalHeight) {
        // Content got shorter: shrink the out-of-range preview. Growing
        // content must not expand the preview on its own.
        setPreview(session.naturalHeight);
      }
    };

    /**
     * Runs the original height animation to `targetHeight`, starting from
     * `fromHeight` (a pixel value when the transition takes over a preview).
     */
    const animateHeightChange = (fromHeight: Height, targetHeight: Height) => {
      const content = contentElement.current;

      if (!content) {
        return;
      }

      showContent(content, fromHeight);

      // Cache content height
      content.style.overflow = "hidden";
      const contentHeight = content.offsetHeight;
      content.style.overflow = "";

      // set total animation time
      const totalDuration = duration + delay;

      let newHeight: Height;
      let timeoutHeight: Height;
      let timeoutOverflow: Overflow = "hidden";

      const isCurrentHeightAuto = fromHeight === "auto";

      if (typeof targetHeight === "number") {
        // Reset negative height to 0
        newHeight = targetHeight < 0 ? 0 : targetHeight;
        timeoutHeight = newHeight;
      } else if (isPercentage(targetHeight)) {
        // If value is string "0%" make sure we convert it to number 0
        newHeight = targetHeight === "0%" ? 0 : targetHeight;
        timeoutHeight = newHeight;
      } else {
        // If not, animate to content height
        // and then reset to auto
        newHeight = contentHeight; // TODO solve contentHeight = 0
        timeoutHeight = "auto";
        timeoutOverflow = undefined;
      }

      if (isCurrentHeightAuto) {
        // This is the height to be animated to
        timeoutHeight = newHeight;

        // If previous height was 'auto'
        // set starting height explicitly to be able to use transition
        newHeight = contentHeight;
      }

      // Animation classes
      const newAnimationStateClassNames = getAnimatingStateClasses(
        stateClasses.current,
        fromHeight,
        targetHeight,
        timeoutHeight,
      );

      // Animation classes to be put after animation is complete
      const timeoutAnimationStateClasses = getStaticStateClasses(
        stateClasses.current,
        timeoutHeight,
      );

      clearTransitionTimers();
      // Invalidate the cleanup of the transition that was running before this
      // one (it might be cleaned up after this function starts new timers).
      animationRunID.current += 1;

      // Set starting height and animating classes
      // When animating from 'auto' we first need to set fixed height
      // that change should be animated
      setPreview(null);
      setCurrentHeight(newHeight);
      setOverflow("hidden");
      setUseTransitions(!isCurrentHeightAuto);
      setAnimationStateClassNames(newAnimationStateClassNames);

      if (isCurrentHeightAuto) {
        // When animating from 'auto' we use a short timeout to start animation
        // after setting fixed height above
        // Short timeout to allow rendering of the initial animation state first
        timeoutID.current = setTimeout(() => {
          setCurrentHeight(timeoutHeight);
          setOverflow(timeoutOverflow);
          setUseTransitions(true);

          // ANIMATION STARTS, run a callback if it exists
          onHeightAnimationStart?.(timeoutHeight);

          // Set static classes and remove transitions when animation ends
          animationClassesTimeoutID.current = setTimeout(() => {
            setUseTransitions(false);
            setAnimationStateClassNames(timeoutAnimationStateClasses);

            // ANIMATION ENDS
            // Hide content if height is 0 (to prevent tabbing into it)
            hideContent(contentElement.current, timeoutHeight, disableDisplayNone);
            // Run a callback if it exists
            onHeightAnimationEnd?.(timeoutHeight);
          }, totalDuration);
        }, 50);
      } else {
        // ANIMATION STARTS, run a callback if it exists
        onHeightAnimationStart?.(newHeight);

        // Set end height, classes and remove transitions when animation is complete
        timeoutID.current = setTimeout(() => {
          setCurrentHeight(timeoutHeight);
          setOverflow(timeoutOverflow);
          setUseTransitions(false);
          setAnimationStateClassNames(timeoutAnimationStateClasses);

          // ANIMATION ENDS
          // If height is auto, don't hide the content
          // (case when element is empty, therefore height is 0)
          if (targetHeight !== "auto") {
            // Hide content if height is 0 (to prevent tabbing into it)
            hideContent(contentElement.current, newHeight, disableDisplayNone); // TODO solve newHeight = 0
          }
          // Run a callback if it exists
          onHeightAnimationEnd?.(newHeight);
        }, totalDuration);
      }
    };

    const cancelDragPreview = () => {
      const session = dragSession.current;

      if (!session || !session.active) {
        // A released candidate waiting for adoption is also cancelled; the
        // page never adopts a value after a cancel event.
        if (pendingRelease.current || previewHeightRef.current !== null) {
          pendingRelease.current = null;

          const previewedHeight = previewHeightRef.current;

          if (previewedHeight !== null) {
            animateHeightChange(previewedHeight, latestHeight.current);
          }
        }

        return;
      }

      // Cancel preview without committing, then restore to the currently
      // controlled height using the normal animation.
      destroyDragSession(session);

      const previewedHeight = previewHeightRef.current;

      if (previewedHeight !== null) {
        animateHeightChange(previewedHeight, latestHeight.current);
      }
    };

    // ------------------ Drag handlers
    const handlePointerDown = (event: PointerEvent) => {
      // Only the primary pointer and its primary button start a preview.
      if (event.isPrimary === false || event.button !== 0) {
        return;
      }

      if (dragSession.current) {
        return;
      }

      const handle = dragHandleRef?.current ?? null;
      const content = contentElement.current;

      if (!handle || !rootElement.current || !content) {
        return;
      }

      const target = event.target as Node | null;

      if (!target) {
        return;
      }

      if (target !== handle && !handle.contains(target)) {
        return;
      }

      // Cancel any transition that is in flight - its completion callback
      // must not land in the preview.
      clearTransitionTimers();

      // A previous release might still be waiting to restore the controlled
      // height. A new drag takes over from whatever is currently visible.
      pendingRelease.current = null;
      heightHandledInLayout.current = null;

      // A collapsed panel has its content hidden with `display: none`; make it
      // measurable again before taking the starting height.
      if (content.style.display === "none") {
        content.style.display = "";
      }

      const naturalHeight = measureNaturalContentHeight();
      const startHeight = clamp(measureVisibleFrameHeight(), 0, naturalHeight);
      const session: DragSession = {
        pointerId: event.pointerId,
        handle,
        startClientY: event.clientY,
        startHeight,
        naturalHeight,
        active: true,
        resizeObserver: null,
      };

      dragSession.current = session;

      const listeners = nativeListeners.current;

      if (listeners) {
        // Pointer capture retargets the events to the handle but they still
        // bubble to the window, so window listeners cover both cases. The
        // `lostpointercapture` listener has to be able to observe an event
        // dispatched at the handle itself, so it is attached in the capture
        // phase.
        window.addEventListener("pointermove", listeners.pointerMove);
        window.addEventListener("pointerup", listeners.pointerUp);
        window.addEventListener("pointercancel", listeners.pointerCancel);
        window.addEventListener(
          "lostpointercapture",
          listeners.lostPointerCapture,
          true,
        );
        window.addEventListener("keydown", listeners.keyDown, true);
      }

      try {
        handle.setPointerCapture(event.pointerId);
      } catch {
        // Pointer capture is not available in every environment.
      }

      if (typeof ResizeObserver !== "undefined") {
        const observer = new ResizeObserver(() => {
          refreshNaturalHeight(session);
        });

        observer.observe(content);
        session.resizeObserver = observer;
      }

      // Freeze at the currently visible height. This takes over an in-flight
      // height transition without jumping.
      setPreview(startHeight);
    };

    const handlePointerMove = (event: PointerEvent) => {
      const session = dragSession.current;

      if (!session || !session.active || event.pointerId !== session.pointerId) {
        return;
      }

      // Always remeasure: this also covers content changes when
      // `ResizeObserver` isn't available.
      refreshNaturalHeight(session);

      const nextHeight = clamp(
        session.startHeight + (event.clientY - session.startClientY),
        0,
        session.naturalHeight,
      );

      // Follows the pointer directly, no duration/delay/transition.
      setPreview(nextHeight);
    };

    const handlePointerUp = (event: PointerEvent) => {
      const session = dragSession.current;

      if (!session || !session.active || event.pointerId !== session.pointerId) {
        return;
      }

      const previewedHeight = previewHeightRef.current;

      // Stop the pointer session first...
      destroyDragSession(session);

      if (previewedHeight === null) {
        return;
      }

      // ...then report the candidate exactly once. The page may update the
      // controlled height synchronously in the callback; that update is
      // batched with `releaseSettleTick`, so the layout effect below sees the
      // adoption and the height-change effect handles the transition. Without
      // an adoption, the same effect restores the controlled height.
      pendingRelease.current = { controlledHeight: latestHeight.current };

      try {
        onHeightDragEndRef.current?.(previewedHeight);
      } finally {
        if (pendingRelease.current) {
          setReleaseSettleTick((tick) => tick + 1);
        }
      }
    };

    const handlePointerCancel = (event?: PointerEvent) => {
      const session = dragSession.current;

      if (!session || !session.active) {
        return;
      }

      // `Escape` is routed here without a pointerId. A pointer event for a
      // different pointer must not cancel the active one.
      if (
        event &&
        typeof (event as PointerEvent).pointerId === "number" &&
        (event as PointerEvent).pointerId !== session.pointerId
      ) {
        return;
      }

      cancelDragPreview();
    };

    const handleLostPointerCapture = (event: PointerEvent) => {
      const session = dragSession.current;

      if (!session || !session.active || event.pointerId !== session.pointerId) {
        return;
      }

      // Releasing a capture dispatches `lostpointercapture` asynchronously. If
      // the handle has already captured this pointer again (e.g. a quick
      // second drag), this notice belongs to the previous session and must not
      // cancel the new preview.
      const target = event.target as Element | null;

      if (
        target &&
        typeof target.hasPointerCapture === "function" &&
        target.hasPointerCapture(event.pointerId)
      ) {
        return;
      }

      cancelDragPreview();
    };

    latestRuntime.current = {
      handlePointerDown,
      handlePointerMove,
      handlePointerUp,
      handlePointerCancel,
      handleLostPointerCapture,
    };

    // ------------------ Did mount
    useEffect(() => {
      // Hide content if height is 0 (to prevent tabbing into it)
      hideContent(contentElement.current, currentHeight, disableDisplayNone);

      // Listen for pointerdown in the capture phase so the page can't swallow
      // it before we get a chance to start a preview. The target is checked
      // against `dragHandleRef` at event time, so swapping the handle element
      // doesn't require re-attaching the listener.
      const listeners = nativeListeners.current;

      if (isBrowser && listeners) {
        window.addEventListener("pointerdown", listeners.pointerDown, true);
      }

      return () => {
        if (isBrowser && listeners) {
          window.removeEventListener("pointerdown", listeners.pointerDown, true);
        }

        const session = dragSession.current;

        if (session) {
          destroyDragSession(session);
        }

        pendingRelease.current = null;
        clearTransitionTimers();
      };

      // This should be explicitly run only on mount
      // eslint-disable-next-line react-hooks/exhaustive-deps
    }, []);

    // ------------------ Handle replacement / unmount during a drag
    useEffect(() => {
      const session = dragSession.current;

      if (!session || !session.active) {
        return;
      }

      const currentHandle = dragHandleRef?.current ?? null;

      if (currentHandle !== session.handle) {
        // The page replaced (or removed) the handle; release the capture and
        // restore the controlled height.
        cancelDragPreview();
      }
    });

    // ------------------ Height update
    useEffect(() => {
      const handledInLayout = heightHandledInLayout.current;
      heightHandledInLayout.current = null;

      if (handledInLayout?.value === height) {
        // A preview takeover already started the transition for this height
        // change in the layout effect above.
        prevHeight.current = initHeight;

        const handledRunID = animationRunID.current;

        return () => {
          if (animationRunID.current === handledRunID) {
            clearTransitionTimers();
          }
        };
      }

      if (height !== prevHeight.current && contentElement.current) {
        if (previewHeightRef.current !== null) {
          // Defensive path: an external height change while previewing should
          // normally be handled in the layout effect. The page request wins.
          const session = dragSession.current;

          if (session) {
            destroyDragSession(session);
          }

          pendingRelease.current = null;
          animateHeightChange(previewHeightRef.current, height);
        } else {
          animateHeightChange(prevHeight.current, height);
        }
      }

      prevHeight.current = initHeight;

      const runID = animationRunID.current;

      return () => {
        // Only the transition that is still current may clear the timers.
        if (animationRunID.current === runID) {
          clearTransitionTimers();
        }
      };

      // This should be explicitly run only on height change
      // eslint-disable-next-line react-hooks/exhaustive-deps
    }, [height]);

    // ------------------ External height change during a preview
    // Runs before the paint so a committed value doesn't flash the old target.
    useIsomorphicLayoutEffect(() => {
      if (height === prevHeight.current) {
        return;
      }

      if (previewHeightRef.current === null) {
        return;
      }

      // The page changed the height while a preview was active (or while a
      // released candidate was awaiting adoption). Terminate the preview and
      // let the page's request win.
      const session = dragSession.current;

      if (session) {
        destroyDragSession(session);
      }

      pendingRelease.current = null;
      heightHandledInLayout.current = { value: height };

      animateHeightChange(previewHeightRef.current, height);

      // This should be explicitly run only on height change
      // eslint-disable-next-line react-hooks/exhaustive-deps
    }, [height]);

    // ------------------ Release settlement
    // Runs when a release schedules a settle (`releaseSettleTick`), in the
    // same commit that carries any synchronous page update from
    // `onHeightDragEnd`. If the page adopted the candidate, the height-change
    // layout effect has already taken over the transition, so this effect only
    // clears the pending release. Otherwise it restores the controlled height
    // with the normal animation.
    useIsomorphicLayoutEffect(() => {
      const pending = pendingRelease.current;

      if (!pending) {
        return;
      }

      // A page-side height update while a release is pending is handled by the
      // height-change layout effect above (it wins and clears the flag).
      if (height !== pending.controlledHeight) {
        return;
      }

      pendingRelease.current = null;

      const previewedHeight = previewHeightRef.current;

      if (previewedHeight !== null) {
        animateHeightChange(previewedHeight, pending.controlledHeight);
      }

      // This should be explicitly run only when a release is scheduled
      // eslint-disable-next-line react-hooks/exhaustive-deps
    }, [releaseSettleTick]);

    // ------------------ Render

    const isPreviewing = previewHeight !== null;
    const renderedHeight = isPreviewing ? previewHeight : currentHeight;

    let componentStyle: CSSProperties = {
      ...style,
      height: renderedHeight,
      overflow: isPreviewing ? "hidden" : overflow || style?.overflow,
    };

    if (isPreviewing) {
      // A preview follows the pointer, so no duration, delay or CSS
      // transition may be applied to it.
      componentStyle.transition = "none";
      componentStyle.WebkitTransition = "none";
    } else if (useTransitions && applyInlineTransitions) {
      componentStyle.transition = `height ${duration}ms ${easing} ${delay}ms`;

      // Include transition passed through styles
      if (style?.transition) {
        componentStyle.transition = `${style.transition}, ${componentStyle.transition}`;
      }

      // Add webkit vendor prefix still used by opera, blackberry...
      componentStyle.WebkitTransition = componentStyle.transition;
    }

    const contentStyle: CSSProperties = {};

    if (animateOpacity) {
      if (isPreviewing) {
        // The preview follows the pointer; opacity follows instantly too.
        contentStyle.transition = "none";
        contentStyle.WebkitTransition = "none";
      } else {
        contentStyle.transition = `opacity ${duration}ms ${easing} ${delay}ms`;
        // Add webkit vendor prefix still used by opera, blackberry...
        contentStyle.WebkitTransition = contentStyle.transition;
      }

      if (renderedHeight === 0) {
        contentStyle.opacity = 0;
      }
    }

    const renderedAnimationStateClassNames = isPreviewing
      ? getStaticStateClasses(stateClasses.current, previewHeight)
      : animationStateClassNames;

    // Check if user passed aria-hidden prop
    const hasAriaHiddenProp = typeof divProps["aria-hidden"] !== "undefined";
    const ariaHidden = hasAriaHiddenProp
      ? divProps["aria-hidden"]
      : isPreviewing
        ? previewHeight === 0
        : height === 0;

    return (
      <div
        {...divProps}
        aria-hidden={ariaHidden}
        className={`${renderedAnimationStateClassNames} ${className}`}
        style={componentStyle}
        ref={(element: HTMLDivElement | null) => {
          rootElement.current = element;

          if (typeof ref === "function") {
            ref(element);
          } else if (ref) {
            (ref as React.MutableRefObject<HTMLDivElement | null>).current = element;
          }
        }}
      >
        <div
          className={contentClassName}
          style={contentStyle}
          ref={(el: HTMLDivElement) => {
            contentElement.current = el;

            if (contentRef) {
              contentRef.current = el;
            }
          }}
        >
          {children}
        </div>
      </div>
    );
  },
);

export default AnimateHeight;
