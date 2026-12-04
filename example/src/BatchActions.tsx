import * as React from "react";
import { Link } from "react-router-dom";
import {
  Action,
  KBarAnimator,
  KBarPortal,
  KBarPositioner,
  KBarProvider,
  KBarResults,
  KBarSearch,
  useKBar,
  useMatches,
} from "../../src";

/**
 * Local example page for batch mode.
 *
 * It mounts its own provider (with `batchMode` on) so the surrounding example
 * app keeps its original behavior. The page disables the outer command bar
 * while it is mounted.
 *
 * Things you can do by hand:
 *  - check actions across groups/search, then run them in check order;
 *  - settle or reject a deferred `batchPerform` callback;
 *  - cancel a running batch and confirm the in-flight signal was aborted;
 *  - unregister and re-register an action under the same id and confirm a
 *    batch that snapshotted the old identity skips it.
 */

interface DeferredEntry {
  label: string;
  resolve: (value: string) => void;
  reject: (reason: unknown) => void;
}

type PendingMap = Record<string, DeferredEntry>;

const pendingContext = React.createContext<{
  pending: PendingMap;
  add: (entry: DeferredEntry) => void;
  remove: (label: string) => void;
}>(null as any);

function usePending() {
  return React.useContext(pendingContext);
}

const style = {
  root: { padding: 24, maxWidth: 820 },
  card: {
    background: "var(--background)",
    border: "1px solid rgba(0, 0, 0, 0.1)",
    borderRadius: 8,
    padding: 16,
    marginBottom: 16,
  },
  row: {
    display: "flex",
    gap: 8,
    flexWrap: "wrap" as const,
    alignItems: "center",
  },
  button: { padding: "6px 10px", cursor: "pointer" },
  log: {
    fontFamily: "monospace",
    fontSize: 12,
    maxHeight: 260,
    overflow: "auto",
    background: "rgba(0, 0, 0, 0.04)",
    padding: 8,
    borderRadius: 6,
  },
};

export default function BatchActionsPage() {
  // Read the *outer* example provider (this page renders inside it) so the
  // surrounding command bar can be paused while the local batch bar is in use.
  const { query: outerQuery } = useKBar();

  React.useEffect(() => {
    outerQuery.disable(true);
    return () => outerQuery.disable(false);
  }, [outerQuery]);

  return (
    <KBarProvider batchMode defaultCheckedActionIds={["batch-arrange"]}>
      <Page>
        <BatchBar />
      </Page>
    </KBarProvider>
  );
}

