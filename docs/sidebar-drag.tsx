import React, { useRef, useState } from 'react';
import AnimateHeight, { Height } from '../src/index';

// Sidebar detail panel with a drag handle that previews the height.
//
// The handle lives outside the collapsible content (in the sidebar header),
// so the panel can still be resized when it is collapsed to 0. The page owns
// the height: while dragging, the component previews a candidate; on release
// `onHeightDragEnd` is asked to adopt it, and the page decides.

const SidebarExample = () => {
  const [height, setHeight] = useState<Height>(120);
  const [status, setStatus] = useState<string>('Ready to drag');
  const handleRef = useRef<HTMLButtonElement | null>(null);
  const detailOpen = height !== 0;

  return (
    <div className="sidebar-example">
      <div className="sidebar">
        <div className="sidebar-header">
          <span>Sidebar</span>
          <button
            id="sidebar-drag-handle"
            ref={handleRef}
            className="sidebar-drag-handle"
            type="button"
            aria-label="Drag to preview the detail panel height"
          >
            ⠿ Drag height
          </button>
        </div>

        <div className="sidebar-body">
          <button
            id="sidebar-detail-toggle"
            type="button"
            onClick={() => {
              // Collapse from the page while a preview is active: the page
              // value wins and the drag preview ends.
              setHeight(detailOpen ? 0 : 'auto');
              setStatus('Page changed the height');
            }}
          >
            {detailOpen ? 'Collapse detail' : 'Show detail'}
          </button>

          <AnimateHeight
            id="sidebar-detail"
            height={height}
            duration={500}
            easing="ease"
            dragHandleRef={handleRef}
            onHeightDragEnd={(candidate) => {
              // Adopt the candidate here to commit it; returning without
              // calling setHeight would animate the panel back.
              setHeight(candidate);
              setStatus(`Adopted ${Math.round(candidate)}px`);
            }}
            onHeightAnimationEnd={(newHeight) => {
              setStatus(`Settled at ${newHeight}`);
            }}
            contentClassName="sidebar-detail-content"
          >
            <div id="sidebar-detail-body">
              <h4>Details</h4>
              <p>
                Lorem ipsum dolor sit amet, consectetur adipiscing elit. Nullam
                vitae nisi at nisl tincidunt convallis. Sed vitae magna non
                magna volutpat fermentum.
              </p>
              <input type="text" placeholder="Resize while typing" />
              <p>
                Drag the handle in the sidebar header to preview this panel&apos;s
                height. The preview follows the pointer; on release the page
                decides whether to keep it.
              </p>
            </div>
          </AnimateHeight>
        </div>

        <p className="sidebar-status" id="sidebar-status">
          {status}
        </p>
      </div>
    </div>
  );
};

export default SidebarExample;
