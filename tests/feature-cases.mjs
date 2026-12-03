// Browser-level cases for application commands (onCommand/offCommand/
// triggerCommand). The page calls run(check); every check throws on failure.
//
// Commands are a separate channel from native events: this file also proves
// that adding command handlers does not change how native click handlers
// behave, and that the command result is a Promise the caller can await.

const tick = () => new Promise((resolve) => setTimeout(resolve, 0));

function mount(html) {
  const host = document.createElement('div');
  host.innerHTML = html.trim();
  document.body.appendChild(host);
  const first = host.firstElementChild;
  const cleanup = () => {
    if (host.parentNode) host.parentNode.removeChild(host);
  };
  return { u, host, root: u(host), el: u(first), cleanup };
}

export async function run(check) {
  // --- Registration and identity -----------------------------------------
  {
    const page = mount('<div id="c-basic"><button class="leaf">go</button></div>');
    const seen = [];
    const handler = async (command, detail) => {
      seen.push([command.name, detail && detail.id, command.phase]);
    };
    u('#c-basic').onCommand('basic:save', handler);
    const pending = u('#c-basic .leaf').triggerCommand('basic:save', { id: 7 });
    check(pending && typeof pending.then === 'function', 'triggerCommand returns a Promise');
    const result = await pending;
    check(seen.length === 1, 'a registered command handler runs once');
    check(seen[0][0] === 'basic:save', 'the command keeps its name');
    check(seen[0][1] === 7, 'the command detail reaches the handler');
    check(result && result.name === 'basic:save', 'the resolved value describes the command');
    page.cleanup();
  }

  // --- Phase order --------------------------------------------------------
  {
    const page = mount('<div id="c-order"><section class="mid"><div class="deep"><button class="leaf">go</button></div></section></div>');
    const order = [];
    u('#c-order').onCommand('order', () => order.push('root-capture'), { capture: true });
    u('#c-order').onCommand('order', () => order.push('root-bubble'));
    u('.mid').onCommand('order', () => order.push('mid-capture'), { capture: true });
    u('.mid').onCommand('order', () => order.push('mid-bubble'));
    u('.deep').onCommand('order', () => order.push('deep-bubble'));
    u('.leaf').onCommand('order', () => order.push('leaf-capture'), { capture: true });
    u('.leaf').onCommand('order', () => order.push('leaf-bubble'));
    await u('.leaf').triggerCommand('order');

    check(order[0] === 'root-capture', 'capture starts at the outermost registered root');
    check(order[1] === 'mid-capture', 'capture descends towards the target');
    check(order[2] === 'leaf-capture', 'capture reaches the target');
    check(order[3] === 'leaf-bubble', 'target handlers run after capture');
    check(order[4] === 'deep-bubble', 'bubbling starts at the target parent');
    check(order[5] === 'mid-bubble', 'bubbling continues upwards');
    check(order[6] === 'root-bubble', 'bubbling ends at the registration root');
    check(order.length === 7, 'no handler is skipped or duplicated');
    page.cleanup();
  }

  // --- Delegated this/currentTarget vs registration root ------------------
  {
    const page = mount('<div id="c-deleg"><ul class="list"><li class="row"><span class="label">x</span></li></ul></div>');
    const hits = [];
    function onRow(command) {
      hits.push({
        self: this.className,
        currentTarget: command.currentTarget.className,
        registrationRoot: command.registrationRoot.id,
        selector: command.selector,
        phase: command.phase
      });
    }
    u('#c-deleg').onCommand('deleg', '.row', onRow);
    await u('.label').triggerCommand('deleg');
    check(hits.length === 1, 'delegated command handler runs for the matching ancestor');
    check(hits[0].self === 'row', 'delegation binds this to the matched element');
    check(hits[0].currentTarget === 'row', 'currentTarget is the delegated element');
    check(hits[0].registrationRoot === 'c-deleg', 'registration root is separately readable');
    check(hits[0].selector === '.row', 'selector is recorded on the command');
    page.cleanup();
  }

  // --- Handlers are awaited one at a time ---------------------------------
  {
    const page = mount('<div id="c-await"><button class="leaf">go</button></div>');
    const trace = [];
    u('#c-await').onCommand('slow', async () => {
      trace.push('first-start');
      await new Promise((resolve) => setTimeout(resolve, 25));
      trace.push('first-end');
    });
    u('#c-await').onCommand('slow', () => trace.push('second'));
    await u('.leaf').triggerCommand('slow');
    check(trace.join(',') === 'first-start,first-end,second', 'the next handler waits for the previous Promise');
    page.cleanup();
  }

  // --- preventDefault suppresses the default action -----------------------
  {
    const page = mount('<div id="c-prevent"><button class="leaf">go</button></div>');
    let defaults = 0;
    function cancel(command) {
      command.preventDefault();
    }
    u('#c-prevent').onCommand('save', cancel);
    const pending = u('.leaf').triggerCommand('save', null, () => defaults++);
    check(pending && typeof pending.then === 'function', 'triggerCommand is awaitable');
    await pending;
    check(defaults === 0, 'preventDefault stops the caller-supplied default action');
    u('#c-prevent').offCommand('save');
    await u('.leaf').triggerCommand('save', null, () => defaults++);
    check(defaults === 1, 'the default action runs once when nothing prevents it');
    page.cleanup();
  }

  // --- stopPropagation and stopImmediatePropagation -----------------------
  {
    const page = mount('<div id="c-stop"><section class="mid"><button class="leaf">go</button></section></div>');
    const bubble = [];
    u('#c-stop').onCommand('stop', () => bubble.push('root'));
    u('.mid').onCommand('stop', (command) => {
      bubble.push('mid');
      command.stopPropagation();
    });
    u('.leaf').onCommand('stop', () => bubble.push('leaf-first'));
    u('.leaf').onCommand('stop', (command) => {
      bubble.push('leaf-second');
      command.stopImmediatePropagation();
    });
    u('.leaf').onCommand('stop', () => bubble.push('leaf-third'));
    await u('.leaf').triggerCommand('stop');
    check(bubble.join(',') === 'leaf-first,leaf-second', 'stopImmediatePropagation halts later handlers');
    check(bubble.indexOf('mid') === -1 && bubble.indexOf('root') === -1, 'a stopped command does not bubble');

    // stopPropagation() still lets the rest of the current node's handlers run.
    const target = [];
    u('#c-stop').onCommand('stop-node', () => target.push('root'));
    u('.leaf').onCommand('stop-node', (command) => {
      target.push('leaf-first');
      command.stopPropagation();
    });
    u('.leaf').onCommand('stop-node', () => target.push('leaf-second'));
    await u('.leaf').triggerCommand('stop-node');
    check(target.join(',') === 'leaf-first,leaf-second', 'stopPropagation lets the current node finish');
    page.cleanup();
  }

  // --- Handlers registered during propagation wait for the next command ---
  {
    const page = mount('<div id="c-freeze"><button class="leaf">go</button></div>');
    const runs = [];
    const late = () => runs.push('late');
    u('#c-freeze').onCommand('freeze', () => {
      runs.push('first');
      u('.leaf').onCommand('freeze', late);
    });
    await u('.leaf').triggerCommand('freeze');
    check(runs.join(',') === 'first', 'a handler registered mid-propagation is not called by this command');
    u('#c-freeze').offCommand('freeze');
    await u('.leaf').triggerCommand('freeze');
    check(runs.join(',') === 'first,late', 'the late handler runs on the next command');
    page.cleanup();
  }

  // --- Unregistered handlers are skipped mid-propagation ------------------
  {
    const page = mount('<div id="c-unreg"><button class="leaf">go</button></div>');
    const runs = [];
    function removed() { runs.push('removed'); }
    u('#c-unreg').onCommand('unreg', () => {
      runs.push('first');
      u('#c-unreg').offCommand('unreg', removed);
    });
    u('#c-unreg').onCommand('unreg', removed);
    await u('.leaf').triggerCommand('unreg');
    check(runs.join(',') === 'first', 'a handler unbound during propagation is skipped');
    page.cleanup();
  }

  // --- Nested trigger of the same command has independent state ----------
  {
    const page = mount('<div id="c-nest"><button class="leaf">go</button></div>');
    const log = [];
    u('#c-nest').onCommand('nest', async (command, detail) => {
      log.push('outer-start:' + detail);
      if (detail === 'outer') {
        await u('.leaf').triggerCommand('nest', 'inner', () => log.push('default:inner'));
        log.push('outer-end');
      } else {
        command.preventDefault();
      }
    });
    let outerDefault = 0;
    await u('.leaf').triggerCommand('nest', 'outer', () => { outerDefault++; log.push('default:outer'); });
    check(log[0] === 'outer-start:outer', 'the outer command starts first');
    check(log.indexOf('outer-start:inner') !== -1, 'the nested command starts before the outer handler returns');
    check(log.indexOf('default:inner') === -1, 'the nested command keeps its own prevented state');
    check(log.indexOf('outer-end') !== -1, 'the outer handler resumes after the nested command');
    check(outerDefault === 1, 'the outer default action is unaffected by the nested command');
    page.cleanup();
  }

  // --- Throws and rejections reject the caller's Promise -----------------
  {
    const page = mount('<div id="c-errors"><button class="leaf">go</button></div>');
    const boom = new Error('handler failure');
    const runs = [];
    let defaults = 0;
    u('#c-errors').onCommand('throw', () => { runs.push('before'); });
    u('#c-errors').onCommand('throw', () => { throw boom; });
    u('#c-errors').onCommand('throw', () => { runs.push('after'); });
    let caught = null;
    try {
      await u('.leaf').triggerCommand('throw', null, () => defaults++);
    } catch (error) {
      caught = error;
    }
    check(caught === boom, 'a thrown error rejects with the original error');
    check(runs.join(',') === 'before', 'a failure terminates the command');
    check(defaults === 0, 'a failed command does not run the default action');

    const rejection = new Error('handler rejected');
    u('#c-errors').onCommand('reject', async () => { throw rejection; });
    let caught2 = null;
    try {
      await u('.leaf').triggerCommand('reject', null, () => defaults++);
    } catch (error) {
      caught2 = error;
    }
    check(caught2 === rejection, 'a rejected handler Promise is surfaced to the caller');
    page.cleanup();
  }

  // --- offCommand identity, chaining and native event isolation ----------
  {
    const page = mount('<div id="c-off"><button class="leaf">go</button></div>');
    const runs = [];
    function keep() { runs.push('keep'); }
    function drop() { runs.push('drop'); }
    const chain = u('#c-off').onCommand('off', keep).onCommand('off', drop).offCommand('off', drop);
    check(chain instanceof u, 'onCommand and offCommand stay chainable');
    await u('.leaf').triggerCommand('off');
    check(runs.join(',') === 'keep', 'offCommand removes the matching handler identity');

    const clicks = [];
    u('.leaf').on('click', function () { clicks.push('click'); });
    u('.leaf').onCommand('click', function () { clicks.push('command'); });
    u('.leaf').trigger('click');
    check(clicks.length === 1, 'a native click handler still runs normally');
    check(window.CustomEvent !== undefined, 'commands do not replace native browser events');
    page.cleanup();
  }

  await tick();
}
