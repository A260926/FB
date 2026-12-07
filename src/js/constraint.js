/* globals TetherBase */

const {
  getBounds,
  isClippingOverflow,
  extend,
  addClass,
  removeClass,
  updateClasses,
  defer
} = TetherBase.Utils;

const BOUNDS_FORMAT = ['left', 'top', 'right', 'bottom'];

const CLIPPING_MARKER = 'tether-clipping-empty';

const AXES = ['x', 'y'];

const AXIS_START = {x: 'Left', y: 'Top'};
const AXIS_END = {x: 'Right', y: 'Bottom'};

// Visible area contributed by each clipping ancestor, evaluated per axis:
// auto, scroll, overlay, hidden and clip tighten the axis; visible does not.
function tetherClippedByAxis(style, axis) {
  // Prefer the per-axis computed value.  Only fall back to the shorthand when
  // the browser does not compute overflowX/overflowY separately.
  const longhand = style[axis === 'x' ? 'overflowX' : 'overflowY'];
  if (typeof longhand === 'string' && longhand !== '') {
    return isClippingOverflow(longhand);
  }

  return isClippingOverflow(style.overflow);
}

// Client area of a clipping ancestor in document coordinates: the clientLeft/
// clientTop/clientWidth/clientHeight box, so borders and scrollbars (which are
// excluded from clientWidth/clientHeight) are not part of the visible area.
function getClientBounds(node) {
  const bounds = getBounds(node);
  const out = {
    left: bounds.left + node.clientLeft,
    top: bounds.top + node.clientTop
  };

  out.right = out.left + node.clientWidth;
  out.bottom = out.top + node.clientHeight;

  if (node.ownerDocument !== document) {
    let win = node.ownerDocument.defaultView;
    out.left += win.pageXOffset;
    out.right += win.pageXOffset;
    out.top += win.pageYOffset;
    out.bottom += win.pageYOffset;
  }

  return out;
}

function getClippingRect(tether) {
  const doc = tether.target.ownerDocument;
  const win = doc.defaultView;

  // Start from the layout viewport, in document coordinates.
  const rect = {
    left: win.pageXOffset,
    top: win.pageYOffset,
    right: win.pageXOffset + doc.documentElement.clientWidth,
    bottom: win.pageYOffset + doc.documentElement.clientHeight
  };

  (tether.clippingParents || []).forEach(node => {
    const style = getComputedStyle(node);
    const bounds = getClientBounds(node);

    AXES.forEach(axis => {
      if (!tetherClippedByAxis(style, axis)) {
        return;
      }

      const start = AXIS_START[axis].toLowerCase();
      const end = AXIS_END[axis].toLowerCase();
      rect[start] = Math.max(rect[start], bounds[start]);
      rect[end] = Math.min(rect[end], bounds[end]);
    });
  });

  return rect;
}

function getBoundingRect(tether, to) {
  if (to === 'scrollParent') {
    to = tether.scrollParents[0];
  } else if (to === 'window') {
    to = [pageXOffset, pageYOffset, innerWidth + pageXOffset, innerHeight + pageYOffset];
  } else if (to === 'clippingParents') {
    const rect = getClippingRect(tether);
    return [rect.left, rect.top, rect.right, rect.bottom];
  }

  if (to === document) {
    to = to.documentElement;
  }

  if (typeof to.nodeType !== 'undefined') {
    const node = to;
    const size = getBounds(to);
    const pos = size;
    const style = getComputedStyle(to);

    to = [pos.left, pos.top, size.width + pos.left, size.height + pos.top];
  
    // Account any parent Frames scroll offset
    if (node.ownerDocument !== document) {
      let win = node.ownerDocument.defaultView;
      to[0] += win.pageXOffset;
      to[1] += win.pageYOffset;
      to[2] += win.pageXOffset;
      to[3] += win.pageYOffset;
    }
  
    BOUNDS_FORMAT.forEach((side, i) => {
      side = side[0].toUpperCase() + side.substr(1);
      if (side === 'Top' || side === 'Left') {
        to[i] += parseFloat(style[`border${ side }Width`]);
      } else {
        to[i] -= parseFloat(style[`border${ side }Width`]);
      }
    });
  }

  return to;
}

