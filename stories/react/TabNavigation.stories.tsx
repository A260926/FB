import type { Meta, StoryObj } from "@storybook/react-vite";
import React, { useState } from "react";
import { VList } from "../../../src";

export default {
  component: VList,
  parameters: {
    layout: "fullscreen",
  },
} as Meta;

const ACTIONS = [
  "Copy",
  "Cut",
  "Paste",
  "Undo",
  "Redo",
  "Find",
  "Replace",
  "Go to line",
  "Toggle sidebar",
  "Toggle terminal",
  "Format document",
  "Save all",
  "Close tab",
  "Next tab",
  "Previous tab",
  "Open settings",
  "Open command palette",
  "Zen mode",
  "Split editor",
  "Join lines",
  "Duplicate line",
  "Move line up",
  "Move line down",
  "Comment selection",
  "Build",
  "Run",
  "Debug",
  "Step over",
  "Step into",
  "Step out",
];

type Shortcut = {
  id: string;
  action: string;
  keys: string[];
  enabled: boolean;
};

const INITIAL: Shortcut[] = Array.from({ length: 300 }, (_, i) => ({
  id: `shortcut-${i}`,
  action: `${ACTIONS[i % ACTIONS.length]} ${i}`,
  keys: [],
  // A few disabled rows to demonstrate `isRowEnabled`.
  enabled: i % 17 !== 0,
}));

const ShortcutRow = ({
  shortcut,
  onKeyChange,
  onReset,
  onToggle,
}: {
  shortcut: Shortcut;
  onKeyChange: (key: string) => void;
  onReset: () => void;
  onToggle: () => void;
}) => {
  return (
    <div
      style={{
        display: "flex",
        alignItems: "center",
        gap: 8,
        height: 48,
        padding: "0 16px",
        boxSizing: "border-box",
        borderBottom: "solid 1px #e5e5e5",
        background: shortcut.enabled ? "#fff" : "#f5f5f5",
        color: shortcut.enabled ? undefined : "#999",
        opacity: shortcut.enabled ? 1 : 0.6,
      }}
    >
      <input
        type="checkbox"
        checked={shortcut.enabled}
        onChange={onToggle}
        aria-label={`Enable ${shortcut.action}`}
      />
      <span
        style={{
          flex: 1,
          minWidth: 0,
          overflow: "hidden",
          textOverflow: "ellipsis",
          whiteSpace: "nowrap",
        }}
      >
        {shortcut.action}
      </span>
      <input
        aria-label={`Shortcut for ${shortcut.action}`}
        placeholder="Press a key"
        value={shortcut.keys.join(" + ")}
        onChange={(ev) => onKeyChange(ev.target.value)}
        style={{ width: 200, padding: "4px 8px", boxSizing: "border-box" }}
      />
      <button onClick={onReset}>Reset</button>
    </div>
  );
};

/**
 * A long keyboard-shortcut settings page. Move through the list with Tab and
 * Shift+Tab: within a row the browser behavior is kept (checkbox → shortcut
 * input → reset button). Leaving the last or first control of a row scrolls to
 * the next or previous enabled row, waits for it to mount, and focuses its
 * first or last control. Clicking or pressing Escape cancels a pending
 * handoff. Rows with `enabled: false` are skipped by `isRowEnabled`.
 */
export const Settings: StoryObj = {
  render: () => {
    const [shortcuts, setShortcuts] = useState(INITIAL);

    const update = (id: string, patch: Partial<Shortcut>) => {
      setShortcuts((current) =>
        current.map((s) => (s.id === id ? { ...s, ...patch } : s)),
      );
    };

    return (
      <div style={{ padding: 24 }}>
        <button>Button before the list</button>
        <div style={{ height: 12 }} />
        <VList
          tabNavigation={{
            isRowEnabled: (index: number) => shortcuts[index]?.enabled ?? true,
          }}
          style={{
            height: "calc(100vh - 160px)",
            border: "solid 1px #ccc",
            background: "#fff",
          }}
          item="div"
        >
          {shortcuts.map((shortcut) => (
            <ShortcutRow
              key={shortcut.id}
              shortcut={shortcut}
              onKeyChange={(key) =>
                update(shortcut.id, { keys: key ? [key] : [] })
              }
              onReset={() => update(shortcut.id, { keys: [] })}
              onToggle={() =>
                update(shortcut.id, { enabled: !shortcut.enabled })
              }
            />
          ))}
        </VList>
        <div style={{ height: 12 }} />
        <button>Button after the list</button>
      </div>
    );
  },
};
