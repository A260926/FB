import {
  IRenderedNotification,
  NotyfArrayEvent,
  NotyfNotification,
  NotyfEventCallback,
} from './notyf.models';
import {
  NotyfHorizontalPosition,
  NotyfVerticalPosition,
  DeepPartial,
  INotyfNotificationOptions,
  NotyfEvent,
  INotyfIcon,
} from './notyf.options';
import { scheduleTimeout, NotyfTimerHandle } from './notyf.timers';

export class NotyfView {
  /**
   * Event names that may indicate the closing animation finished. Browsers
   * prefix the animation event differently, so all known spellings are
   * observed. Transition events are intentionally excluded: the toast contains
   * unrelated transitions (e.g. the dismiss button hover effect) whose end
   * would otherwise settle a removal before the closing animation completes.
   */
  private static readonly ANIMATION_END_EVENTS = [
    'animationend',
    'webkitAnimationEnd',
    'oAnimationEnd',
    'oanimationend',
    'MSAnimationEnd',
  ];

  /**
   * Grace period after which a toast is removed even if its `animationend`
   * event never fires. Keeps capacity from being leaked by browsers or
   * environments that don't dispatch animation events (e.g. tests, reduced
   * motion, hidden pages). The CSS closing animation lasts ~550ms, so this
   * wait is just long enough to let it complete.
   */
  private static readonly ANIMATION_FALLBACK_MS = 600;

  public a11yContainer!: HTMLElement;
  public animationEndEventName: string;
  public container: HTMLElement;
  public notifications: IRenderedNotification[] = [];
  private events: Partial<Record<NotyfEvent, NotyfEventCallback>> = {};

  private readonly X_POSITION_FLEX_MAP: Record<NotyfHorizontalPosition, string> = {
    left: 'flex-start',
    center: 'center',
    right: 'flex-end',
  };

  private readonly Y_POSITION_FLEX_MAP: Record<NotyfVerticalPosition, string> = {
    top: 'flex-start',
    center: 'center',
    bottom: 'flex-end',
  };

  constructor() {
    // Creates the main notifications container
    const docFrag = document.createDocumentFragment();
    const notyfContainer = this._createHTMLElement({ tagName: 'div', className: 'notyf' });
    docFrag.appendChild(notyfContainer);
    document.body.appendChild(docFrag);
    this.container = notyfContainer;

    // Identifies the main animation end event
    this.animationEndEventName = this._getAnimationEndEventName();
    this._createA11yContainer();
  }

  public on(event: NotyfEvent, cb: NotyfEventCallback) {
    this.events = { ...this.events, [event]: cb };
  }

  public update(notification: NotyfNotification, type: NotyfArrayEvent) {
    if (type === NotyfArrayEvent.Add) {
      this.addNotification(notification);
    } else if (type === NotyfArrayEvent.Remove) {
      this.removeNotification(notification);
    }
  }

  public removeNotification(notification: NotyfNotification, onClosed?: () => void) {
    const renderedNotification = this._popRenderedNotification(notification);
    if (!renderedNotification) {
      // Nothing was rendered for this notification (it was queued, or already
      // removed). Report closure anyway so callers can settle their state.
      if (onClosed) {
        onClosed();
      }
      return;
    }
    const node = renderedNotification.node;
    node.classList.add('notyf__toast--disappear');
    let settled = false;
    let fallbackTimer: NotyfTimerHandle | null = null;
    const eventNames = NotyfView.ANIMATION_END_EVENTS;

    // The node may leave the DOM due to an abrupt animation event, an explicit
    // animationend, or the fallback timer below. All paths funnel through
    // `settle`, which is idempotent so duplicated events are harmless.
    const settle = () => {
      if (settled) {
        return;
      }
      settled = true;
      if (fallbackTimer !== null) {
        fallbackTimer();
        fallbackTimer = null;
      }
      eventNames.forEach((name) => node.removeEventListener(name, handleEvent));
      node.removeEventListener(this.animationEndEventName, handleEvent);
      if (node.parentNode === this.container) {
        this.container.removeChild(node);
      }
      if (onClosed) {
        onClosed();
      }
    };
    const handleEvent = (event: Event) => {
      if (event.target === node) {
        settle();
      }
    };
    eventNames.forEach((name) => node.addEventListener(name, handleEvent));
    node.addEventListener(this.animationEndEventName, handleEvent);
    // Controlled exit path for environments where the animation event never
    // fires (animation disabled, node detached, reduced motion, etc.).
    fallbackTimer = scheduleTimeout(NotyfView.ANIMATION_FALLBACK_MS, settle);
  }

