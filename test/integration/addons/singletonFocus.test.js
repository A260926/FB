import {fireEvent} from '@testing-library/dom';
import {h} from '../../utils';

import createSingleton from '../../../src/addons/createSingleton';
import tippy from '../../../src';
import {getChildren} from '../../../src/template';

const flushMicrotask = () => Promise.resolve();

function createEditableContent(index) {
  const el = document.createElement('div');
  el.className = `content-${index}`;

  const inputA = document.createElement('input');
  inputA.className = `input-a-${index}`;
  const inputB = document.createElement('input');
  inputB.className = `input-b-${index}`;

  el.appendChild(inputA);
  el.appendChild(inputB);

  return {el, inputA, inputB};
}

function setup(options = {}) {
  const refs = [h(), h(), h()];
  const aliasForFirst = h();
  const aliasForSecond = h();

  const contents = [0, 1, 2].map((index) => createEditableContent(index));

  const instances = refs.map((ref, index) =>
    tippy(ref, {
      content: contents[index].el,
      triggerTarget:
        index === 0
          ? [refs[0], aliasForFirst]
          : index === 1
          ? [refs[1], aliasForSecond]
          : undefined,
    })
  );

  const singleton = createSingleton(instances, {
    interactive: true,
    retainFocus: options.retainFocus !== false,
    delay: options.delay === undefined ? [0, 100] : options.delay,
    ...(options.onHide ? {onHide: options.onHide} : {}),
    ...(options.aria ? {aria: options.aria} : {}),
  });

  return {
    refs,
    aliasForFirst,
    aliasForSecond,
    instances,
    singleton,
    contents,
  };
}

let singletons = [];
let instances = [];

afterEach(() => {
  singletons.forEach((singleton) => {
    if (!singleton.state.isDestroyed) {
      singleton.destroy(false);
    }
  });
  instances.forEach((instance) => {
    if (!instance.state.isDestroyed) {
      instance.destroy();
    }
  });
  singletons = [];
  instances = [];
});

function track(created) {
  singletons.push(created.singleton);
  instances = instances.concat(created.instances);
  return created;
}

// Focuses an element inside the popper so the singleton becomes occupied.
async function occupy(input) {
  input.focus();
  fireEvent.focusIn(input);
  await flushMicrotask();
}

describe('retainFocus: occupation', () => {
  it('defers mouseenter, focus and click from other entries without replacing the content', async () => {
    const {refs, singleton, contents} = track(setup());

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    await occupy(contents[0].inputA);

    expect(singleton.state.isVisible).toBe(true);
    expect(singleton.props.content).toBe(contents[0].el);

    contents[0].inputA.value = 'draft';
    fireEvent.input(contents[0].inputA);

    fireEvent.mouseEnter(refs[1]);
    fireEvent.focus(refs[2]);
    fireEvent.click(refs[1]);

    expect(singleton.props.content).toBe(contents[0].el);
    expect(
      getChildren(singleton.popper).content.contains(contents[0].inputA)
    ).toBe(true);
    expect(contents[0].inputA.value).toBe('draft');
    expect(document.activeElement).toBe(contents[0].inputA);
  });

  it('does not hide when the pointer leaves or when pressing outside while occupied', async () => {
    const {refs, singleton, contents} = track(setup());

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    await occupy(contents[0].inputA);

    fireEvent.mouseLeave(refs[0]);
    jest.advanceTimersByTime(500);

    expect(singleton.state.isVisible).toBe(true);

    fireEvent.mouseDown(document.body);
    jest.runAllTimers();

    expect(singleton.state.isVisible).toBe(true);
  });

  it('keeps the occupation when focus moves between the popper inputs', async () => {
    const {refs, singleton, contents} = track(setup());

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    await occupy(contents[0].inputA);

    fireEvent.focusOut(contents[0].inputA);
    contents[0].inputB.focus();
    fireEvent.focusIn(contents[0].inputB);
    await flushMicrotask();

    expect(document.activeElement).toBe(contents[0].inputB);
    expect(singleton.props.content).toBe(contents[0].el);
    expect(singleton.state.isVisible).toBe(true);
  });

  it('cancels a pending delayed hide when focus enters the popper before the timer fires', async () => {
    const {refs, singleton, contents} = track(setup({delay: [0, 100]}));

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();

    // The pointer leaves and schedules the interactive hide, but the user tabs
    // into the input before the 100ms timer fires.
    fireEvent.mouseLeave(refs[0]);
    contents[0].inputA.focus();
    fireEvent.focusIn(contents[0].inputA);

    jest.advanceTimersByTime(500);

    expect(singleton.state.isVisible).toBe(true);
    expect(document.activeElement).toBe(contents[0].inputA);
  });

  it('retains the occupation when focus leaves and re-enters the popper within the same microtask checkpoint', async () => {
    const {refs, singleton, contents} = track(setup());

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    await occupy(contents[0].inputA);

    // A pending request exists, but focus coming back in the same round must
    // win over it.
    fireEvent.mouseEnter(refs[1]);

    fireEvent.focusOut(contents[0].inputA);
    contents[0].inputB.focus();
    fireEvent.focusIn(contents[0].inputB);

    await flushMicrotask();

    expect(singleton.props.content).toBe(contents[0].el);
    expect(document.activeElement).toBe(contents[0].inputB);
  });
});

