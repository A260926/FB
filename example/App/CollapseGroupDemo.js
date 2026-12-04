/* eslint-disable react/prop-types, react/destructuring-assignment, react/require-default-props, react/no-unused-prop-types, max-len, no-underscore-dangle, operator-assignment, operator-linebreak, lines-between-class-members, no-nested-ternary, class-methods-use-this */
import React from 'react';
import {CollapseGroup, CollapseGroupItem} from '../../src/CollapseGroup';


const GROUP_THEME = {collapse: 'GroupDemo--collapse', content: 'GroupDemo--content'};
const INNER_THEME = {collapse: 'InnerGroup--collapse', content: 'InnerGroup--content'};
const PANEL_KEYS = ['A', 'B', 'C'];


// Heavy, stateful panel: real mount/unmount counting plus a text field whose
// state must survive a close-and-reopen of the same item.
class HeavyPanel extends React.Component {
  constructor(props) {
    super(props);
    this.instanceId = `inst-${props.itemKey}-${Math.random().toString(36).slice(2, 8)}`;
    this.state = {text: ''};
  }

  componentDidMount() {
    if (this.props.onMount) {
      this.props.onMount(this.props.itemKey);
    }
  }

  componentWillUnmount() {
    if (this.props.onUnmount) {
      this.props.onUnmount(this.props.itemKey);
    }
  }

  handleChange = event => {
    this.setState({text: event.target.value});
    if (this.props.onTextChange) {
      this.props.onTextChange(this.props.itemKey, event.target.value);
    }
  };

  render() {
    const {itemKey, tone} = this.props;
    return (
      <div
        className={`GroupDemo--panel GroupDemo--panel-${itemKey.toLowerCase()}`}
        data-group-panel={itemKey}
        data-instance-id={this.instanceId}>
        <div className="GroupDemo--panel-head">
          <strong>Panel {itemKey}</strong>
          <span className="GroupDemo--instance">{this.instanceId}</span>
        </div>
        <p>
          This is intentionally heavy settings content. The group only mounts the
          active item; while one panel is closing its subtree stays alive so its
          input state and component instances are preserved, and the next panel
          is mounted only after the old one has measured its way to height 0.
        </p>
        <label className="GroupDemo--field">
          <span>Persistent note in {itemKey}:</span>
          <input
            className="input GroupDemo--input"
            type="text"
            value={this.state.text}
            onChange={this.handleChange}
            placeholder={`type something into panel ${itemKey}`} />
        </label>
        <div className="GroupDemo--blocks" style={{background: tone}}>
          {Array.from({length: 6}, (_, i) => (
            <p key={i} className="text">
              Heavy row {itemKey}-{i + 1}. CollapseGroup serializes handoffs by
              listening to the real <code>onRest</code> of the single mounted
              Collapse, never by guessing a timeout. Nested Collapses and nested
              groups inside this content keep their own callbacks and cannot
              complete the outer handoff.
            </p>
          ))}
        </div>
      </div>
    );
  }
}


export class CollapseGroupDemo extends React.Component {
  constructor(props) {
    super(props);
    this.state = {
      activeKey: 'A',
      order: [...PANEL_KEYS],
      items: [...PANEL_KEYS],
      counters: {
        A: {mount: 0, unmount: 0},
        B: {mount: 0, unmount: 0},
        C: {mount: 0, unmount: 0}
      },
      logs: []
    };

    this.logSeq = 0;
    this.timeline = [];
    this.timelineSeq = 0;
    this.pendingLogs = [];
    this.logFlushScheduled = false;
    this.statusRef = React.createRef();
    this.collapseWrapRef = React.createRef();
    this.sampler = undefined;

    // Imperative API used by the automated browser check
    // (test/browser-group-check.js) and handy from the DevTools console.
    this.api = {
      ready: true,
      go: key => this.setActive(key),
      rapidABC: () => {
        this.setActive('B');
        setTimeout(() => this.setActive('C'), 220);
      },
      reopenCurrent: () => {
        const current = this.state.activeKey;
        this.setActive(PANEL_KEYS.find(k => k !== current) || 'B');
        setTimeout(() => this.setActive(current), 260);
      },
      reorder: () => this.setState(prev => ({order: [prev.order[2], prev.order[0], prev.order[1]]})),
      removeA: () => {
        this.setState(prev => ({items: prev.items.filter(k => k !== 'A'), activeKey: null}));
      },
      readdA: () => {
        this.setState(prev => ({items: prev.items.includes('A') ? prev.items : [...prev.items, 'A'], activeKey: 'A'}));
      },
      counters: () => this.state.counters,
      timeline: () => this.timeline.slice(-240),
      snapshot: () => {
        const root = this.collapseWrapRef.current;
        const collapse = root ? root.querySelector('.GroupDemo--collapse') : null;
        const mounted = root ? root.querySelector('[data-group-panel]') : null;
        return {
          activeKey: this.state.activeKey,
          items: this.state.items,
          order: this.state.order,
          mountedKey: mounted ? mounted.getAttribute('data-group-panel') : null,
          mountedInstanceId: mounted ? mounted.getAttribute('data-instance-id') : null,
          clientHeight: collapse ? collapse.clientHeight : null,
          styleHeight: collapse ? collapse.style.height : null
        };
      }
    };
  }

