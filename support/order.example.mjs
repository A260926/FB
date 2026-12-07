// Order-confirmation example for tAsync().
//
// The confirmation text is assembled from an async formatter chain for the amount
// (`{{amount, quote, currency(USD)}}`) and a nested $t() delivery sentence whose own
// ETA formatter is async (`{{eta, quote, window}}`). Both async steps are manually
// controlled Promises, so a test (or this demo) can suspend the outer amount and the
// inner delivery independently and complete them in any order, without any timers.
//
// Run it directly:  node support/order.example.mjs
import i18next from '../src/i18next.js';

export const orderResources = {
  en: {
    checkout: {
      orderConfirm:
        'Order #{{orderId}} — total {{amount, quote, currency(USD)}} — $t(delivery, {"count": {{itemCount}}, "context": "{{speed}}"})',
      delivery_express_one: 'express delivery (1 item), {{eta, quote, window}}',
      delivery_express_other: 'express delivery ({{count}} items), {{eta, quote, window}}',
      delivery_standard_one: 'standard delivery (1 item), {{eta, quote, window}}',
      delivery_standard_other: 'standard delivery ({{count}} items), {{eta, quote, window}}',
    },
  },
  fr: {
    checkout: {
      orderConfirm:
        'Commande n°{{orderId}} — total {{amount, quote, currency(EUR)}} — $t(delivery, {"count": {{itemCount}}, "context": "{{speed}}"})',
      delivery_express_one: 'livraison express (1 article), {{eta, quote, window}}',
      delivery_express_other: 'livraison express ({{count}} articles), {{eta, quote, window}}',
      delivery_standard_one: 'livraison standard (1 article), {{eta, quote, window}}',
      delivery_standard_other: 'livraison standard ({{count}} articles), {{eta, quote, window}}',
    },
  },
};

const deferred = () => {
  let resolve;
  let reject;
  const promise = new Promise((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return { promise, resolve, reject };
};

// Builds an instance whose `quote` formatter hands back a manually-controlled Promise.
// `kind` tells an amount quote apart from an ETA quote so each can be resolved separately.
export async function createOrderInstance() {
  const instance = i18next.createInstance();
  await instance.init({
    lng: 'en',
    fallbackLng: 'en',
    ns: ['checkout'],
    defaultNS: 'checkout',
    initImmediate: false,
    resources: orderResources,
  });

  // every pending quote, tagged with the value it was asked to quote
  const amountQuotes = [];
  const etaQuotes = [];

  instance.services.formatter.add('quote', (value) => {
    const d = deferred();
    // amount values are numbers (cents); ETA values are strings
    if (typeof value === 'number') amountQuotes.push({ ...d, value });
    else etaQuotes.push({ ...d, value });
    return d.promise;
  });

  // runs on the resolved quote result, proving the raw settled value (not a Promise)
  // reaches the next formatter in the chain
  instance.services.formatter.add('currency', (value, lng, opt) =>
    new Intl.NumberFormat(lng, { style: 'currency', currency: opt.currency }).format(value),
  );
  instance.services.formatter.add('window', (value) => `arrives ${value}`);

  const controls = {
    amountQuotes,
    etaQuotes,
    // cents -> major units, handed straight to the currency formatter of the same chain
    resolveAmountQuote() {
      const entry = amountQuotes.shift();
      entry.resolve(entry.value / 100);
    },
    resolveEtaQuote() {
      const entry = etaQuotes.shift();
      entry.resolve(entry.value);
    },
    rejectAmountQuote(error) {
      amountQuotes.shift().reject(error);
    },
  };

  return { instance, controls };
}

// A second instance whose formatters resolve immediately: its t() output is the
// deterministic reference the async result must match.
export async function createSyncReferenceInstance() {
  const instance = i18next.createInstance();
  await instance.init({
    lng: 'en',
    fallbackLng: 'en',
    ns: ['checkout'],
    defaultNS: 'checkout',
    initImmediate: false,
    resources: orderResources,
  });
  instance.services.formatter.add('quote', (value) =>
    typeof value === 'number' ? value / 100 : value,
  );
  instance.services.formatter.add('currency', (value, lng, opt) =>
    new Intl.NumberFormat(lng, { style: 'currency', currency: opt.currency }).format(value),
  );
  instance.services.formatter.add('window', (value) => `arrives ${value}`);
  return instance;
}

const flushMicrotasks = (ticks = 20) =>
  Array.from({ length: ticks }).reduce((p) => p.then(() => {}), Promise.resolve());

// Deterministic demo. Interpolation (the outer amount) is awaited before nesting (the inner
// $t delivery) runs, so a single order text crosses two manual suspension points in order:
// first the amount quote hangs, then — once it resolves — the inner delivery ETA quote hangs.
// The cross-call interleaving (two orders, reverse completion) is covered in the test file.
async function main() {
  const { instance, controls } = await createOrderInstance();
  const reference = await createSyncReferenceInstance();

  const params = {
    orderId: 'A-1024',
    amount: 129900,
    itemCount: 3,
    speed: 'express',
    eta: 'tomorrow 9–12',
  };
  const pending = instance.tAsync('orderConfirm', params);

  await flushMicrotasks();
  console.log('outer amount quote pending:', controls.amountQuotes.length); // 1
  console.log('inner ETA quote pending:', controls.etaQuotes.length); // 0: nesting has not run yet

  // release the outer amount; the chain's currency formatter then runs and nesting starts
  controls.resolveAmountQuote();
  await flushMicrotasks();
  console.log('after amount resolves, inner ETA quote pending:', controls.etaQuotes.length); // 1

  // release the inner delivery ETA; the whole text can now finish
  controls.resolveEtaQuote();
  const text = await pending;

  console.log('tAsync :', text);
  console.log('t() ref :', reference.t('orderConfirm', params));
}

// ESM entry-point check so importing this file from tests does not run the demo
if (import.meta.url === `file://${process.argv[1]}`) {
  main();
}