describe('retainFocus: pending switch requests', () => {
  it('remembers only the last valid request and applies it on focus loss with fresh props', async () => {
    const {refs, instances, singleton, contents} = track(setup());

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    await occupy(contents[0].inputA);

    singleton.show(instances[1]);
    singleton.show(instances[2]);

    // Update the requested source after the request was recorded: no stale
    // content snapshot may be carried over.
    instances[2].setProps({content: 'fresh-content'});

    contents[0].inputA.blur();
    fireEvent.focusOut(contents[0].inputA);
    await flushMicrotask();

    expect(singleton.props.content).toBe('fresh-content');
    expect(singleton.state.isVisible).toBe(true);
    // Focus must not be stolen back from the page's current control.
    expect(document.activeElement).toBe(document.body);
  });

  it('showNext/showPrevious compute adjacency from the latest member array and wrap around', async () => {
    const first = track(setup());

    // The last member is on display: showNext wraps back to the first member.
    fireEvent.mouseEnter(first.refs[2]);
    jest.runAllTimers();
    await occupy(first.contents[2].inputA);

    first.singleton.showNext();

    first.contents[2].inputA.blur();
    fireEvent.focusOut(first.contents[2].inputA);
    await flushMicrotask();

    expect(first.singleton.props.content).toBe(first.contents[0].el);

    const second = track(setup());

    // The first member is on display: showPrevious wraps to the last member.
    fireEvent.mouseEnter(second.refs[0]);
    jest.runAllTimers();
    await occupy(second.contents[0].inputA);

    second.singleton.showPrevious();

    second.contents[0].inputA.blur();
    fireEvent.focusOut(second.contents[0].inputA);
    await flushMicrotask();

    expect(second.singleton.props.content).toBe(second.contents[2].el);
  });

  it('showNext uses the member position after reordering rather than the original one', async () => {
    const {refs, instances, singleton, contents} = track(setup());

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    await occupy(contents[0].inputA);

    // Member 1 moves to the end: the neighbor of member 0 is now member 2.
    singleton.setInstances([instances[0], instances[2], instances[1]]);

    singleton.showNext();

    contents[0].inputA.blur();
    fireEvent.focusOut(contents[0].inputA);
    await flushMicrotask();

    expect(singleton.props.content).toBe(contents[2].el);
  });

  it('numeric show() resolves the source at call time and keeps it across reordering', async () => {
    const {refs, instances, singleton, contents} = track(setup());

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    await occupy(contents[0].inputA);

    singleton.show(1);

    singleton.setInstances([instances[2], instances[1], instances[0]]);

    contents[0].inputA.blur();
    fireEvent.focusOut(contents[0].inputA);
    await flushMicrotask();

    // Still the instance that lived at index 1 at call time, not the member now
    // occupying that array position.
    expect(singleton.props.content).toBe(contents[1].el);
  });

  it('uses the last actual trigger element for programmatic requests and drops detached ones', async () => {
    const {refs, aliasForSecond, instances, singleton, contents} = track(
      setup()
    );

    // Member 1 is triggered through its alias first.
    fireEvent.mouseEnter(aliasForSecond);
    expect(singleton.props.content).toBe(contents[1].el);
    fireEvent.mouseLeave(aliasForSecond);
    jest.runAllTimers();

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    await occupy(contents[0].inputA);

    singleton.show(instances[1]);

    aliasForSecond.parentNode.removeChild(aliasForSecond);

    contents[0].inputA.blur();
    fireEvent.focusOut(contents[0].inputA);
    await flushMicrotask();

    // Request dropped: its trigger element is disconnected. The popper keeps
    // the current source.
    expect(singleton.props.content).toBe(contents[0].el);
  });

  it('falls back to the first triggerTarget for a source that was never triggered', async () => {
    const refs = [h(), h()];
    const alias = h();
    const instances = [
      tippy(refs[0]),
      tippy(refs[1], {triggerTarget: [refs[1], alias]}),
    ];
    const singleton = createSingleton(instances, {
      retainFocus: true,
      interactive: true,
      appendTo: document.body,
    });
    track({
      refs,
      instances,
      singleton,
      aliasForFirst: null,
      aliasForSecond: alias,
      contents: [],
    });

    // Member 1 has never been triggered: a programmatic show resolves to its
    // first trigger target and makes it the current source.
    singleton.show(instances[1]);

    expect(singleton.state.isVisible).toBe(true);
    expect(refs[1].getAttribute('aria-expanded')).toBe('true');
    expect(alias.getAttribute('aria-expanded')).toBe('false');
  });

  it('drops a request when the trigger element no longer belongs to the source', async () => {
    const {refs, instances, singleton, contents} = track(setup());

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    await occupy(contents[0].inputA);

    singleton.show(instances[1]);

    const replacement = h();
    instances[1].setProps({triggerTarget: replacement});

    contents[0].inputA.blur();
    fireEvent.focusOut(contents[0].inputA);
    await flushMicrotask();

    expect(singleton.props.content).toBe(contents[0].el);
  });

  it('releasing without a pending request keeps the current source and restores normal rules', async () => {
    const {refs, singleton, contents} = track(setup());

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    await occupy(contents[0].inputA);

    contents[0].inputA.blur();
    fireEvent.focusOut(contents[0].inputA);
    await flushMicrotask();

    expect(singleton.props.content).toBe(contents[0].el);
    expect(singleton.state.isVisible).toBe(true);

    // Normal switching works again afterwards.
    fireEvent.mouseEnter(refs[1]);
    expect(singleton.props.content).toBe(contents[1].el);
  });
});