  componentDidMount() {
    window.__groupDemo = this.api;
    this.sampler = setInterval(() => {
      const snap = this.api.snapshot();
      this.timeline.push({seq: this.timelineSeq += 1, t: Date.now(), ...snap});
      if (this.timeline.length > 600) {
        this.timeline.splice(0, this.timeline.length - 600);
      }
      if (this.statusRef.current) {
        this.statusRef.current.textContent =
          `activeKey=${String(snap.activeKey)}  mounted=${snap.mountedKey || '—'}  `
          + `height=${snap.clientHeight === null ? '—' : Math.round(snap.clientHeight)}px  style=${snap.styleHeight || '—'}`;
      }
    }, 50);
  }

  componentWillUnmount() {
    clearInterval(this.sampler);
    if (window.__groupDemo === this.api) {
      delete window.__groupDemo;
    }
  }

  setActive = key => {
    this.setState({activeKey: key});
  };

  logEvent = (source, kind, payload) => {
    const entry = {
      id: (this.logSeq += 1),
      time: new Date().toLocaleTimeString(),
      source,
      kind,
      closed: Boolean(payload && payload.isFullyClosed),
      opened: Boolean(payload && payload.isFullyOpened),
      isOpened: payload ? payload.isOpened : undefined,
      containerHeight: payload ? Math.round(payload.containerHeight) : undefined,
      contentHeight: payload ? payload.contentHeight : undefined
    };

    // Collapse may sample/report the same settled state more than once and
    // callbacks can fire from inside its measurement loop; coalesce log
    // updates into one state flush per microtask so a callback-driven
    // re-render cannot re-enter the measurement chain synchronously.
    this.pendingLogs.unshift(entry);
    if (this.pendingLogs.length > 40) {
      this.pendingLogs.length = 40;
    }
    if (this.logFlushScheduled) {
      return;
    }
    this.logFlushScheduled = true;
    Promise.resolve().then(() => {
      this.logFlushScheduled = false;
      const batch = this.pendingLogs;
      this.pendingLogs = [];
      this.setState(prev => ({logs: [...batch, ...prev.logs].slice(0, 40)}));
    });
  };

  handleGroupWork = payload => this.logEvent('group', 'work', payload);
  handleGroupRest = payload => this.logEvent('group', 'rest', payload);

  makeItemCallbacks = key => ({
    onWork: payload => this.logEvent(`item:${key}`, 'work', payload),
    onRest: payload => this.logEvent(`item:${key}`, 'rest', payload)
  });

  bumpCounter = (key, type) => {
    this.setState(prev => ({
      counters: {
        ...prev.counters,
        [key]: {...prev.counters[key], [type]: prev.counters[key][type] + 1}
      }
    }));
  };

