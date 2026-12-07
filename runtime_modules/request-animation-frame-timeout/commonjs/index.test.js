"use strict";

var _index = require("./index.js");

describe('setTimeout/clearTimeout', function () {
  it('should setTimeout/clearTimeout', function () {
    var triggered = false;
    var timerId = (0, _index.setTimeout)(function () {
      triggered = true;
    }, 0);
    (0, _index.clearTimeout)(timerId);
    (0, _index.setTimeout)(function () {
      if (triggered !== false) {
        throw new Error('The timer shouldn\'t have been triggered');
      }
    }, 100);
  });
});
//# sourceMappingURL=index.test.js.map