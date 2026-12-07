import { setTimeout, clearTimeout } from './index.js';
describe('setTimeout/clearTimeout', function () {
  it('should setTimeout/clearTimeout', function () {
    var triggered = false;
    var timerId = setTimeout(function () {
      triggered = true;
    }, 0);
    clearTimeout(timerId);
    setTimeout(function () {
      if (triggered !== false) {
        throw new Error('The timer shouldn\'t have been triggered');
      }
    }, 100);
  });
});
//# sourceMappingURL=index.test.js.map