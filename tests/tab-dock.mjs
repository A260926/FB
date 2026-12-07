/**
 * Browser checks for the tab docking extension.
 *
 * Exports run({jsPanel, check}). Every check gets one of the groups
 * 'membership', 'geometry' or 'lifecycle'.
 */

import '../es6module/extensions/tabs/jspanel.tabs.js';

const rect = panel => panel.getBoundingClientRect();
const near = (a, b, tolerance = 0.5) => Math.abs(a - b) <= tolerance;
const tabIds = () => Array.from(document.querySelectorAll('.jsPanel-tabbar .jsPanel-tab')).map(tab => tab.dataset.panelId);

function sendPointer(target, type, x, y) {
    target.dispatchEvent(
        new PointerEvent(type, {
            bubbles: true,
            cancelable: true,
            composed: true,
            pointerId: 1,
            pointerType: 'mouse',
            isPrimary: true,
            button: 0,
            buttons: type === 'pointerup' ? 0 : 1,
            clientX: x,
            clientY: y,
        })
    );
}

function dragBy(panel, dx, dy) {
    const handle = panel.titlebar;
    const box = handle.getBoundingClientRect();
    const x = box.left + Math.min(box.width / 2, 40);
    const y = box.top + box.height / 2;
    sendPointer(handle, 'pointerdown', x, y);
    sendPointer(document, 'pointermove', x + dx / 2, y + dy / 2);
    sendPointer(document, 'pointermove', x + dx, y + dy);
    sendPointer(document, 'pointerup', x + dx, y + dy);
}

function resizeBy(panel, dx, dy, direction = 'se') {
    const handle = panel.querySelector(`.jsPanel-resizeit-${direction}`);
    const box = handle.getBoundingClientRect();
    const x = box.left + box.width / 2;
    const y = box.top + box.height / 2;
    sendPointer(handle, 'pointerdown', x, y);
    sendPointer(document, 'pointermove', x + dx / 2, y + dy / 2);
    sendPointer(document, 'pointermove', x + dx, y + dy);
    sendPointer(document, 'pointerup', x + dx, y + dy);
}

