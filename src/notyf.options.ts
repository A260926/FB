export type DeepPartial<T> = { [P in keyof T]?: DeepPartial<T[P]> };

export type NotyfHorizontalPosition = 'left' | 'center' | 'right';
export type NotyfVerticalPosition = 'top' | 'center' | 'bottom';

export interface INotyfPosition {
  x: NotyfHorizontalPosition;
  y: NotyfVerticalPosition;
}

export enum NotyfEvent {
  Dismiss = 'dismiss',
  Click = 'click',
  MouseEnter = 'mouseenter',
  MouseLeave = 'mouseleave',
}

export interface INotyfIcon {
  className: string;
  tagName: keyof ElementTagNameMap;
  text: string;
  color: string;
}

export interface INotyfNotificationOptions {
  type: string;
  className: string;
  duration: number;
  icon: string | INotyfIcon | false;
  /**
   * @deprecated Use `background` instead. Removal target: v4.0.0.
   */
  backgroundColor: string;
  background: string;
  message: string;
  ripple: boolean;
  position: INotyfPosition;
  dismissible: boolean;
  /**
   * Logical channel used to calculate the notification display capacity. When
   * omitted, the notification type is used as its channel.
   */
  channel?: string;
  /**
   * Alias of `channel`.
   */
  group?: string;
  /**
   * Alias of `channel`.
   */
  category?: string;
  /**
   * Maximum number of visible notifications for this channel. Usually it is
   * configured once in `channels`, but it can also be declared per type or per
   * notification as an override.
   */
  capacity?: number;
  /**
   * Aliases of `capacity`.
   */
  maxVisible?: number;
  limit?: number;
  max?: number;
  size?: number;
}

export interface INotyfChannelOptions {
  /**
   * Maximum number of simultaneously visible notifications in this channel.
   */
  capacity?: number;
  /**
   * Aliases of `capacity`.
   */
  maxVisible?: number;
  limit?: number;
  max?: number;
  size?: number;
  /**
   * Notification types that belong to this channel. This lets a channel be
   * selected without setting `channel` on every notification. If omitted, this
   * channel is addressed by its map key or by its own `channel`/`name`/`type`.
   */
  types?: string[];
  type?: string;
  name?: string;
  channel?: string;
}

export type INotyfChannelInput = number | INotyfChannelOptions;

export type INotyfChannelConfig =
  | { [channel: string]: INotyfChannelInput }
  | INotyfChannelOptions[];

export interface INotyfOptions {
  types: Array<DeepPartial<INotyfNotificationOptions>>;
  duration: number;
  ripple: boolean;
  position: INotyfPosition;
  dismissible: boolean;
  /**
   * Display capacity per channel. Both:
   *   { upload: 2, system: 1 }
   * and:
   *   { upload: { capacity: 2 }, system: { capacity: 1 } }
   * are accepted. Channels are independent, so an exhausted channel never
   * consumes the capacity of another one.
   */
  channels?: INotyfChannelConfig;
  /**
   * Alternate spelling of `channels`, merged into it.
   */
  capacities?: INotyfChannelConfig;
  /**
   * Alternate spelling of `channels`, merged into it.
   */
  channelCapacities?: INotyfChannelConfig;
  /**
   * Alternate spelling of `channels`, merged into it.
   */
  perChannel?: INotyfChannelConfig;
  /**
   * Alternate spelling of `channels`, merged into it.
   */
  byChannel?: INotyfChannelConfig;
  /**
   * Alternate spelling of `channels`, merged into it.
   */
  channelLimits?: INotyfChannelConfig;
  /**
   * Alternate spelling of `channels`, merged into it.
   */
  perType?: INotyfChannelConfig;
  /**
   * Fallback capacity for channels that do not have an explicit entry.
   * When unset, capacity is unlimited (the historical behaviour). A numeric
   * value caps every channel that has no explicit entry.
   */
  capacity?: number | INotyfChannelConfig;
  /**
   * Alias of the fallback capacity (or a channel map).
   */
  maxVisible?: number | INotyfChannelConfig;
  /**
   * Alias of the fallback capacity (or a channel map).
   */
  limit?: number | INotyfChannelConfig;
}

export const DEFAULT_OPTIONS: INotyfOptions = {
  types: [
    {
      type: 'success',
      className: 'notyf__toast--success',
      backgroundColor: '#3dc763',
      icon: {
        className: 'notyf__icon--success',
        tagName: 'i',
      },
    },
    {
      type: 'error',
      className: 'notyf__toast--error',
      backgroundColor: '#ed3d3d',
      icon: {
        className: 'notyf__icon--error',
        tagName: 'i',
      },
    },
  ],
  duration: 2000,
  ripple: true,
  position: {
    x: 'right',
    y: 'bottom',
  },
  dismissible: false,
  channels: {},
  capacity: Infinity,
};
