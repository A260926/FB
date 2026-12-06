import { describe, it, expect, vi } from 'vitest';
import i18next from '../../src/i18next.js';
import LanguageSwitchSession, {
  LanguageSwitchCancelledError,
} from '../../src/LanguageSwitchSession.js';

/**
 * A backend whose reads are never answered on their own: every `read()` registers a handle and
 * the test resolves or fails each `lng|ns` key explicitly, in whatever order the scenario needs
 * (including out-of-order / reverse completion). Equal `lng|ns` keys are deduplicated by the
 * BackendConnector queue/state, so a key usually has exactly one read handle per connector even
 * when several sessions, instances or clones wait on it.
 */
class ManualBackend {
  constructor() {
    this.type = 'backend';
    // declare the callback convention so the connector calls read(lng, ns, callback) directly
    this.callbackApi = true;
    this.readCalls = [];
    this.handles = new Map();
  }

  read(language, namespace, callback) {
    const key = `${language}|${namespace}`;
    this.readCalls.push({ lng: language, ns: namespace, key });
    const handle = {
      key,
      lng: language,
      ns: namespace,
      callback,
      settled: false,
      resolve: (data) => {
        if (handle.settled) return;
        handle.settled = true;
        callback(null, data);
      },
      fail: (err) => {
        if (handle.settled) return;
        handle.settled = true;
        callback(err || new Error(`manual backend failed for ${key}`));
      },
    };
    if (!this.handles.has(key)) this.handles.set(key, []);
    this.handles.get(key).push(handle);
    return undefined;
  }

  handlesFor(key) {
    return this.handles.get(key) || [];
  }

  readCount(key) {
    return this.readCalls.filter((call) => call.key === key).length;
  }

  // Answer every pending read for a key (a shared key has one connector read; several independent
  // instances sharing this backend object each have their own).
  resolve(key, data) {
    this.handlesFor(key).forEach((handle) => handle.resolve(data));
  }

  fail(key, err) {
    this.handlesFor(key).forEach((handle) => handle.fail(err));
  }

  // Resolve the given keys in the given order, with generated bundles.
  resolveInOrder(keys, dataFor) {
    keys.forEach((key) => {
      const [lng, ns] = key.split('|');
      this.resolve(key, dataFor ? dataFor(lng, ns) : bundle(lng, ns));
    });
  }

  pendingKeys() {
    return [...this.handles.keys()].filter((key) => this.handlesFor(key).some((h) => !h.settled));
  }
}

const bundle = (lng, ns, extra = {}) => ({
  hello: `${lng}:${ns}:hello`,
  title: `${lng}:${ns}:title`,
  ...extra,
});

// Creates an initialized instance whose initial `lng` namespaces have already been answered, so the
// test starts from a stable committed language. initAsync: false makes init's load register the
// manual reads synchronously.
async function createControlledInstance(backend, config = {}) {
  const { ns = ['common', 'app'], lng = 'en', fallbackLng = 'en', options = {} } = config;
  const i18n = i18next.createInstance();
  i18n.use(backend);
  const initPromise = i18n.init({
    lng,
    fallbackLng,
    ns,
    defaultNS: ns[0],
    initAsync: false,
    maxRetries: 0,
    maxParallelReads: 50,
    ...options,
  });
  const initialNs = options.ns || ns;
  initialNs.forEach((n) => backend.resolve(`${lng}|${n}`, bundle(lng, n)));
  await initPromise;
  return i18n;
}

const flushMicrotasks = async (times = 3) => {
  for (let i = 0; i < times; i += 1) await Promise.resolve();
};

