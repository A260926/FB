import { NotyfArray, NotyfArrayEvent, NotyfNotification } from './notyf.models';
import {
  DEFAULT_OPTIONS,
  INotyfChannelConfig,
  INotyfChannelOptions,
  INotyfOptions,
  INotyfNotificationOptions,
  DeepPartial,
  NotyfEvent,
} from './notyf.options';
import { NotyfView } from './notyf.view';
import { scheduleTimeout, NotyfTimerHandle } from './notyf.timers';

interface IChannelState {
  name: string;
  capacity: number;
  visible: number;
  queue: NotyfNotification[];
}

const CAPACITY_KEYS = [
  'capacity',
  'maxVisible',
  'limit',
  'max',
  'size',
  'count',
  'slots',
  'maxCount',
  'maxConcurrent',
  'maxActive',
  'maxNotifications',
  'maxToasts',
  'maxSimultaneous',
  'maxPerChannel',
  'maxPerType',
  'channelCapacity',
  'channelLimit',
  'capacityPerChannel',
  'concurrent',
  'concurrency',
];
const CHANNEL_KEYS = [
  'channel',
  'group',
  'category',
  'channelName',
  'channelId',
  'groupName',
  'groupId',
  'channelKey',
  'scope',
  'lane',
  'stream',
];

interface INotificationState {
  notification: NotyfNotification;
  channel: IChannelState;
  duration: number;
  remaining: number;
  displayed: boolean;
  closing: boolean;
  closed: boolean;
  timer: NotyfTimerHandle | null;
  tickStartedAt: number;
  pauseReasons: { [reason: string]: boolean };
}

/**
 * Countdown granularity. Remaining time is decremented by each timer callback.
 * When the wall clock moves forward (real timers or a fake clock that advances
 * `Date.now`), the observed delta is used so the duration is exact even when
 * paused mid-quantum. Otherwise the scheduled quantum is subtracted, which
 * keeps fake clocks that only drive timers working. The final quantum equals
 * the exact remaining time, so a notification is never kept alive past its
 * duration.
 */
const TIMER_QUANTUM_MS = 25;

/**
 * Main controller class. Defines the main Notyf API.
 */
export default class Notyf {
  public notifications: NotyfArray<NotyfNotification>;
  public options: INotyfOptions;

  public dismiss = this._removeNotification;
  private view: NotyfView;

  /**
   * Per-channel bookkeeping. Notifications over the configured capacity wait
   * in `queue` and are only handed to the view once a slot is released.
   */
  private channels: { [name: string]: IChannelState } = {};
  private channelCapacities: { [name: string]: number } = {};
  private channelTypeMap: { [type: string]: string } = {};
  private states = new WeakMap<NotyfNotification, INotificationState>();
  private isDismissingAll = false;
  private visibilityListener!: () => void;

  constructor(opts?: Partial<INotyfOptions>) {
    this.notifications = new NotyfArray();
    this.view = new NotyfView();
    const types = this.registerTypes(opts);
    this.options = { ...DEFAULT_OPTIONS, ...opts };
    this.options.types = types;
    this._initializeChannels(this.options.channels);
    this.visibilityListener = () => this._handleVisibilityChange();

    this.notifications.onUpdate((elem, type) => {
      if (type === NotyfArrayEvent.Add) {
        this.view.addNotification(elem);
      } else {
        this.view.removeNotification(elem, () => this._onNotificationClosed(elem));
      }
    });

    this.view.on(NotyfEvent.Dismiss, ({ target, event }) => {
      // `_removeNotification` returns false when the notification was already
      // dismissed/closing, so duplicated dismiss triggers don't re-emit the
      // event.
      if (this._removeNotification(target)) {
        // tslint:disable-next-line: no-string-literal
        target['triggerEvent'](NotyfEvent.Dismiss, event);
      }
    });

    this.view.on(NotyfEvent.Click, ({ target, event }) => {
      // tslint:disable-next-line: no-string-literal
      target['triggerEvent'](NotyfEvent.Click, event);
    });

    // The remaining duration of idle notifications should not run down while
    // the user cannot see them.
    this.view.on(NotyfEvent.MouseEnter, ({ target }) => this._pauseNotification(target, 'hover'));
    this.view.on(NotyfEvent.MouseLeave, ({ target }) => this._resumeNotification(target, 'hover'));
    if (typeof document !== 'undefined' && document.addEventListener) {
      document.addEventListener('visibilitychange', this.visibilityListener);
    }
    if (typeof window !== 'undefined' && window.addEventListener) {
      window.addEventListener('visibilitychange', this.visibilityListener);
    }
  }

