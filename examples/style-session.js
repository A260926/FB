/**
 * Interactive style-session demonstration for task_support/run.mjs target.
 *
 * The SSR child produced `fixture.snapshots.acme` and `fixture.markup.acme`
 * (a real server <style data-goober-session="acme"> node plus probe
 * elements). This demo injects that markup into a ShadowRoot, takes the
 * snapshot over the original node, reads actual getComputedStyle colors
 * before and after a reverse-order re-registration, and exposes live
 * controls for late base loading and scoped glob updates.
 */
import { createStyleSession } from '../src/index.js';
import {
    EXPECTED,
    registerPrimaryAll,
    colorOf,
    tick,
    countOccurrences
} from '../test/style-session-kit.mjs';

const PANEL_STYLE = [
    'font:13px/1.5 -apple-system,Segoe UI,Roboto,sans-serif',
    'color:#1b1b1f',
    'background:#f7f7fa',
    'border:1px solid #d4d4de',
    'border-radius:12px',
    'padding:16px',
    'margin:16px auto',
    'max-width:980px',
    'box-shadow:0 8px 28px rgba(20,20,60,.12)'
].join(';');

const BUTTON_STYLE = [
    'appearance:none',
    'border:1px solid #5b5bd6',
    'background:#5b5bd6',
    'color:#fff',
    'border-radius:8px',
    'padding:8px 12px',
    'font-size:13px',
    'cursor:pointer',
    'margin:0 8px 8px 0'
].join(';');

const READOUT_STYLE = [
    'white-space:pre-wrap',
    'font:12px/1.55 ui-monospace,SFMono-Regular,Menlo,monospace',
    'background:#101018',
    'color:#d7f7d7',
    'border-radius:8px',
    'padding:10px 12px',
    'min-height:120px',
    'margin:8px 0'
].join(';');