describe('retainFocus: setInstances()', () => {
  it('reordering while the current source stays keeps the input nodes, typed value and focus', async () => {
    const {refs, instances, singleton, contents} = track(setup());

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    await occupy(contents[0].inputA);

    contents[0].inputA.value = 'keep-me';
    fireEvent.input(contents[0].inputA);

    singleton.setInstances([instances[2], instances[0], instances[1]]);

    expect(singleton.state.isVisible).toBe(true);
    expect(singleton.props.content).toBe(contents[0].el);
    expect(
      getChildren(singleton.popper).content.contains(contents[0].inputA)
    ).toBe(true);
    expect(contents[0].inputA.value).toBe('keep-me');
    expect(document.activeElement).toBe(contents[0].inputA);
  });

  it('drops a pending request when its member is removed instead of taking the new member at the same position', async () => {
    const {refs, instances, singleton, contents} = track(setup());

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    await occupy(contents[0].inputA);

    singleton.show(instances[1]);

    singleton.setInstances([instances[0], instances[2]]);

    contents[0].inputA.blur();
    fireEvent.focusOut(contents[0].inputA);
    await flushMicrotask();

    expect(singleton.props.content).toBe(contents[0].el);
  });

  it('force-ends the shared display when the current source is removed even if onHide rejects', async () => {
    const {refs, instances, singleton, contents} = track(
      setup({onHide: () => false})
    );

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    await occupy(contents[0].inputA);

    singleton.setInstances([instances[1], instances[2]]);

    expect(singleton.state.isVisible).toBe(false);
  });

  it('restores the enabled state and wrapped methods of removed members, which can trigger independently again', () => {
    const {refs, instances, singleton} = track(setup());

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();

    singleton.setInstances([instances[1], instances[2]]);

    expect(instances[0].state.isEnabled).toBe(true);

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();

    expect(instances[0].state.isVisible).toBe(true);
    expect(singleton.state.isVisible).toBe(false);
  });

  it('restores the natural enabled state of members added and removed through setInstances', () => {
    const created = track(setup());
    const {instances, singleton} = created;

    const addedRef = h();
    const addedInstance = tippy(addedRef);
    instances.push(addedInstance);

    singleton.setInstances([
      instances[0],
      instances[1],
      instances[2],
      addedInstance,
    ]);

    expect(addedInstance.state.isEnabled).toBe(false);

    singleton.setInstances([instances[0], instances[1], instances[2]]);

    // The added member was enabled before the takeover and must be enabled
    // again after leaving, rather than memorizing the disabled state.
    expect(addedInstance.state.isEnabled).toBe(true);

    fireEvent.mouseEnter(addedRef);
    jest.runAllTimers();

    expect(addedInstance.state.isVisible).toBe(true);
  });

  it('restores an originally disabled member to disabled when the singleton is destroyed', () => {
    const refs = [h(), h()];
    const instances = tippy(refs);

    instances[1].disable();

    const singleton = createSingleton(instances, {retainFocus: true});
    track({
      refs,
      instances,
      singleton,
      aliasForFirst: null,
      aliasForSecond: null,
      contents: [],
    });

    expect(instances[0].state.isEnabled).toBe(false);
    expect(instances[1].state.isEnabled).toBe(false);

    singleton.destroy(false);

    expect(instances[0].state.isEnabled).toBe(true);
    expect(instances[1].state.isEnabled).toBe(false);
  });
});

