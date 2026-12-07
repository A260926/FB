import test from 'node:test';
import assert from 'node:assert/strict';
import i18next from '../src/i18next.js';
import {
  createOrderInstance,
  createSyncReferenceInstance,
  orderResources,
} from './order.example.mjs';

// A Promise resolved/rejected from outside the formatter. No timers are used: the tests decide
// exactly when each step completes, so the interleavings are deterministic rather than lucky.
const deferred = () => {
  let resolve;
  let reject;
  const promise = new Promise((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return { promise, resolve, reject };
};

// Drain the microtask queue a fixed number of hops. tAsync reaches a pending formatter after a
// constant number of internal awaits; this advances those hops without any wall-clock timing.
const flush = (hops = 30) =>
  Array.from({ length: hops }).reduce((p) => p.then(() => {}), Promise.resolve());

async function buildInstance(extraResources = {}) {
  const i = i18next.createInstance();
  await i.init({
    lng: 'en',
    fallbackLng: 'en',
    ns: ['translation'],
    defaultNS: 'translation',
    initImmediate: false,
    resources: {
      en: { translation: { ...baseEn(), ...(extraResources.en?.translation || {}) } },
      fr: { translation: { ...baseFr(), ...(extraResources.fr?.translation || {}) } },
    },
  });
  return i;
}

const baseEn = () => ({
  price: 'Total {{amount, quote, currency(USD)}}',
  plain: 'Hello {{name}}',
  raw: 'escaped {{v}} | raw {{- v}}',
  plural_one: '{{count}} item',
  plural_other: '{{count}} items',
  pc_compact_one: '{{count}} pc',
  pc_compact_other: '{{count}} pcs',
  summary: 'Cart: $t(plural, {"count": {{n}}})',
  summaryCtx: 'Cart: $t(pc, {"count": {{n}}, "context": "compact"})',
  delivery_fast_one: 'one express ({{count}}) note={{note}}',
  delivery_fast_other: '{{count}} express note={{note}}',
  deliveryFr_nested: 'Ship: $t(delivery, {"count": {{c}}, "context": "fast", "lng": "fr"})',
  chainNest: 'X $t(item, quote, badge) Y',
  item: 'item-{{n}}',
  withFmt: '{{a, quote}} and {{b, quote}}',
  skip: 'A {{a}} B',
  objectLike: 'val {{x}}',
  pp: 'pp {{name}}',
  errSync: 'boom {{x, failSync}}',
  errAsync: 'boom {{x, failAsync}}',
  nestErr: 'outer $t(innerErr) tail',
  innerErr: '{{y, failAsync}}',
  chainThenFail: '{{x, quote, failSync}}',
});

const baseFr = () => ({
  plain: 'Bonjour {{name}}',
  delivery_fast_one: 'fr un express ({{count}}) note={{note}}',
  delivery_fast_other: 'fr {{count}} express note={{note}}',
});

// registers the standard set of formatters; quote is deferred, the rest are synchronous
function registerFormatters(i, { quoteStore } = {}) {
  i.services.formatter.add('quote', (value) => {
    const d = deferred();
    quoteStore?.push({ ...d, value });
    return d.promise;
  });
  i.services.formatter.add('currency', (value, lng, opt) => `${opt.currency}!${value}`);
  i.services.formatter.add('badge', (value) => `<b>${value}</b>`);
  const syncError = new Error('sync-formatter-failed');
  const asyncError = new Error('async-formatter-rejected');
  i.services.formatter.add('failSync', () => {
    throw syncError;
  });
  i.services.formatter.add('failAsync', () => Promise.reject(asyncError));
  return { syncError, asyncError };
}

test('tAsync exists on the instance and returns a Promise; t stays synchronous', async () => {
  const i = await buildInstance();
  assert.equal(typeof i.tAsync, 'function');
  const pending = i.tAsync('plain', { name: 'Ada' });
  assert.ok(pending instanceof Promise);
  assert.equal(await pending, 'Hello Ada');
  // existing t() is still a plain string, not a Promise
  const sync = i.t('plain', { name: 'Ada' });
  assert.equal(typeof sync, 'string');
  assert.equal(sync, 'Hello Ada');
});

test('async format chain awaits each step and only escapes the completed value', async () => {
  const i = await buildInstance();
  const quotes = [];
  registerFormatters(i, { quoteStore: quotes });

  const pending = i.tAsync('price', { amount: 4 });
  await flush();
  assert.equal(quotes.length, 1); // quote is hanging
  assert.equal(quotes[0].value, 4);

  // the pending text never contains a Promise or [object Promise]
  const race = await Promise.race([
    pending.then(() => 'resolved-too-early'),
    Promise.resolve('still-pending'),
  ]);
  assert.equal(race, 'still-pending');

  quotes[0].resolve('Q4'); // quote's resolved raw value goes into currency next
  const text = await pending;
  assert.equal(text, 'Total USD!Q4');

  // escaping still happens after all formatters settle
  const p2 = i.tAsync('price', { amount: 7 });
  await flush();
  quotes.at(-1).resolve('<q>');
  assert.equal(await p2, 'Total USD!&lt;q&gt;');
});

test('plain {{value}} and unescaped {{- value}} keep their escape behaviour', async () => {
  const i = await buildInstance();
  assert.equal(await i.tAsync('raw', { v: '<i>' }), 'escaped &lt;i&gt; | raw <i>');
  assert.equal(
    await i.tAsync('raw', { v: '<i>', interpolation: { escapeValue: false } }),
    'escaped <i> | raw <i>',
  );
});

test('string key and fallback key array both resolve', async () => {
  const i = await buildInstance();
  assert.equal(await i.tAsync('plain', { name: 'K' }), 'Hello K');
  assert.equal(
    await i.tAsync(['missing.key', 'plain'], { name: 'K' }),
    'Hello K',
  );
  // a fully missing key falls back to the key itself, like t()
  assert.equal(await i.tAsync('no.such.key', {}), 'no.such.key');
  assert.equal(i.t('no.such.key', {}), 'no.such.key');

  // the (key, defaultValueString, options) overload keeps the third argument and matches t()
  const overloadArgs = ['missing.key', 'fallback {{x}}', { x: 1 }];
  assert.equal(await i.tAsync(...overloadArgs), i.t(...overloadArgs));
  assert.equal(await i.tAsync('missing.key', 'fallback {{x}}', { x: 1 }), 'fallback 1');
});

test('count and context select the same forms as t()', async () => {
  const i = await buildInstance();
  assert.equal(await i.tAsync('summary', { n: 2 }), 'Cart: 2 items');
  assert.equal(await i.tAsync('summaryCtx', { n: 2 }), 'Cart: 2 pcs');
  assert.equal(await i.tAsync('plural', { count: 1 }), '1 item');
});

test('nested $t runs on the async path with its own count/context/lng', async () => {
  const i = await buildInstance();
  const quotes = [];
  registerFormatters(i, { quoteStore: quotes });

  // nested count + context (plural + fast context)
  assert.equal(
    await i.tAsync('summaryCtx', { n: 1 }),
    'Cart: 1 pc',
  );

  // an explicit lng inside the nesting options selects the French nested resource
  const withLng = i.tAsync('deliveryFr_nested', { c: 2, note: '<n>' });
  assert.equal(await withLng, 'Ship: fr 2 express note=&lt;n&gt;');
});

test('$t(key, quote, badge) formats the settled nested result through the chain', async () => {
  const i = await buildInstance();
  const quotes = [];
  registerFormatters(i, { quoteStore: quotes });

  const pending = i.tAsync('chainNest', { n: 7 });
  await flush();
  assert.equal(quotes.length, 1);
  assert.equal(quotes[0].value, 'item-7'); // the nested text, not a Promise
  quotes[0].resolve('quoted');
  const text = await pending;
  // nested $t() results are not HTML-escaped by design (i18next #854); badge output stays literal
  assert.equal(text, 'X <b>quoted</b> Y');
  // and this matches the synchronous formatter behaviour exactly
  i.services.formatter.add('quote', (v) => `Q-${v}`);
  assert.equal(
    await i.tAsync('chainNest', { n: 7 }),
    i.t('chainNest', { n: 7 }),
  );
});

test('outer amount and inner delivery can each be suspended (order example)', async () => {
  const { instance, controls } = await createOrderInstance();
  const reference = await createSyncReferenceInstance();
  const params = {
    orderId: 'A-1',
    amount: 129900,
    itemCount: 3,
    speed: 'express',
    eta: 'tomorrow 9-12',
  };

  const pending = instance.tAsync('orderConfirm', params);
  await flush();
  // suspension point 1: the outer amount quote is hanging, nesting has not started
  assert.equal(controls.amountQuotes.length, 1);
  assert.equal(controls.etaQuotes.length, 0);

  controls.resolveAmountQuote();
  await flush();
  // suspension point 2: the inner delivery ETA quote is now hanging
  assert.equal(controls.etaQuotes.length, 1);

  controls.resolveEtaQuote();
  const text = await pending;
  // placeholder order and nested options match the synchronous reference exactly
  assert.equal(text, reference.t('orderConfirm', params));
  assert.match(text, /total \$1,299\.00/);
  assert.match(text, /express delivery \(3 items\), arrives tomorrow 9-12/);
});

test('language and call options are fixed at call start; a later changeLanguage does not switch them', async () => {
  const i = await buildInstance();
  const quotes = [];
  registerFormatters(i, { quoteStore: quotes });

  // English text with an async amount and a nested delivery that must stay English
  i.addResource('en', 'translation', 'hanging', 'EN {{x, quote}} $t(plural, {"count": 1})');
  i.addResource('fr', 'translation', 'hanging', 'FR {{x, quote}} $t(plural, {"count": 1})');
  i.addResource('fr', 'translation', 'plural_one', 'fr-un article');

  const en = i.tAsync('hanging', { x: 'en-x' });
  await flush();
  assert.equal(quotes.length, 1);

  // switch the whole instance to French while the English call is pending
  await i.changeLanguage('fr');
  assert.equal(i.t('plain', { name: 'S' }), 'Bonjour S'); // sync t follows the new language

  quotes[0].resolve('done');
  const enText = await en;
  // the pending call kept its original language, including the nested plural form
  assert.equal(enText, 'EN done 1 item');
});

test('two calls with different lng/formatParams/delimiters/escapeValue resolve correctly in reverse order', async () => {
  const i = i18next.createInstance();
  await i.init({
    lng: 'en',
    fallbackLng: 'en',
    initImmediate: false,
    resources: {
      en: { translation: { money: 'EN {{amount, quote, money}}', plain: 'EN {{name}}' } },
      fr: { translation: { moneyBr: 'FR [[amount, quote, money]]', plain: 'FR {{name}}' } },
    },
  });
  const quotes = [];
  i.services.formatter.add('quote', (value) => {
    const d = deferred();
    quotes.push({ ...d, value });
    return d.promise;
  });
  i.services.formatter.add('money', (value, lng, opt) => `${opt.formatParams?.amount?.sym || ''}${value}`);

  // call A: English, {{ }}, HTML escaping on, $
  const a = i.tAsync('money', {
    amount: 100,
    formatParams: { amount: { sym: '$' } },
  });
  // call B: French, [[ ]] delimiters, escaping off, euro sign
  const b = i.tAsync('moneyBr', {
    amount: 200,
    lng: 'fr',
    formatParams: { amount: { sym: '€' } },
    interpolation: { prefix: '[[', suffix: ']]', escapeValue: false },
  });
  await flush();
  assert.deepEqual(quotes.map((q) => q.value), [100, 200]);

  // an unrelated synchronous translation stays available while both are pending
  assert.equal(i.t('plain', { name: 'S' }), 'EN S');

  // complete B first, then A (reverse of start order)
  const bEntry = quotes.find((q) => q.value === 200);
  const aEntry = quotes.find((q) => q.value === 100);
  bEntry.resolve('<raw>');
  const bText = await b;
  aEntry.resolve('<raw>');
  const aText = await a;

  assert.equal(aText, 'EN $&lt;raw&gt;'); // English, escaped
  assert.equal(bText, 'FR €<raw>'); // French, custom delimiters, not escaped

  // per-call delimiters did not leak into a later ordinary translation
  assert.equal(i.t('plain', { name: 'X' }), 'EN X');
});

test('skipOnVariables still governs {{...}} and $t(...) appearing inside a value', async () => {
  const i = await buildInstance();
  i.addResource('en', 'translation', 'inner', 'INNER');

  // default skipOnVariables: braces and nesting that come from a value stay literal
  assert.equal(await i.tAsync('skip', { a: '{{b}}', b: 'B' }), 'A {{b}} B');
  assert.equal(
    await i.tAsync('skip', { a: '$t(inner)' }),
    'A $t(inner) B',
  );

  // opt out: the value is interpolated / nested again
  assert.equal(
    await i.tAsync('skip', { a: '{{b}}', b: 'B', interpolation: { skipOnVariables: false } }),
    'A B B',
  );
  assert.equal(
    await i.tAsync('skip', {
      a: '$t(inner)',
      interpolation: { skipOnVariables: false },
    }),
    'A INNER B',
  );

  // identical to the synchronous behaviour
  assert.equal(i.t('skip', { a: '{{b}}', b: 'B' }), 'A {{b}} B');
});

test('a synchronous formatter throw rejects tAsync with the original error and skips post-processing', async () => {
  const i = await buildInstance();
  const { syncError } = registerFormatters(i);
  let ppCalls = 0;
  i.use({
    type: 'postProcessor',
    name: 'pp',
    process: (s) => {
      ppCalls += 1;
      return s.toUpperCase();
    },
  });

  await assert.rejects(
    i.tAsync('errSync', { x: 1, postProcess: 'pp' }),
    (err) => err === syncError,
  );
  assert.equal(ppCalls, 0); // the failed text is never handed to a post-processor

  // the instance keeps working on the next call
  assert.equal(await i.tAsync('plain', { name: 'ok' }), 'Hello ok');
});

test('a Promise rejection rejects tAsync with the original error, including from a nested $t', async () => {
  const i = await buildInstance();
  const { asyncError, syncError } = registerFormatters(i);
  let ppCalls = 0;
  i.use({
    type: 'postProcessor',
    name: 'pp',
    process: (s) => {
      ppCalls += 1;
      return s;
    },
  });

  await assert.rejects(
    i.tAsync('errAsync', { x: 1, postProcess: 'pp' }),
    (err) => err === asyncError,
  );
  assert.equal(ppCalls, 0);

  await assert.rejects(
    i.tAsync('nestErr', { y: 2, postProcess: 'pp' }),
    (err) => err === asyncError,
  );
  assert.equal(ppCalls, 0);

  // a later-stage failure after an earlier async stage: no intermediate value leaks
  const quotes = [];
  i.services.formatter.add('quote', (value) => {
    const d = deferred();
    quotes.push({ ...d, value });
    return d.promise;
  });
  const pending = i.tAsync('chainThenFail', { x: 5, postProcess: 'pp' });
  await flush();
  quotes[0].resolve('intermediate');
  await assert.rejects(pending, (err) => err === syncError);
  assert.equal(ppCalls, 0);
});

test('on success the post-processor receives the completed string and runs once', async () => {
  const i = await buildInstance();
  const seen = [];
  i.use({
    type: 'postProcessor',
    name: 'pp',
    process: (s, key, options, translator) => {
      seen.push({ s, key, hasTranslator: !!translator });
      return `[${s}]`;
    },
  });

  const out = await i.tAsync('pp', { name: 'Ada', postProcess: 'pp' });
  assert.equal(out, '[pp Ada]');
  assert.equal(seen.length, 1);
  assert.equal(seen[0].s, 'pp Ada'); // the fully completed string
});

test('broad parity: tAsync matches t for the same inputs when formatters are synchronous', async () => {
  const i = await buildInstance();
  i.services.formatter.add('quote', (v) => `Q${v}`);
  i.services.formatter.add('currency', (v, lng, opt) => `${opt.currency}!${v}`);
  i.services.formatter.add('badge', (v) => `<b>${v}</b>`);

  const cases = [
    ['plain', { name: '<A>' }],
    ['raw', { v: '<i>' }],
    ['raw', { v: '<i>', interpolation: { escapeValue: false } }],
    ['price', { amount: 4 }],
    ['plural', { count: 0 }],
    ['plural', { count: 1 }],
    ['summary', { n: 2 }],
    ['summaryCtx', { n: 2 }],
    ['chainNest', { n: 5 }],
    ['withFmt', { a: 1, b: 2 }],
    ['skip', { a: '{{b}}', b: 'B' }],
    [['missing', 'plain'], { name: 'K' }],
    ['plain', { name: 'Z', lng: 'fr' }],
    ['unknown', { defaultValue: 'D {{x}}', x: 9 }],
  ];

  for (const [key, opt] of cases) {
    const sync = i.t(key, structuredClone(opt));
    const async = await i.tAsync(key, structuredClone(opt));
    assert.equal(async, sync, `mismatch for ${JSON.stringify(key)} ${JSON.stringify(opt)}`);
  }
});

test('the order resources include both languages and namespaces used by the example', () => {
  assert.ok(orderResources.en.checkout.orderConfirm);
  assert.ok(orderResources.fr.checkout.orderConfirm);
  assert.ok(orderResources.en.checkout.delivery_express_other.includes('{{count}}'));
});
