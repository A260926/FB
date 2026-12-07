// @flow

import * as React from 'react';
import * as ReactDOM from 'react-dom';
import {
  registerScrollListener,
  unregisterScrollListener,
} from './utils/onScroll';
import {
  getDimensions,
  getPositionOffset,
  getScrollOffset,
} from './utils/dimensions';
import createDetectElementResize from '../vendor/detectElementResize';

type Props = {
  /**
   * Function responsible for rendering children.
   * This function should implement the following signature:
   * ({ height, isScrolling, scrollLeft, scrollTop, width }) => PropTypes.element
   */
  children: ({
    onChildScroll: ({scrollTop: number}) => void,
    registerChild: (?Element) => void,
    height: number,
    isScrolling: boolean,
    scrollLeft: number,
    scrollTop: number,
    width: number,
  }) => React.Node,

  /** Callback to be invoked on-resize: ({ height, width }) */
  onResize: ({height: number, width: number}) => void,

  /** Callback to be invoked on-scroll: ({ scrollLeft, scrollTop }) */
  onScroll: ({scrollLeft: number, scrollTop: number}) => void,

  /** Element to attach scroll event listeners. Defaults to window. */
  scrollElement: ?(typeof window | Element),
  /**
   * Wait this amount of time after the last scroll event before resetting child `pointer-events`.
   */
  scrollingResetTimeInterval: number,

  /** Height used for server-side rendering */
  serverHeight: number,

  /** Width used for server-side rendering */
  serverWidth: number,
};

type State = {
  height: number,
  width: number,
  isScrolling: boolean,
  scrollLeft: number,
  scrollTop: number,
};

type ResizeHandler = (element: Element, onResize: () => void) => void;

type DetectElementResize = {
  addResizeListener: ResizeHandler,
  removeResizeListener: ResizeHandler,
};

/**
 * Specifies the number of miliseconds during which to disable pointer events while a scroll is in progress.
 * This improves performance and makes scrolling smoother.
 */
export const IS_SCROLLING_TIMEOUT = 150;

const getWindow = () => (typeof window !== 'undefined' ? window : undefined);

export default class WindowScroller extends React.PureComponent<Props, State> {
  static defaultProps = {
    onResize: () => {},
    onScroll: () => {},
    scrollingResetTimeInterval: IS_SCROLLING_TIMEOUT,
    scrollElement: getWindow(),
    serverHeight: 0,
    serverWidth: 0,
  };

  _window = getWindow();
  _isMounted = false;
  _positionFromTop = 0;
  _positionFromLeft = 0;
  _detectElementResize: DetectElementResize;
  _child: ?Element;

  state = {
    ...getDimensions(this.props.scrollElement, this.props),
    isScrolling: false,
    scrollLeft: 0,
    scrollTop: 0,
  };

  updatePosition(scrollElement: ?Element = this.props.scrollElement) {
    const {onResize} = this.props;
    const {height, width, isScrolling, scrollLeft, scrollTop} = this.state;

    const thisNode = this._child || ReactDOM.findDOMNode(this);

    let nextScrollLeft = scrollLeft;
    let nextScrollTop = scrollTop;
    let nextIsScrolling = isScrolling;

    if (scrollElement) {
      if (thisNode instanceof Element) {
        const offset = getPositionOffset(thisNode, scrollElement);
        this._positionFromTop = offset.top;
        this._positionFromLeft = offset.left;
      }

      // Keep the reported coordinates in sync with the host's current scroll
      // position. This matters when attaching to an already-scrolled host
      // (either at mount time or during a scrollElement migration).
      const scrollOffset = getScrollOffset(scrollElement);
      nextScrollLeft = Math.max(
        0,
        scrollOffset.left - this._positionFromLeft,
      );
      nextScrollTop = Math.max(0, scrollOffset.top - this._positionFromTop);
    } else {
      // Without a host there is no relative scroll position and no scrolling.
      this._positionFromTop = 0;
      this._positionFromLeft = 0;
      nextScrollLeft = 0;
      nextScrollTop = 0;
      nextIsScrolling = false;
    }

    const dimensions = getDimensions(scrollElement, this.props);
    const dimensionsChanged =
      height !== dimensions.height || width !== dimensions.width;
    const scrollChanged =
      nextScrollLeft !== scrollLeft || nextScrollTop !== scrollTop;
    const isScrollingChanged = nextIsScrolling !== isScrolling;

    if (
      dimensionsChanged ||
      scrollChanged ||
      isScrollingChanged
    ) {
      this.setState({
        height: dimensions.height,
        width: dimensions.width,
        scrollLeft: nextScrollLeft,
        scrollTop: nextScrollTop,
        isScrolling: nextIsScrolling,
      });
    }

    if (dimensionsChanged) {
      onResize({
        height: dimensions.height,
        width: dimensions.width,
      });
    }
  }