TetherBase.modules.push({
  position({top, left, targetAttachment}) {
    if (!this.options.constraints) {
      return true;
    }

    let {height, width} = this.cache('element-bounds', () => {
      return getBounds(this.element);
    });

    if (width === 0 && height === 0 && typeof this.lastSize !== 'undefined') {
      // Handle the item getting hidden as a result of our positioning without glitching
      // the classes in and out
      ({width, height} = this.lastSize);
    }

    const targetSize = this.cache('target-bounds', () => {
      return this.getTargetBounds();
    });

    const {height: targetHeight, width: targetWidth} = targetSize;

    // tether-clipping-empty belongs to the element and is maintained outside of
    // the deferred pinned/out-of-bounds class update.
    const allClasses = [this.getClass('pinned'), this.getClass('out-of-bounds')];

    this.options.constraints.forEach(constraint => {
      const {outOfBoundsClass, pinnedClass} = constraint;
      if (outOfBoundsClass) {
        allClasses.push(outOfBoundsClass);
      }
      if (pinnedClass) {
        allClasses.push(pinnedClass);
      }
    });

    allClasses.forEach(cls => {
      ['left', 'top', 'right', 'bottom'].forEach(side => {
        allClasses.push(`${ cls }-${ side }`);
      });
    });

    const addClasses = [];

    const tAttachment = extend({}, targetAttachment);
    const eAttachment = extend({}, this.attachment);

    // A 'clippingParents' constraint is resolved once, before any flipping or
    // pinning, so the several ancestors form a single visible area rather than
    // one constraint per ancestor.
    const clippingBounds = [];
    let clippingEmpty = false;

    this.options.constraints.forEach((constraint, i) => {
      if (constraint.to !== 'clippingParents') {
        return;
      }

      const bounds = getBoundingRect(this, 'clippingParents');
      clippingBounds[i] = bounds;
      if (bounds[0] >= bounds[2] || bounds[1] >= bounds[3]) {
        clippingEmpty = true;
      }
    });

    if (clippingEmpty) {
      // Nothing of the element can be visible.  Keep the previous finite
      // position (or leave the element alone if it has never been positioned)
      // and advertise the state instead of producing nonsense bounds.
      // Returning false stops Tether before it moves the element.
      addClass(this.element, CLIPPING_MARKER);
      return false;
    }

    // A usable intersection, or a target without clipping ancestors, clears any
    // empty marker left by an earlier configuration.
    removeClass(this.element, CLIPPING_MARKER);

    this.options.constraints.forEach((constraint, i) => {
      let {to, attachment, pin} = constraint;

      if (typeof attachment === 'undefined') {
        attachment = '';
      }

      let changeAttachX, changeAttachY;
      if (attachment.indexOf(' ') >= 0) {
        [changeAttachY, changeAttachX] = attachment.split(' ');
      } else {
        changeAttachX = changeAttachY = attachment;
      }

      const bounds = clippingBounds[i] || getBoundingRect(this, to);

      if (changeAttachY === 'target' || changeAttachY === 'both') {
        if (top < bounds[1] && tAttachment.top === 'top') {
          top += targetHeight;
          tAttachment.top = 'bottom';
        }

        if (top + height > bounds[3] && tAttachment.top === 'bottom') {
          top -= targetHeight;
          tAttachment.top = 'top';
        }
      }

      if (changeAttachY === 'together') {
        if (tAttachment.top === 'top') {
          if (eAttachment.top === 'bottom' && top < bounds[1]) {
            top += targetHeight;
            tAttachment.top = 'bottom';

            top += height;
            eAttachment.top = 'top';

          } else if (eAttachment.top === 'top' && top + height > bounds[3] && top - (height - targetHeight) >= bounds[1]) {
            top -= height - targetHeight;
            tAttachment.top = 'bottom';

            eAttachment.top = 'bottom';
          }
        }

        if (tAttachment.top === 'bottom') {
          if (eAttachment.top === 'top' && top + height > bounds[3]) {
            top -= targetHeight;
            tAttachment.top = 'top';

            top -= height;
            eAttachment.top = 'bottom';

          } else if (eAttachment.top === 'bottom'&& top < bounds[1] && top + (height*2 - targetHeight) <= bounds[3]) {
            top += height - targetHeight;
            tAttachment.top = 'top';

            eAttachment.top = 'top';

          }
        }

        if (tAttachment.top === 'middle') {
          if (top + height > bounds[3] && eAttachment.top === 'top') {
            top -= height;
            eAttachment.top = 'bottom';

          } else if (top < bounds[1] && eAttachment.top === 'bottom') {
            top += height;
            eAttachment.top = 'top';
          }
        }
      }

      if (changeAttachX === 'target' || changeAttachX === 'both') {
        if (left < bounds[0] && tAttachment.left === 'left') {
          left += targetWidth;
          tAttachment.left = 'right';
        }

        if (left + width > bounds[2] && tAttachment.left === 'right') {
          left -= targetWidth;
          tAttachment.left = 'left';
        }
      }

      if (changeAttachX === 'together') {
        if (left < bounds[0] && tAttachment.left === 'left') {
          if (eAttachment.left === 'right') {
            left += targetWidth;
            tAttachment.left = 'right';

            left += width;
            eAttachment.left = 'left';

          } else if (eAttachment.left === 'left') {
            left += targetWidth;
            tAttachment.left = 'right';

            left -= width;
            eAttachment.left = 'right';
          }

        } else if (left + width > bounds[2] && tAttachment.left === 'right') {
          if (eAttachment.left === 'left') {
            left -= targetWidth;
            tAttachment.left = 'left';

            left -= width;
            eAttachment.left = 'right';

          } else if (eAttachment.left === 'right') {
            left -= targetWidth;
            tAttachment.left = 'left';

            left += width;
            eAttachment.left = 'left';
          }

        } else if (tAttachment.left === 'center') {
          if (left + width > bounds[2] && eAttachment.left === 'left') {
            left -= width;
            eAttachment.left = 'right';

          } else if (left < bounds[0] && eAttachment.left === 'right') {
            left += width;
            eAttachment.left = 'left';
          }
        }
      }

      if (changeAttachY === 'element' || changeAttachY === 'both') {
        if (top < bounds[1] && eAttachment.top === 'bottom') {
          top += height;
          eAttachment.top = 'top';
        }

        if (top + height > bounds[3] && eAttachment.top === 'top') {
          top -= height;
          eAttachment.top = 'bottom';
        }
      }

      if (changeAttachX === 'element' || changeAttachX === 'both') {
        if (left < bounds[0]) {
          if (eAttachment.left === 'right') {
            left += width;
            eAttachment.left = 'left';
          } else if (eAttachment.left === 'center') {
            left += (width / 2);
            eAttachment.left = 'left';
          }
        }

        if (left + width > bounds[2]) {
          if (eAttachment.left === 'left') {
            left -= width;
            eAttachment.left = 'right';
          } else if (eAttachment.left === 'center') {
            left -= (width / 2);
            eAttachment.left = 'right';
          }
        }
      }

      if (typeof pin === 'string') {
        pin = pin.split(',').map(p => p.trim());
      } else if (pin === true) {
        pin = ['top', 'left', 'right', 'bottom'];
      }

      pin = pin || [];

      const pinned = [];
      const oob = [];

      if (top < bounds[1]) {
        if (pin.indexOf('top') >= 0) {
          top = bounds[1];
          pinned.push('top');
        } else {
          oob.push('top');
        }
      }

      if (top + height > bounds[3]) {
        if (pin.indexOf('bottom') >= 0) {
          top = bounds[3] - height;
          pinned.push('bottom');
        } else {
          oob.push('bottom');
        }
      }

      if (left < bounds[0]) {
        if (pin.indexOf('left') >= 0) {
          left = bounds[0];
          pinned.push('left');
        } else {
          oob.push('left');
        }
      }

      if (left + width > bounds[2]) {
        if (pin.indexOf('right') >= 0) {
          left = bounds[2] - width;
          pinned.push('right');
        } else {
          oob.push('right');
        }
      }

      // When the element is larger than the space available on one axis, the
      // ordinary checks can pin the far edge and slide the element past the
      // opposite edge (pinning bottom to bounds[3] - height puts the top above
      // bounds[1]).  If both sides of that axis may pin, settle on its start
      // edge and keep the opposite side flagged as out of bounds.
      if (to === 'clippingParents') {
        const settleOversizedAxis = (capacity, size, start, end) => {
          if (size <= capacity || pin.indexOf(start) < 0 || pin.indexOf(end) < 0) {
            return false;
          }

          for (let i = pinned.length - 1; i >= 0; --i) {
            if (pinned[i] === start || pinned[i] === end) {
              pinned.splice(i, 1);
            }
          }
          for (let i = oob.length - 1; i >= 0; --i) {
            if (oob[i] === start || oob[i] === end) {
              oob.splice(i, 1);
            }
          }

          pinned.push(start);
          oob.push(end);
          return true;
        };

        if (settleOversizedAxis(bounds[3] - bounds[1], height, 'top', 'bottom')) {
          top = bounds[1];
        }

        if (settleOversizedAxis(bounds[2] - bounds[0], width, 'left', 'right')) {
          left = bounds[0];
        }
      }

      if (pinned.length) {
        let pinnedClass;
        if (typeof this.options.pinnedClass !== 'undefined') {
          pinnedClass = this.options.pinnedClass;
        } else {
          pinnedClass = this.getClass('pinned');
        }

        addClasses.push(pinnedClass);
        pinned.forEach(side => {
          addClasses.push(`${ pinnedClass }-${ side }`);
        });
      }

      if (oob.length) {
        let oobClass;
        if (typeof this.options.outOfBoundsClass !== 'undefined') {
          oobClass = this.options.outOfBoundsClass;
        } else {
          oobClass = this.getClass('out-of-bounds');
        }

        addClasses.push(oobClass);
        oob.forEach(side => {
          addClasses.push(`${ oobClass }-${ side }`);
        });
      }

      if (pinned.indexOf('left') >= 0 || pinned.indexOf('right') >= 0) {
        eAttachment.left = tAttachment.left = false;
      }
      if (pinned.indexOf('top') >= 0 || pinned.indexOf('bottom') >= 0) {
        eAttachment.top = tAttachment.top = false;
      }

      if (tAttachment.top !== targetAttachment.top ||
          tAttachment.left !== targetAttachment.left ||
          eAttachment.top !== this.attachment.top ||
          eAttachment.left !== this.attachment.left) {
        this.updateAttachClasses(eAttachment, tAttachment);
        this.trigger('update', {
          attachment: eAttachment,
          targetAttachment: tAttachment,
        });
      }
    });

    defer(() => {
      if (!(this.options.addTargetClasses === false)) {
        updateClasses(this.target, addClasses, allClasses);
      }
      updateClasses(this.element, addClasses, allClasses);
    });

    return {top, left};
  }
});
