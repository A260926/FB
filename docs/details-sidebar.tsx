import React, { useState, useRef } from 'react';

import AnimateHeight, { Height } from '../src/index';

// A sidebar whose details area can be previewed by dragging a handle under the
// summary. The handle is rendered outside AnimateHeight and passed through
// `dragHandleRef`.
//
// The page owns the committed height. During a drag the component previews the
// height directly; on release `onHeightDragEnd` receives the candidate in
// pixels and this page either adopts it (tall enough to be considered open) or
// keeps the current height (the component animates back).

const COLLAPSED_HEIGHT = 0;
const OPEN_THRESHOLD = 48;

const summary = `Account details`;

export default function DetailsSidebar() {
  const handleRef = useRef<HTMLDivElement | null>(null);
  const [height, setHeight] = useState<Height>(COLLAPSED_HEIGHT);
  const [expanded, setExpanded] = useState(false);
  const [activity, setActivity] = useState([
    'Signed in from a new device',
    'Billing address updated',
    'Password changed',
  ]);
  const [lastCandidate, setLastCandidate] = useState<number | null>(null);

  const addActivity = () => {
    setActivity((items) => [
      ...items,
      `New activity recorded at ${new Date().toLocaleTimeString()}`,
    ]);
  };

  const shrinkActivity = () => {
    setActivity((items) => items.slice(0, 1));
  };

  return (
    <div className="demo-sidebar">
      <div className="demo-sidebar-summary">
        <span>{summary}</span>
        <button
          className="btn btn-sm"
          onClick={() => {
            // The page can change the height at any time, even mid-drag; the
            // component then drops the preview and follows this value.
            const next = expanded ? COLLAPSED_HEIGHT : 'auto';
            setExpanded(!expanded);
            setHeight(next);
          }}
        >
          {expanded ? 'Collapse' : 'Expand'}
        </button>
      </div>

      <AnimateHeight
        height={height}
        duration={250}
        className="demo-sidebar-details"
        dragHandleRef={handleRef}
        onHeightDragEnd={(candidate) => {
          setLastCandidate(candidate);
          // The page decides: a small candidate means "collapse".
          setHeight(candidate < OPEN_THRESHOLD ? COLLAPSED_HEIGHT : candidate);
          setExpanded(candidate >= OPEN_THRESHOLD);
        }}
      >
        <div className="demo-sidebar-content">
          <p>
            Drag the grip below to preview how tall the details should be. The
            preview follows the pointer without animation; the height animation
            runs once the candidate is accepted or rejected.
          </p>
          <p>
            Last candidate: <b>{lastCandidate === null ? 'none' : `${lastCandidate}px`}</b>
          </p>
          <div className="buttons">
            <button className="btn btn-sm" onClick={addActivity}>
              Add activity
            </button>
            <button className="btn btn-sm" onClick={shrinkActivity}>
              Shrink activity
            </button>
          </div>
          <ul className="demo-sidebar-activity">
            {activity.map((item) => (
              <li key={item}>{item}</li>
            ))}
          </ul>
        </div>
      </AnimateHeight>

      <div
        className="demo-sidebar-handle"
        ref={handleRef}
        role="separator"
        aria-orientation="horizontal"
        aria-label="Drag to preview details height"
        tabIndex={0}
      >
        <span aria-hidden="true">⋮⋮</span>
      </div>
    </div>
  );
}