  componentDidMount() {
    const scrollElement = this.props.scrollElement;

    this._detectElementResize = createDetectElementResize();

    this.updatePosition(scrollElement);

    if (scrollElement) {
      registerScrollListener(this, scrollElement);
      this._registerResizeListener(scrollElement);
    }

    this._isMounted = true;
  }

  componentDidUpdate(prevProps: Props, prevState: State) {
    const {scrollElement} = this.props;
    const {scrollElement: prevScrollElement} = prevProps;

    if (prevScrollElement !== scrollElement) {
      // Every transition is a full hand-off, including A -> null -> B -> window
      // and transitions where either side is null. The old host loses this
      // instance's scroll and resize listeners (and, when it was the last
      // subscriber, its host group and pending reset) before the new host is
      // wired up.
      if (prevScrollElement) {
        unregisterScrollListener(this, prevScrollElement);
        this._unregisterResizeListener(prevScrollElement);
      }

      if (scrollElement) {
        registerScrollListener(this, scrollElement);
        this._registerResizeListener(scrollElement);
      }

      // Recompute relative offsets and coordinates for the new host
      // immediately instead of waiting for the next user scroll.
      this.updatePosition(scrollElement);

      // A queued reset from the previous host must not leave the migrated
      // instance reporting isScrolling; the new host starts out quiet.
      if (this.state.isScrolling) {
        this.setState({isScrolling: false});
      }
    }
  }

  componentWillUnmount() {
    const scrollElement = this.props.scrollElement;
    if (scrollElement) {
      unregisterScrollListener(this, scrollElement);
      this._unregisterResizeListener(scrollElement);
    }

    this._isMounted = false;
  }

  render() {
    const {children} = this.props;
    const {isScrolling, scrollTop, scrollLeft, height, width} = this.state;

    return children({
      onChildScroll: this._onChildScroll,
      registerChild: this._registerChild,
      height,
      isScrolling,
      scrollLeft,
      scrollTop,
      width,
    });
  }

  _registerChild = element => {
    if (element && !(element instanceof Element)) {
      console.warn(
        'WindowScroller registerChild expects to be passed Element or null',
      );
    }
    this._child = element;
    this.updatePosition();
  };

  _onChildScroll = ({scrollTop}) => {
    if (this.state.scrollTop === scrollTop) {
      return;
    }

    const scrollElement = this.props.scrollElement;
    if (scrollElement) {
      if (typeof scrollElement.scrollTo === 'function') {
        scrollElement.scrollTo(0, scrollTop + this._positionFromTop);
      } else {
        scrollElement.scrollTop = scrollTop + this._positionFromTop;
      }
    }
  };

  _registerResizeListener = element => {
    if (element === window) {
      window.addEventListener('resize', this._onResize, false);
    } else {
      this._detectElementResize.addResizeListener(element, this._onResize);
    }
  };

  _unregisterResizeListener = element => {
    if (element === window) {
      window.removeEventListener('resize', this._onResize, false);
    } else if (element) {
      this._detectElementResize.removeResizeListener(element, this._onResize);
    }
  };

  _onResize = () => {
    this.updatePosition();
  };

  // Referenced by utils/onScroll
  __handleWindowScrollEvent = (scrollElement: Element = this.props.scrollElement) => {
    if (!this._isMounted) {
      return;
    }

    // A scroll event queued for the host this instance used to be attached to
    // must not update the instance after it has migrated elsewhere.
    if (!scrollElement || scrollElement !== this.props.scrollElement) {
      return;
    }

    const {onScroll} = this.props;

    const scrollOffset = getScrollOffset(scrollElement);
    const scrollLeft = Math.max(
      0,
      scrollOffset.left - this._positionFromLeft,
    );
    const scrollTop = Math.max(0, scrollOffset.top - this._positionFromTop);

    this.setState({
      isScrolling: true,
      scrollLeft,
      scrollTop,
    });

    onScroll({
      scrollLeft,
      scrollTop,
    });
  };

  // Referenced by utils/onScroll
  __resetIsScrolling = (scrollElement: Element = this.props.scrollElement) => {
    if (!this._isMounted) {
      return;
    }

    // Only the quiet period of the host this instance is currently attached to
    // may reset it. A reset queued by a previous host is ignored.
    if (!scrollElement || scrollElement !== this.props.scrollElement) {
      return;
    }

    this.setState({
      isScrolling: false,
    });
  };
}
