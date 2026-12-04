import { deepEqual } from "fast-equals";
import * as React from "react";
import invariant from "tiny-invariant";
import { ActionInterface } from "./action/ActionInterface";
import { history } from "./action/HistoryImpl";
import { BatchController } from "./batch/BatchController";
import type {
  Action,
  ActionId,
  BatchItemState,
  IKBarContext,
  KBarOptions,
  KBarProviderProps,
  KBarQuery,
  KBarState,
} from "./types";
import { VisualState } from "./types";

type useStoreProps = KBarProviderProps;

/**
 * Deduplicates ids while preserving the order they were first supplied in.
 */
function uniqueIds(ids: ActionId[]): ActionId[] {
  const seen: ActionId[] = [];
  for (let i = 0; i < ids.length; i++) {
    if (seen.indexOf(ids[i]) === -1) seen.push(ids[i]);
  }
  return seen;
}

export function useStore(props: useStoreProps) {
  const optionsRef = React.useRef({
    animations: {
      enterMs: 200,
      exitMs: 100,
    },
    ...props.options,
  } as KBarOptions);

  const batchMode =
    props.batchMode === true || optionsRef.current.batchMode === true;

  const controlled = props.checkedActionIds !== undefined;

  // Latest values that the (stable) query/controller callbacks need. The
  // provider may re-render with new controlled props at any time.
  const controlledRef = React.useRef(controlled);
  controlledRef.current = controlled;
  const checkedPropRef = React.useRef<ActionId[] | undefined>(
    props.checkedActionIds
  );
  checkedPropRef.current = props.checkedActionIds;
  const onCheckedChangeRef = React.useRef(props.onCheckedActionIdsChange);
  onCheckedChangeRef.current = props.onCheckedActionIdsChange;
  const batchModeRef = React.useRef(batchMode);
  batchModeRef.current = batchMode;

  const actionsInterface = React.useMemo(
    () =>
      new ActionInterface(props.actions || [], {
        historyManager: optionsRef.current.enableHistory ? history : undefined,
      }),
    // eslint-disable-next-line react-hooks/exhaustive-deps
    []
  );

  const initialChecked = uniqueIds(
    (controlled ? props.checkedActionIds : props.defaultCheckedActionIds) || []
  );

  // TODO: at this point useReducer might be a better approach to managing state.
  const [state, setState] = React.useState<KBarState>({
    searchQuery: "",
    currentRootActionId: null,
    visualState: VisualState.hidden,
    actions: { ...actionsInterface.actions },
    activeIndex: 0,
    disabled: false,
    batchMode,
    checkedActionIds: initialChecked,
    batchItems: [],
    batchRunning: false,
  });

  const currState = React.useRef(state);
  currState.current = state;

  const getState = React.useCallback(() => currState.current, []);
  const publisher = React.useMemo(() => new Publisher(getState), [getState]);

  React.useEffect(() => {
    currState.current = state;
    publisher.notify();
  }, [state, publisher]);

  // Controlled mode: the parent's value always wins. Mirror it into the
  // provider's own state so `useKBar` and results stay consistent.
  React.useEffect(() => {
    if (!controlled) return;
    const next = uniqueIds(props.checkedActionIds || []);
    setState((state) => {
      if (deepEqual(state.checkedActionIds, next)) return state;
      return { ...state, checkedActionIds: next };
    });
  }, [controlled, props.checkedActionIds]);

  const getCheckedActionIds = React.useCallback(() => {
    if (controlledRef.current) {
      return uniqueIds(checkedPropRef.current || []);
    }
    return currState.current.checkedActionIds;
  }, []);

  const requestCheckedActionIds = React.useCallback(
    (updater: (previous: ActionId[]) => ActionId[]) => {
      if (controlledRef.current) {
        const next = uniqueIds(updater(uniqueIds(checkedPropRef.current || [])));
        onCheckedChangeRef.current?.(next);
        return;
      }
      setState((state) => {
        const next = uniqueIds(updater(state.checkedActionIds));
        if (deepEqual(next, state.checkedActionIds)) return state;
        return { ...state, checkedActionIds: next };
      });
    },
    []
  );

  // Forget checks whose action has disappeared from the store. The action
  // may be hidden by search or unloaded from the virtual window and stay
  // checked; only an actual removal drops it. The first run is skipped so an
  // `defaultCheckedActionIds` entry for an asynchronously registered action
  // is not dropped before that registration lands.
  const reconciledOnce = React.useRef(false);
  React.useEffect(() => {
    if (!batchMode) return;
    if (controlledRef.current) return;
    if (!reconciledOnce.current) {
      reconciledOnce.current = true;
      return;
    }
    const actions = state.actions;
    requestCheckedActionIds((previous) =>
      previous.filter((id) => {
        const action = actions[id];
        return (
          !!action &&
          typeof action.batchPerform === "function" &&
          action.children.length === 0
        );
      })
    );
  }, [batchMode, requestCheckedActionIds, state.actions]);

  const publishBatch = React.useCallback(
    (items: BatchItemState[], running: boolean) => {
      setState((state) => {
        if (state.batchRunning === running && deepEqual(state.batchItems, items)) {
          return state;
        }
        return { ...state, batchItems: items, batchRunning: running };
      });
    },
    []
  );

  const controller = React.useMemo(
    () =>
      new BatchController({
        isBatchMode: () => batchModeRef.current,
        getActions: () => currState.current.actions,
        getCheckedActionIds,
        requestCheckedActionIds,
        publish: publishBatch,
      }),
    [getCheckedActionIds, publishBatch, requestCheckedActionIds]
  );

  React.useEffect(() => {
    // Abort in-flight work when this provider goes away. The controller is
    // per-provider, so its late settlements can never reach a new provider.
    // `activate` also covers StrictMode's development remount cycle: the
    // controller object is reused, but it must be usable again.
    controller.activate();
    return () => controller.dispose();
  }, [controller]);

  const registerActions = React.useCallback(
    (actions: Action[]) => {
      setState((state) => {
        return {
          ...state,
          actions: actionsInterface.add(actions),
        };
      });

      return function unregister() {
        // Work out which ids will actually disappear (including children),
        // before the store mutates, so their checks can be dropped.
        const removedIds = new Set<ActionId>();
        const collect = (id: ActionId) => {
          if (removedIds.has(id)) return;
          removedIds.add(id);
          const action = actionsInterface.actions[id];
          action?.children.forEach((child) => collect(child.id));
        };
        actions.forEach((action) => collect(action.id));

        setState((state) => {
          return {
            ...state,
            actions: actionsInterface.remove(actions),
          };
        });

        if (removedIds.size) {
          requestCheckedActionIds((previous) =>
            previous.filter((id) => !removedIds.has(id))
          );
        }
      };
    },
    [actionsInterface, requestCheckedActionIds]
  );

  const inputRef = React.useRef<HTMLInputElement | null>(null);

  // Results publishes its flattened item list here so `KBarSearch` can
  // resolve the active row for Ctrl+Space without duplicating search logic.
  const activeItemsRef = React.useRef<any[]>([]);

  return React.useMemo(() => {
    const query: KBarQuery = {
      setCurrentRootAction: (actionId) => {
        setState((state) => ({
          ...state,
          currentRootActionId: actionId,
        }));
      },
      setVisualState: (cb) => {
        setState((state) => ({
          ...state,
          visualState: typeof cb === "function" ? cb(state.visualState) : cb,
        }));
      },
      setSearch: (searchQuery) =>
        setState((state) => ({
          ...state,
          searchQuery,
        })),
      registerActions,
      toggle: () =>
        setState((state) => ({
          ...state,
          visualState: [VisualState.animatingOut, VisualState.hidden].includes(
            state.visualState
          )
            ? VisualState.animatingIn
            : VisualState.animatingOut,
        })),
      setActiveIndex: (cb) =>
        setState((state) => ({
          ...state,
          activeIndex: typeof cb === "number" ? cb : cb(state.activeIndex),
        })),
      inputRefSetter: (el: HTMLInputElement) => {
        inputRef.current = el;
      },
      getInput: () => {
        invariant(
          inputRef.current,
          "Input ref is undefined, make sure you attach `query.inputRefSetter` to your search input."
        );
        return inputRef.current;
      },
      disable: (disable: boolean) => {
        setState((state) => ({
          ...state,
          disabled: disable,
        }));
      },
      toggleCheckedAction: (actionId) => {
        if (!batchModeRef.current) return;
        const action = currState.current.actions[actionId];
        // Only leaf actions that expose `batchPerform` are checkable.
        if (
          !action ||
          typeof action.batchPerform !== "function" ||
          action.children.length > 0
        ) {
          return;
        }
        requestCheckedActionIds((previous) =>
          previous.indexOf(actionId) === -1
            ? [...previous, actionId]
            : previous.filter((id) => id !== actionId)
        );
      },
      setCheckedActionIds: (actionIds) => {
        if (!batchModeRef.current) return;
        const actions = currState.current.actions;
        const sanitized: ActionId[] = [];
        for (let i = 0; i < actionIds.length; i++) {
          const id = actionIds[i];
          const action = actions[id];
          if (
            action &&
            typeof action.batchPerform === "function" &&
            action.children.length === 0 &&
            sanitized.indexOf(id) === -1
          ) {
            sanitized.push(id);
          }
        }
        requestCheckedActionIds(() => sanitized);
      },
      runBatch: () => {
        controller.run();
      },
      cancelBatch: () => controller.cancel(),
    };
    return {
      getState,
      query,
      options: optionsRef.current,
      activeItemsRef,
      subscribe: (collector, cb) => publisher.subscribe(collector, cb),
    } as IKBarContext;
  }, [controller, getState, publisher, registerActions, requestCheckedActionIds]);
}

class Publisher {
  getState;
  subscribers: Subscriber[] = [];

  constructor(getState: () => KBarState) {
    this.getState = getState;
  }

  subscribe<C>(
    collector: (state: KBarState) => C,
    onChange: (collected: C) => void
  ) {
    const subscriber = new Subscriber(
      () => collector(this.getState()),
      onChange
    );
    this.subscribers.push(subscriber);
    return this.unsubscribe.bind(this, subscriber);
  }

  unsubscribe(subscriber: Subscriber) {
    if (this.subscribers.length) {
      const index = this.subscribers.indexOf(subscriber);
      if (index > -1) {
        return this.subscribers.splice(index, 1);
      }
    }
  }

  notify() {
    this.subscribers.forEach((subscriber) => subscriber.collect());
  }
}

class Subscriber {
  collected: any;
  collector;
  onChange;

  constructor(collector: () => any, onChange: (collected: any) => any) {
    this.collector = collector;
    this.onChange = onChange;
  }

  collect() {
    try {
      // grab latest state
      const recollect = this.collector();
      if (!deepEqual(recollect, this.collected)) {
        this.collected = recollect;
        if (this.onChange) {
          this.onChange(this.collected);
        }
      }
    } catch (error) {
      console.warn(error);
    }
  }
}
