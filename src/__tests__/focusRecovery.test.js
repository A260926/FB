import { StrictMode, useState, useRef } from 'react';
import { render as libRender, screen, fireEvent, waitFor, act } from '@testing-library/react';
import { Menu, MenuItem, MenuButton, ControlledMenu, SubMenu, FocusableItem } from './entry';
import * as utils from './utils';

const { queryByRole } = screen;

const MENU_LABEL = 'Recovery Menu';
const anchorRef = {
  current: {
    getBoundingClientRect: () => ({
      left: 0,
      right: 0,
      top: 0,
      bottom: 0,
      width: 0,
      height: 0
    })
  }
};

const render = (ui, options) => libRender(ui, options);

const pressArrowDownTo = async (menu, name, presses) => {
  for (let i = 0; i < presses; i++) {
    fireEvent.keyDown(menu, { key: 'ArrowDown' });
  }
  await waitFor(() => expect(utils.queryMenuItem(name)).toHaveFocus());
  return utils.queryMenuItem(name);
};

const rerenderWith = async (rerender, ui) => {
  await act(async () => {
    rerender(ui);
  });
};

describe('focusRecovery="nearest" ordering', () => {
  // Original order: A, B, C, D; focus is on B.
  // The same commit removes B, disables C, moves D before A and inserts E.
  // Expected: D is the first available old entry after B (C is disabled).
  test('chooses the first available old entry after the focused one (canonical update)', async () => {
    const Phase0 = (
      <ControlledMenu
        aria-label={MENU_LABEL}
        state="open"
        anchorRef={anchorRef}
        focusRecovery="nearest"
      >
        <MenuItem key="a">A</MenuItem>
        <MenuItem key="b">B</MenuItem>
        <MenuItem key="c">C</MenuItem>
        <MenuItem key="d">D</MenuItem>
      </ControlledMenu>
    );
    const { rerender } = render(Phase0);
    await waitFor(() => utils.expectMenuToHaveFocus({ name: MENU_LABEL }));

    const menu = utils.queryMenu({ name: MENU_LABEL });
    await pressArrowDownTo(menu, 'B', 2);
    expect(utils.queryMenuItem('B')).toHaveFocus();

    const Phase1 = (
      <ControlledMenu
        aria-label={MENU_LABEL}
        state="open"
        anchorRef={anchorRef}
        focusRecovery="nearest"
      >
        <MenuItem key="d">D</MenuItem>
        <MenuItem key="a">A</MenuItem>
        <MenuItem key="e">E</MenuItem>
        <MenuItem key="c" disabled>
          C
        </MenuItem>
      </ControlledMenu>
    );
    await rerenderWith(rerender, Phase1);

    utils.expectMenuToBeOpen(true, { name: MENU_LABEL });
    const target = utils.queryMenuItem('D');
    await waitFor(() => expect(target).toHaveFocus());
    utils.expectMenuItemToBeHover(target, true);

    // The newly inserted E must not have taken focus.
    expect(utils.queryMenuItem('E')).not.toHaveFocus();
    expect(utils.queryMenuItem('E')).not.toHaveClass('szh-menu__item--hover');
    // C is still in the DOM but disabled and therefore not a candidate.
    utils.expectToBeDisabled(utils.queryMenuItem('C'), true);

    // Arrow keys now follow the new DOM order: D -> A -> E -> D (C is disabled
    // and unregistered from keyboard navigation).
    fireEvent.keyDown(menu, { key: 'ArrowDown' });
    await waitFor(() => utils.expectMenuItemToBeHover(utils.queryMenuItem('A'), true));
    expect(utils.queryMenuItem('A')).toHaveFocus();

    fireEvent.keyDown(menu, { key: 'ArrowDown' });
    await waitFor(() => utils.expectMenuItemToBeHover(utils.queryMenuItem('E'), true));
    expect(utils.queryMenuItem('E')).toHaveFocus();

    fireEvent.keyDown(menu, { key: 'ArrowDown' });
    await waitFor(() => utils.expectMenuItemToBeHover(target, true));
    expect(target).toHaveFocus();
  });

  test('searches backwards when there is no available entry after the focused one', async () => {
    const Phase0 = (
      <ControlledMenu
        aria-label={MENU_LABEL}
        state="open"
        anchorRef={anchorRef}
        focusRecovery="nearest"
      >
        <MenuItem key="a">A</MenuItem>
        <MenuItem key="b">B</MenuItem>
        <MenuItem key="c">C</MenuItem>
      </ControlledMenu>
    );
    const { rerender } = render(Phase0);
    await waitFor(() => utils.expectMenuToHaveFocus({ name: MENU_LABEL }));

    const menu = utils.queryMenu({ name: MENU_LABEL });
    await pressArrowDownTo(menu, 'C', 3);

    // Remove the focused last entry C; B is the nearest available earlier item.
    await rerenderWith(
      rerender,
      <ControlledMenu
        aria-label={MENU_LABEL}
        state="open"
        anchorRef={anchorRef}
        focusRecovery="nearest"
      >
        <MenuItem key="a">A</MenuItem>
        <MenuItem key="b">B</MenuItem>
      </ControlledMenu>
    );

    utils.expectMenuToBeOpen(true, { name: MENU_LABEL });
    await waitFor(() => expect(utils.queryMenuItem('B')).toHaveFocus());
    utils.expectMenuItemToBeHover(utils.queryMenuItem('B'), true);
  });

  test('stays on the menu container when no old sibling is available', async () => {
    const Phase0 = (
      <ControlledMenu
        aria-label={MENU_LABEL}
        state="open"
        anchorRef={anchorRef}
        focusRecovery="nearest"
      >
        <MenuItem key="a">A</MenuItem>
        <MenuItem key="b">B</MenuItem>
        <MenuItem key="c">C</MenuItem>
        <MenuItem key="d">D</MenuItem>
      </ControlledMenu>
    );
    const { rerender } = render(Phase0);
    await waitFor(() => utils.expectMenuToHaveFocus({ name: MENU_LABEL }));

    const menu = utils.queryMenu({ name: MENU_LABEL });
    await pressArrowDownTo(menu, 'B', 2);

    // B is removed and every other old entry is disabled in the same commit.
    await rerenderWith(
      rerender,
      <ControlledMenu
        aria-label={MENU_LABEL}
        state="open"
        anchorRef={anchorRef}
        focusRecovery="nearest"
      >
        <MenuItem key="a" disabled>
          A
        </MenuItem>
        <MenuItem key="c" disabled>
          C
        </MenuItem>
        <MenuItem key="d" disabled>
          D
        </MenuItem>
      </ControlledMenu>
    );

    utils.expectMenuToBeOpen(true, { name: MENU_LABEL });
    await waitFor(() => utils.expectMenuToHaveFocus({ name: MENU_LABEL }));
    expect(utils.queryMenuItem('A')).not.toHaveClass('szh-menu__item--hover');
  });

  test('keeps focus on a surviving entry that is merely reordered', async () => {
    const Phase0 = (
      <ControlledMenu
        aria-label={MENU_LABEL}
        state="open"
        anchorRef={anchorRef}
        focusRecovery="nearest"
      >
        <MenuItem key="a">A</MenuItem>
        <MenuItem key="b">B</MenuItem>
        <MenuItem key="c">C</MenuItem>
        <MenuItem key="d">D</MenuItem>
      </ControlledMenu>
    );
    const { rerender } = render(Phase0);
    await waitFor(() => utils.expectMenuToHaveFocus({ name: MENU_LABEL }));

    const menu = utils.queryMenu({ name: MENU_LABEL });
    const c = await pressArrowDownTo(menu, 'C', 3);

    // Only reorder: C moves before B. Nothing is removed or disabled.
    await rerenderWith(
      rerender,
      <ControlledMenu
        aria-label={MENU_LABEL}
        state="open"
        anchorRef={anchorRef}
        focusRecovery="nearest"
      >
        <MenuItem key="a">A</MenuItem>
        <MenuItem key="c">C</MenuItem>
        <MenuItem key="b">B</MenuItem>
        <MenuItem key="d">D</MenuItem>
      </ControlledMenu>
    );

    const cAfter = utils.queryMenuItem('C');
    expect(cAfter).toBe(c); // same React-keyed node identity
    utils.expectMenuItemToBeHover(cAfter, true);

    // Arrow navigation uses the new DOM order: C -> B -> D -> A.
    fireEvent.keyDown(menu, { key: 'ArrowDown' });
    await waitFor(() => utils.expectMenuItemToBeHover(utils.queryMenuItem('B'), true));
    fireEvent.keyDown(menu, { key: 'ArrowDown' });
    await waitFor(() => utils.expectMenuItemToBeHover(utils.queryMenuItem('D'), true));
    fireEvent.keyDown(menu, { key: 'ArrowDown' });
    await waitFor(() => utils.expectMenuItemToBeHover(utils.queryMenuItem('A'), true));
  });

  test('empty list then entries reappear: menu stays open and keyboard navigation works', async () => {
    const Phase0 = (
      <ControlledMenu
        aria-label={MENU_LABEL}
        state="open"
        anchorRef={anchorRef}
        focusRecovery="nearest"
      >
        <MenuItem key="a">A</MenuItem>
        <MenuItem key="b">B</MenuItem>
        <MenuItem key="c">C</MenuItem>
      </ControlledMenu>
    );
    const { rerender } = render(Phase0);
    await waitFor(() => utils.expectMenuToHaveFocus({ name: MENU_LABEL }));

    const menu = utils.queryMenu({ name: MENU_LABEL });
    await pressArrowDownTo(menu, 'B', 2);

    // Remove every entry in one commit.
    await rerenderWith(
      rerender,
      <ControlledMenu
        aria-label={MENU_LABEL}
        state="open"
        anchorRef={anchorRef}
        focusRecovery="nearest"
      />
    );
    utils.expectMenuToBeOpen(true, { name: MENU_LABEL });
    await waitFor(() => utils.expectMenuToHaveFocus({ name: MENU_LABEL }));
    expect(queryByRole('menuitem')).not.toBeInTheDocument();

    // Entries reappear (new mount); focus is still on the container and the
    // first ArrowDown reaches the first reappeared item.
    await rerenderWith(
      rerender,
      <ControlledMenu
        aria-label={MENU_LABEL}
        state="open"
        anchorRef={anchorRef}
        focusRecovery="nearest"
      >
        <MenuItem key="x">X</MenuItem>
        <MenuItem key="y">Y</MenuItem>
      </ControlledMenu>
    );
    utils.expectMenuToBeOpen(true, { name: MENU_LABEL });
    expect(utils.queryMenuItem('X')).toBeInTheDocument();

    fireEvent.keyDown(menu, { key: 'ArrowDown' });
    await waitFor(() => utils.expectMenuItemToBeHover(utils.queryMenuItem('X'), true));
    expect(utils.queryMenuItem('X')).toHaveFocus();
  });
});