describe('retainFocus: destroy', () => {
  it('force-ends the display when the displayed member is destroyed even if onHide rejects', async () => {
    const {refs, instances, singleton, contents} = track(
      setup({onHide: () => false})
    );

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    await occupy(contents[0].inputA);

    instances[0].destroy();

    expect(singleton.state.isVisible).toBe(false);
    expect(instances[0].state.isDestroyed).toBe(true);
  });

  it('stale focus microtasks and hide timers cannot switch, hide or revive the display after destroy', async () => {
    const {refs, instances, singleton, contents} = track(setup());

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    await occupy(contents[0].inputA);

    singleton.show(instances[1]);

    fireEvent.focusOut(contents[0].inputA);
    fireEvent.mouseLeave(refs[0]);

    singleton.destroy(false);

    await flushMicrotask();
    expect(() => jest.runAllTimers()).not.toThrow();

    expect(singleton.state.isDestroyed).toBe(true);
    expect(singleton.state.isVisible).toBe(false);
  });

  it('released instances still trigger once after the singleton is destroyed, and a new singleton can take over', () => {
    const created = track(setup());
    const {refs, instances, singleton} = created;

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    expect(singleton.state.isVisible).toBe(true);

    singleton.destroy(false);

    expect(instances[0].state.isEnabled).toBe(true);

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();

    expect(instances[0].state.isVisible).toBe(true);

    const nextSingleton = createSingleton(instances, {retainFocus: true});
    singletons.push(nextSingleton);

    fireEvent.mouseEnter(refs[1]);
    jest.runAllTimers();

    expect(nextSingleton.state.isVisible).toBe(true);
  });
});