describe('cancellable language switch sessions', () => {
  describe('ja selected first, de selected second with reverse completion', () => {
    it('cancels the older round, still caches late ja resources and never emits languageChanged for ja', async () => {
      const backend = new ManualBackend();
      const i18n = await createControlledInstance(backend);
      const languageChanged = [];
      i18n.on('languageChanged', (lng) => languageChanged.push(lng));

      // Round 1: Japanese, loading two namespaces at once (en fallback bundles are already cached).
      const ja = i18n.changeLanguageSession('ja');
      expect(ja).toBeInstanceOf(LanguageSwitchSession);
      expect(
        backend.readCalls
          .map((c) => c.key)
          .filter((k) => k.startsWith('ja|'))
          .sort(),
      ).toEqual(['ja|app', 'ja|common']);

      // Round 2: German starts before any ja answer -> the ja session is superseded.
      const de = i18n.changeLanguageSession('de');
      expect(ja.status).toBe('cancelled');
      expect(ja.cancelled).toBe(true);
      expect(ja.signal.aborted).toBe(true);
      const jaResult = await ja.promise;
      expect(jaResult).toMatchObject({
        status: 'cancelled',
        cancelled: true,
        canceled: true,
        id: ja.id,
        lng: 'ja',
        reason: 'superseded',
      });
      // awaiting the result-mode session yields the same explicit result
      await expect(ja).resolves.toEqual(jaResult);

      // Answer German first (reverse of the call order / the ja requests were opened first).
      backend.resolve('de|common', bundle('de', 'common'));
      backend.resolve('de|app', bundle('de', 'app'));
      const deResult = await de.promise;
      expect(deResult).toMatchObject({ status: 'committed', committed: true, lng: 'de' });
      expect(i18n.language).toBe('de');
      expect(i18n.languages).toEqual(['de', 'en']);
      expect(languageChanged).toEqual(['de']);
      expect(i18n.t('common:hello')).toBe('de:common:hello');

      // The late Japanese resources arrive after German is committed: they fill the ja cache but
      // must not move the current language or trigger a Japanese languageChanged.
      backend.resolve('ja|common', bundle('ja', 'common'));
      backend.resolve('ja|app', bundle('ja', 'app'));
      await flushMicrotasks();

      expect(i18n.hasResourceBundle('ja', 'common')).toBe(true);
      expect(i18n.hasResourceBundle('ja', 'app')).toBe(true);
      expect(i18n.getResourceBundle('ja', 'common')).toEqual(bundle('ja', 'common'));
      expect(i18n.getResourceBundle('ja', 'app')).toEqual(bundle('ja', 'app'));

      expect(i18n.language).toBe('de');
      expect(i18n.languages[0]).toBe('de');
      expect(languageChanged).toEqual(['de']);
      expect(i18n.t('common:hello')).toBe('de:common:hello');
      expect(ja.result.status).toBe('cancelled');

      // Same language+namespace underlying requests were merged: exactly one read per key.
      ['ja|common', 'ja|app', 'de|common', 'de|app'].forEach((key) => {
        expect(backend.readCount(key)).toBe(1);
      });
    });

    it('delivers an explicit result when cancel() is called directly and supports AbortSignal', async () => {
      const backend = new ManualBackend();
      const i18n = await createControlledInstance(backend);

      const session = i18n.changeLanguageSession('ja');
      const result = session.cancel('user switched away');
      expect(result.status).toBe('cancelled');
      expect(session.cancelled).toBe(true);
      expect(session.settled).toBe(true);
      expect(session.signal.aborted).toBe(true);
      expect(session.signal.reason).toBe('user switched away');
      expect(await session.promise).toBe(result);
      // idempotent
      expect(session.cancel('again')).toBe(result);

      backend.resolve('ja|common', bundle('ja', 'common'));
      backend.resolve('ja|app', bundle('ja', 'app'));
      expect(i18n.language).toBe('en');
      expect(i18n.hasResourceBundle('ja', 'common')).toBe(true);

      // AbortController-driven cancellation through options.signal
      const controller = new AbortController();
      const signalled = i18n.changeLanguageSession('de', { signal: controller.signal });
      controller.abort('aborted by controller');
      const signalledResult = await signalled.promise;
      expect(signalledResult.status).toBe('cancelled');
      expect(signalledResult.cancelled).toBe(true);
      expect(signalledResult.reason).toBe('aborted by controller');

      // The legacy changeLanguage() return is a real Promise<TFunction> augmented with the handle.
      const legacy = i18n.changeLanguage('fr');
      expect(legacy).toBeInstanceOf(Promise);
      expect(typeof legacy.cancel).toBe('function');
      expect(legacy.session).toBeInstanceOf(LanguageSwitchSession);
      legacy.cancel(new LanguageSwitchCancelledError('legacy cancel'));
      expect(legacy.cancelled).toBe(true);
      expect(legacy.status).toBe('cancelled');
      const legacyResult = await legacy.promise;
      expect(legacyResult.status).toBe('cancelled');

      // Let the rounds settle; the legacy await still resolves to the bound t function.
      backend.resolve('de|common', bundle('de', 'common'));
      backend.resolve('de|app', bundle('de', 'app'));
      backend.resolve('fr|common', bundle('fr', 'common'));
      backend.resolve('fr|app', bundle('fr', 'app'));
      const t = await legacy;
      expect(typeof t).toBe('function');
      expect(i18n.language).toBe('en');
    });

    it('the legacy changeLanguage() handle reports supersession through its rich promise', async () => {
      const backend = new ManualBackend();
      const i18n = await createControlledInstance(backend);
      const first = i18n.changeLanguage('ja');
      const second = i18n.changeLanguage('de');

      expect(first.cancelled).toBe(true);
      expect((await first.promise).status).toBe('cancelled');
      expect(second.status).toBe('pending');

      // reverse completion
      backend.resolveInOrder(['de|common', 'de|app', 'ja|common', 'ja|app']);
      const secondResult = await second.promise;
      expect(secondResult.status).toBe('committed');
      expect(i18n.language).toBe('de');
      const firstT = await first;
      expect(typeof firstT).toBe('function');
    });
  });

  describe('request merging and waiter isolation', () => {
    it('shares one underlying request across sessions and a clone; cancelling one waiter leaves the others', async () => {
      const backend = new ManualBackend();
      const parent = await createControlledInstance(backend);
      const parentEvents = [];
      parent.on('languageChanged', (lng) => parentEvents.push(lng));

      // Parent waiter round 1 for Italian.
      const parentIt = parent.changeLanguageSession('it');
      expect(backend.readCount('it|common')).toBe(1);
      expect(backend.readCount('it|app')).toBe(1);

      // A clone shares the parent's connector and store: its waiters join the in-flight requests.
      const clone = parent.cloneInstance({ initAsync: false });
      const cloneIt = clone.changeLanguageSession('it');
      expect(backend.readCount('it|common')).toBe(1);
      expect(backend.readCount('it|app')).toBe(1);

      // A second parent session for the same language joins the same requests and supersedes the first.
      const parentIt2 = parent.changeLanguageSession('it');
      expect(backend.readCount('it|common')).toBe(1);
      expect(backend.readCount('it|app')).toBe(1);

      // Cancelling the original parent waiter must not affect the clone or the newest parent waiter.
      parentIt.cancel();
      expect(parentIt.status).toBe('cancelled');

      backend.resolve('it|common', bundle('it', 'common'));
      backend.resolve('it|app', bundle('it', 'app'));

      const [cloneResult, parent2Result] = await Promise.all([cloneIt.promise, parentIt2.promise]);
      expect(cloneResult.status).toBe('committed');
      expect(parent2Result.status).toBe('committed');
      expect(clone.language).toBe('it');
      expect(parent.language).toBe('it');
      // Only the newest parent session commits on the parent; the cancelled first round emits nothing.
      expect(parentEvents).toEqual(['it']);
      expect(clone.t('common:hello')).toBe('it:common:hello');

      ['it|common', 'it|app'].forEach((key) => expect(backend.readCount(key)).toBe(1));
    });

    it('cancelling a session on one instance does not affect another instance waiting on the same backend', async () => {
      const backend = new ManualBackend();
      const a = await createControlledInstance(backend);
      const b = await createControlledInstance(backend);

      const sessionA = a.changeLanguageSession('ja');
      const sessionB = b.changeLanguageSession('ja');

      // Separate connectors => separate reads per instance (merging is per connector/shared clone).
      expect(backend.readCount('ja|common')).toBe(2);
      expect(backend.readCount('ja|app')).toBe(2);

      sessionA.cancel();
      backend.resolve('ja|common', bundle('ja', 'common'));
      backend.resolve('ja|app', bundle('ja', 'app'));

      const resultB = await sessionB.promise;
      expect(resultB.status).toBe('committed');
      expect(b.language).toBe('ja');
      expect(b.t('common:hello')).toBe('ja:common:hello');
      expect(a.language).toBe('en');
      expect((await sessionA.promise).status).toBe('cancelled');
      // instance A's resources were still cached by its own connector/store
      expect(a.hasResourceBundle('ja', 'common')).toBe(true);
    });
  });

  describe('partial failure and the commit policy', () => {
    it('commits by default when a namespace of the round fails and still reports the errors', async () => {
      const backend = new ManualBackend();
      const i18n = await createControlledInstance(backend);
      const events = [];
      i18n.on('languageChanged', (lng) => events.push(lng));

      const session = i18n.changeLanguageSession('ja');
      backend.resolve('ja|common', bundle('ja', 'common'));
      backend.fail('ja|app', new Error('app namespace boom'));

      const result = await session.promise;
      expect(result.status).toBe('committed');
      expect(i18n.language).toBe('ja');
      expect(events).toEqual(['ja']);
      expect(i18n.t('common:hello')).toBe('ja:common:hello');
      expect(i18n.hasResourceBundle('ja', 'common')).toBe(true);
      expect(i18n.hasResourceBundle('ja', 'app')).toBe(false);
    });

    it('with the abort policy a partial failure keeps the previous language and never mixes languages', async () => {
      const backend = new ManualBackend();
      const i18n = await createControlledInstance(backend, {
        options: { languageChangeFailurePolicy: 'abort' },
      });
      const changed = [];
      const failed = vi.fn();
      i18n.on('languageChanged', (lng) => changed.push(lng));
      i18n.on('languageChangeFailed', failed);

      const session = i18n.changeLanguageSession('ja');
      // While the round is in flight the page still translates with the committed English language.
      expect(i18n.language).toBe('en');
      expect(i18n.languages).toEqual(['en']);
      expect(i18n.t('common:hello')).toBe('en:common:hello');

      backend.resolve('ja|common', { hello: 'JA must not become current' });
      expect(i18n.language).toBe('en');
      expect(i18n.t('common:hello')).toBe('en:common:hello');

      backend.fail('ja|app', new Error('app namespace boom'));
      const result = await session.promise;
      expect(result.status).toBe('failed');
      expect(result.failed).toBe(true);
      expect(result.committed).toBe(false);
      expect(result.errors).toHaveLength(1);
      expect(result.errors[0].message).toBe('app namespace boom');

      // The switch is not committable: language props and the translator stay on English.
      expect(i18n.language).toBe('en');
      expect(i18n.languages).toEqual(['en']);
      expect(changed).toEqual([]);
      expect(failed).toHaveBeenCalledTimes(1);
      expect(failed.mock.calls[0][0]).toBe('ja');

      // The successfully loaded partial bundle is cached for a later switch.
      expect(i18n.getResourceBundle('ja', 'common').hello).toBe('JA must not become current');
      expect(i18n.t('common:hello')).toBe('en:common:hello');

      // A subsequent healthy switch commits normally.
      const de = i18n.changeLanguageSession('de');
      backend.resolve('de|common', bundle('de', 'common'));
      backend.resolve('de|app', bundle('de', 'app'));
      expect((await de.promise).status).toBe('committed');
      expect(i18n.language).toBe('de');
      expect(changed).toEqual(['de']);
      expect(i18n.t('common:hello')).toBe('de:common:hello');
    });

    it('applies the policy to failed fallback-hierarchy codes and accepts boolean/per-call overrides', async () => {
      const backend = new ManualBackend();
      // strict via the boolean alias `allowPartialLanguageLoad: false`
      const i18n = await createControlledInstance(backend, {
        options: { supportedLngs: ['en', 'de', 'de-DE', 'fr'], allowPartialLanguageLoad: false },
      });

      // Switch to a regional code: the round loads de-DE -> de -> en hierarchy (en is cached).
      const regional = i18n.changeLanguageSession('de-DE');
      const keys = ['de-DE|common', 'de-DE|app', 'de|common', 'de|app'];
      keys.forEach((key) => expect(backend.readCount(key)).toBe(1));

      backend.resolve('de-DE|common', bundle('de-DE', 'common'));
      backend.resolve('de-DE|app', bundle('de-DE', 'app'));
      backend.resolve('de|common', bundle('de', 'common'));
      backend.fail('de|app', new Error('fallback de app failed'));

      const result = await regional.promise;
      expect(result.status).toBe('failed');
      expect(i18n.language).toBe('en');

      // A per-call commit override wins over the strict instance option, on a fresh language.
      const overridden = i18n.changeLanguageSession('fr', { commitOnPartialLoad: true });
      backend.resolve('fr|common', bundle('fr', 'common'));
      backend.fail('fr|app', new Error('fr app failed'));
      const overriddenResult = await overridden.promise;
      expect(overriddenResult.status).toBe('committed');
      expect(i18n.language).toBe('fr');
    });
  });

  describe('direct loadNamespaces stays a plain loader', () => {
    it('loads newly added namespaces through the shared connector and resolves as before', async () => {
      const backend = new ManualBackend();
      const i18n = await createControlledInstance(backend, { ns: ['common'] });
      const events = [];
      i18n.on('languageChanged', (lng) => events.push(lng));

      const promise = i18n.loadNamespaces(['extra']);
      expect(promise).toBeInstanceOf(Promise);
      expect(backend.readCount('en|extra')).toBe(1);
      expect(backend.readCount('en|common')).toBe(1); // from init, not re-requested

      backend.resolve('en|extra', { extraKey: 'extra value' });
      await expect(promise).resolves.toBeUndefined();
      expect(i18n.hasResourceBundle('en', 'extra')).toBe(true);
      expect(i18n.t('extra:extraKey')).toBe('extra value');
      expect(events).toEqual([]); // loading namespaces never changes the language

      // callback style still works and fires with no error on success
      const callback = vi.fn();
      i18n.loadNamespaces(['extra2'], callback);
      expect(backend.readCount('en|extra2')).toBe(1);
      backend.resolve('en|extra2', { extra2Key: 'two' });
      expect(callback).toHaveBeenCalledTimes(1);
      expect(callback).toHaveBeenCalledWith(undefined);
      expect(i18n.t('extra2:extra2Key')).toBe('two');
    });
  });

  describe('instance destruction cleanup', () => {
    it('cancels pending sessions on destroy and late responses neither commit nor throw', async () => {
      const backend = new ManualBackend();
      const i18n = await createControlledInstance(backend);
      const languageChanged = vi.fn();
      i18n.on('languageChanged', languageChanged);

      const session = i18n.changeLanguageSession('ja');
      expect(backend.readCount('ja|common')).toBe(1);
      expect(backend.readCount('ja|app')).toBe(1);

      expect(i18n.destroy()).toBe(i18n);
      expect(i18n.destroyed).toBe(true);
      expect(i18n.observers.languageChanged).toBeUndefined();

      const result = await session.promise;
      expect(result).toMatchObject({ status: 'cancelled', reason: 'destroyed' });

      // The manually controlled backend answers after destruction: the connector chain and the
      // session callbacks run without throwing and never commit on the destroyed instance.
      expect(() => {
        backend.resolve('ja|common', bundle('ja', 'common'));
        backend.resolve('ja|app', bundle('ja', 'app'));
      }).not.toThrow();
      await flushMicrotasks();

      expect(i18n.language).toBe('en');
      expect(i18n.hasResourceBundle('ja', 'common')).toBe(true); // cache fill still happened
      expect(languageChanged).not.toHaveBeenCalled();
      expect(i18n.destroy()).toBe(i18n); // idempotent
    });

    it('destroying a clone cancels only that clone session; the parent and its waiters continue', async () => {
      const backend = new ManualBackend();
      const parent = await createControlledInstance(backend);
      const clone = parent.cloneInstance({ initAsync: false });

      const parentIt = parent.changeLanguageSession('it');
      const cloneIt = clone.changeLanguageSession('it');
      expect(backend.readCount('it|common')).toBe(1); // merged through the shared connector

      clone.destroy();
      const cloneResult = await cloneIt.promise;
      expect(cloneResult.status).toBe('cancelled');
      expect(cloneResult.reason).toBe('destroyed');

      backend.resolve('it|common', bundle('it', 'common'));
      backend.resolve('it|app', bundle('it', 'app'));

      const parentResult = await parentIt.promise;
      expect(parentResult.status).toBe('committed');
      expect(parent.language).toBe('it');
      expect(clone.language).toBe('en');
      expect(parent.t('common:hello')).toBe('it:common:hello');
    });
  });

  describe('public session surface', () => {
    it('exposes the cancellation error and a session result with stable discriminants', async () => {
      const error = new LanguageSwitchCancelledError('nope');
      expect(error.name).toBe('LanguageSwitchCancelledError');
      expect(error.code).toBe('LANGUAGE_SWITCH_CANCELLED');
      expect(error.cancelled).toBe(true);

      const backend = new ManualBackend();
      const i18n = await createControlledInstance(backend);
      const session = i18n.changeLanguageSession('ja');
      const result = session.cancel(error);
      expect(result.reason).toBe(error);
      expect(result).toHaveProperty('session', session);
      // cancelling through the instance by session object or id is idempotent and returns the result
      expect(i18n.cancelLanguageSwitch(session)).toBe(result);
      expect(i18n.cancelLanguageSwitch(session.id)).toBe(result);
      expect(i18n.cancelLanguageSwitch('ja')).toBe(result); // unknown id -> newest session
      // a new pending session can be cancelled through the instance without a target
      const next = i18n.changeLanguageSession('de');
      expect(i18n.cancelLanguageSwitch()).toMatchObject({
        status: 'cancelled',
        reason: 'cancelled',
      });
      expect(next.cancelled).toBe(true);
    });

    it('settles immediately for an already aborted signal and exposes the alias entry points', async () => {
      const backend = new ManualBackend();
      const i18n = await createControlledInstance(backend);

      // AbortSignal.abort() is already aborted before the session exists: the constructor must
      // settle the rich result without touching an uninitialized deferred.
      const preAborted = i18n.changeLanguageSession('ja', {
        signal: AbortSignal.abort('already gone'),
      });
      expect(preAborted.status).toBe('cancelled');
      expect(preAborted.cancelled).toBe(true);
      const result = await preAborted.promise;
      expect(result.status).toBe('cancelled');
      expect(result.reason).toBe('already gone');

      // every alias starts the same kind of session
      const aliases = [
        i18n.createLanguageSwitchSession('de'),
        i18n.createLanguageChangeSession('de'),
        i18n.languageChangeSession('de'),
        i18n.changeLanguageWithSession('de'),
        i18n.startLanguageSwitch('de'),
      ];
      aliases.forEach((session) => expect(session).toBeInstanceOf(LanguageSwitchSession));
      // only the newest alias is still pending; starting each one supersedes the previous
      expect(aliases.slice(0, -1).every((s) => s.cancelled)).toBe(true);
      expect(aliases[aliases.length - 1].status).toBe('pending');
      i18n.destroy();
    });
  });
});