describe('focusRecovery across submenu branches', () => {
  const NestedPortalMenu = ({ phase }) => (
    <ControlledMenu
      aria-label={MENU_LABEL}
      state="open"
      anchorRef={anchorRef}
      focusRecovery="nearest"
      submenuOpenDelay={60}
      submenuCloseDelay={40}
    >
      <MenuItem key="a">Root A</MenuItem>
      {phase === 'full' && (
        <SubMenu key="tools" label="Tools" portal>
          <MenuItem key="t1">Tool One</MenuItem>
          <SubMenu key="advanced" label="Advanced" portal>
            <FocusableItem>
              {({ ref }) => <input ref={ref} data-testid="deep-input" aria-label="Deep input" />}
            </FocusableItem>
            <MenuItem key="deep">Deep Item</MenuItem>
          </SubMenu>
        </SubMenu>
      )}
      <MenuItem key="b">Root B</MenuItem>
    </ControlledMenu>
  );

  test('removing a portal submenu branch with focus deep inside recovers at the parent level', async () => {
    const { rerender } = render(<NestedPortalMenu phase="full" />);
    await waitFor(() => utils.expectMenuToHaveFocus({ name: MENU_LABEL }));

    // Open the outer portal submenu and the nested portal submenu.
    fireEvent.click(utils.queryMenuItem('Tools'));
    await waitFor(() => utils.expectMenuToBeOpen(true, { name: 'Tools' }));
    fireEvent.click(utils.queryMenuItem('Advanced'));
    await waitFor(() => utils.expectMenuToBeOpen(true, { name: 'Advanced' }));

    const deepInput = screen.getByTestId('deep-input');
    await act(async () => {
      deepInput.focus();
    });
    await waitFor(() => expect(deepInput).toHaveFocus());

    // One commit removes the whole chain: Tools -> Advanced -> deep input.
    await rerenderWith(rerender, <NestedPortalMenu phase="empty" />);

    // Root menu stays open; the invalidated branch is gone.
    utils.expectMenuToBeOpen(true, { name: MENU_LABEL });
    expect(utils.queryMenu({ name: 'Tools' })).not.toBeInTheDocument();
    expect(utils.queryMenu({ name: 'Advanced' })).not.toBeInTheDocument();
    expect(screen.queryByTestId('deep-input')).not.toBeInTheDocument();

    // Root old order was [Root A, Tools, Root B]; Tools was the focused
    // branch edge, so the first available old entry after it is Root B.
    await waitFor(() => expect(utils.queryMenuItem('Root B')).toHaveFocus());
    utils.expectMenuItemToBeHover(utils.queryMenuItem('Root B'), true);
    expect(utils.queryMenuItem('Root A')).not.toHaveClass('szh-menu__item--hover');
  });

  test('disabling a portal submenu entry closes the descendant branch and recovers at the parent', async () => {
    const Tree = ({ toolsDisabled }) => (
      <ControlledMenu
        aria-label={MENU_LABEL}
        state="open"
        anchorRef={anchorRef}
        focusRecovery="nearest"
      >
        <MenuItem key="a">Root A</MenuItem>
        <SubMenu key="tools" label="Tools" portal disabled={toolsDisabled}>
          <MenuItem key="t1">Tool One</MenuItem>
          <SubMenu key="advanced" label="Advanced" portal>
            <FocusableItem>
              {({ ref }) => <input ref={ref} data-testid="deep-input" aria-label="Deep input" />}
            </FocusableItem>
          </SubMenu>
        </SubMenu>
        <MenuItem key="b">Root B</MenuItem>
      </ControlledMenu>
    );

    const { rerender } = render(<Tree toolsDisabled={false} />);
    await waitFor(() => utils.expectMenuToHaveFocus({ name: MENU_LABEL }));

    fireEvent.click(utils.queryMenuItem('Tools'));
    await waitFor(() => utils.expectMenuToBeOpen(true, { name: 'Tools' }));
    fireEvent.click(utils.queryMenuItem('Advanced'));
    await waitFor(() => utils.expectMenuToBeOpen(true, { name: 'Advanced' }));

    const deepInput = screen.getByTestId('deep-input');
    await act(async () => {
      deepInput.focus();
    });
    await waitFor(() => expect(deepInput).toHaveFocus());

    await rerenderWith(rerender, <Tree toolsDisabled />);

    utils.expectMenuToBeOpen(true, { name: MENU_LABEL });
    utils.expectToBeDisabled(utils.queryMenuItem('Tools'), true);
    // The invalidated descendant branch is closed.
    await waitFor(() => utils.expectMenuToBeOpen(false, { name: 'Advanced' }));
    await waitFor(() => utils.expectMenuToBeOpen(false, { name: 'Tools' }));
    // Recovery at the nearest surviving parent (root): Root B follows Tools.
    await waitFor(() => expect(utils.queryMenuItem('Root B')).toHaveFocus());
  });

  test('removing an intermediate submenu recovers at that submenu level', async () => {
    const Tree = ({ advanced }) => (
      <ControlledMenu
        aria-label={MENU_LABEL}
        state="open"
        anchorRef={anchorRef}
        focusRecovery="nearest"
      >
        <MenuItem key="a">Root A</MenuItem>
        <SubMenu key="tools" label="Tools" portal>
          <MenuItem key="t0">Tool Zero</MenuItem>
          {advanced && (
            <SubMenu key="advanced" label="Advanced" portal>
              <FocusableItem>
                {({ ref }) => <input ref={ref} data-testid="mid-input" aria-label="Mid input" />}
              </FocusableItem>
              <MenuItem key="deep">Deep Item</MenuItem>
            </SubMenu>
          )}
          <MenuItem key="t2">Tool Two</MenuItem>
        </SubMenu>
        <MenuItem key="b">Root B</MenuItem>
      </ControlledMenu>
    );

    const { rerender } = render(<Tree advanced />);
    await waitFor(() => utils.expectMenuToHaveFocus({ name: MENU_LABEL }));

    fireEvent.click(utils.queryMenuItem('Tools'));
    await waitFor(() => utils.expectMenuToBeOpen(true, { name: 'Tools' }));
    fireEvent.click(utils.queryMenuItem('Advanced'));
    await waitFor(() => utils.expectMenuToBeOpen(true, { name: 'Advanced' }));

    const midInput = screen.getByTestId('mid-input');
    await act(async () => {
      midInput.focus();
    });
    await waitFor(() => expect(midInput).toHaveFocus());

    // Remove the Advanced branch inside the Tools menu in one commit.
    await rerenderWith(rerender, <Tree advanced={false} />);

    utils.expectMenuToBeOpen(true, { name: MENU_LABEL });
    utils.expectMenuToBeOpen(true, { name: 'Tools' });
    expect(utils.queryMenu({ name: 'Advanced' })).not.toBeInTheDocument();

    // At the Tools level the old order was [Tool Zero, Advanced, Tool Two];
    // Advanced was the broken edge, so Tool Two is the successor.
    await waitFor(() => expect(utils.queryMenuItem('Tool Two')).toHaveFocus());
    utils.expectMenuItemToBeHover(utils.queryMenuItem('Tool Two'), true);
  });

  test('moving focus between controls inside one FocusableItem is not branch invalidation', async () => {
    render(
      <ControlledMenu
        aria-label={MENU_LABEL}
        state="open"
        anchorRef={anchorRef}
        focusRecovery="nearest"
      >
        <MenuItem key="a">A</MenuItem>
        <FocusableItem key="fi">
          {({ ref }) => (
            <>
              <input ref={ref} data-testid="fi-input-1" aria-label="Input one" />
              <button type="button" data-testid="fi-btn">
                Inner button
              </button>
            </>
          )}
        </FocusableItem>
        <MenuItem key="b">B</MenuItem>
      </ControlledMenu>
    );
    await waitFor(() => utils.expectMenuToHaveFocus({ name: MENU_LABEL }));

    const input1 = screen.getByTestId('fi-input-1');
    const innerButton = screen.getByTestId('fi-btn');
    await act(async () => {
      input1.focus();
    });
    await waitFor(() => expect(input1).toHaveFocus());

    // Move from the inner input to the inner button: the FocusableItem entry
    // stays mounted and the menu must not run recovery.
    await act(async () => {
      innerButton.focus();
    });
    expect(innerButton).toHaveFocus();
    expect(utils.queryMenuItem('A')).toBeInTheDocument();
    expect(utils.queryMenuItem('B')).toBeInTheDocument();
    utils.expectMenuToBeOpen(true, { name: MENU_LABEL });
  });
});