describe('retainFocus: explicit hide()', () => {
  it('keeps the occupation and pending request when onHide rejects, and applies the last request once focus leaves later', async () => {
    const {refs, instances, singleton, contents} = track(
      setup({onHide: () => false})
    );

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    await occupy(contents[0].inputA);

    singleton.show(instances[2]);
    singleton.hide();

    expect(singleton.state.isVisible).toBe(true);

    // Still occupied: further requests are deferred rather than applied.
    fireEvent.mouseEnter(refs[1]);
    expect(singleton.props.content).toBe(contents[0].el);

    contents[0].inputA.blur();
    fireEvent.focusOut(contents[0].inputA);
    await flushMicrotask();

    // The mouseenter on member 1 overwrote the earlier programmatic request.
    expect(singleton.props.content).toBe(contents[1].el);
  });

  it('clears the occupation and pending request only after a successful hide', async () => {
    const {refs, instances, singleton, contents} = track(setup());

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    await occupy(contents[0].inputA);

    singleton.show(instances[2]);
    singleton.hide();

    expect(singleton.state.isVisible).toBe(false);

    fireEvent.mouseEnter(refs[1]);
    jest.runAllTimers();

    expect(singleton.props.content).toBe(contents[1].el);
  });
});

describe('retainFocus: ARIA ownership', () => {
  it('marks only the actual trigger element as expanded', () => {
    const {refs, aliasForFirst, singleton} = track(setup());

    fireEvent.mouseEnter(aliasForFirst);
    jest.runAllTimers();

    expect(aliasForFirst.getAttribute('aria-expanded')).toBe('true');
    expect(refs[0].getAttribute('aria-expanded')).toBe('false');
    expect(refs[1].getAttribute('aria-expanded')).toBe('false');
    expect(refs[2].getAttribute('aria-expanded')).toBe('false');

    fireEvent.mouseEnter(refs[1]);

    expect(aliasForFirst.getAttribute('aria-expanded')).toBe('false');
    expect(refs[1].getAttribute('aria-expanded')).toBe('true');
  });

  it('associates explicit aria.content only with the current actual trigger', () => {
    const {aliasForFirst, singleton} = track(
      setup({aria: {content: 'labelledby'}})
    );

    const id = singleton.popper.id;

    fireEvent.mouseEnter(aliasForFirst);
    jest.runAllTimers();

    expect(aliasForFirst.getAttribute('aria-labelledby')).toBe(id);
    expect(singleton.props.aria.content).toBe(null);

    singleton.hide();
    jest.runAllTimers();

    expect(aliasForFirst.getAttribute('aria-labelledby')).toBe(null);
  });

  it('does not manage aria-expanded when aria.expanded is explicitly disabled', () => {
    const {refs, aliasForFirst, singleton} = track(
      setup({aria: {expanded: false}})
    );

    fireEvent.mouseEnter(aliasForFirst);
    jest.runAllTimers();

    expect(aliasForFirst.hasAttribute('aria-expanded')).toBe(false);
    expect(refs[0].hasAttribute('aria-expanded')).toBe(false);
  });

  it('restores the built-in ARIA behavior when retainFocus is turned off', () => {
    const {refs, singleton} = track(setup({aria: {content: 'labelledby'}}));

    singleton.setProps({retainFocus: false});

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();

    // Built-in behavior associates every trigger target with the popper.
    expect(refs[0].getAttribute('aria-labelledby')).toBe(singleton.popper.id);
  });
});

describe('retainFocus disabled', () => {
  it('keeps the original immediate switching behavior when the option is off', () => {
    const {refs, singleton, contents} = track(setup({retainFocus: false}));

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();

    contents[0].inputA.focus();
    fireEvent.focusIn(contents[0].inputA);

    fireEvent.mouseEnter(refs[1]);

    expect(singleton.props.content).toBe(contents[1].el);
  });

  it('can be toggled at runtime through setProps', async () => {
    const {refs, singleton, contents} = track(setup({retainFocus: false}));

    singleton.setProps({retainFocus: true});

    fireEvent.mouseEnter(refs[0]);
    jest.runAllTimers();
    await occupy(contents[0].inputA);

    fireEvent.mouseEnter(refs[1]);
    expect(singleton.props.content).toBe(contents[0].el);

    singleton.setProps({retainFocus: false});
    fireEvent.mouseEnter(refs[1]);
    expect(singleton.props.content).toBe(contents[1].el);
  });
});