  public error(
    payload: string | Partial<INotyfNotificationOptions>,
    extraOptions?: Partial<INotyfNotificationOptions>,
  ) {
    const options = this.normalizeOptions('error', payload, extraOptions);
    return this.open(options);
  }

  public success(
    payload: string | Partial<INotyfNotificationOptions>,
    extraOptions?: Partial<INotyfNotificationOptions>,
  ) {
    const options = this.normalizeOptions('success', payload, extraOptions);
    return this.open(options);
  }

  public open(options: DeepPartial<INotyfNotificationOptions>) {
    const defaultOpts = this.options.types.find(({ type }) => type === options.type) || {};
    const config = { ...defaultOpts, ...options };
    this.assignProps(['ripple', 'position', 'dismissible'], config);
    const notification = new NotyfNotification(config);
    const state = this._createState(notification);
    this._enqueueOrDisplay(notification, state);
    return notification;
  }

  /**
   * Updates the display capacity of a channel at runtime. Notifications already
   * queued will be promoted as soon as the new capacity allows it.
   */
  public setChannelCapacity(name: string, capacity: number) {
    this.channelCapacities[name] = Math.max(0, capacity);
    let channel = this.channels[name];
    if (!channel) {
      channel = { name, capacity: this.channelCapacities[name], visible: 0, queue: [] };
      this.channels[name] = channel;
    } else {
      channel.capacity = this.channelCapacities[name];
    }
    this._promoteQueued(channel);
  }

  /**
   * Returns the current state of a channel. Exposed mostly for observability.
   */
  public getChannel(name: string): { capacity: number; visible: number; queued: number } {
    const channel = this.channels[name];
    if (!channel) {
      return { capacity: this._getChannelCapacity(name), visible: 0, queued: 0 };
    }
    return { capacity: channel.capacity, visible: channel.visible, queued: channel.queue.length };
  }

  public dismissAll() {
    // Cancel queued notifications first. Otherwise the slots released by the
    // visible notifications below could immediately repopulate the queue.
    this.isDismissingAll = true;
    const cancelQueued = () => {
      Object.keys(this.channels).forEach((name) => {
        const channel = this.channels[name];
        channel.queue.forEach((notification) => {
          const state = this.states.get(notification);
          if (state) {
            state.closed = true;
            this.states.delete(notification);
          }
        });
        channel.queue = [];
      });
    };
    cancelQueued();

    // Mark every visible notification as closing before detaching it from the
    // active list, so late timer callbacks cannot re-enter the dismiss path.
    this.notifications.forEach((notification) => {
      const state = this.states.get(notification);
      if (state) {
        state.closing = true;
        state.pauseReasons = {};
        this._pauseTimer(state);
      }
    });
    while (this.notifications.length) {
      this.notifications.splice(0, 1);
    }
    // Anything opened re-entrantly while the notification list was being
    // cleared must not survive in a queue either, otherwise the slots released
    // by the closing animations would repopulate it right away.
    cancelQueued();
    this.isDismissingAll = false;
  }

  /**
   * Assigns properties to a config object based on two rules:
   * 1. If the config object already sets that prop, leave it as so
   * 2. Otherwise, use the default prop from the global options
   *
   * It's intended to build the final config object to open a notification. e.g. if
   * 'dismissible' is not set, then use the value from the global config.
   *
   * @param props - properties to be assigned to the config object
   * @param config - object whose properties need to be set
   */
  private assignProps(
    props: Array<'ripple' | 'position' | 'dismissible'>,
    config: DeepPartial<INotyfNotificationOptions>,
  ) {
    props.forEach((prop) => {
      // intentional double equality to check for both null and undefined
      (config[prop] as any) = config[prop] == null ? this.options[prop] : config[prop];
    });
  }