describe('focusRecovery guards', () => {
  test('does not move focus when focus is on an external control before the update', async () => {
    const Tree = ({ phase }) => (
      <>
        <input data-testid="external-input" aria-label="External input" />
        <ControlledMenu
          aria-label={MENU_LABEL}
          state="open"
          anchorRef={anchorRef}
          focusRecovery="nearest"
        >
          {phase === 0 ? (
            <>
              <MenuItem key="a">A</MenuItem>
              <MenuItem key="b">B</MenuItem>
              <MenuItem key="c">C</MenuItem>
            </>
          ) : (
            <>
              <MenuItem key="a">A</MenuItem>
              <MenuItem key="c" disabled>
                C
              </MenuItem>
            </>
          )}
        </ControlledMenu>
      </>
    );

    const { rerender } = render(<Tree phase={0} />);
    await waitFor(() => utils.expectMenuToHaveFocus({ name: MENU_LABEL }));
    const menu = utils.queryMenu({ name: MENU_LABEL });
    await pressArrowDownTo(menu, 'B', 2);

    // Focus moves to the external input (the controlled menu stays open).
    const externalInput = screen.getByTestId('external-input');
    await act(async () => {
      externalInput.focus();
    });
    await waitFor(() => expect(externalInput).toHaveFocus());

    await rerenderWith(rerender, <Tree phase={1} />);

    utils.expectMenuToBeOpen(true, { name: MENU_LABEL });
    expect(externalInput).toHaveFocus();
    expect(utils.queryMenuItem('A')).not.toHaveClass('szh-menu__item--hover');
  });

  test('does not steal focus when the app explicitly focuses an external control during the commit', async () => {
    const App = () => {
      const [phase, setPhase] = useState(0);
      const externalRef = useRef(null);
      return (
        <>
          <button
            type="button"
            data-testid="apply-btn"
            onClick={() => {
              setPhase(1);
              externalRef.current && externalRef.current.focus();
            }}
          >
            Apply
          </button>
          <input ref={externalRef} data-testid="app-external" />
          <ControlledMenu
            aria-label={MENU_LABEL}
            state="open"
            anchorRef={anchorRef}
            focusRecovery="nearest"
          >
            {phase === 0 ? (
              <>
                <MenuItem key="a">A</MenuItem>
                <MenuItem key="b">B</MenuItem>
              </>
            ) : (
              <MenuItem key="a">A</MenuItem>
            )}
          </ControlledMenu>
        </>
      );
    };

    render(<App />);
    await waitFor(() => utils.expectMenuToHaveFocus({ name: MENU_LABEL }));
    const menu = utils.queryMenu({ name: MENU_LABEL });
    await pressArrowDownTo(menu, 'B', 2);

    fireEvent.click(screen.getByTestId('apply-btn'));

    const appExternal = screen.getByTestId('app-external');
    await waitFor(() => expect(appExternal).toHaveFocus());
    utils.expectMenuToBeOpen(true, { name: MENU_LABEL });
    expect(utils.queryMenuItem('A')).not.toHaveClass('szh-menu__item--hover');
  });
});