export async function run({jsPanel, check}) {
    let seq = 0;
    const makePanel = (options = {}) => {
        seq += 1;
        return jsPanel.create(
            Object.assign(
                {
                    id: `tabdock-${seq}`,
                    headerTitle: `tabdock-${seq}`,
                    panelSize: {width: 260, height: 140},
                    position: `left-top ${20 + seq * 10} ${20 + seq * 10}`,
                    animateIn: false,
                    animateOut: false,
                    dragit: {snap: false},
                    resizeit: {},
                    content: '<input value="kept">',
                },
                options
            )
        );
    };
    const closeAll = panels =>
        panels.forEach(panel => {
            if (panel && panel.isConnected) {
                panel.close();
            }
        });
    const created = [];

    try {
        // ------------------------------------------------------------------ membership
        {
            const a = makePanel();
            const b = makePanel();
            const c = makePanel();
            created.push(a, b, c);
            const aOriginal = rect(a);
            const bOriginal = rect(b);

            check('membership', jsPanel.tabs.join(b, a) === true, 'join returns true');
            check('membership', jsPanel.tabs.join(b, a) === true, 'repeated join returns true');
            check('membership', b.style.display === '', 'joined panel is the active page');
            check('membership', a.style.display === 'none', 'target becomes an inactive member');
            check('membership', near(rect(b).left, aOriginal.left), 'joined panel adopts target rect');
            const tabsAfterRepeat = tabIds();
            check('membership', tabsAfterRepeat.length === 2, 'repeated join does not duplicate members');
            check('membership', tabsAfterRepeat.join(',') === [a.id, b.id].join(','), 'member order is target first');

            check('membership', jsPanel.tabs.join(c, b) === true, 'join to another group member works');
            check('membership', tabIds().length === 3, 'group has three tabs');
            check('membership', c.style.display === '' && a.style.display === 'none' && b.style.display === 'none', 'only new member visible');

            // A panel may not belong to two groups at once.
            const d = makePanel();
            const e = makePanel();
            created.push(d, e);
            check('membership', jsPanel.tabs.join(e, d) === true, 'second group created');
            const tabsBefore = tabIds();
            check('membership', jsPanel.tabs.join(b, d) === false, 'panel cannot join a second group');
            check('membership', tabIds().join(',') === tabsBefore.join(','), 'failed join leaves groups unchanged');
            check('membership', document.querySelectorAll('.jsPanel-tabbar').length === 2, 'two independent tabbars exist');

            // Cross-container joins are rejected and leave both panels untouched.
            const container = document.createElement('div');
            container.style.cssText = 'position:absolute;left:700px;top:40px;width:300px;height:200px;';
            document.body.append(container);
            const f = makePanel({container});
            created.push(f);
            const fRect = rect(f);
            check('membership', jsPanel.tabs.join(f, a) === false, 'cross-container join rejected');
            check('membership', f.style.display === '' && near(rect(f).left, fRect.left), 'cross-container panel unchanged');
            check('membership', jsPanel.tabs.join(f, e) === false, 'cross-container join to a group rejected');

            // Clean up the second group so later tab counts only reflect the
            // group under test.
            jsPanel.tabs.detach(d);
            jsPanel.tabs.detach(e);
            check('membership', document.querySelectorAll('.jsPanel-tabbar').length === 1, 'second group dissolved');
            const tabsAfterCleanup = tabIds();

            // An existing master/slave dock relation blocks joining and keeps
            // both panels' original state.
            const master = makePanel();
            const slave = makePanel();
            created.push(master, slave);
            slave.dock({master, position: {my: 'left-top', at: 'right-top'}});
            const slaveRect = rect(slave);
            check('membership', jsPanel.tabs.join(slave, a) === false, 'slave cannot join a tab group');
            check('membership', jsPanel.tabs.join(master, a) === false, 'master cannot join a tab group');
            check('membership', slave.dockedTo === master.id && master.slaves.has(slave), 'dock relation unchanged');
            check('membership', near(rect(slave).left, slaveRect.left), 'slave position unchanged');
            check('membership', tabIds().join(',') === tabsAfterCleanup.join(','), 'rejected dock join leaves group unchanged');

            // Only existing, normalized panels may join.
            const g = makePanel();
            created.push(g);
            g.minimize();
            const gRect = rect(g);
            check('membership', jsPanel.tabs.join(g, a) === false, 'minimized panel cannot join');
            check('membership', g.status === 'minimized', 'minimized panel keeps its status');
            g.normalize();
            check('membership', jsPanel.tabs.join(g, a) === true, 'normalized panel can join');
            check('membership', tabIds().length === 4, 'four members in the group');

            check('membership', jsPanel.tabs.join(document.createElement('div'), a) === false, 'non-panel element rejected');
            check('membership', jsPanel.tabs.join(null, a) === false, 'null rejected');

            // Nodes, values and listeners survive every membership change.
            const contentNodes = new Map();
            const inputNodes = new Map();
            const changes = new Map();
            [a, b, c, g].forEach(panel => {
                contentNodes.set(panel, panel.content);
                const input = panel.content.querySelector('input');
                input.value = panel.id;
                inputNodes.set(panel, input);
                const count = {n: 0};
                changes.set(panel, count);
                input.addEventListener('change', () => count.n++);
            });

            jsPanel.tabs.activate(a);
            check('membership', a.style.display === '' && c.style.display === 'none', 'activate switches pages');
            check('membership', jsPanel.tabs.activate(b) === true, 'activate returns true');
            check('membership', jsPanel.tabs.activate(document.body) === false, 'activate rejects non-panel');

            [a, b, c, g].forEach(panel => {
                check('membership', panel.content === contentNodes.get(panel), `content node preserved ${panel.id}`);
                const input = panel.content.querySelector('input');
                check('membership', input === inputNodes.get(panel), `input node preserved ${panel.id}`);
                check('membership', input.value === panel.id, `form value preserved ${panel.id}`);
                input.dispatchEvent(new Event('change'));
                check('membership', changes.get(panel).n === 1, `custom listener preserved ${panel.id}`);
            });

            // A rendered tab is clickable and activates its member.
            jsPanel.tabs.activate(c);
            const aTab = document.querySelector(`.jsPanel-tab[data-panel-id="${a.id}"]`);
            check('membership', aTab !== null, 'tab element exists for inactive member');
            aTab.dispatchEvent(new MouseEvent('click', {bubbles: true, cancelable: true}));
            check('membership', a.style.display === '' && c.style.display === 'none', 'clicking a tab activates its member');
            check('membership', a.status === 'normalized', 'activated member is normalized');

            // detach restores the member's own pre-join floating rectangle.
            jsPanel.tabs.detach(b);
            check('membership', b.style.display === '', 'detached panel becomes visible');
            check('membership', near(rect(b).left, bOriginal.left) && near(rect(b).top, bOriginal.top), 'detach restores original position');
            check('membership', near(rect(b).width, bOriginal.width) && near(rect(b).height, bOriginal.height), 'detach restores original size');
            check('membership', tabIds().length === 3 && !tabIds().includes(b.id), 'detached tab removed');
            check('membership', b.content === contentNodes.get(b) && b.content.querySelector('input') === inputNodes.get(b), 'detach preserves nodes');

            jsPanel.tabs.detach(a);
            jsPanel.tabs.detach(c);
            jsPanel.tabs.detach(g);
            check('membership', document.querySelector('.jsPanel-tabbar') === null, 'tabbar removed when group dissolves');
            check('membership', a.isConnected && c.isConnected && g.isConnected, 'members survive dissolution');
            [a, c, g].forEach(panel => {
                check('membership', panel.status === 'normalized', `dissolved member normalized ${panel.id}`);
                check('membership', panel.content === contentNodes.get(panel), `content identity after detach ${panel.id}`);
            });

            // Detaching a panel that is not grouped is a no-op.
            check('membership', jsPanel.tabs.detach(b) === false, 'detach of ungrouped panel returns false');
            check('membership', jsPanel.tabs.activate(b) === false, 'activate of ungrouped panel returns false');
        }

        // ------------------------------------------------------------------ geometry
        {
            const a = makePanel({panelSize: {width: 240, height: 130}, position: 'left-top 40 60'});
            const b = makePanel({panelSize: {width: 200, height: 110}, position: 'left-top 320 90'});
            const c = makePanel({panelSize: {width: 160, height: 90}, position: 'left-top 560 120'});
            created.push(a, b, c);
            const aOriginal = rect(a);
            const bOriginal = rect(b);
            const cOriginal = rect(c);

            check('geometry', jsPanel.tabs.join(b, a) === true, 'join b into a');
            check('geometry', near(rect(b).width, aOriginal.width), 'joined member adopts target width');
            check('geometry', near(rect(b).height, aOriginal.height), 'joined member adopts target height');
            check('geometry', near(rect(b).left, aOriginal.left), 'joined member adopts target left');
            check('geometry', near(rect(b).top, aOriginal.top), 'joined member adopts target top');

            check('geometry', jsPanel.tabs.join(c, a) === true, 'join c into the group');
            check('geometry', near(rect(c).width, aOriginal.width) && near(rect(c).left, aOriginal.left), 'third member adopts group rect');

            // Dragging the active page's titlebar moves the shared group rect.
            const beforeDrag = {left: rect(c).left, top: rect(c).top};
            dragBy(c, 60, 40);
            check('geometry', near(rect(c).left - beforeDrag.left, 60, 1), 'titlebar drag moves group horizontally');
            check('geometry', near(rect(c).top - beforeDrag.top, 40, 1), 'titlebar drag moves group vertically');

            // Switching pages keeps the dragged rectangle for every member.
            jsPanel.tabs.activate(a);
            check('geometry', near(rect(a).left, beforeDrag.left + 60), 'group left kept after tab switch');
            check('geometry', near(rect(a).top, beforeDrag.top + 40), 'group top kept after tab switch');
            check('geometry', near(rect(a).width, aOriginal.width), 'group width kept after tab switch');
            check('geometry', near(rect(a).height, aOriginal.height), 'group height kept after tab switch');
            jsPanel.tabs.activate(c);
            check('geometry', near(rect(c).left, beforeDrag.left + 60), 'reactivated member uses moved group rect');
            check('geometry', near(rect(c).top, beforeDrag.top + 40), 'reactivated member uses moved group rect top');

            // Resizing through the handle of the active member changes the same rect.
            const beforeResize = {left: rect(c).left, top: rect(c).top, width: rect(c).width, height: rect(c).height};
            resizeBy(c, 50, 30);
            check('geometry', near(rect(c).width, beforeResize.width + 50, 1.5), 'resize handle grows group width');
            check('geometry', near(rect(c).height, beforeResize.height + 30, 1.5), 'resize handle grows group height');
            check('geometry', near(rect(c).left, beforeResize.left, 1), 'resize handle keeps left');
            check('geometry', near(rect(c).top, beforeResize.top, 1), 'resize handle keeps top');
            jsPanel.tabs.activate(a);
            check('geometry', near(rect(a).width, beforeResize.width + 50, 1.5), 'other member sees resized width');
            check('geometry', near(rect(a).height, beforeResize.height + 30, 1.5), 'other member sees resized height');

            // resize()/reposition() on any member change the shared group rect.
            jsPanel.tabs.activate(b);
            b.resize({width: 350, height: 180});
            check('geometry', near(rect(b).width, 350, 1), 'resize() on active member sets group width');
            check('geometry', near(rect(b).height, 180, 1), 'resize() on active member sets group height');
            jsPanel.tabs.activate(c);
            check('geometry', near(rect(c).width, 350, 1), 'resize() propagates to other member');
            check('geometry', near(rect(c).height, 180, 1), 'resize() propagates height to other member');
            check('geometry', near(rect(c).left, beforeResize.left, 1), 'resize() keeps group left');

            b.reposition('left-top 150 200');
            jsPanel.tabs.activate(b);
            check('geometry', near(rect(b).left, 150, 1), 'reposition() moves group left');
            check('geometry', near(rect(b).top, 200, 1), 'reposition() moves group top');
            jsPanel.tabs.activate(a);
            check('geometry', near(rect(a).left, 150, 1), 'reposition() reflected on active member');
            check('geometry', near(rect(a).top, 200, 1), 'reposition() reflected on active member top');
            check('geometry', near(rect(a).width, 350, 1), 'reposition() keeps resized width');

            // detach restores each member's own original rect, not the group rect
            // and not geometry written by other members.
            jsPanel.tabs.detach(a);
            check('geometry', near(rect(a).width, aOriginal.width, 1), 'a detach restores original width');
            check('geometry', near(rect(a).height, aOriginal.height, 1), 'a detach restores original height');
            check('geometry', near(rect(a).left, aOriginal.left, 1), 'a detach restores original left');
            check('geometry', near(rect(a).top, aOriginal.top, 1), 'a detach restores original top');

            jsPanel.tabs.detach(b);
            check('geometry', near(rect(b).width, bOriginal.width, 1), 'b detach restores original width');
            check('geometry', near(rect(b).height, bOriginal.height, 1), 'b detach restores original height');
            check('geometry', near(rect(b).left, bOriginal.left, 1), 'b detach restores original left');
            check('geometry', near(rect(b).top, bOriginal.top, 1), 'b detach restores original top');

            // Only one member is left, so the tabbar is gone but detach still
            // restores that member's own pre-group rectangle.
            check('geometry', document.querySelector('.jsPanel-tabbar') === null, 'tabbar removed when one member remains');
            jsPanel.tabs.detach(c);
            check('geometry', near(rect(c).width, cOriginal.width, 1), 'last member detach restores original width');
            check('geometry', near(rect(c).height, cOriginal.height, 1), 'last member detach restores original height');
            check('geometry', near(rect(c).left, cOriginal.left, 1), 'last member detach restores original left');
            check('geometry', near(rect(c).top, cOriginal.top, 1), 'last member detach restores original top');
        }

        // ------------------------------------------------------------------ lifecycle
        {
            const a = makePanel({panelSize: {width: 220, height: 120}, position: 'left-top 100 80'});
            const b = makePanel({panelSize: {width: 180, height: 100}, position: 'left-top 400 140'});
            const c = makePanel({panelSize: {width: 300, height: 150}, position: 'left-top 700 220'});
            created.push(a, b, c);
            const aNormalRect = rect(a);

            check('lifecycle', jsPanel.tabs.join(b, a) === true, 'join b into a');
            check('lifecycle', jsPanel.tabs.join(c, a) === true, 'join c into a');

            // Minimize acts on the whole group and switching pages must not
            // reveal a minimized group.
            b.minimize();
            check('lifecycle', b.status === 'minimized', 'active member minimized');
            check('lifecycle', a.status === 'minimized' && c.status === 'minimized', 'whole group minimized');
            check('lifecycle', a.style.display === 'none' && c.style.display === 'none', 'inactive minimized members hidden');
            const tabbar = document.querySelector('.jsPanel-tabbar');
            check('lifecycle', tabbar !== null && tabbar.style.display === 'none', 'tabbar hidden while minimized');
            jsPanel.tabs.activate(a);
            check('lifecycle', a.status === 'minimized' && b.status === 'minimized' && c.status === 'minimized', 'switching tab keeps group minimized');
            check('lifecycle', a.style.display === 'none', 'switching tab does not reveal the minimized group');
            check('lifecycle', tabbar.style.display === 'none', 'tabbar still hidden while minimized');

            // normalize returns to the last normal group rectangle.
            b.normalize();
            check('lifecycle', a.status === 'normalized' && b.status === 'normalized' && c.status === 'normalized', 'normalize restores group status');
            check('lifecycle', a.style.display === '' && b.style.display === 'none' && c.style.display === 'none', 'active page a visible after normalize');
            check('lifecycle', near(rect(a).left, aNormalRect.left, 1), 'normalize returns to last group left');
            check('lifecycle', near(rect(a).top, aNormalRect.top, 1), 'normalize returns to last group top');
            check('lifecycle', near(rect(a).width, aNormalRect.width, 1), 'normalize returns to last group width');
            check('lifecycle', near(rect(a).height, aNormalRect.height, 1), 'normalize returns to last group height');
            check('lifecycle', tabbar.style.display !== 'none', 'tabbar visible after normalize');

            // Maximize acts on the whole group; switching keeps the max rect.
            a.maximize();
            check('lifecycle', a.status === 'maximized' && b.status === 'maximized' && c.status === 'maximized', 'group maximized');
            check('lifecycle', a.style.display === '' && b.style.display === 'none', 'maximized active page visible');
            const maxRect = {left: rect(a).left, top: rect(a).top, width: rect(a).width, height: rect(a).height};
            jsPanel.tabs.activate(c);
            check('lifecycle', near(rect(c).width, maxRect.width, 1), 'tab switch keeps maximized width');
            check('lifecycle', near(rect(c).height, maxRect.height, 1), 'tab switch keeps maximized height');
            check('lifecycle', near(rect(c).left, maxRect.left, 1), 'tab switch keeps maximized left');
            check('lifecycle', c.status === 'maximized', 'switched page stays maximized');
            c.normalize();
            check('lifecycle', a.status === 'normalized' && b.status === 'normalized' && c.status === 'normalized', 'normalize after maximize restores group');
            check('lifecycle', near(rect(c).left, aNormalRect.left, 1), 'normalize returns to last normal group left');
            check('lifecycle', near(rect(c).width, aNormalRect.width, 1), 'normalize returns to last normal group width');

            // Closing an inactive member only closes it, honouring its own veto.
            let vetoed = false;
            const veto = () => {
                vetoed = true;
                return false;
            };
            a.options.onbeforeclose.push(veto);
            jsPanel.tabs.activate(b);
            const bRect = rect(b);
            const orderBefore = tabIds();
            a.close();
            check('lifecycle', vetoed === true, 'onbeforeclose ran for inactive member');
            check('lifecycle', a.isConnected, 'vetoed close keeps inactive member');
            check('lifecycle', a.style.display === 'none', 'vetoed inactive member stays hidden');
            check('lifecycle', b.style.display === '', 'active page unchanged after veto');
            check('lifecycle', near(rect(b).width, bRect.width, 1) && near(rect(b).top, bRect.top, 1), 'rect unchanged after veto');
            check('lifecycle', tabIds().join(',') === orderBefore.join(','), 'member order unchanged after veto');
            a.options.onbeforeclose.splice(a.options.onbeforeclose.indexOf(veto), 1);

            // Closing the active member picks the right neighbour first.
            jsPanel.tabs.activate(b);
            b.close();
            check('lifecycle', !b.isConnected, 'active member closed');
            check('lifecycle', a.isConnected && c.isConnected, 'other members survive member close');
            check('lifecycle', c.style.display === '', 'right neighbour becomes the active page');
            check('lifecycle', a.style.display === 'none', 'left neighbour stays inactive');

            // Closing a non-active member chooses the right survivor of that
            // member as well: activate a, then close a as the active page.
            jsPanel.tabs.activate(a);
            a.close();
            check('lifecycle', !a.isConnected, 'second active member closed');
            check('lifecycle', c.isConnected, 'last member survives');
            check('lifecycle', document.querySelector('.jsPanel-tabbar') === null, 'tabbar removed on dissolution');
            check('lifecycle', c.status === 'normalized' && c.style.display === '', 'survivor normalized and visible');

            // The lone survivor keeps its pre-group floating rect for detach.
            check('lifecycle', jsPanel.tabs.activate(c) === false, 'dissolved survivor is no longer grouped');
            check('lifecycle', jsPanel.tabs.detach(c) === true, 'detach dissolved survivor restores its pre-group rect');
            check('lifecycle', near(rect(c).width, 300, 1) && near(rect(c).height, 150, 1), 'survivor original size restored');
            check('lifecycle', near(rect(c).left, 700, 1) && near(rect(c).top, 220, 1), 'survivor original position restored');

            // The survivor can be re-grouped and detached again.
            const d = makePanel({panelSize: {width: 200, height: 100}, position: 'left-top 900 300'});
            created.push(d);
            check('lifecycle', jsPanel.tabs.join(c, d) === true, 'survivor can form a new group');
            check('lifecycle', jsPanel.tabs.detach(c) === true, 'detach from the new group works');
            check('lifecycle', near(rect(c).width, 300, 1) && near(rect(c).left, 700, 1), 're-join then detach restores pre-group rect again');

            // After dissolution a single drag or state operation acts exactly
            // once, with no stale listeners from the dissolved group.
            const e = makePanel({panelSize: {width: 210, height: 120}, position: 'left-top 780 120'});
            const f = makePanel({panelSize: {width: 190, height: 110}, position: 'left-top 360 420'});
            created.push(e, f);
            check('lifecycle', jsPanel.tabs.join(f, e) === true, 'create a fresh group');
            const eJoinRect = {left: rect(e).left, top: rect(e).top};
            jsPanel.tabs.detach(e);
            const eAfterDetach = {left: rect(e).left, top: rect(e).top};
            check('lifecycle', near(eAfterDetach.left, eJoinRect.left, 1), 'detach restores e original left');
            dragBy(f, 30, 20);
            check('lifecycle', near(rect(e).left, eAfterDetach.left, 1) && near(rect(e).top, eAfterDetach.top, 1), 'detached e does not follow f drag');

            const fBefore = {left: rect(f).left, top: rect(f).top};
            dragBy(f, 25, 15);
            check('lifecycle', near(rect(f).left - fBefore.left, 25, 1), 'survivor drag applies once horizontally');
            check('lifecycle', near(rect(f).top - fBefore.top, 15, 1), 'survivor drag applies once vertically');
            f.minimize();
            check('lifecycle', f.status === 'minimized', 'survivor minimizes normally');
            f.normalize();
            check('lifecycle', f.status === 'normalized', 'survivor normalizes normally');

            // Nothing in this group lingers after it dissolved.
            check('lifecycle', document.querySelector('.jsPanel-tabbar') === null, 'no tabbar left after dissolutions');
        }
    } finally {
        document.querySelectorAll('.jsPanel-tabbar').forEach(tabbar => tabbar.parentElement && tabbar.parentElement.removeChild(tabbar));
        closeAll(created);
    }
}