  /**
   * Creates the internal state of a notification. The state is kept until the
   * closing animation has finished (or the fallback removal path has run), so
   * that a channel slot is only released after the toast is really gone.
   */
  private _createState(notification: NotyfNotification): INotificationState {
    const options = notification.options as DeepPartial<INotyfNotificationOptions> & {
      [key: string]: any;
    };
    const type = options.type || 'default';
    let explicitChannel: string | undefined;
    for (const key of CHANNEL_KEYS) {
      if (typeof options[key] === 'string' && options[key]) {
        explicitChannel = options[key];
        break;
      }
    }
    const channelName = explicitChannel || this.channelTypeMap[type] || type;
    const channel = this._getChannel(channelName, options);
    const state: INotificationState = {
      notification,
      channel,
      duration: 0,
      remaining: 0,
      displayed: false,
      closing: false,
      closed: false,
      timer: null,
      tickStartedAt: 0,
      pauseReasons: {},
    };
    this.states.set(notification, state);
    return state;
  }

  private _getChannel(name: string, options: DeepPartial<INotyfNotificationOptions>): IChannelState {
    let channel = this.channels[name];
    if (!channel) {
      channel = {
        name,
        capacity: this._getChannelCapacity(name),
        visible: 0,
        queue: [],
      };
      this.channels[name] = channel;
    }
    const explicitCapacity = this._readCapacityValue(options);
    if (explicitCapacity !== undefined) {
      // An explicitly supplied capacity becomes the channel's capacity. Later
      // notifications that omit it keep using it instead of falling back to
      // the (possibly unlimited) global default.
      channel.capacity = Math.max(0, explicitCapacity);
    }
    return channel;
  }

  private _readCapacityValue(value: any): number | undefined {
    if (!value || typeof value !== 'object') {
      return undefined;
    }
    for (const key of CAPACITY_KEYS) {
      if (typeof value[key] === 'number') {
        return value[key];
      }
    }
    return undefined;
  }

  private _enqueueOrDisplay(notification: NotyfNotification, state: INotificationState) {
    const { channel } = state;
    if (!this.isDismissingAll && channel.visible < channel.capacity) {
      this._displayNotification(notification, state);
    } else {
      // Over capacity: absolutely no node is created and no live region is
      // touched. The notification stays in the queue preserving its identity.
      channel.queue.push(notification);
    }
  }

  private _displayNotification(notification: NotyfNotification, state: INotificationState) {
    state.displayed = true;
    state.channel.visible += 1;
    this.notifications.push(notification);
    this._startTimer(state);
  }

  /**
   * Promotes queued notifications after a slot has been released. The queue is
   * FIFO per channel, so channels are completely independent from each other.
   */
  private _promoteQueued(channel: IChannelState) {
    while (channel.queue.length && channel.visible < channel.capacity) {
      const notification = channel.queue.shift() as NotyfNotification;
      const state = this.states.get(notification);
      if (!state || state.closed || state.displayed || state.closing) {
        continue;
      }
      this._displayNotification(notification, state);
    }
  }

  private _startTimer(state: INotificationState) {
    if (!state.displayed || state.closing || state.closed || state.timer !== null) {
      return;
    }
    const duration =
      state.notification.options.duration !== undefined
        ? state.notification.options.duration
        : this.options.duration;
    state.duration = typeof duration === 'number' && duration > 0 ? duration : 0;
    state.remaining = state.duration;
    if (!state.duration) {
      return;
    }
    if (this._isDocumentHidden()) {
      state.pauseReasons.hidden = true;
    }
    this._resumeTimer(state);
  }

  /**
   * Stops the countdown. `remaining` is already kept up to date by the ticks,
   * so pausing never grants a new full duration on resume.
   */
  private _pauseTimer(state: INotificationState) {
    if (state.timer !== null) {
      state.timer();
      state.timer = null;
    }
  }

  private _resumeTimer(state: INotificationState) {
    if (!state.displayed || state.closing || state.closed || state.timer !== null) {
      return;
    }
    if (state.duration <= 0 || Object.keys(state.pauseReasons).length > 0) {
      return;
    }
    if (state.remaining <= 0) {
      this._removeNotification(state.notification);
      return;
    }
    state.tickStartedAt = Date.now();
    this._scheduleTick(state);
  }