describe('focusRecovery delayed actions and StrictMode', () => {
  test('clears pending delayed open actions of a removed branch; same-key remount is unaffected', async () => {
    const Tree = ({ phase }) => (
      <ControlledMenu
        aria-label={MENU_LABEL}
        state="open"
        anchorRef={anchorRef}
        focusRecovery="nearest"
        submenuOpenDelay={80}
        submenuCloseDelay={40}
      >
        <MenuItem key="a">A</MenuItem>
        {phase !== 'removed' && (
          <SubMenu key="sm" label={phase === 'readded' ? 'SM New' : 'SM'}>
            <MenuItem key="s1">SM One</MenuItem>
            <MenuItem key="s2">SM Two</MenuItem>
          </SubMenu>
        )}
        <MenuItem key="b">B</MenuItem>
      </ControlledMenu>
    );

    const { rerender } = render(<Tree phase="full" />);
    await waitFor(() => utils.expectMenuToHaveFocus({ name: MENU_LABEL }));

    // Arm the delayed open timer of the SM submenu via pointer movement.
    const smItem = utils.queryMenuItem('SM');
    fireEvent.pointerMove(smItem);
    utils.expectMenuItemToBeHover(smItem, true);

    // Remove the branch before the open delay elapses.
    await rerenderWith(rerender, <Tree phase="removed" />);
    expect(utils.queryMenuItem('SM')).not.toBeInTheDocument();

    // Wait beyond the original open delay: the stale timer must not open anything.
    await utils.delayFor(220);
    expect(utils.queryMenu({ name: 'SM' })).not.toBeInTheDocument();
    expect(utils.queryMenu({ name: 'SM New' })).not.toBeInTheDocument();
    utils.expectMenuToBeOpen(true, { name: MENU_LABEL });

    // Remount a new component under the same React key.
    await rerenderWith(rerender, <Tree phase="readded" />);
    const newSmItem = utils.queryMenuItem('SM New');
    expect(newSmItem).toBeInTheDocument();
    await utils.delayFor(220);
    // The new instance must not have inherited the old delayed action; its
    // menu is not even mounted until the submenu is opened.
    utils.expectMenuToBeInTheDocument(false, { name: 'SM New' });

    // The new submenu still works with a click and keyboard navigation.
    fireEvent.click(newSmItem);
    await waitFor(() => utils.expectMenuToBeOpen(true, { name: 'SM New' }));
    await waitFor(() => utils.expectMenuToHaveFocus({ name: 'SM New' }));
    const newSubMenu = utils.queryMenu({ name: 'SM New' });
    fireEvent.keyDown(newSubMenu, { key: 'ArrowDown' });
    await waitFor(() => utils.expectMenuItemToBeHover(utils.queryMenuItem('SM One'), true));
    fireEvent.keyDown(newSubMenu, { key: 'ArrowDown' });
    await waitFor(() => utils.expectMenuItemToBeHover(utils.queryMenuItem('SM Two'), true));
  });

  test('pending close-delay timer is cleared by recovery and cannot steal focus', async () => {
    const Tree = ({ removeTools }) => (
      <ControlledMenu
        aria-label={MENU_LABEL}
        state="open"
        anchorRef={anchorRef}
        focusRecovery="nearest"
        submenuOpenDelay={60}
        submenuCloseDelay={40}
      >
        <MenuItem key="a">Root A</MenuItem>
        {!removeTools && (
          <SubMenu key="tools" label="Tools" portal>
            <FocusableItem>
              {({ ref }) => <input ref={ref} data-testid="timer-input" aria-label="Timer input" />}
            </FocusableItem>
            <MenuItem key="t2">Tool Two</MenuItem>
          </SubMenu>
        )}
        <MenuItem key="b">Root B</MenuItem>
      </ControlledMenu>
    );

    const { rerender } = render(<Tree removeTools={false} />);
    await waitFor(() => utils.expectMenuToHaveFocus({ name: MENU_LABEL }));

    fireEvent.click(utils.queryMenuItem('Tools'));
    await waitFor(() => utils.expectMenuToBeOpen(true, { name: 'Tools' }));
    const timerInput = screen.getByTestId('timer-input');
    await act(async () => {
      timerInput.focus();
    });
    await waitFor(() => expect(timerInput).toHaveFocus());

    // Moving over Root A arms the shared close-delay timer (40ms) whose
    // callback would move hover/focus back to Root A.
    fireEvent.pointerMove(utils.queryMenuItem('Root A'));

    // Remove the invalidated Tools branch in the same window.
    await rerenderWith(rerender, <Tree removeTools />);

    utils.expectMenuToBeOpen(true, { name: MENU_LABEL });
    expect(utils.queryMenu({ name: 'Tools' })).not.toBeInTheDocument();
    await waitFor(() => expect(utils.queryMenuItem('Root B')).toHaveFocus());

    // Let the old close-delay timer (if it had survived) fire.
    await utils.delayFor(150);
    expect(utils.queryMenuItem('Root B')).toHaveFocus();
    // Root A only retains the local pointer-over class from the synthetic
    // pointer move (no pointer leave was fired); it must not hold the menu
    // hover/focus state (tabindex stays -1).
    expect(utils.queryMenuItem('Root A')).toHaveAttribute('tabindex', '-1');
    fireEvent.pointerLeave(utils.queryMenuItem('Root A'));
    expect(utils.queryMenuItem('Root A')).not.toHaveClass('szh-menu__item--hover');
  });

  test('recovery works under StrictMode controlled rerender', async () => {
    const Tree = ({ phase }) => (
      <ControlledMenu
        aria-label={MENU_LABEL}
        state="open"
        anchorRef={anchorRef}
        focusRecovery="nearest"
      >
        {phase === 0 ? (
          <>
            <MenuItem key="a">A</MenuItem>
            <MenuItem key="b">B</MenuItem>
            <MenuItem key="c">C</MenuItem>
            <MenuItem key="d">D</MenuItem>
          </>
        ) : (
          <>
            <MenuItem key="d">D</MenuItem>
            <MenuItem key="a">A</MenuItem>
            <MenuItem key="e">E</MenuItem>
            <MenuItem key="c" disabled>
              C
            </MenuItem>
          </>
        )}
      </ControlledMenu>
    );

    const { rerender } = libRender(
      <StrictMode>
        <Tree phase={0} />
      </StrictMode>
    );
    await waitFor(() => utils.expectMenuToHaveFocus({ name: MENU_LABEL }));
    const menu = utils.queryMenu({ name: MENU_LABEL });
    await pressArrowDownTo(menu, 'B', 2);

    await act(async () => {
      rerender(
        <StrictMode>
          <Tree phase={1} />
        </StrictMode>
      );
    });

    utils.expectMenuToBeOpen(true, { name: MENU_LABEL });
    await waitFor(() => expect(utils.queryMenuItem('D')).toHaveFocus());
    utils.expectMenuItemToBeHover(utils.queryMenuItem('D'), true);
    expect(utils.queryMenuItem('E')).not.toHaveFocus();
  });
});