  public addNotification(notification: NotyfNotification) {
    const node = this._renderNotification(notification);
    this.notifications.push({ notification, node });
    // For a11y purposes, we still want to announce that there's a notification in the screen
    // even if it comes with no message.
    this._announce(notification.options.message || 'Notification');
  }

  private _renderNotification(notification: NotyfNotification): HTMLElement {
    const card = this._buildNotificationCard(notification);
    const className = notification.options.className;
    if (className) {
      card.classList.add(...className.split(' '));
    }
    this.container.appendChild(card);
    return card;
  }

  private _popRenderedNotification(notification: NotyfNotification): IRenderedNotification | undefined {
    let idx = -1;
    for (let i = 0; i < this.notifications.length && idx < 0; i++) {
      if (this.notifications[i].notification === notification) {
        idx = i;
      }
    }
    if (idx !== -1) {
      return this.notifications.splice(idx, 1)[0];
    }
    return;
  }

  private getXPosition(options: DeepPartial<INotyfNotificationOptions>) {
    return options?.position?.x || 'right';
  }

  private getYPosition(options: DeepPartial<INotyfNotificationOptions>) {
    return options?.position?.y || 'bottom';
  }

  private adjustContainerAlignment(options: DeepPartial<INotyfNotificationOptions>) {
    const align = this.X_POSITION_FLEX_MAP[this.getXPosition(options)];
    const justify = this.Y_POSITION_FLEX_MAP[this.getYPosition(options)];
    const { style } = this.container;
    style.setProperty('justify-content', justify);
    style.setProperty('align-items', align);
  }

  private _buildNotificationCard(notification: NotyfNotification): HTMLElement {
    const { options } = notification;
    const iconOpts = options.icon;

    // Adjust container according to position (e.g. top-left, bottom-center, etc)
    this.adjustContainerAlignment(options);

    // Create elements
    const notificationElem = this._createHTMLElement({ tagName: 'div', className: 'notyf__toast' });
    const ripple = this._createHTMLElement({ tagName: 'div', className: 'notyf__ripple' });
    const wrapper = this._createHTMLElement({ tagName: 'div', className: 'notyf__wrapper' });
    const message = this._createHTMLElement({ tagName: 'div', className: 'notyf__message' });

    message.innerHTML = options.message || '';
    const mainColor = options.background || options.backgroundColor;

    // Build the icon and append it to the card
    if ( iconOpts ) {
      
      const iconContainer = this._createHTMLElement({ tagName: 'div', className: 'notyf__icon' });

      if ( typeof iconOpts === 'string' || iconOpts instanceof String ) iconContainer.innerHTML = new String(iconOpts).valueOf()

      if ( typeof iconOpts === 'object' ) {

        const { tagName = 'i', className, text, color = mainColor } = iconOpts

        const iconElement: HTMLElement = this._createHTMLElement({ tagName, className, text });
        
        if ( color ) iconElement.style.color = color;

        iconContainer.appendChild(iconElement);
        
      }
      
      wrapper.appendChild(iconContainer);

    }

    wrapper.appendChild(message);
    notificationElem.appendChild(wrapper);

    // Add ripple if applicable, else just paint the full toast
    if (mainColor) {
      if (options.ripple) {
        ripple.style.background = mainColor;
        notificationElem.appendChild(ripple);
      } else {
        notificationElem.style.background = mainColor;
      }
    }

    // Add dismiss button
    if (options.dismissible) {
      const dismissWrapper = this._createHTMLElement({ tagName: 'div', className: 'notyf__dismiss' });
      const dismissButton = this._createHTMLElement({
        tagName: 'button',
        className: 'notyf__dismiss-btn',
      }) as HTMLButtonElement;
      dismissWrapper.appendChild(dismissButton);
      wrapper.appendChild(dismissWrapper);
      notificationElem.classList.add(`notyf__toast--dismissible`);
      dismissButton.addEventListener('click', (event) => {
        this.events[NotyfEvent.Dismiss]?.({ target: notification, event });
        event.stopPropagation();
      });
    }

    notificationElem.addEventListener('click', (event) =>
      this.events[NotyfEvent.Click]?.({ target: notification, event }),
    );

    // Pause countdown while the user is hovering over a toast. Both the
    // non-bubbling enter/leave pair and the bubbling over/out pair are handled
    // so that mouse, touch and synthetic events all behave consistently.
    notificationElem.addEventListener('mouseenter', (event) =>
      this.events[NotyfEvent.MouseEnter]?.({ target: notification, event }),
    );
    notificationElem.addEventListener('mouseleave', (event) =>
      this.events[NotyfEvent.MouseLeave]?.({ target: notification, event }),
    );
    notificationElem.addEventListener('mouseover', (event) =>
      this.events[NotyfEvent.MouseEnter]?.({ target: notification, event }),
    );
    notificationElem.addEventListener('mouseout', (event) => {
      const related = (event as MouseEvent).relatedTarget as Node | null;
      if (!related || !notificationElem.contains(related)) {
        this.events[NotyfEvent.MouseLeave]?.({ target: notification, event });
      }
    });

    // Adjust margins depending on whether its an upper or lower notification
    const className = this.getYPosition(options) === 'top' ? 'upper' : 'lower';
    notificationElem.classList.add(`notyf__toast--${className}`);
    return notificationElem;
  }

