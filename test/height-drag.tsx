import React, { useRef, useState } from 'react';
import { createRoot } from 'react-dom/client';

import AnimateHeight, { Height } from '../src/index';

// Page driven by cypress/e2e/height-drag.cy.js. It exposes small controls so a
// real browser can put the component into specific states (collapsed, mid
// transition, content shrinking) and inspect the outcome via element ids.

const DragPage = () => {
  const [height, setHeight] = useState<Height>(0);
  const [duration, setDuration] = useState<number>(500);
  const [accept, setAccept] = useState<boolean>(true);
  const [longText, setLongText] = useState<boolean>(true);
  const [status, setStatus] = useState<string>('ready');
  const [lastDragEnd, setLastDragEnd] = useState<string>('none');
  const [lastAnimationEnd, setLastAnimationEnd] = useState<string>('none');

  const handleRef = useRef<HTMLButtonElement | null>(null);

  return (
    <div>
      <button id="drag-open" type="button" onClick={() => setHeight('auto')}>
        open
      </button>
      <button id="drag-collapse" type="button" onClick={() => setHeight(0)}>
        collapse
      </button>
      <button id="drag-set-height" type="button" onClick={() => setHeight(120)}>
        set 120
      </button>
      <button
        id="drag-slow"
        type="button"
        onClick={() => setDuration((value) => (value === 500 ? 2000 : 500))}
      >
        slow motion: {duration}ms
      </button>
      <button
        id="drag-accept-toggle"
        type="button"
        onClick={() => setAccept((value) => !value)}
      >
        accept: {accept ? 'yes' : 'no'}
      </button>
      <button
        id="drag-shrink-content"
        type="button"
        onClick={() => setLongText(false)}
      >
        shrink content
      </button>

      <button
        id="drag-handle"
        ref={handleRef}
        type="button"
        style={{
          display: 'block',
          marginTop: 8,
          marginBottom: 8,
          cursor: 'ns-resize',
          touchAction: 'none',
          userSelect: 'none',
        }}
      >
        drag handle
      </button>

      <AnimateHeight
        id="drag-panel"
        height={height}
        duration={duration}
        dragHandleRef={handleRef}
        onHeightDragEnd={(candidate) => {
          setLastDragEnd(String(candidate));
          if (accept) {
            setHeight(candidate);
            setStatus('adopted');
          } else {
            setStatus('rejected');
          }
        }}
        onHeightAnimationEnd={(newHeight) => {
          setLastAnimationEnd(String(newHeight));
        }}
        contentClassName="drag-content"
      >
        <div id="drag-content" style={{ background: '#f3f3f3', padding: 8 }}>
          <p>First paragraph of the detail.</p>
          {longText ? (
            <>
              <p>
                A longer paragraph that makes the panel tall enough to drag.
                Lorem ipsum dolor sit amet, consectetur adipiscing elit.
              </p>
              <p>
                Another paragraph so the natural height stays clearly above the
                starting height in the browser checks.
              </p>
              <p>
                A final paragraph. The exact natural height is measured by the
                test instead of hardcoded.
              </p>
            </>
          ) : (
            <p>Short content.</p>
          )}
        </div>
      </AnimateHeight>

      <p id="drag-status">{status}</p>
      <p id="drag-last-drag-end">{lastDragEnd}</p>
      <p id="drag-last-animation-end">{lastAnimationEnd}</p>
    </div>
  );
};

const container = document.getElementById('demo') as Element;
const root = createRoot(container);
root.render(<DragPage />);