function Page({ children }: { children: React.ReactNode }) {
  const [pending, setPending] = React.useState<PendingMap>({});
  const [log, setLog] = React.useState<string[]>([]);
  const [sameIdVersion, setSameIdVersion] = React.useState(1);
  const [registered, setRegistered] = React.useState(true);

  const pushLog = React.useCallback((line: string) => {
    setLog((lines) => [...lines, line]);
  }, []);

  const add = React.useCallback((entry: DeferredEntry) => {
    setPending((map) => ({ ...map, [entry.label]: entry }));
  }, []);
  const remove = React.useCallback((label: string) => {
    setPending((map) => {
      const next = { ...map };
      delete next[label];
      return next;
    });
  }, []);

  const settle = React.useCallback(
    (label: string, kind: "resolve" | "reject") => {
      setPending((map) => {
        const entry = map[label];
        if (!entry) return map;
        if (kind === "resolve") entry.resolve(`${label} settled`);
        else entry.reject(new Error(`${label} rejected`));
        const next = { ...map };
        delete next[label];
        return next;
      });
    },
    []
  );

  const value = React.useMemo(() => ({ pending, add, remove }), [add, pending, remove]);

  return (
    <pendingContext.Provider value={value}>
      <div style={style.root}>
        <h1>Batch actions</h1>
        <p>
          Press <kbd>cmd</kbd>+<kbd>k</kbd> (or <kbd>ctrl</kbd>+<kbd>k</kbd>).
          Check leaves by clicking them or with <kbd>Ctrl</kbd>+
          <kbd>Space</kbd> while the search box is focused. <kbd>Enter</kbd>{" "}
          runs the checked actions in check order. <kbd>Escape</kbd> cancels a
          running batch before closing the panel.
        </p>

        <div style={style.card}>
          <div style={style.row}>
            <strong>Deferred callbacks</strong>
          </div>
          {Object.keys(pending).length ? (
            Object.keys(pending).map((label) => (
              <div key={label} style={{ ...style.row, marginTop: 8 }}>
                <span>{label} awaiting settlement</span>
                <button style={style.button} onClick={() => settle(label, "resolve")}>
                  Resolve
                </button>
                <button style={style.button} onClick={() => settle(label, "reject")}>
                  Reject
                </button>
              </div>
            ))
          ) : (
            <div style={{ marginTop: 8, opacity: 0.6 }}>nothing in flight</div>
          )}
        </div>

        <div style={style.card}>
          <div style={style.row}>
            <strong>Same-id registration</strong>
            <button style={style.button} onClick={() => setRegistered(false)}>
              Unregister
            </button>
            <button style={style.button} onClick={() => setRegistered(true)}>
              Re-register
            </button>
            <button
              style={style.button}
              onClick={() => setSameIdVersion((v) => v + 1)}
            >
              New callback (v{sameIdVersion})
            </button>
            <span style={{ opacity: 0.6 }}>
              registered: {registered ? "yes" : "no"}
            </span>
          </div>
        </div>

        {children}

        <div style={style.card}>
          <div style={style.row}>
            <strong>Log</strong>
            <button style={style.button} onClick={() => setLog([])}>
              Clear
            </button>
          </div>
          <pre style={style.log}>{log.length ? log.join("\n") : "No events yet."}</pre>
        </div>
        <Link to="/">Back home</Link>
      </div>
      <Actions
        pushLog={pushLog}
        sameIdVersion={sameIdVersion}
        registered={registered}
      />
    </pendingContext.Provider>
  );
}

function Actions({
  pushLog,
  sameIdVersion,
  registered,
}: {
  pushLog: (line: string) => void;
  sameIdVersion: number;
  registered: boolean;
}) {
  const { query } = useKBar();
  const { add, remove } = usePending();

  const deferred = React.useCallback(
    (label: string) =>
      ({ signal }: { signal: AbortSignal }) => {
        pushLog(`${label}: started`);
        return new Promise<string>((resolve, reject) => {
          signal.addEventListener("abort", () => {
            pushLog(`${label}: aborted (signal.aborted=${signal.aborted})`);
            remove(label);
          });
          add({
            label,
            resolve: (value) => {
              pushLog(`${label}: resolved`);
              remove(label);
              resolve(value);
            },
            reject: (reason) => {
              pushLog(`${label}: rejected`);
              remove(label);
              reject(reason);
            },
          });
        });
      },
    // `add`/`remove` come from the pending context and are stable.
    [add, pushLog, remove]
  );

  // The static provider-level actions.
  const actions = React.useMemo<Action[]>(
    () => [
      {
        id: "batch-root",
        name: "Batch tools",
        keywords: "arrange style focus",
        section: "Batch",
      },
      {
        id: "batch-arrange",
        parent: "batch-root",
        name: "Bring layers to front",
        keywords: "arrange organize",
        section: "Batch",
        batchPerform: () => {
          pushLog("Bring layers to front");
          return "arranged";
        },
      },
      {
        id: "batch-style",
        parent: "batch-root",
        name: "Apply style to selection",
        keywords: "format style",
        section: "Batch",
        batchPerform: () => {
          pushLog("Apply style to selection");
          return "styled";
        },
      },
      {
        id: "batch-focus",
        parent: "batch-root",
        name: "Focus selection",
        keywords: "zoom locate",
        section: "Batch",
        batchPerform: () => {
          pushLog("Focus selection");
          return "focused";
        },
      },
      {
        id: "batch-deferred",
        parent: "batch-root",
        name: "Deferred (settle manually)",
        keywords: "wait resolve manual",
        section: "Batch",
        batchPerform: deferred("Deferred"),
      },
      {
        id: "batch-reject",
        parent: "batch-root",
        name: "Deferred (reject manually)",
        keywords: "fail error manual",
        section: "Batch",
        batchPerform: deferred("Rejectable"),
      },
    ],
    [deferred, pushLog]
  );

  React.useEffect(() => {
    const unregister = query.registerActions(actions);
    return () => unregister();
  }, [actions, query]);

  // A separate action that can be unregistered and re-registered under the
  // same id with a brand-new callback.
  const sameIdAction = React.useMemo<Action>(
    () => ({
      id: "batch-same-id",
      parent: "batch-root",
      name: `Same-id action (v${sameIdVersion})`,
      keywords: "identity replace",
      section: "Batch",
      batchPerform: () => {
        pushLog(`Same-id action v${sameIdVersion} ran`);
        return `same-id v${sameIdVersion}`;
      },
    }),
    [pushLog, sameIdVersion]
  );

  // Re-registering after an unregister produces a new ActionImpl identity
  // while keeping the same id.
  React.useEffect(() => {
    if (!registered) return;
    const unregister = query.registerActions([sameIdAction]);
    return () => unregister();
  }, [query, registered, sameIdAction]);

  return null;
}