  private _createHTMLElement({
    tagName,
    className,
    text,
  }: {
    tagName: keyof ElementTagNameMap;
    className?: string;
    text?: string;
  }): HTMLElement {
    const elem = document.createElement(tagName);
    if (className) {
      elem.className = className;
    }
    elem.textContent = text || null;
    return elem;
  }

  /**
   * Creates an invisible container which will announce the notyfs to
   * screen readers
   */
  private _createA11yContainer() {
    const a11yContainer = this._createHTMLElement({ tagName: 'div', className: 'notyf-announcer' });
    a11yContainer.setAttribute('aria-atomic', 'true');
    a11yContainer.setAttribute('aria-live', 'polite');
    // Set the a11y container to be visible hidden. Can't use display: none as
    // screen readers won't read it.
    a11yContainer.style.border = '0';
    a11yContainer.style.clip = 'rect(0 0 0 0)';
    a11yContainer.style.height = '1px';
    a11yContainer.style.margin = '-1px';
    a11yContainer.style.overflow = 'hidden';
    a11yContainer.style.padding = '0';
    a11yContainer.style.position = 'absolute';
    a11yContainer.style.width = '1px';
    a11yContainer.style.outline = '0';
    document.body.appendChild(a11yContainer);
    this.a11yContainer = a11yContainer;
  }

  /**
   * Announces a message to screenreaders.
   */
  private _announce(message: string) {
    this.a11yContainer.textContent = '';

    // This 100ms timeout is necessary for some browser + screen-reader combinations:
    // - Both JAWS and NVDA over IE11 will not announce anything without a non-zero timeout.
    // - With Chrome and IE11 with NVDA or JAWS, a repeated (identical) message won't be read a
    //   second time without clearing and then using a non-zero delay.
    // (using JAWS 17 at time of this writing).
    // https://github.com/angular/material2/blob/master/src/cdk/a11y/live-announcer/live-announcer.ts
    scheduleTimeout(100, () => {
      this.a11yContainer.textContent = message;
    });
  }

  /**
   * Determine which animationend event is supported
   */
  private _getAnimationEndEventName(): string {
    const el = document.createElement('_fake');
    const transitions: { [key: string]: string } = {
      MozTransition: 'animationend',
      OTransition: 'oAnimationEnd',
      WebkitTransition: 'webkitAnimationEnd',
      transition: 'animationend',
    };
    let t: any;
    for (t in transitions) {
      if (el.style[t] !== undefined) {
        return transitions[t];
      }
    }
    // No supported animation end event. Using "animationend" as a fallback
    return 'animationend';
  }
}
