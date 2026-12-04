import React from 'react';
import PropTypes from 'prop-types';
import {Collapse} from './Collapse';


const DEFAULT_THEME = Collapse.defaultProps.theme;


// Declarative marker. CollapseGroup reads itemKey and the Collapse props
// (theme/checkTimeout/onWork/onRest/children) from the children elements and
// renders only the single slot it is currently handshaking. The component
// itself renders nothing; its props are consumed by the parent group.
export function CollapseGroupItem() {
  return null;
}

// The descriptor's props are read by CollapseGroup from the element props,
// not by the marker itself, so the unused-prop-types / default-props checks
// do not apply here.
/* eslint-disable react/no-unused-prop-types, react/require-default-props */
CollapseGroupItem.propTypes = {
  itemKey: PropTypes.oneOfType([PropTypes.string, PropTypes.number]).isRequired,
  theme: PropTypes.shape({
    collapse: PropTypes.string,
    content: PropTypes.string
  }),
  checkTimeout: PropTypes.number,
  onWork: PropTypes.func,
  onRest: PropTypes.func,
  children: PropTypes.node
};
/* eslint-enable react/no-unused-prop-types, react/require-default-props */


const resolveTargetKey = (activeKey, itemMap) => {
  if (activeKey === null || activeKey === undefined) {
    return null;
  }
  return itemMap.has(activeKey) ? activeKey : null;
};


const buildItemMap = children => {
  const itemMap = new Map();

  React.Children.forEach(children, child => {
    if (!React.isValidElement(child) || child.type !== CollapseGroupItem) {
      return;
    }

    const {itemKey} = child.props;
    if (itemKey === null || itemKey === undefined) {
      return;
    }

    // itemKey has to be unique within a group. Last declaration wins if a
    // consumer accidentally duplicates keys, matching React's own key model.
    itemMap.set(itemKey, child.props);
  });

  return itemMap;
};


let slotInstanceSeq = 0;


const createSlot = (itemKey, enterFromZero) => {
  slotInstanceSeq = slotInstanceSeq + 1;
  return {
    instanceId: slotInstanceSeq,
    itemKey,
    opened: true,
    // First mount of the initial active item renders straight at `auto`.
    // Every slot mounted after a handoff starts at height 0 and expands.
    enterFromZero
  };
};


// Pure transition of the single mounted slot. The group never mounts two
// item subtrees at once: there is exactly one Collapse slot and its React
// key is the slot instance id, so swapping the slot unmounts the old panel
// before/while mounting the new one in the same commit.
const deriveSlot = (slot, props, itemMap) => {
  const {activeKey} = props;
  const targetKey = resolveTargetKey(activeKey, itemMap);

  if (!slot) {
    return targetKey === null ? null : createSlot(targetKey, true);
  }

  if (!itemMap.has(slot.itemKey)) {
    // The item that currently owns the slot was removed from the group.
    // Its content is unmounted immediately; the latest activeKey then picks
    // an item that still exists (or the group stays empty).
    return targetKey === null ? null : createSlot(targetKey, true);
  }

  if (targetKey === slot.itemKey) {
    // The desired panel is the one already mounted. If it was closing
    // (activeKey briefly moved away and came back), flip it back to open so
    // Collapse reverses the transition from the current visible height and
    // the mounted subtree (inputs, component state) stays intact.
    return slot.opened ? slot : {...slot, opened: true};
  }

  // A different item (or no item) is requested. Keep the current slot mounted
  // but close it; the actual handoff happens only from its real onRest with
  // isFullyClosed, see handleSlotRest.
  return slot.opened ? {...slot, opened: false} : slot;
};


export class CollapseGroup extends React.Component {
  static propTypes = {
    activeKey: PropTypes.oneOfType([PropTypes.string, PropTypes.number]),
    theme: PropTypes.shape({
      collapse: PropTypes.string,
      content: PropTypes.string
    }),
    checkTimeout: PropTypes.number,
    onWork: PropTypes.func,
    onRest: PropTypes.func,
    children: PropTypes.node.isRequired
  };


  static defaultProps = {
    activeKey: null,
    theme: DEFAULT_THEME,
    checkTimeout: Collapse.defaultProps.checkTimeout,
    onWork: undefined,
    onRest: undefined
  };


  static getDerivedStateFromProps(props, state) {
    const itemMap = buildItemMap(props.children);
    const slot = deriveSlot(state.slot, props, itemMap);
    return slot === state.slot ? null : {slot};
  }