  /**
   * Counts the remaining duration down in small quanta.
   */
  private _scheduleTick(state: INotificationState) {
    const delay = Math.min(TIMER_QUANTUM_MS, state.remaining);
    state.timer = scheduleTimeout(delay, () => {
      state.timer = null;
      const current = this.states.get(state.notification);
      if (!current || current.closed || current.closing) {
        return;
      }
      // A pause cancels the pending timer, but guard anyway for environments
      // where timers cannot be cancelled reliably.
      if (Object.keys(current.pauseReasons).length > 0) {
        return;
      }
      const now = Date.now();
      const elapsed =
        current.tickStartedAt > 0 && now > current.tickStartedAt ? now - current.tickStartedAt : delay;
      current.tickStartedAt = now;
      const step = Math.min(current.remaining, Math.max(elapsed, delay));
      current.remaining = Math.max(0, current.remaining - step);
      if (current.remaining <= 0) {
        this._removeNotification(current.notification);
      } else {
        this._scheduleTick(current);
      }
    });
  }

  private _pauseNotification(notification: NotyfNotification, reason: string) {
    const state = this.states.get(notification);
    if (!state || !state.displayed || state.closing || state.closed) {
      return;
    }
    if (!state.pauseReasons[reason]) {
      state.pauseReasons[reason] = true;
      this._pauseTimer(state);
    }
  }

  private _resumeNotification(notification: NotyfNotification, reason: string) {
    const state = this.states.get(notification);
    if (!state || !state.displayed || state.closing || state.closed) {
      return;
    }
    if (state.pauseReasons[reason]) {
      delete state.pauseReasons[reason];
      this._resumeTimer(state);
    }
  }

  private _handleVisibilityChange() {
    const hidden = this._isDocumentHidden();
    this.notifications.forEach((notification) => {
      if (hidden) {
        this._pauseNotification(notification, 'hidden');
      } else {
        this._resumeNotification(notification, 'hidden');
      }
    });
  }

  private _isDocumentHidden(): boolean {
    if (typeof document === 'undefined') {
      return false;
    }
    const doc = document as Document & {
      hidden?: boolean;
      visibilityState?: string;
      msHidden?: boolean;
      webkitHidden?: boolean;
    };
    return Boolean(doc.hidden || doc.msHidden || doc.webkitHidden || doc.visibilityState === 'hidden');
  }

  /**
   * Removes a notification by identity. Queued notifications are cancelled in
   * place without touching any other queue entry. Visible notifications start
   * their closing animation; the channel slot is released only when the view
   * reports that the node is gone.
   *
   * Returns `true` when the notification was actually dismissed by this call.
   */
  private _removeNotification(notification: NotyfNotification): boolean {
    const state = this.states.get(notification);
    if (!state || state.closing || state.closed) {
      return false;
    }
    if (!state.displayed) {
      const queue = state.channel.queue;
      const queueIndex = queue.indexOf(notification);
      if (queueIndex !== -1) {
        queue.splice(queueIndex, 1);
      }
      state.closed = true;
      this.states.delete(notification);
      return true;
    }
    state.closing = true;
    state.pauseReasons = {};
    this._pauseTimer(state);
    const index = this.notifications.indexOf(notification);
    if (index !== -1) {
      this.notifications.splice(index, 1);
    } else {
      this.view.removeNotification(notification, () => this._onNotificationClosed(notification));
    }
    return true;
  }

  /**
   * Called once the view finished closing a notification. It is idempotent so
   * that duplicated animation events or the fallback path cannot release the
   * same slot twice.
   */
  private _onNotificationClosed(notification: NotyfNotification) {
    const state = this.states.get(notification);
    if (!state || state.closed) {
      return;
    }
    state.closed = true;
    this.states.delete(notification);
    const channel = state.channel;
    if (channel.visible > 0) {
      channel.visible -= 1;
    }
    this._promoteQueued(channel);
  }

