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

type DragHandleRef = React.RefObject<HTMLElement | null>;

// Minimal shape of the events used by the drag logic. PointerEvent itself is
// not available in every test environment, and the drag only needs these
// fields.
type PointerLikeEvent = {
  target?: EventTarget | null;
  pointerId: number;
  isPrimary?: boolean;
  button?: number;
  clientY: number;
  preventDefault?: () => void;
};

type DragSession = {
  pointerId: number;
  startY: number;
  startHeight: number;
  contentHeight: number;
  candidate: number;
  handle: HTMLElement;
  onPointerMove: (event: Event) => void;
  onPointerUp: (event: Event) => void;
  onPointerCancel: (event: Event) => void;
  onLostPointerCapture: (event: Event) => void;
  onKeyDown: (event: Event) => void;
};

type PendingCommit = {
  candidate: number;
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

function normalizeHeight(height: Height): Height {
  if (typeof height === "number") {
    // Reset negative height to 0
    return height < 0 ? 0 : height;
  }

  if (isPercentage(height)) {
    // If value is string "0%" make sure we convert it to number 0
    return height === "0%" ? 0 : height;
  }

  return height;
}

function getOverflowForHeight(height: Height): Overflow {
  return typeof height === "number" || isPercentage(height) ? "hidden" : "visible";
}

function clamp(value: number, min: number, max: number) {
  if (value < min) {
    return min;
  }

  if (value > max) {
    return max;
  }

  return value;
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

function getAnimationStateClasses(
  animationStateClasses: AnimationStateClasses,
  startHeight: number,
  timeoutHeight: Height,
  targetNumber: number,
  targetIsAuto: boolean,
) {
  // Mirrors the direction rules of a regular height change: an auto target
  // always animates down, and percentage targets have no direction class.
  const isUp = !targetIsAuto && targetNumber !== startHeight && startHeight > targetNumber;
  const isDown = targetIsAuto || startHeight < targetNumber;

  return [
    animationStateClasses.animating,
    isUp && animationStateClasses.animatingUp,
    isDown && animationStateClasses.animatingDown,
    timeoutHeight === 0 && animationStateClasses.animatingToHeightZero,
    timeoutHeight === "auto" && animationStateClasses.animatingToHeightAuto,
    typeof timeoutHeight === "number" && timeoutHeight > 0
      ? animationStateClasses.animatingToHeightSpecific
      : null,
  ]
    .filter((v) => v)
    .join(" ");
}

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
  dragHandleRef?: DragHandleRef;
  duration?: number;
  easing?: string;
  height: Height;
  onHeightAnimationEnd?: (newHeight: Height) => any;
  onHeightAnimationStart?: (newHeight: Height) => any;
  /**
   * Called once when the user releases the drag handle. Receives the candidate
   * height in pixels. If the parent applies it synchronously (by updating
   * `height`), the component animates to that value; otherwise it animates
   * back to the currently controlled height.
   */
  onHeightDragEnd?: (newHeight: number) => any;
  style?: Omit<CSSProperties, OmitCSSProperties>;
}

const AnimateHeight = React.forwardRef<HTMLDivElement, AnimateHeightProps>(
  (componentProps, ref) => {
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
    const contentElement = useRef<HTMLDivElement | null>(null);
    const outerElement = useRef<HTMLDivElement | null>(null);
    const dragSession = useRef<DragSession | null>(null);
    const pendingCommit = useRef<PendingCommit | null>(null);
    const measuredContentHeight = useRef<number>(0);

    const animationClassesTimeoutID = useRef<Timeout>(undefined);
    const timeoutID = useRef<Timeout>(undefined);
    const dragTimeoutID = useRef<Timeout>(undefined);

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

    const initHeight = normalizeHeight(height);
    const initOverflow = getOverflowForHeight(height);

    const [currentHeight, setCurrentHeight] = useState<Height>(initHeight);
    const [overflow, setOverflow] = useState<Overflow>(initOverflow);
    const [useTransitions, setUseTransitions] = useState<boolean>(false);
    const [animationStateClassNames, setAnimationStateClassNames] = useState<string>(
      getStaticStateClasses(stateClasses.current, height),
    );
    // Non-null while the user is dragging the handle. It overrides the rendered
    // height with no transition, so the preview directly follows the pointer.
    const [previewHeight, setPreviewHeight] = useState<number | null>(null);
    // Used to force one render after a pointer session is released, so the
    // commit effect can read the (possibly synchronously updated) `height` prop.
    const [commitTick, setCommitTick] = useState<number>(0);

    const currentHeightRef = useRef<Height>(currentHeight);
    currentHeightRef.current = currentHeight;
    const heightRef = useRef<Height>(height);
    heightRef.current = height;
    const onHeightDragEndRef = useRef(onHeightDragEnd);
    onHeightDragEndRef.current = onHeightDragEnd;
    const dragHandleRefRef = useRef(dragHandleRef);
    dragHandleRefRef.current = dragHandleRef;

    const setOuterRef = (element: HTMLDivElement | null) => {
      outerElement.current = element;

      if (typeof ref === "function") {
        ref(element);
      } else if (ref) {
        (ref as React.MutableRefObject<HTMLDivElement | null>).current = element;
      }
    };

    const setContentRef = (element: HTMLDivElement | null) => {
      contentElement.current = element;

      if (contentRef) {
        contentRef.current = element;
      }
    };

    const clearDragTimers = () => {
      clearTimeout(dragTimeoutID.current);
      dragTimeoutID.current = undefined;
    };

    const measureContentHeight = (revealHiddenContent: boolean) => {
      const element = contentElement.current;

      if (!element) {
        return 0;
      }

      // Content is display:none while collapsed, which would make it measure
      // as 0. Restore it so the natural height can be used as the upper bound.
      if (revealHiddenContent) {
        element.style.display = "";
      } else if (element.style.display === "none") {
        // Collapsed content is not laid out. Do not reveal it from a passive
        // measurement (e.g. ResizeObserver), otherwise hideContent is undone.
        return measuredContentHeight.current;
      }

      // The content div lays out at its natural height; the outer element only
      // clips what is painted, so `offsetHeight` here is not limited by the
      // preview height.
      const contentHeight = element.offsetHeight;

      measuredContentHeight.current = contentHeight;

      return contentHeight;
    };

    const getVisibleHeight = () => {
      const element = outerElement.current;

      if (element) {
        // The actual visible height when the drag starts can be between two
        // values if a height transition is still running.
        const rect = element.getBoundingClientRect?.();

        if (rect && rect.height > 0) {
          return rect.height;
        }

        if (element.offsetHeight > 0) {
          return element.offsetHeight;
        }
      }

      const value = currentHeightRef.current;

      if (typeof value === "number") {
        return Math.max(0, value);
      }

      // 'auto' and percentages have no pixel value stored; the natural content
      // height is the best visible-height approximation.
      return measureContentHeight(true);
    };

    const stopDragSession = () => {
      const session = dragSession.current;

      if (!session) {
        return;
      }

      // Clear the session first, so a `lostpointercapture` fired by our own
      // `releasePointerCapture` call is not treated as a user cancellation.
      dragSession.current = null;

      if (typeof window !== "undefined") {
        window.removeEventListener("pointermove", session.onPointerMove, true);
        window.removeEventListener("pointerup", session.onPointerUp, true);
        window.removeEventListener("pointercancel", session.onPointerCancel, true);
        window.removeEventListener("lostpointercapture", session.onLostPointerCapture, true);
        window.removeEventListener("keydown", session.onKeyDown, true);
      }

      try {
        session.handle.releasePointerCapture?.(session.pointerId);
      } catch {
        // Pointer capture may already have been released.
      }
    };

    // Animate from a pixel height that is already on screen (a drag preview or
    // the rendered target) to the requested height. The starting pixel height
    // is already rendered, so transitions can be enabled in the same commit.
    const animateFromHeight = (startHeight: number, targetHeight: Height) => {
      const normalizedTarget = normalizeHeight(targetHeight);

      let newHeight: Height;
      let timeoutHeight: Height;
      let timeoutOverflow: Overflow = "hidden";

      if (typeof normalizedTarget === "number") {
        newHeight = normalizedTarget;
        timeoutHeight = normalizedTarget;
      } else if (isPercentage(normalizedTarget)) {
        newHeight = normalizedTarget;
        timeoutHeight = normalizedTarget;
      } else {
        // Animate to the current content height and then reset to auto.
        newHeight = measureContentHeight(true);
        timeoutHeight = "auto";
        timeoutOverflow = undefined;
      }

      const targetForDirection =
        typeof timeoutHeight === "number" ? timeoutHeight : startHeight;

      clearDragTimers();
      clearTimeout(timeoutID.current);
      clearTimeout(animationClassesTimeoutID.current);

      setCurrentHeight(newHeight);
      setOverflow("hidden");
      setUseTransitions(true);
      setAnimationStateClassNames(
        getAnimationStateClasses(
          stateClasses.current,
          startHeight,
          timeoutHeight,
          targetForDirection,
          normalizedTarget === "auto",
        ),
      );
      setPreviewHeight(null);

      onHeightAnimationStart?.(newHeight);

      dragTimeoutID.current = setTimeout(() => {
        setCurrentHeight(timeoutHeight);
        setOverflow(timeoutOverflow);
        setUseTransitions(false);
        setAnimationStateClassNames(
          getStaticStateClasses(stateClasses.current, timeoutHeight),
        );

        if (targetHeight !== "auto") {
          // Hide content if height is 0 (to prevent tabbing into it)
          hideContent(contentElement.current, newHeight, disableDisplayNone);
        }

        onHeightAnimationEnd?.(newHeight);
      }, duration + delay);
    };

    const cancelActiveDrag = () => {
      const session = dragSession.current;

      if (!session) {
        return;
      }

      const startHeight = session.candidate;
      const controlledHeight = heightRef.current;

      stopDragSession();
      animateFromHeight(startHeight, controlledHeight);
    };

    const startDrag = (event: PointerLikeEvent) => {
      const handle = dragHandleRefRef.current?.current;

      if (!handle || dragSession.current) {
        return;
      }

      // Only the primary pointer's main button starts a drag.
      if (event.isPrimary === false) {
        return;
      }

      if (event.button !== undefined && event.button !== 0) {
        return;
      }

      const target = event.target as Node | null;

      // Only a press on the handle (or inside it) starts the drag.
      if (target && !handle.contains(target)) {
        return;
      }

      event.preventDefault?.();

      // Stop pending height animation completion. It must not notify the new
      // preview when it finishes, and a stale hide timer must not set
      // display:none on the content being measured.
      clearTimeout(timeoutID.current);
      clearTimeout(animationClassesTimeoutID.current);
      clearDragTimers();

      const contentHeight = measureContentHeight(true);

      // Start from the height that is actually visible, which can be between
      // two values while a height transition is still running.
      const startHeight = Math.min(getVisibleHeight(), contentHeight);
      const candidate = startHeight;

      setUseTransitions(false);

      const onPointerMove = (rawEvent: Event) => {
        const moveEvent = rawEvent as unknown as PointerLikeEvent;
        const activeSession = dragSession.current;

        if (
          !activeSession ||
          moveEvent.pointerId !== activeSession.pointerId ||
          moveEvent.isPrimary === false
        ) {
          return;
        }

        // Re-measure on every move. This is also the fallback when
        // ResizeObserver is not available.
        const currentContentHeight = measureContentHeight(true);
        activeSession.contentHeight = currentContentHeight;

        const nextHeight = clamp(
          activeSession.startHeight + (moveEvent.clientY - activeSession.startY),
          0,
          currentContentHeight,
        );
        activeSession.candidate = nextHeight;
        setPreviewHeight(nextHeight);
      };

      const onPointerUp = (rawEvent: Event) => {
        const upEvent = rawEvent as unknown as PointerLikeEvent;
        const activeSession = dragSession.current;

        if (
          !activeSession ||
          upEvent.pointerId !== activeSession.pointerId ||
          upEvent.isPrimary === false
        ) {
          return;
        }

        const candidate = activeSession.candidate;

        // Stop the pointer session first, so no late event can commit again.
        stopDragSession();

        pendingCommit.current = {
          candidate,
        };

        try {
          // The parent may synchronously update the controlled height.
          onHeightDragEndRef.current?.(candidate);
        } finally {
          // Force a render, so the commit effect can read the updated prop.
          setCommitTick((tick) => tick + 1);
        }
      };

      const onPointerCancel = (rawEvent: Event) => {
        const cancelEvent = rawEvent as unknown as PointerLikeEvent;
        const activeSession = dragSession.current;

        if (!activeSession || cancelEvent.pointerId !== activeSession.pointerId) {
          return;
        }

        cancelActiveDrag();
      };

      const onLostPointerCapture = (rawEvent: Event) => {
        const lostEvent = rawEvent as unknown as PointerLikeEvent;
        const activeSession = dragSession.current;

        if (!activeSession || lostEvent.pointerId !== activeSession.pointerId) {
          return;
        }

        cancelActiveDrag();
      };

      const onKeyDown = (rawEvent: Event) => {
        const keyEvent = rawEvent as unknown as KeyboardEvent;

        if (keyEvent.key === "Escape") {
          rawEvent.preventDefault?.();
          cancelActiveDrag();
        }
      };

      const session: DragSession = {
        pointerId: event.pointerId,
        startY: event.clientY,
        startHeight,
        contentHeight,
        candidate,
        handle,
        onPointerMove,
        onPointerUp,
        onPointerCancel,
        onLostPointerCapture,
        onKeyDown,
      };

      dragSession.current = session;
      setPreviewHeight(candidate);

      if (typeof window !== "undefined") {
        window.addEventListener("pointermove", onPointerMove, true);
        window.addEventListener("pointerup", onPointerUp, true);
        window.addEventListener("pointercancel", onPointerCancel, true);
        window.addEventListener("lostpointercapture", onLostPointerCapture, true);
        window.addEventListener("keydown", onKeyDown, true);
      }

      try {
        handle.setPointerCapture?.(event.pointerId);
      } catch {
        // Pointer capture is not available in every environment.
      }
    };

    // ------------------ Did mount
    useEffect(() => {
      // Hide content if height is 0 (to prevent tabbing into it)
      hideContent(contentElement.current, currentHeight, disableDisplayNone);

      // This should be explicitly run only on mount
      // eslint-disable-next-line react-hooks/exhaustive-deps
    }, []);

    // Watch the drag handle. The actual pointerdown listener is attached once
    // and resolves the current handle at event time, so replacing the handle
    // does not leave a listener behind on the old element.
    const startDragRef = useRef(startDrag);
    startDragRef.current = startDrag;

    useEffect(() => {
      // The drag feature is only active when a handle is provided.
      if (!isBrowser || !dragHandleRef) {
        return;
      }

      const onPointerDown = (event: Event) => {
        startDragRef.current(event as unknown as PointerLikeEvent);
      };

      window.addEventListener("pointerdown", onPointerDown, true);

      return () => {
        window.removeEventListener("pointerdown", onPointerDown, true);

        // StrictMode unmounts and remounts effects; a drag started before that
        // must not keep listeners or a captured pointer alive.
        stopDragSession();
        clearDragTimers();
      };
      // eslint-disable-next-line react-hooks/exhaustive-deps
    }, [dragHandleRef]);

    // Observe content size changes while dragging (when available). Without
    // ResizeObserver, pointer moves re-measure the content.
    const measureContentHeightRef = useRef(measureContentHeight);
    measureContentHeightRef.current = measureContentHeight;

    useEffect(() => {
      if (!isBrowser) {
        return;
      }

      const ResizeObserverConstructor =
        (window as unknown as { ResizeObserver?: new (cb: () => void) => any }).ResizeObserver ||
        (typeof globalThis !== "undefined"
          ? (globalThis as unknown as { ResizeObserver?: new (cb: () => void) => any })
              .ResizeObserver
          : undefined);

      const element = contentElement.current;

      if (!ResizeObserverConstructor || !element) {
        return;
      }

      const observer = new ResizeObserverConstructor(() => {
        const contentHeight = measureContentHeightRef.current(false);
        const session = dragSession.current;

        if (!session) {
          // Only track the natural height while dragging.
          measuredContentHeight.current = contentHeight;
          return;
        }

        session.contentHeight = contentHeight;

        // A growing content area only raises the upper bound. A shrinking one
        // pulls an out-of-bounds preview back into range.
        if (session.candidate > contentHeight) {
          session.candidate = contentHeight;
          setPreviewHeight(contentHeight);
        }
      });

      observer.observe(element);

      return () => {
        observer.disconnect();
      };
      // eslint-disable-next-line react-hooks/exhaustive-deps
    }, []);

    // If the page swaps the handle while a drag is active, release the old
    // pointer session and restore the controlled height. The new handle starts
    // its own session through the pointerdown listener.
    useLayoutEffect(() => {
      const session = dragSession.current;
      const nextHandle = dragHandleRef?.current ?? null;

      if (session && session.handle !== nextHandle) {
        const startHeight = session.candidate;

        stopDragSession();
        animateFromHeight(startHeight, heightRef.current);
      }
      // eslint-disable-next-line react-hooks/exhaustive-deps
    });

    // ------------------ Height update
    // Runs after a drag is released or when the parent changes the controlled
    // height while a preview is active. Layout effect, so the preview does not
    // flash back to the old rendered height before the new target is applied.
    useLayoutEffect(() => {
      const pending = pendingCommit.current;

      if (pending) {
        pendingCommit.current = null;

        const controlledHeight = heightRef.current;

        // The height effect below is passive. Neutralize it, otherwise it
        // would animate from its own previous target instead of the preview.
        prevHeight.current = normalizeHeight(controlledHeight);

        animateFromHeight(pending.candidate, controlledHeight);

        return;
      }

      if (dragSession.current && height !== prevHeight.current) {
        const session = dragSession.current;
        const startHeight = session.candidate;

        // The parent requested a new height during the drag: end the preview
        // immediately and let the parent's value win. A later pointer release
        // finds no session and cannot commit.
        stopDragSession();
        prevHeight.current = normalizeHeight(height);

        // The preview is already rendered and on screen, so animating from it
        // to the parent's value does not flash back to an old target.
        animateFromHeight(startHeight, height);
      }
      // eslint-disable-next-line react-hooks/exhaustive-deps
    }, [height, commitTick]);

    useEffect(() => {
      if (height !== prevHeight.current && contentElement.current) {
        // A normal height update takes over from any drag animation that is
        // still finishing.
        clearDragTimers();

        // A drag whose release has not been observed yet also ends here: the
        // parent's new value wins and the late release must not commit.
        stopDragSession();

        showContent(contentElement.current, prevHeight.current);

        // Cache content height
        contentElement.current.style.overflow = "hidden";
        const contentHeight = contentElement.current.offsetHeight;
        contentElement.current.style.overflow = "";

        // set total animation time
        const totalDuration = duration + delay;

        let newHeight: Height;
        let timeoutHeight: Height;
        let timeoutOverflow: Overflow = "hidden";
        let timeoutUseTransitions: boolean;

        const isCurrentHeightAuto = prevHeight.current === "auto";

        if (typeof height === "number") {
          // Reset negative height to 0
          newHeight = height < 0 ? 0 : height;
          timeoutHeight = newHeight;
        } else if (isPercentage(height)) {
          // If value is string "0%" make sure we convert it to number 0
          newHeight = height === "0%" ? 0 : height;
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
        const newAnimationStateClassNames = [
          stateClasses.current.animating,
          (prevHeight.current === "auto" || height < prevHeight.current) &&
          stateClasses.current.animatingUp,
          (height === "auto" || height > prevHeight.current) && stateClasses.current.animatingDown,
          timeoutHeight === 0 && stateClasses.current.animatingToHeightZero,
          timeoutHeight === "auto" && stateClasses.current.animatingToHeightAuto,
          typeof timeoutHeight === "number" && timeoutHeight > 0
            ? stateClasses.current.animatingToHeightSpecific
            : null,
        ]
          .filter((v) => v)
          .join(" ");

        // Animation classes to be put after animation is complete
        const timeoutAnimationStateClasses = getStaticStateClasses(
          stateClasses.current,
          timeoutHeight,
        );

        // Set starting height and animating classes
        // When animating from 'auto' we first need to set fixed height
        // that change should be animated
        setCurrentHeight(newHeight);
        setOverflow("hidden");
        setUseTransitions(!isCurrentHeightAuto);
        setAnimationStateClassNames(newAnimationStateClassNames);

        // Clear timeouts
        clearTimeout(timeoutID.current);
        clearTimeout(animationClassesTimeoutID.current);

        if (isCurrentHeightAuto) {
          // When animating from 'auto' we use a short timeout to start animation
          // after setting fixed height above
          timeoutUseTransitions = true;

          // Short timeout to allow rendering of the initial animation state first
          timeoutID.current = setTimeout(() => {
            setCurrentHeight(timeoutHeight);
            setOverflow(timeoutOverflow);
            setUseTransitions(timeoutUseTransitions);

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
            if (height !== "auto") {
              // Hide content if height is 0 (to prevent tabbing into it)
              hideContent(contentElement.current, newHeight, disableDisplayNone); // TODO solve newHeight = 0
            }
            // Run a callback if it exists
            onHeightAnimationEnd?.(newHeight);
          }, totalDuration);
        }
      }

      prevHeight.current = initHeight;

      return () => {
        clearTimeout(timeoutID.current);
        clearTimeout(animationClassesTimeoutID.current);
      };

      // This should be explicitly run only on height change
      // eslint-disable-next-line react-hooks/exhaustive-deps
    }, [height]);

    // ------------------ Cleanup on unmount
    useEffect(() => {
      return () => {
        // Release pointer capture and listeners, and stop pending animations.
        // A late pointer release must not call onHeightDragEnd after unmount.
        stopDragSession();
        clearTimeout(timeoutID.current);
        clearTimeout(animationClassesTimeoutID.current);
        clearDragTimers();
      };
      // eslint-disable-next-line react-hooks/exhaustive-deps
    }, []);

    // ------------------ Render

    const renderedHeight = previewHeight !== null ? previewHeight : currentHeight;
    const renderedOverflow = previewHeight !== null ? "hidden" : overflow;
    const renderedStateClassNames =
      previewHeight !== null
        ? getStaticStateClasses(stateClasses.current, previewHeight)
        : animationStateClassNames;

    const componentStyle: CSSProperties = {
      ...style,
      height: renderedHeight,
      overflow: renderedOverflow || style?.overflow,
    };

    if (previewHeight !== null) {
      // The preview must follow the pointer directly, without duration or delay.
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
      contentStyle.transition = `opacity ${duration}ms ${easing} ${delay}ms`;
      // Add webkit vendor prefix still used by opera, blackberry...
      contentStyle.WebkitTransition = contentStyle.transition;

      if (previewHeight !== null) {
        // Keep opacity in sync with the direct height preview.
        contentStyle.transition = "none";
        contentStyle.WebkitTransition = "none";
      }

      if (renderedHeight === 0) {
        contentStyle.opacity = 0;
      }
    }

    // Check if user passed aria-hidden prop
    const hasAriaHiddenProp = typeof divProps["aria-hidden"] !== "undefined";
    const ariaHidden = hasAriaHiddenProp ? divProps["aria-hidden"] : renderedHeight === 0;

    return (
      <div
        {...divProps}
        aria-hidden={ariaHidden}
        className={`${renderedStateClassNames} ${className}`}
        style={componentStyle}
        ref={setOuterRef}
      >
        <div className={contentClassName} style={contentStyle} ref={setContentRef}>
          {children}
        </div>
      </div>
    );
  },
);

export default AnimateHeight;