  render() {
    const {activeKey, order, items, counters, logs} = this.state;
    const visibleKeys = order.filter(key => items.includes(key));

    return (
      <div className="GroupDemo">
        <div className="GroupDemo-controls config">
          <span className="GroupDemo-label">activeKey:</span>
          {PANEL_KEYS.map(key => (
            <button
              key={key}
              type="button"
              className={`GroupDemo-btn${activeKey === key ? ' GroupDemo-btn--active' : ''}`}
              data-group-action={`select-${key}`}
              onClick={() => this.setActive(key)}>
              {key}
            </button>
          ))}
          <button
            type="button"
            className={`GroupDemo-btn${activeKey === null ? ' GroupDemo-btn--active' : ''}`}
            data-group-action="select-null"
            onClick={() => this.setActive(null)}>
            null (close all)
          </button>
          <span className="GroupDemo-sep" />
          <button type="button" className="GroupDemo-btn" data-group-action="rapid-abc" onClick={this.api.rapidABC}>
            快速 A→B→C
          </button>
          <button type="button" className="GroupDemo-btn" data-group-action="reopen" onClick={this.api.reopenCurrent}>
            关闭途中重开当前项
          </button>
          <button type="button" className="GroupDemo-btn" data-group-action="reorder" onClick={this.api.reorder}>
            重排顺序
          </button>
          <button type="button" className="GroupDemo-btn" data-group-action="remove-a" onClick={this.api.removeA}>
            删除 A
          </button>
          <button type="button" className="GroupDemo-btn" data-group-action="readd-a" onClick={this.api.readdA}>
            重新加入 A
          </button>
        </div>

        <div className="GroupDemo-status" ref={this.statusRef} data-group-status />

        <div className="GroupDemo-counters">
          {PANEL_KEYS.map(key => (
            <span key={key} className="GroupDemo-counter" data-group-counter={key}>
              {key}: mount={counters[key].mount} unmount={counters[key].unmount}
            </span>
          ))}
        </div>

        <div ref={this.collapseWrapRef}>
          <CollapseGroup
            activeKey={activeKey}
            theme={GROUP_THEME}
            checkTimeout={30}
            onWork={this.handleGroupWork}
            onRest={this.handleGroupRest}>
            {visibleKeys.map(key => (
              <CollapseGroupItem key={key} itemKey={key} {...this.makeItemCallbacks(key)}>
                <HeavyPanel
                  itemKey={key}
                  tone={key === 'A' ? 'rgba(3,169,244,0.08)' : key === 'B' ? 'rgba(100,181,246,0.10)' : 'rgba(129,199,132,0.12)'}
                  onMount={k => this.bumpCounter(k, 'mount')}
                  onUnmount={k => this.bumpCounter(k, 'unmount')} />
              </CollapseGroupItem>
            ))}
          </CollapseGroup>
        </div>

        <div className="GroupDemo-log" data-group-log>
          <div className="GroupDemo-log-title">Callback log (real onWork / onRest payloads)</div>
          {logs.length === 0 ? (
            <div className="GroupDemo-log-empty">No transition events yet — switch panels.</div>
          ) : (
            logs.map(entry => (
              <div key={entry.id} className={`GroupDemo-log-line GroupDemo-log-line--${entry.kind}`}>
                <span className="GroupDemo-log-time">{entry.time}</span>
                <span className="GroupDemo-log-source">{entry.source}</span>
                <span className="GroupDemo-log-kind">{entry.kind}</span>
                <span className="GroupDemo-log-flags">
                  isOpened={String(entry.isOpened)}
                  {entry.closed ? ' isFullyClosed' : ''}
                  {entry.opened ? ' isFullyOpened' : ''}
                  {entry.containerHeight !== undefined ? ` h=${entry.containerHeight}/${entry.contentHeight}` : ''}
                </span>
              </div>
            ))
          )}
        </div>
      </div>
    );
  }
}


class InnerDemoGroup extends React.Component {
  constructor(props) {
    super(props);
    this.state = {innerKey: 'X'};
  }

  switchInner = () => {
    this.setState(prev => ({innerKey: prev.innerKey === 'X' ? 'Y' : 'X'}));
  };

  render() {
    const {outerId, counters} = this.props;
    const {innerKey} = this.state;
    return (
      <div className="InnerDemo">
        <button type="button" className="GroupDemo-btn" data-inner-switch={outerId} onClick={this.switchInner}>
          内层 {outerId}: 切换 X↔Y (current {innerKey})
        </button>
        <CollapseGroup activeKey={innerKey} theme={INNER_THEME} checkTimeout={20}>
          <CollapseGroupItem itemKey="X">
            <HeavyPanel
              itemKey={`${outerId}-X`}
              label={`Inner ${outerId} / X`}
              onMount={() => counters.bump(`${outerId}-X`, 'mount')}
              onUnmount={() => counters.bump(`${outerId}-X`, 'unmount')} />
          </CollapseGroupItem>
          <CollapseGroupItem itemKey="Y">
            <HeavyPanel
              itemKey={`${outerId}-Y`}
              label={`Inner ${outerId} / Y`}
              onMount={() => counters.bump(`${outerId}-Y`, 'mount')}
              onUnmount={() => counters.bump(`${outerId}-Y`, 'unmount')} />
          </CollapseGroupItem>
        </CollapseGroup>
      </div>
    );
  }
}