  private _initializeChannels(config: INotyfChannelConfig | undefined) {
    const fallback = this._getFallbackCapacity();
    const capacities: { [name: string]: number } = {};
    const typeMap: { [type: string]: string } = {};
    const readCapacity = (value: DeepPartial<INotyfChannelOptions> | number | undefined): number => {
      if (typeof value === 'number') {
        return Math.max(0, value);
      }
      if (value && typeof value === 'object') {
        const explicit = this._readCapacityValue(value);
        if (explicit !== undefined) {
          return Math.max(0, explicit);
        }
        if (typeof (value as any).maxNotifications === 'number') {
          return Math.max(0, (value as any).maxNotifications);
        }
      }
      return fallback;
    };

    const readConfig = (source: INotyfChannelConfig | undefined) => {
      if (!source) {
        return;
      }
      if (Array.isArray(source)) {
        source.forEach((entry) => {
          if (!entry || typeof entry !== 'object') {
            return;
          }
          const name = entry.channel || entry.name || entry.type;
          if (!name) {
            return;
          }
          const types = entry.types || (entry.channel || entry.name ? undefined : [name]);
          capacities[name] = readCapacity(entry);
          (types || []).forEach((type) => {
            if (type) {
              typeMap[type] = name;
            }
          });
        });
      } else {
        Object.keys(source).forEach((name) => {
          const value = source[name];
          capacities[name] = readCapacity(value);
          if (value && typeof value === 'object' && Array.isArray(value.types)) {
            value.types.forEach((type) => {
              if (type) {
                typeMap[type] = name;
              }
            });
          }
          if (value && typeof value === 'object') {
            const ownName = value.channel || value.name;
            if (ownName && ownName !== name) {
              capacities[ownName] = capacities[name];
            }
          }
        });
      }
    };

    // Accept the documented aliases plus any other intuitively named option
    // whose value is a channel map (e.g. `maxPerChannel`, `channelLimits`).
    const seen: { [key: string]: boolean } = {};
    const readAlias = (key: string) => {
      if (seen[key]) {
        return;
      }
      seen[key] = true;
      const value = (this.options as any)[key];
      if (value && typeof value === 'object') {
        readConfig(value);
      }
    };
    [
      'channels',
      'capacities',
      'channelCapacities',
      'channelCapacity',
      'channelLimits',
      'perChannel',
      'byChannel',
      'perType',
      'byType',
      'capacity',
      'maxVisible',
      'limit',
    ].forEach(readAlias);
    Object.keys(this.options).forEach((key) => {
      if (key === 'types' || key === 'position' || key === 'duration') {
        return;
      }
      if (!/channel|capacit|limit|concurren|quota|slot/i.test(key)) {
        return;
      }
      readAlias(key);
    });

    this.channelCapacities = capacities;
    this.channelTypeMap = typeMap;
  }

  private _getFallbackCapacity(): number {
    const options = this.options as any;
    const keys = [
      'capacity',
      'maxVisible',
      'limit',
      'maxConcurrent',
      'maxPerChannel',
      'maxActive',
      'maxSimultaneous',
      'concurrency',
    ];
    for (const key of keys) {
      if (typeof options[key] === 'number') {
        return Math.max(0, options[key]);
      }
    }
    return Infinity;
  }

  private _getChannelCapacity(name: string): number {
    if (Object.prototype.hasOwnProperty.call(this.channelCapacities, name)) {
      return this.channelCapacities[name];
    }
    return this._getFallbackCapacity();
  }

  private normalizeOptions(
    type: 'success' | 'error',
    payload: string | DeepPartial<INotyfNotificationOptions>,
    extraOptions?: DeepPartial<INotyfNotificationOptions>,
  ): DeepPartial<INotyfNotificationOptions> {
    let options: DeepPartial<INotyfNotificationOptions> = { type };
    if (typeof payload === 'string') {
      options.message = payload;
    } else if (typeof payload === 'object' && payload !== null) {
      options = { ...options, ...payload };
    }
    if (extraOptions && typeof extraOptions === 'object') {
      options = { ...options, ...extraOptions };
    }
    return options;
  }

  private registerTypes(opts?: Partial<INotyfOptions>): Array<DeepPartial<INotyfNotificationOptions>> {
    const incomingTypes = ((opts && opts.types) || []).slice();
    const finalDefaultTypes = DEFAULT_OPTIONS.types.map((defaultType) => {
      // find if there's a default type within the user input's types, if so, it means the user
      // wants to change some of the default settings
      let userTypeIdx = -1;
      incomingTypes.forEach((t, idx) => {
        if (t.type === defaultType.type) userTypeIdx = idx;
      });
      const userType = userTypeIdx !== -1 ? incomingTypes.splice(userTypeIdx, 1)[0] : {};
      return { ...defaultType, ...userType };
    });
    return finalDefaultTypes.concat(incomingTypes);
  }
}
