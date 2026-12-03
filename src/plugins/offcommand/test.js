describe(".offCommand()", function () {

  beforeEach(function () {
    base.append('<div class="cmd-root"><button class="cmd-leaf">go</button></div>');
  });

  afterEach(function () {
    u('.cmd-root').offCommand('cmd');
    u('.cmd-root').remove();
  });

  it("should be defined", function () {
    isFn(base.offCommand);
  });

  it("can be chained", function () {
    expect(u('.cmd-root').offCommand('cmd') instanceof u).to.equal(true);
  });

  it("removes a specific handler identity", async function () {
    var runs = [];
    function keep() { runs.push('keep'); }
    function drop() { runs.push('drop'); }
    u('.cmd-root').onCommand('cmd', keep).onCommand('cmd', drop);
    u('.cmd-root').offCommand('cmd', drop);
    await u('.cmd-leaf').triggerCommand('cmd');
    same(runs, ['keep']);
  });

  it("removes a delegated handler by selector and callback", async function () {
    var runs = [];
    function keep() { runs.push('keep'); }
    function drop() { runs.push('drop'); }
    u('.cmd-root').onCommand('cmd', '.cmd-leaf', keep);
    u('.cmd-root').onCommand('cmd', '.cmd-leaf', drop);
    u('.cmd-root').offCommand('cmd', '.cmd-leaf', drop);
    await u('.cmd-leaf').triggerCommand('cmd');
    same(runs, ['keep']);
  });

  it("removes all handlers for the command when no callback is given", async function () {
    var runs = [];
    u('.cmd-root').onCommand('cmd', function () { runs.push('a'); });
    u('.cmd-root').onCommand('cmd', function () { runs.push('b'); });
    u('.cmd-root').offCommand('cmd');
    await u('.cmd-leaf').triggerCommand('cmd');
    same(runs, []);
  });
});
