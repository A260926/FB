describe(".onCommand()", function () {

  beforeEach(function () {
    base.append('<div class="cmd-root"><div class="cmd-mid"><button class="cmd-leaf">go</button></div></div>');
  });

  afterEach(function () {
    u('.cmd-root').offCommand('cmd');
    u('.cmd-mid').offCommand('cmd');
    u('.cmd-leaf').offCommand('cmd');
    u('.cmd-root').remove();
  });

  it("should be defined", function () {
    isFn(base.onCommand);
  });

  it("can be chained", function () {
    expect(u('.cmd-leaf').onCommand('cmd', function () {}) instanceof u).to.equal(true);
  });

  it("runs a handler with the command name and detail", async function () {
    var seen;
    u('.cmd-root').onCommand('cmd', function (command, detail) {
      seen = [command.name, detail];
    });
    await u('.cmd-leaf').triggerCommand('cmd', 'data');
    same(seen, ['cmd', 'data']);
  });

  it("runs handlers in capture, target and bubble order", async function () {
    var order = [];
    u('.cmd-root').onCommand('cmd', function () { order.push('root-capture'); }, { capture: true });
    u('.cmd-root').onCommand('cmd', function () { order.push('root-bubble'); });
    u('.cmd-mid').onCommand('cmd', function () { order.push('mid-capture'); }, { capture: true });
    u('.cmd-mid').onCommand('cmd', function () { order.push('mid-bubble'); });
    u('.cmd-leaf').onCommand('cmd', function () { order.push('leaf'); });
    await u('.cmd-leaf').triggerCommand('cmd');
    same(order, ['root-capture', 'mid-capture', 'leaf', 'mid-bubble', 'root-bubble']);
  });

  it("supports delegation with this/currentTarget and registration root", async function () {
    var hit;
    u('.cmd-root').onCommand('cmd', '.cmd-leaf', function (command) {
      hit = {
        self: this.className,
        currentTarget: command.currentTarget.className,
        root: command.registrationRoot.className,
        selector: command.selector
      };
    });
    await u('.cmd-leaf').triggerCommand('cmd');
    same(hit, { self: 'cmd-leaf', currentTarget: 'cmd-leaf', root: 'cmd-root', selector: '.cmd-leaf' });
  });

  it("waits for the previous handler's Promise", async function () {
    var order = [];
    u('.cmd-root').onCommand('cmd', function () {
      order.push('first-start');
      return new Promise(function (resolve) {
        setTimeout(function () {
          order.push('first-end');
          resolve();
        }, 10);
      });
    });
    u('.cmd-root').onCommand('cmd', function () {
      order.push('second');
    });
    await u('.cmd-leaf').triggerCommand('cmd');
    same(order, ['first-start', 'first-end', 'second']);
  });
});
