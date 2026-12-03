describe(".triggerCommand()", function () {

  beforeEach(function () {
    base.append('<div class="cmd-root"><div class="cmd-mid"><button class="cmd-leaf">go</button></div></div>');
  });

  afterEach(function () {
    u('.cmd-root').offCommand('cmd');
    u('.cmd-mid').offCommand('cmd');
    u('.cmd-leaf').offCommand('cmd');
    u('.cmd-root').remove();
  });

  it("should be a function", function () {
    isFn(base.triggerCommand);
  });

  it("returns a Promise", function () {
    expect(u('.cmd-leaf').triggerCommand('cmd') instanceof Promise).to.equal(true);
  });

  it("passes the detail to the handler", async function () {
    var seen;
    u('.cmd-root').onCommand('cmd', function (command, detail) {
      seen = detail;
    });
    await u('.cmd-leaf').triggerCommand('cmd', { id: 3 });
    same(seen, { id: 3 });
  });

  it("lets a handler stop later propagation", async function () {
    var runs = [];
    u('.cmd-root').onCommand('cmd', function () { runs.push('root'); });
    u('.cmd-leaf').onCommand('cmd', function (command) {
      runs.push('leaf');
      command.stopPropagation();
    });
    await u('.cmd-leaf').triggerCommand('cmd');
    same(runs, ['leaf']);
  });

  it("runs the default action once when nothing prevents it", async function () {
    var calls = 0;
    await u('.cmd-leaf').triggerCommand('cmd', null, function () { calls++; });
    expect(calls).to.equal(1);
  });

  it("does not run the default action when preventDefault is called", async function () {
    var calls = 0;
    u('.cmd-root').onCommand('cmd', function (command) { command.preventDefault(); });
    await u('.cmd-leaf').triggerCommand('cmd', null, function () { calls++; });
    expect(calls).to.equal(0);
  });

  it("rejects with the original error", async function () {
    var boom = new Error('boom');
    u('.cmd-root').onCommand('cmd', function () { throw boom; });
    var caught = null;
    try {
      await u('.cmd-leaf').triggerCommand('cmd');
    } catch (error) {
      caught = error;
    }
    expect(caught).to.equal(boom);
  });

  it("defers handlers registered during propagation to the next command", async function () {
    var runs = [];
    function late() { runs.push('late'); }
    u('.cmd-root').onCommand('cmd', function () {
      runs.push('first');
      u('.cmd-leaf').onCommand('cmd', late);
    });
    await u('.cmd-leaf').triggerCommand('cmd');
    same(runs, ['first']);
    u('.cmd-root').offCommand('cmd');
    await u('.cmd-leaf').triggerCommand('cmd');
    same(runs, ['first', 'late']);
  });

  it("keeps nested triggers of the same command independent", async function () {
    var log = [];
    u('.cmd-root').onCommand('cmd', async function (command, detail) {
      log.push('outer:' + detail);
      if (detail === 'outer') {
        await u('.cmd-leaf').triggerCommand('cmd', 'inner');
        log.push('outer-resumed');
      }
    });
    await u('.cmd-leaf').triggerCommand('cmd', 'outer');
    same(log, ['outer:outer', 'outer:inner', 'outer-resumed']);
  });

  it("does not affect native events", async function () {
    var clicks = 0;
    u('.cmd-leaf').on('click', function () { clicks++; });
    u('.cmd-leaf').trigger('click');
    expect(clicks).to.equal(1);
  });
});
