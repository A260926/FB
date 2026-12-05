import {
  defaultState,
  state,
  swipeLeftTransitionEnd,
  swipeRightTransitionEnd,
} from "../../src/base/internal.js";
import ListBox from "../../src/base/ListBox.js";
import SwipeCommandsMixin from "../../src/base/SwipeCommandsMixin.js";
import TouchSwipeMixin from "../../src/base/TouchSwipeMixin.js";
import TrackpadSwipeMixin from "../../src/base/TrackpadSwipeMixin.js";

const Base = SwipeCommandsMixin(
  TouchSwipeMixin(TrackpadSwipeMixin(ListBox))
);

/**
 * A candidate material review list with asynchronous swipe commands.
 *
 * With `asyncCommands` enabled (the default for this demo), reaching a swipe
 * commit condition dispatches `swipecommandrequest`; the host page shows
 * Allow/Deny buttons and settles the request's `waitUntil` promise. The list
 * itself stays focused on the lifecycle: approval runs the original commit
 * hook and the transition-end hook once; rejection springs the card back.
 *
 * This component is fully offline: cards are static markup and all styling is
 * inline or in the demo page.
 *
 * @inherits ListBox
 * @mixes SwipeCommandsMixin
 * @mixes TouchSwipeMixin
 * @mixes TrackpadSwipeMixin
 */
export default class AsyncSwipeCandidateList extends Base {
  // @ts-ignore
  get [defaultState]() {
    return Object.assign(super[defaultState] || {}, {
      asyncCommands: true,
      // Swipe left (reveals the right command) rejects a candidate: follow
      // through and collapse the card, then remove it after the animation.
      swipeLeftFollowsThrough: true,
      swipeLeftRemovesItem: true,
      // Swipe right (reveals the left command) approves: animate back to the
      // neutral position and mark the card in the transition-end hook.
      swipeRightFollowsThrough: false,
      swipeRightRemovesItem: false,
    });
  }

  [swipeLeftTransitionEnd]() {
    const item = this[state].swipeItem;
    if (item) {
      /** @type {any} */ const cast = item;
      this.dispatchEvent(
        new CustomEvent("candidate-rejected", {
          bubbles: true,
          composed: true,
          detail: { candidateId: cast.dataset ? cast.dataset.candidateId : null },
        })
      );
      item.remove();
    }
  }

  [swipeRightTransitionEnd]() {
    const item = this[state].swipeItem;
    if (item) {
      item.classList.add("is-approved");
      /** @type {any} */ const cast = item;
      this.dispatchEvent(
        new CustomEvent("candidate-approved", {
          bubbles: true,
          composed: true,
          detail: { candidateId: cast.dataset ? cast.dataset.candidateId : null },
        })
      );
    }
  }
}

customElements.define(
  "async-swipe-candidate-list",
  AsyncSwipeCandidateList
);