export async function runDemo({ check, fixture }) {
    const snap = fixture.snapshots.acme;

    const host = document.createElement('div');
    host.id = 'style-session-demo';
    host.style.cssText = PANEL_STYLE;

    const title = document.createElement('h2');
    title.textContent = 'goober createStyleSession — 命名样式会话 / 级联层接管演示';
    title.style.cssText = 'margin:0 0 4px;font-size:18px';
    host.appendChild(title);

    const subtitle = document.createElement('p');
    subtitle.textContent =
        '服务器先产出快照与 <style data-goober-session="acme">，浏览器在 ShadowRoot 中接管原节点；' +
        '层顺序固定为 base → theme → overrides，与注册先后无关。';
    subtitle.style.cssText = 'margin:0 0 10px;color:#555';
    host.appendChild(subtitle);

    const readout = document.createElement('pre');
    readout.id = 'demo-readout';
    readout.style.cssText = READOUT_STYLE;
    host.appendChild(readout);

    const controls = document.createElement('div');
    controls.id = 'demo-controls';
    host.appendChild(controls);

    const worldHost = document.createElement('div');
    worldHost.id = 'demo-world-host';
    worldHost.style.cssText = 'border:1px dashed #b9b9c9;border-radius:10px;padding:10px;margin-top:6px;background:#fff';
    host.appendChild(worldHost);

    // The returned element must be connected when runDemo resolves.
    document.body.appendChild(host);

    const root = worldHost.attachShadow({ mode: 'open' });
    root.innerHTML = fixture.markup.acme;

    // Extra live probes driven by the controls.
    const extra = document.createElement('div');
    extra.id = 'demo-extra';
    extra.style.cssText = 'margin-top:10px;display:flex;gap:10px;flex-wrap:wrap;';
    root.appendChild(extra);

    const lateProbe = document.createElement('div');
    lateProbe.id = 'demo-late-probe';
    lateProbe.textContent = '迟到 base 实验元素（先只有 overrides 类）';
    lateProbe.style.cssText = 'padding:8px 12px;border:1px solid #ccc;border-radius:8px;';
    extra.appendChild(lateProbe);

    const globProbe = document.createElement('div');
    globProbe.id = 'demo-glob-probe';
    globProbe.textContent = '跨层 glob 更新实验元素';
    globProbe.style.cssText = 'padding:8px 12px;border:1px solid #ccc;border-radius:8px;';
    extra.appendChild(globProbe);

    const serverStyle = root.querySelector('style[data-goober-session="acme"]');
    check(!!serverStyle, 'demo: server style node present in shadow');

    const session = createStyleSession({ id: snap.id, layers: snap.layers, target: root, snapshot: snap });
    check(session.node === serverStyle, 'demo: snapshot takeover keeps the exact server style node');

    const log = [];
    const renderReadout = () => {
        readout.textContent = log.join('\n');
    };

    const identityLine = () => {
        const node = session.node;
        const same = node === serverStyle;
        const count = root.querySelectorAll('style[data-goober-session="acme"]').length;
        return (
            'style 节点身份: ' +
            (node ? node.tagName.toLowerCase() + '[data-goober-session="' + snap.id + '"]' : 'memory') +
            ' | 接管同一节点=' + same +
            ' | 节点数=' + count +
            ' | 已连接=' + (node && node.isConnected) +
            ' | css 长度=' + (node ? node.textContent.length : snap.css.length)
        );
    };

    /** Reads the actual computed colors and records a phase report. */
    const measure = (phase) => {
        const cascadeEl = root.getElementById('acme-cascade');
        const importantEl = root.getElementById('acme-important');
        const cardEl = root.getElementById('acme-card');
        const spinEl = root.getElementById('acme-spin');
        const drillEl = root.getElementById('acme-glob-drill');

        const cascadeColor = colorOf(cascadeEl);
        const importantColor = colorOf(importantEl);
        const cardColor = colorOf(cardEl);
        const spinName = getComputedStyle(spinEl).animationName;
        const drillColor = colorOf(drillEl);

        check(cascadeColor === EXPECTED.cascadeNormal, 'demo[' + phase + '] normal cascade = overrides red, got ' + cascadeColor);
        check(importantColor === EXPECTED.importantWinner, 'demo[' + phase + '] important reversal = base blue, got ' + importantColor);
        check(cardColor === EXPECTED.cardOuter, 'demo[' + phase + '] styled composition outer color, got ' + cardColor);
        check(spinName === fixture.refs.acme.spin.name, 'demo[' + phase + '] keyframes name ' + spinName);
        check(drillColor === EXPECTED.globDrillV2, 'demo[' + phase + '] server glob final color, got ' + drillColor);
        check(identityLine().indexOf('接管同一节点=true') !== -1, 'demo[' + phase + '] style node identity preserved');

        log.push(
            '■ ' + phase + '\n' +
            '  普通声明 #acme-cascade      computed color = ' + cascadeColor + '   期望 ' + EXPECTED.cascadeNormal + '（overrides 胜出）\n' +
            '  !important #acme-important  computed color = ' + importantColor + '   期望 ' + EXPECTED.importantWinner + '（层顺序反转，base 胜出）\n' +
            '  styled 组合 #acme-card      computed color = ' + cardColor + '   期望 ' + EXPECTED.cardOuter + '\n' +
            '  keyframes #acme-spin       animation-name = ' + spinName + '\n' +
            '  glob 更新 #acme-glob-drill  computed color = ' + drillColor + '\n' +
            '  ' + identityLine()
        );
        renderReadout();
    };

    // Initial overrides-only class for the late-base control.
    const lateOverClass = session.layer('overrides').css({ color: '#ff0000' });
    lateProbe.className = lateOverClass;
    check(colorOf(lateProbe) === EXPECTED.cascadeNormal, 'demo: late probe starts overrides-red');

    // Phase 1: state right after takeover (server registration order).
    measure('接管后 · 服务器倒序产出（overrides 最先，base 最后）');

    // Control action 1: reverse-order re-registration, exactly like the
    // hydration cases do on the client.
    const replay = async () => {
        registerPrimaryAll(session, fixture.refs.acme, { reverse: true });
        await tick(0);
        check(session.node.textContent === snap.css, 'demo: reverse replay leaves adopted css unchanged');
        for (const rule of snap.rules) {
            check(countOccurrences(session.node.textContent, rule.css) === 1, 'demo: rule once after replay ' + rule.layer);
        }
        measure('浏览器按相反顺序再次注册后');
        log.push('  → 反向重注册未插入重复规则、未改变优先级、未丢规则；节点仍是同一个 style。');
        renderReadout();
    };

    // Control action 2: a base-layer rule arrives late onto an element that
    // already carries an overrides-layer class with equal specificity.
    const lateBase = async () => {
        const before = colorOf(lateProbe);
        const baseClass = session.layer('base').css({ color: '#0000ff' });
        lateProbe.className = lateOverClass + ' ' + baseClass;
        await tick(0);
        const after = colorOf(lateProbe);
        check(before === EXPECTED.cascadeNormal, 'demo late-base: before late base the probe is red');
        check(after === EXPECTED.cascadeNormal, 'demo late-base: late base blue does not beat overrides red, got ' + after);
        check(session.node === serverStyle, 'demo late-base: still the same style node');
        log.push(
            '■ 控件「迟到的 base 层规则」\n' +
            '  加载前颜色 = ' + before + '（仅 overrides）\n' +
            '  base 最后注册后颜色 = ' + after + '（相同 specificity 仍由 overrides 胜出）\n' +
            '  ' + identityLine()
        );
        renderReadout();
    };

    // Control action 3: scoped glob replacement in this session's base layer.
    const globUpdate = async () => {
        session.layer('base').glob('#demo-glob-probe{color:rgb(10,20,30);}');
        check(colorOf(globProbe) === 'rgb(10, 20, 30)', 'demo glob v1 applied');
        session.layer('base').glob('#demo-glob-probe{color:rgb(200,100,50);}');
        await tick(0);
        const globColor = colorOf(globProbe);
        check(globColor === 'rgb(200, 100, 50)', 'demo glob replacement applied, got ' + globColor);
        check(colorOf(root.getElementById('acme-glob-drill')) === EXPECTED.globDrillV2, 'demo glob update did not touch the other base glob block');
        check(session.node.textContent.includes('#demo-glob-probe{color:rgb(200,100,50);}'), 'demo glob v2 block present');
        check(!session.node.textContent.includes('#demo-glob-probe{color:rgb(10,20,30);}'), 'demo glob v1 block replaced');
        log.push(
            '■ 控件「更新本会话 base 层 glob」\n' +
            '  #demo-glob-probe computed color = ' + globColor + '（v2 替换 v1）\n' +
            '  同层服务器 glob #acme-glob-drill 仍为 ' + colorOf(root.getElementById('acme-glob-drill')) + '，其他层/会话不受影响\n' +
            '  ' + identityLine()
        );
        renderReadout();
    };

    const addButton = (label, action) => {
        const button = document.createElement('button');
        button.type = 'button';
        button.textContent = label;
        button.style.cssText = BUTTON_STYLE;
        button.addEventListener('click', () => {
            action().catch((error) => {
                log.push('控件动作失败: ' + (error && error.stack ? error.stack : error));
                renderReadout();
            });
        });
        controls.appendChild(button);
        return button;
    };
    addButton('① 浏览器反向顺序重新注册', replay);
    addButton('② 模拟迟到的 base 层规则', lateBase);
    addButton('③ 更新本会话本层 glob', globUpdate);

    // The headless runner exercises the same actions the buttons expose.
    await replay();
    await lateBase();
    await globUpdate();

    check(host.isConnected && host instanceof Element, 'demo returns a connected Element');
    check(controls.querySelectorAll('button').length === 3, 'demo exposes three visible controls');
    return host;
}