function BatchBar() {
  return (
    <KBarPortal>
      <KBarPositioner>
        <KBarAnimator style={{ maxWidth: 640, width: "100%" }}>
          <KBarSearch
            style={{ padding: 12, width: "100%", boxSizing: "border-box" }}
          />
          <BatchResults />
        </KBarAnimator>
      </KBarPositioner>
    </KBarPortal>
  );
}

function BatchResults() {
  const { results } = useMatches();
  const { query, checkedActionIds, batchRunning } = useKBar((state) => ({
    checkedActionIds: state.checkedActionIds,
    batchRunning: state.batchRunning,
  }));

  return (
    <>
      <div style={{ ...style.row, padding: "8px 12px", fontSize: 12 }}>
        <span>checked: {checkedActionIds.join(", ") || "none"}</span>
        <button style={style.button} onClick={query.runBatch}>
          Run batch
        </button>
        <button style={style.button} onClick={query.cancelBatch}>
          Cancel batch
        </button>
        <span>{batchRunning ? "running" : "idle"}</span>
      </div>
      <KBarResults
        items={results}
        onRender={({ item, active, checked, checkedIndex, status }) =>
          typeof item === "string" ? (
            <div style={{ padding: "8px 16px", fontSize: 10, opacity: 0.5 }}>
              {item}
            </div>
          ) : (
            <div
              style={{
                padding: "10px 16px",
                display: "flex",
                justifyContent: "space-between",
                background: active ? "rgba(0,0,0,.05)" : "transparent",
              }}
            >
              <span>
                {checked ? "☑ " : "☐ "}
                {item.name}
              </span>
              <span style={{ fontSize: 11, opacity: 0.7 }}>
                {checkedIndex !== undefined && checkedIndex >= 0
                  ? `#${checkedIndex + 1} `
                  : ""}
                {status || ""}
              </span>
            </div>
          )
        }
      />
      <BatchStateList />
    </>
  );
}

function BatchStateList() {
  const { batchItems } = useKBar((state) => ({
    batchItems: state.batchItems,
  }));

  if (!batchItems.length) return null;
  return (
    <div style={{ padding: "8px 12px", fontSize: 12 }}>
      {batchItems.map((item) => (
        <div key={item.id}>
          {item.id}: {item.status}
          {item.error ? ` (${String(item.error)})` : ""}
        </div>
      ))}
    </div>
  );
}