export class CollapseGroupTwoLayerDemo extends React.Component {
  constructor(props) {
    super(props);
    this.state = {outerKey: 'O1'};
    this.counters = {
      O1: {mount: 0, unmount: 0},
      O2: {mount: 0, unmount: 0},
      'O1-X': {mount: 0, unmount: 0},
      'O1-Y': {mount: 0, unmount: 0},
      'O2-X': {mount: 0, unmount: 0},
      'O2-Y': {mount: 0, unmount: 0}
    };
    this.counterVersion = 0;
    this.counterRef = React.createRef();

    this.api = {
      snapshot: () => ({
        outerKey: this.state.outerKey,
        counters: {...this.counters},
        outerPanels: Array.from(document.querySelectorAll('[data-two-layer-outer]')).map(el => el.getAttribute('data-two-layer-outer')),
        innerPanels: Array.from(document.querySelectorAll('[data-group-panel]')).map(el => el.getAttribute('data-group-panel'))
      })
    };
  }

  componentDidMount() {
    window.__groupTwoLayer = this.api;
  }

  componentWillUnmount() {
    if (window.__groupTwoLayer === this.api) {
      delete window.__groupTwoLayer;
    }
  }

  bump = (key, type) => {
    if (!this.counters[key]) {
      this.counters[key] = {mount: 0, unmount: 0};
    }
    this.counters[key][type] += 1;
    this.counterVersion += 1;
    if (this.counterRef.current) {
      this.counterRef.current.textContent = Object.keys(this.counters)
        .map(k => `${k}: m=${this.counters[k].mount}/u=${this.counters[k].unmount}`)
        .join('   ');
    }
  };

  switchOuter = () => {
    this.setState(prev => ({outerKey: prev.outerKey === 'O1' ? 'O2' : 'O1'}));
  };

  outerMount = key => this.bump(key, 'mount');
  outerUnmount = key => this.bump(key, 'unmount');

  renderOuterPanel = id => (
    <div data-two-layer-outer={id} className="OuterDemo--panel">
      <InnerDemoGroup outerId={id} counters={{bump: this.bump}} />
    </div>
  );

  render() {
    const {outerKey} = this.state;
    return (
      <div className="GroupDemo GroupDemo--two-layer">
        <div className="GroupDemo-controls config">
          <span className="GroupDemo-label">外层 activeKey:</span>
          <button
            type="button"
            className={`GroupDemo-btn${outerKey === 'O1' ? ' GroupDemo-btn--active' : ''}`}
            data-two-layer-outer-switch="O1"
            onClick={() => this.setState({outerKey: 'O1'})}>
            O1
          </button>
          <button
            type="button"
            className={`GroupDemo-btn${outerKey === 'O2' ? ' GroupDemo-btn--active' : ''}`}
            data-two-layer-outer-switch="O2"
            onClick={() => this.setState({outerKey: 'O2'})}>
            O2
          </button>
          <button type="button" className="GroupDemo-btn" data-two-layer-both onClick={this.switchOuter}>
            同时切换外层（再点各内层按钮制造两层并发）
          </button>
        </div>
        <div className="GroupDemo-counters" ref={this.counterRef} data-two-layer-counters />
        <CollapseGroup activeKey={outerKey} theme={GROUP_THEME} checkTimeout={30}>
          <CollapseGroupItem itemKey="O1">
            <OuterMountBridge id="O1" onMount={this.outerMount} onUnmount={this.outerUnmount}>
              {this.renderOuterPanel('O1')}
            </OuterMountBridge>
          </CollapseGroupItem>
          <CollapseGroupItem itemKey="O2">
            <OuterMountBridge id="O2" onMount={this.outerMount} onUnmount={this.outerUnmount}>
              {this.renderOuterPanel('O2')}
            </OuterMountBridge>
          </CollapseGroupItem>
        </CollapseGroup>
      </div>
    );
  }
}


// Reports outer panel mount/unmount without adding a wrapper DOM element.
class OuterMountBridge extends React.Component {
  componentDidMount() {
    this.props.onMount(this.props.id);
  }

  componentWillUnmount() {
    this.props.onUnmount(this.props.id);
  }

  render() {
    return this.props.children;
  }
}