describe('focusRecovery opt-in on Menu and default behaviour preserved', () => {
  test('Menu accepts focusRecovery and recovers after a controlled list update', async () => {
    const getMenu = (phase) => (
      <Menu
        aria-label={MENU_LABEL}
        menuButton={<MenuButton>Permission Menu</MenuButton>}
        focusRecovery="nearest"
      >
        {phase === 0 ? (
          <>
            <MenuItem key="a">A</MenuItem>
            <MenuItem key="b">B</MenuItem>
            <MenuItem key="c">C</MenuItem>
          </>
        ) : (
          <>
            <MenuItem key="a">A</MenuItem>
            <MenuItem key="c" disabled>
              C
            </MenuItem>
          </>
        )}
      </Menu>
    );

    const { rerender } = render(getMenu(0));
    utils.clickMenuButton({ name: 'Permission Menu', keyboard: true });
    await waitFor(() => utils.expectMenuItemToBeHover(utils.queryMenuItem('A'), true));

    // Keyboard open already focuses the first item A; one ArrowDown reaches B.
    const menu = utils.queryMenu({ name: MENU_LABEL });
    await pressArrowDownTo(menu, 'B', 1);

    // Rerender the same Menu instance with the permission update (remove B,
    // disable C); the Menu's internal open state is preserved.
    await rerenderWith(rerender, getMenu(1));

    utils.expectMenuToBeOpen(true, { name: MENU_LABEL });
    // Old order [A, B, C]: B removed; the next old entry C is disabled, so
    // recovery searches backwards and lands on A.
    await waitFor(() => expect(utils.queryMenuItem('A')).toHaveFocus());
    utils.expectMenuItemToBeHover(utils.queryMenuItem('A'), true);
    expect(utils.queryMenuItem('C')).toHaveAttribute('aria-disabled', 'true');
  });

  test('without focusRecovery the original fallback to the menu container is kept', async () => {
    const Tree = ({ showB }) => (
      <ControlledMenu aria-label={MENU_LABEL} state="open" anchorRef={anchorRef}>
        <MenuItem key="a">A</MenuItem>
        {showB && <MenuItem key="b">B</MenuItem>}
        <MenuItem key="c">C</MenuItem>
      </ControlledMenu>
    );

    const { rerender } = render(<Tree showB />);
    await waitFor(() => utils.expectMenuToHaveFocus({ name: MENU_LABEL }));
    const menu = utils.queryMenu({ name: MENU_LABEL });
    await pressArrowDownTo(menu, 'B', 2);
    expect(utils.queryMenuItem('B')).toHaveFocus();

    await rerenderWith(rerender, <Tree showB={false} />);

    // Original behaviour: the focused item unregisters and focus returns to
    // the menu container (no nearest-item recovery).
    await waitFor(() => utils.expectMenuToHaveFocus({ name: MENU_LABEL }));
    expect(utils.queryMenuItem('A')).not.toHaveClass('szh-menu__item--hover');
  });

  test('keyboard and pointer interaction keep working with focusRecovery enabled', async () => {
    render(
      <Menu
        aria-label={MENU_LABEL}
        menuButton={<MenuButton>Menu</MenuButton>}
        focusRecovery="nearest"
      >
        <MenuItem>One</MenuItem>
        <SubMenu label="Submenu">
          <MenuItem>Sub One</MenuItem>
          <MenuItem>Sub Two</MenuItem>
        </SubMenu>
        <MenuItem>Two</MenuItem>
      </Menu>
    );

    utils.clickMenuButton();
    await waitFor(() => utils.expectMenuToHaveFocus());

    const menu = utils.queryMenu();
    fireEvent.keyDown(menu, { key: 'ArrowDown' });
    await waitFor(() => utils.expectMenuItemToBeHover(utils.queryMenuItem('One'), true));
    fireEvent.keyDown(menu, { key: 'ArrowDown' });
    await waitFor(() => utils.expectMenuItemToBeHover(utils.queryMenuItem('Submenu'), true));

    // Open the submenu with the keyboard and navigate inside it.
    fireEvent.keyDown(utils.queryMenuItem('Submenu'), { key: 'ArrowRight' });
    await waitFor(() => utils.expectMenuToBeOpen(true, { name: 'Submenu' }));
    await waitFor(() => utils.expectMenuItemToBeHover(utils.queryMenuItem('Sub One'), true));
    fireEvent.keyDown(utils.queryMenu({ name: 'Submenu' }), { key: 'ArrowDown' });
    await waitFor(() => utils.expectMenuItemToBeHover(utils.queryMenuItem('Sub Two'), true));

    // Pointer hover still updates hover/focus.
    fireEvent.pointerMove(utils.queryMenuItem('Two'));
    await waitFor(() => utils.expectMenuItemToBeHover(utils.queryMenuItem('Two'), true));

    // Clicking an item closes the menu as usual.
    fireEvent.click(utils.queryMenuItem('Two'));
    utils.expectMenuToBeOpen(false);
  });
});