  constructor(props) {
    super(props);
    this.unmounted = false;
    this.itemMap = buildItemMap(props.children);
    // Slot instance tokens whose closed-rest handoff has already been
    // initiated. Upstream Collapse can repeat a closed sample after a
    // re-render; the handoff itself must be idempotent per slot generation.
    this.swappedTokens = new Set();

    const initialKey = resolveTargetKey(props.activeKey, this.itemMap);
    this.state = {
      slot: initialKey === null ? null : createSlot(initialKey, false)
    };
  }


  componentWillUnmount() {
    // The group itself owns no timers, but make any in-flight slot callback
    // a no-op once the group (and its slot Collapse) is gone.
    this.unmounted = true;
  }


  emitUserCallback = (itemKey, callbackName, payload) => {
    const itemProps = this.itemMap.get(itemKey);
    const itemCallback = itemProps ? itemProps[callbackName] : undefined;
    const {[callbackName]: groupCallback} = this.props;

    // Both callbacks receive the real notification from the one Collapse
    // currently occupying the slot; the group's internal listener never
    // replaces the user's callbacks.
    if (typeof itemCallback === 'function') {
      itemCallback(payload);
    }
    if (typeof groupCallback === 'function') {
      groupCallback(payload);
    }
  };


  handleSlotWork = (token, payload) => {
    if (this.unmounted) {
      return;
    }
    const {slot} = this.state;
    if (!slot || slot.instanceId !== token) {
      // Notification from a previous slot instance (e.g. same itemKey removed
      // and re-added): it must not touch the current generation.
      return;
    }
    this.emitUserCallback(slot.itemKey, 'onWork', payload);
  };


  handleSlotRest = (token, payload) => {
    if (this.unmounted) {
      return;
    }
    const {slot} = this.state;
    if (!slot || slot.instanceId !== token) {
      // Stale rest from an unmounted/replaced slot instance. The old
      // instance's close notification can never advance the new one.
      return;
    }

    this.emitUserCallback(slot.itemKey, 'onRest', payload);

    if (!payload || payload.isFullyClosed !== true || payload.isOpened !== false) {
      // Open-settled rest (or any other sample) does not advance the handoff.
      return;
    }

    const {activeKey, children} = this.props;
    const itemMap = buildItemMap(children);
    const targetKey = resolveTargetKey(activeKey, itemMap);

    if (targetKey === slot.itemKey) {
      // The same key is active again. getDerivedStateFromProps already
      // reversed the slot to opened; nothing to remount.
      if (!slot.opened) {
        this.setState({slot: {...slot, opened: true}});
      }
      return;
    }

    // The old panel has genuinely measured its way to height 0 and Collapse
    // has finalized the closed state. Only now unmount it and mount the
    // latest requested item (or stay empty). The new slot starts at 0 height
    // and expands on its own real measurements.
    //
    // Guard against a repeated closed sample for the same slot instance
    // (upstream Collapse may re-report after a re-render, and user callbacks
    // may trigger re-renders): the handoff for this token runs once.
    if (this.swappedTokens.has(token)) {
      return;
    }
    this.swappedTokens.add(token);

    this.setState({
      slot: targetKey === null ? null : createSlot(targetKey, true)
    });
  };


  render() {
    const {theme: groupTheme, checkTimeout: groupCheckTimeout, children} = this.props;
    this.itemMap = buildItemMap(children);

    const {slot} = this.state;
    if (!slot) {
      return null;
    }

    const itemProps = this.itemMap.get(slot.itemKey);
    if (!itemProps) {
      // Defensive: getDerivedStateFromProps drops slots whose item is gone.
      return null;
    }

    const theme = itemProps.theme || groupTheme;
    const checkTimeout = itemProps.checkTimeout !== undefined
      ? itemProps.checkTimeout
      : groupCheckTimeout;

    const collapseProps = {
      key: slot.instanceId,
      theme,
      checkTimeout,
      isOpened: slot.opened,
      onWork: payload => this.handleSlotWork(slot.instanceId, payload),
      onRest: payload => this.handleSlotRest(slot.instanceId, payload)
    };

    if (slot.enterFromZero) {
      collapseProps.initialStyle = {height: '0px', overflow: 'hidden'};
    }

    return (
      <Collapse {...collapseProps}>
        {itemProps.children}
      </Collapse>
    );
  }
}
