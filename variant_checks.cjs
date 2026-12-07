'use strict';

// Behavioral checks for Polyglot catalog mode. Every assertion goes through
// the supplied c.check / c.equal / c.throws harness (real assert calls).
const Polyglot = require('./index.js');

function silence() {}

const baseTable = {
  $select: ['gender', 'tone'],
  $plural: 'count',
  $forms: {
    'female|formal|one': '%{name} has one item',
    '*|*|other': '%{count} items'
  }
};

// ---------------------------------------------------------------------------
// Inheritance: locale chains, barriers, contracts and catalog maintenance
// ---------------------------------------------------------------------------
async function testInheritance(c) {
  // Parent precise branch beats a nearer wildcard branch; same tuple is
  // overridden by the nearer catalog.
  const p = new Polyglot({
    locale: 'fr-CA',
    fallbackLocale: 'en',
    catalogs: {
      en: { notice: baseTable },
      'fr-CA': {
        notice: {
          $select: ['gender', 'tone'],
          $plural: 'count',
          $forms: {
            'female|*|one': 'fille une',
            '*|*|other': 'articles %{count}'
          }
        }
      }
    },
    warn: silence
  });

  // Same tuple ("*|*|other") -> nearer fr-CA catalog wins.
  c.equal(
    p.t('notice', { gender: 'male', tone: 'casual', count: 3 }),
    'articles 3',
    'same tuple is overridden by the nearer regional catalog'
  );
  // Parent tuple has more literal string axes at the same plural priority,
  // so the English exact branch wins over the French wildcard.
  c.equal(
    p.t('notice', { gender: 'female', tone: 'formal', count: 1, name: 'Ada' }),
    'Ada has one item',
    'parent precise branch wins over child wildcard branch'
  );
  // Request not matching the precise English tuple falls through to fr-CA.
  c.equal(
    p.t('notice', { gender: 'female', tone: 'casual', count: 1, name: 'Ada' }),
    'fille une',
    'regional wildcard still serves tuples the parent cannot match'
  );

  // Locale chain: current locale and parents, then fallback and parents,
  // de-duplicated while preserving order.
  const chain = new Polyglot({
    locale: 'fr-CA',
    fallbackLocale: 'en-GB',
    catalogs: {
      en: { k: 'english' },
      'en-GB': { k: 'british' },
      fr: { k: 'francais' }
    },
    warn: silence
  });
  c.equal(
    chain.t('k'),
    'francais',
    'parent locale "fr" is reached before the fallback chain'
  );
  chain.locale('en-GB');
  c.equal(chain.t('k'), 'british', 'nearest locale wins inside the fallback chain');
  chain.locale('en');
  c.equal(chain.t('k'), 'english', 'fallback parent locale is reachable');

  const deduped = new Polyglot({
    locale: 'fr-CA',
    fallbackLocale: 'fr',
    catalogs: { fr: { k: 'only-fr' }, en: { k: 'english' } },
    warn: silence
  });
  c.equal(
    deduped.t('k'),
    'only-fr',
    'fallback locale already in the parent chain is not appended twice'
  );
  deduped.locale('fr-CA');
  // "en" is not part of any chain without a fallbackLocale pointing at it.
  const noFallback = new Polyglot({
    locale: 'fr-CA',
    catalogs: { 'fr-CA': {}, en: { k: 'english' } },
    warn: silence
  });
  let warned = false;
  noFallback.warn = function () { warned = true; };
  c.equal(noFallback.t('k'), 'k', 'without fallbackLocale unrelated catalogs are not searched');
  c.check(warned, 'missing key triggers the warn hook');

  // Intl canonicalization of accepted language[-Script][-Region] shapes.
  const canonical = new Polyglot({
    locale: 'zh-hant-tw',
    catalogs: { 'Zh-Hant-TW': { k: 'traditional' } },
    warn: silence
  });
  c.equal(canonical.locale(), 'zh-Hant-TW', 'locale case is canonicalized with Intl');
  c.equal(canonical.t('k'), 'traditional', 'canonicalized locale and catalog key converge');

  // Every other locale shape is rejected. An empty/falsy locale keeps the
  // legacy default of 'en' rather than being treated as an explicit locale.
  ['en_US', 'en-US-u-nu-latn', 'english', '123', 'fr-CA-extra'].forEach((bad) => {
    c.throws(
      () => new Polyglot({ locale: bad, catalogs: { en: {} }, warn: silence }),
      RangeError,
      'unsupported locale shape is rejected: ' + JSON.stringify(bad)
    );
  });
  c.throws(
    () => p.locale('en_US'),
    RangeError,
    'runtime locale switching validates the shape too'
  );

  // A plain string in a nearer layer is a barrier stopping the walk to a
  // farther variant table.
  const barrier = new Polyglot({
    locale: 'fr-CA',
    fallbackLocale: 'en',
    catalogs: {
      en: { k: { $select: ['g'], $plural: 'n', $forms: { '*|other': 'english-table' } } },
      fr: { k: 'plain french string' }
    },
    warn: silence
  });
  c.equal(
    barrier.t('k', { g: 'x', n: 2 }),
    'plain french string',
    'nearest plain string is used directly and hides farther tables'
  );

  // Removing that barrier would expose an incompatible child table: the
  // mutation must fail and leave the previous content in place.
  const guarded = new Polyglot({
    locale: 'fr-CA',
    fallbackLocale: 'en',
    catalogs: {
      en: { k: { $select: ['g'], $plural: 'n', $forms: { '*|other': 'english-table' } } },
      fr: { k: 'plain french string' },
      'fr-CA': { k: { $select: ['x'], $plural: 'n', $forms: { '*|other': 'regional-table' } } }
    },
    warn: silence
  });
  c.equal(guarded.t('k', { x: 'z', n: 2 }), 'regional-table', 'regional table is reachable while barrier exists');
  c.throws(
    () => guarded.unsetLocale('fr', 'k'),
    /Variant contract mismatch/,
    'removing the string barrier fails on the inherited axis contract conflict'
  );
  c.equal(
    guarded.t('k', { x: 'z', n: 2 }),
    'regional-table',
    'failed barrier removal preserves the previous catalog state'
  );
  c.throws(
    () => guarded.clearLocale('fr'),
    /Variant contract mismatch/,
    'clearing the barrier locale is rejected for the same reason'
  );

  // Updating a parent catalog must re-validate every affected child region.
  c.throws(
    () => guarded.extendLocale('en', {
      k: { $select: ['different'], $plural: 'n', $forms: { '*|other': 'new-contract' } }
    }),
    /Variant contract mismatch/,
    'parent update that breaks a child contract is rejected'
  );
  c.equal(
    guarded.t('k', { x: 'z', n: 2 }),
    'regional-table',
    'rejected parent update leaves existing translations intact'
  );

  // Contract conflicts are already rejected at construction time.
  c.throws(
    () => new Polyglot({
      locale: 'fr-CA',
      fallbackLocale: 'en',
      catalogs: {
        en: { k: { $select: ['g'], $plural: 'n', $forms: { '*|other': 'a' } } },
        'fr-CA': { k: { $select: ['x'], $plural: 'n', $forms: { '*|other': 'b' } } }
      },
      warn: silence
    }),
    /Variant contract mismatch/,
    'construction rejects incompatible inherited variant contracts'
  );

  // Layers missing the key are simply skipped.
  const skips = new Polyglot({
    locale: 'fr-CA',
    fallbackLocale: 'en',
    catalogs: {
      'fr-CA': { other: 'x' },
      fr: {},
      en: { k: 'english only' }
    },
    warn: silence
  });
  c.equal(skips.t('k'), 'english only', 'layers without the key are skipped');

  // Input catalogs are copied: mutating the caller's objects afterwards
  // cannot change the instance.
  const external = {
    en: { k: { $select: [], $plural: 'n', $forms: { other: 'original' } } }
  };
  const isolated = new Polyglot({ locale: 'en', catalogs: external, warn: silence });
  external.en.k.$forms.other = 'mutated';
  external.en.k.$forms['=0'] = 'added';
  external.en.extra = 'new';
  c.equal(isolated.t('k', { n: 5 }), 'original', 'external catalog mutations do not leak in');
  c.check(!isolated.has('extra'), 'externally added keys stay invisible');

  // has() reflects effective inherited strings and any valid branch.
  c.check(p.has('notice'), 'has() sees an inherited variant table');
  c.check(!p.has('absent'), 'has() is false for unknown keys');
}

// ---------------------------------------------------------------------------
// Selection: parameter validation, plural classification, ranking, ambiguity
// ---------------------------------------------------------------------------
async function testSelection(c) {
  // Russian cardinal classification through Intl.PluralRules.
  const ru = new Polyglot({
    locale: 'ru',
    catalogs: {
      ru: {
        apples: {
          $select: [],
          $plural: 'count',
          $forms: {
            one: '%{count} яблоко (one)',
            few: '%{count} яблока (few)',
            many: '%{count} яблок (many)',
            other: '%{count} яблоко (other)'
          }
        }
      }
    },
    warn: silence
  });
  c.equal(ru.t('apples', { count: 1 }), '1 яблоко (one)', 'Russian one');
  c.equal(ru.t('apples', { count: 2 }), '2 яблока (few)', 'Russian few for 2');
  c.equal(ru.t('apples', { count: 22 }), '22 яблока (few)', 'Russian few for 22');
  c.equal(ru.t('apples', { count: 3 }), '3 яблока (few)', 'Russian few for 3');
  c.equal(ru.t('apples', { count: 11 }), '11 яблок (many)', 'Russian many for 11');
  c.equal(ru.t('apples', { count: 0 }), '0 яблок (many)', 'Russian many for 0');

  // Exact numeric tuple beats the plural category, which beats "other".
  const ranked = new Polyglot({
    locale: 'ru',
    catalogs: {
      ru: {
        n: {
          $select: [],
          $plural: 'count',
          $forms: {
            '=2': 'exact two',
            few: 'few form',
            other: 'other form'
          }
        }
      }
    },
    warn: silence
  });
  c.equal(ranked.t('n', { count: 2 }), 'exact two', 'exact =2 outranks the few category');
  c.equal(ranked.t('n', { count: 3 }), 'few form', 'category outranks other');
  c.equal(ranked.t('n', { count: 11 }), 'other form', 'other catches remaining categories');
  c.equal(ranked.t('n', { count: 2.5 }), 'other form', 'fractional counts never match exact integers');

  // Literal string axes win over wildcards when plural priority is equal.
  const literal = new Polyglot({
    locale: 'en',
    catalogs: {
      en: {
        m: {
          $select: ['a', 'b'],
          $plural: 'n',
          $forms: {
            'x|*|other': 'one literal',
            '*|y|other': 'one literal too',
            'x|y|other': 'two literals',
            '*|*|other': 'none'
          }
        }
      }
    },
    warn: silence
  });
  c.equal(literal.t('m', { a: 'x', b: 'y', n: 5 }), 'two literals', 'most literal tuple wins');
  c.equal(literal.t('m', { a: 'x', b: 'z', n: 5 }), 'one literal', 'single-literal tuple beats all-wildcard');
  c.equal(literal.t('m', { a: 'z', b: 'z', n: 5 }), 'none', 'all-wildcard tuple still matches');

  // Ambiguity: same plural priority and same literal count, regardless of
  // object insertion order. The error must name key, locale and both tuples.
  const ambiguousFormsA = { 'x|*|other': '1', '*|y|other': '2' };
  const ambiguousFormsB = { '*|y|other': '2', 'x|*|other': '1' };
  [ambiguousFormsA, ambiguousFormsB].forEach((forms, index) => {
    const amb = new Polyglot({
      locale: 'en',
      catalogs: { en: { x: { $select: ['a', 'b'], $plural: 'n', $forms: forms } } },
      warn: silence
    });
    c.throws(
      () => amb.t('x', { a: 'x', b: 'y', n: 5 }),
      (error) => error instanceof Error
        && error.message.indexOf('"x"') !== -1
        && error.message.indexOf('"en"') !== -1
        && error.message.indexOf('x|*|other') !== -1
        && error.message.indexOf('*|y|other') !== -1,
      'ambiguity error names key, locale and conflicting tuples (order ' + index + ')'
    );
  });

  // Parameter validation for variant lookups.
  const strict = new Polyglot({
    locale: 'en',
    catalogs: {
      en: {
        v: {
          $select: ['gender', 'tone'],
          $plural: 'count',
          $forms: { '*|*|other': 'ok' }
        }
      }
    },
    warn: silence
  });
  c.throws(() => strict.t('v', { tone: 'formal', count: 1 }), /gender/, 'missing string axis throws');
  c.throws(() => strict.t('v', { gender: '', tone: 'formal', count: 1 }), TypeError, 'empty axis string throws');
  c.throws(() => strict.t('v', { gender: 'a|b', tone: 'formal', count: 1 }), TypeError, 'axis containing | throws');
  c.throws(() => strict.t('v', { gender: 7, tone: 'formal', count: 1 }), TypeError, 'non-string axis throws');
  c.throws(() => strict.t('v', { gender: null, tone: 'formal', count: 1 }), TypeError, 'null axis throws');
  c.throws(() => strict.t('v', { gender: 'f', tone: 'formal' }), /count/, 'missing plural parameter throws');
  c.throws(() => strict.t('v', { gender: 'f', tone: 'formal', count: -1 }), TypeError, 'negative count throws');
  c.throws(() => strict.t('v', { gender: 'f', tone: 'formal', count: NaN }), TypeError, 'NaN count throws');
  c.throws(() => strict.t('v', { gender: 'f', tone: 'formal', count: Infinity }), TypeError, 'Infinity count throws');
  c.throws(() => strict.t('v', { gender: 'f', tone: 'formal', count: '3' }), TypeError, 'string count throws');

  // Numeric shorthand only supplies smart_count.
  const countOnly = new Polyglot({
    locale: 'en',
    catalogs: {
      en: { c: { $select: [], $plural: 'count', $forms: { other: '%{count} items' } } }
    },
    warn: silence
  });
  c.throws(
    () => countOnly.t('c', 3),
    /count/,
    'numeric shorthand does not fabricate the named plural parameter'
  );
  const smart = new Polyglot({
    locale: 'en',
    catalogs: {
      en: { s: { $select: [], $plural: 'smart_count', $forms: { other: '%{smart_count} items' } } }
    },
    warn: silence
  });
  c.equal(smart.t('s', 3), '3 items', 'numeric shorthand works when the plural axis is smart_count');

  // Empty $select: tuples carry only the plural segment.
  const noAxes = new Polyglot({
    locale: 'en',
    catalogs: {
      en: { e: { $select: [], $plural: 'n', $forms: { '=0': 'zero', other: 'some' } } }
    },
    warn: silence
  });
  c.equal(noAxes.t('e', { n: 0 }), 'zero', 'empty $select with exact tuple');
  c.equal(noAxes.t('e', { n: 9 }), 'some', 'empty $select with category tuple');

  // Empty string is a valid branch and needs no interpolation parameters to
  // be detected by has().
  const empty = new Polyglot({
    locale: 'en',
    catalogs: {
      en: { blank: { $select: [], $plural: 'n', $forms: { '=0': '', other: 'text' } } }
    },
    warn: silence
  });
  c.equal(empty.t('blank', { n: 0 }), '', 'empty string branch renders as empty string');
  c.check(empty.has('blank'), 'has() is true while at least one valid branch exists');

  // After branch selection only ordinary interpolation runs: custom tokens,
  // replace callbacks and literal "||||" all keep working.
  const custom = new Polyglot({
    locale: 'en',
    interpolation: { prefix: '{{', suffix: '}}' },
    catalogs: {
      en: { hi: { $select: ['g'], $plural: 'n', $forms: { '*|other': 'Hi {{name}} |||| done' } } }
    },
    warn: silence
  });
  c.equal(
    custom.t('hi', { g: 'f', n: 2, name: 'Ada' }),
    'Hi Ada |||| done',
    'custom interpolation runs and |||| stays literal inside a branch'
  );

  let replaceCalls = 0;
  const replaced = new Polyglot({
    locale: 'en',
    replace: function customReplace() {
      replaceCalls += 1;
      return String.prototype.replace.apply(this, arguments);
    },
    catalogs: {
      en: { hi: { $select: [], $plural: 'n', $forms: { other: '%{name}!' } } }
    },
    warn: silence
  });
  c.equal(replaced.t('hi', { n: 2, name: 'Bo' }), 'Bo!', 'custom replace callback is preserved');
  c.check(replaceCalls > 0, 'the custom replace callback actually ran');

  // Missing branch falls back through _, onMissingKey / allowMissing / warn.
  const missing = new Polyglot({ locale: 'en', catalogs: { en: {} }, warn: silence });
  c.equal(
    missing.t('gone', { _: 'default %{x}', x: 'v' }),
    'default v',
    'underscore default is used when no branch matches'
  );
  let onMissingArgs = null;
  const onMissing = new Polyglot({
    locale: 'en',
    catalogs: { en: {} },
    onMissingKey(key, options, locale) { onMissingArgs = [key, options, locale]; return 'handler'; },
    warn: silence
  });
  c.equal(onMissing.t('gone', { n: 1 }), 'handler', 'onMissingKey handles unmatched variant keys');
  c.equal(onMissingArgs[0], 'gone', 'onMissingKey receives the key');
  c.equal(onMissingArgs[2], 'en', 'onMissingKey receives the locale');

  const allow = new Polyglot({
    locale: 'en',
    allowMissing: true,
    catalogs: { en: {} },
    warn: silence
  });
  c.equal(allow.t('missing.key', { smart_count: 2 }), 'missing.key', 'allowMissing routes through transformPhrase');

  // Plain catalog strings keep the legacy |||| plural behavior, including
  // custom pluralRules.
  const oldStyle = new Polyglot({
    locale: 'fr',
    catalogs: { fr: { items: 'one item |||| %{smart_count} items' } },
    warn: silence
  });
  c.equal(oldStyle.t('items', 0), 'one item', 'legacy string pluralization in catalog mode (fr)');
  c.equal(oldStyle.t('items', 5), '5 items', 'legacy string plural form selection');
  c.equal(
    oldStyle.t('items'),
    'one item |||| %{smart_count} items',
    'without smart_count the delimiter remains part of the string'
  );

  const customRules = new Polyglot({
    locale: 'xx',
    pluralRules: {
      pluralTypes: { custom: (n) => (n === 1 ? 0 : 1) },
      pluralTypeToLanguages: { custom: ['xx'] }
    },
    catalogs: { xx: { items: 'singular |||| plural' } },
    warn: silence
  });
  c.equal(customRules.t('items', 1), 'singular', 'custom pluralRules apply to catalog plain strings');
  c.equal(customRules.t('items', 2), 'plural', 'custom pluralRules plural form');

  // Invalid tuples are rejected when entered, not silently unmatchable.
  c.throws(
    () => new Polyglot({
      locale: 'en',
      catalogs: { en: { bad: { $select: ['g'], $plural: 'n', $forms: { 'other': 'x' } } } },
      warn: silence
    }),
    /Invalid tuple/,
    'tuple with the wrong number of segments is rejected'
  );
  c.throws(
    () => new Polyglot({
      locale: 'en',
      catalogs: { en: { bad: { $select: ['g'], $plural: 'n', $forms: { '*|=02': 'x' } } } },
      warn: silence
    }),
    /Invalid tuple/,
    'exact number with a leading zero is rejected'
  );
  c.throws(
    () => new Polyglot({
      locale: 'en',
      catalogs: { en: { bad: { $select: ['g'], $plural: 'n', $forms: { '*|lots': 'x' } } } },
      warn: silence
    }),
    /Invalid tuple/,
    'unknown plural category is rejected'
  );
  c.throws(
    () => new Polyglot({
      locale: 'en',
      catalogs: { en: { bad: { $select: ['g', 'g'], $plural: 'n', $forms: { '*|*|other': 'x' } } } },
      warn: silence
    }),
    /Duplicate/,
    'duplicate $select axes are rejected'
  );
  c.throws(
    () => new Polyglot({
      locale: 'en',
      catalogs: { en: { bad: { $select: ['n'], $plural: 'n', $forms: { '*|other': 'x' } } } },
      warn: silence
    }),
    /must not also appear/,
    '$plural overlapping an axis is rejected'
  );
  c.throws(
    () => new Polyglot({
      locale: 'en',
      catalogs: { en: { bad: { $select: [], $plural: 'n', $forms: {}, $bogus: true } } },
      warn: silence
    }),
    /Unknown variant table field/,
    'unknown table fields are rejected'
  );
}

// ---------------------------------------------------------------------------
// Mutations: locale-scoped editing, recovery, legacy compatibility
// ---------------------------------------------------------------------------
async function testMutations(c) {
  const p = new Polyglot({
    locale: 'fr-CA',
    fallbackLocale: 'en',
    catalogs: {
      en: {
        notice: baseTable,
        onlyEnglish: 'english'
      },
      'fr-CA': {
        notice: {
          $select: ['gender', 'tone'],
          $plural: 'count',
          $forms: { 'female|*|one': 'fille une' }
        }
      }
    },
    phrases: { seeded: 'initial phrase' },
    warn: silence
  });

  // Constructor phrases land in the initial (current) locale catalog.
  c.equal(p.t('seeded'), 'initial phrase', 'constructor phrases join the initial locale');
  c.check(!new Polyglot({ locale: 'en', catalogs: { en: {} }, warn: silence }).has('seeded'),
    'constructor phrases are not scattered into other locales');

  // extend merges $forms; null deletes one regional tuple so the parent
  // tuple becomes visible again, and re-adding recovers the regional one.
  const casual = { gender: 'female', tone: 'casual', count: 1 };
  c.equal(p.t('notice', casual), 'fille une', 'regional tuple initially wins');
  p.extend({
    notice: {
      $select: ['gender', 'tone'],
      $plural: 'count',
      $forms: { 'female|*|one': null }
    }
  });
  c.equal(
    p.t('notice', { gender: 'female', tone: 'casual', count: 3 }),
    '3 items',
    'null form removes the regional tuple and exposes the parent table'
  );
  p.extend({
    notice: {
      $select: ['gender', 'tone'],
      $plural: 'count',
      $forms: { 'female|*|one': 'fille une' }
    }
  });
  c.equal(p.t('notice', casual), 'fille une', 're-added regional tuple is restored');

  // unset removes the whole regional key but never touches parent catalogs.
  p.unset({ notice: { $select: ['gender', 'tone'], $plural: 'count', $forms: {} } });
  c.check(p.has('notice'), 'key remains visible through the parent catalog after local unset');
  c.equal(
    p.t('notice', { gender: 'female', tone: 'formal', count: 1, name: 'Ada' }),
    'Ada has one item',
    'unset only removes the regional entry, parent survives'
  );
  p.unset('onlyEnglish');
  c.equal(p.t('onlyEnglish'), 'english', 'unset on a parent-only key does not delete the parent');

  // Nested objects and prefixes still flatten; variant tables stay leaves.
  p.extend({ nav: { msg: { $select: [], $plural: 'n', $forms: { other: 'nested %{n}' } } } }, 'ui');
  c.equal(p.t('ui.nav.msg', { n: 4 }), 'nested 4', 'prefix plus nested flattening reaches the variant leaf');

  // replace/clear only operate on the current locale; parents stay intact.
  p.replace({ fresh: 'regional only' });
  c.check(!p.has('ui.nav.msg'), 'replace drops previous regional phrases');
  c.equal(p.t('onlyEnglish'), 'english', 'replace cannot remove parent catalog entries');
  p.clear();
  c.check(!p.has('fresh'), 'clear empties the current locale');
  c.equal(p.t('onlyEnglish'), 'english', 'clear cannot remove parent catalog entries');

  // Explicit-locale editors target the named region, not the current one.
  p.extendLocale('fr', { regional: 'francais' });
  p.locale('fr');
  c.equal(p.t('regional'), 'francais', 'extendLocale wrote the requested locale');
  // Clearing the current fr-CA catalog must not remove what was written to fr.
  p.locale('fr-CA');
  p.clear();
  p.locale('fr');
  c.equal(p.t('regional'), 'francais', 'extendLocale(fr) did not land in the fr-CA catalog');
  p.extendLocale('fr-CA', { local: 'quebecois' });
  p.locale('fr-CA');
  c.equal(p.t('local'), 'quebecois', 'the fr-CA catalog stayed in place across locale switches');
  p.locale('fr');
  c.check(!p.has('local'), 'locale switching does not move catalogs between locales');
  p.unsetLocale('fr', 'regional');
  c.check(!p.has('regional'), 'unsetLocale removes from the named locale');
  p.extendLocale('fr', { a: '1', b: '2' });
  p.replaceLocale('fr', { only: 'replaced' });
  c.check(!p.has('a'), 'replaceLocale swaps only the named locale');
  c.equal(p.t('only'), 'replaced', 'replaceLocale content is readable in that locale');
  p.clearLocale('fr');
  c.check(!p.has('only'), 'clearLocale empties only the named locale');
  c.equal(p.t('onlyEnglish'), 'english', 'locale-scoped clear leaves parent/fallback catalogs alone');

  // Failed mutations are atomic: invalid content leaves prior state intact.
  const editor = new Polyglot({
    locale: 'en',
    catalogs: {
      en: { k: { $select: ['g'], $plural: 'n', $forms: { '*|other': 'before' } } }
    },
    warn: silence
  });
  c.throws(
    () => editor.extend({ k: { $select: ['g'], $plural: 'n', $forms: { 'bad-segment': 'x' } } }),
    /Invalid tuple/,
    'invalid tuple is rejected while editing'
  );
  c.equal(editor.t('k', { g: 'a', n: 2 }), 'before', 'rejected extend preserves previous content');
  c.throws(
    () => editor.extend({ k: { $select: ['different'], $plural: 'n', $forms: { '*|other': 'x' } } }),
    /Variant contract mismatch/,
    'contract-breaking extend is rejected'
  );
  c.equal(editor.t('k', { g: 'a', n: 2 }), 'before', 'rejected contract change preserves previous content');
  c.throws(
    () => editor.replace({ k: { $select: [], $plural: 'n', $forms: { nope: 'x' } } }),
    /Invalid tuple/,
    'invalid replace is rejected'
  );
  c.equal(editor.t('k', { g: 'a', n: 2 }), 'before', 'rejected replace preserves previous content');

  // Add/delete recovery across locales: deleting a regional override makes
  // the parent visible; adding it back shadows the parent again.
  const recovery = new Polyglot({
    locale: 'fr-CA',
    fallbackLocale: 'en',
    catalogs: {
      en: { k: { $select: [], $plural: 'n', $forms: { other: 'parent %{n}', '=0': 'parent zero' } } },
      'fr-CA': { k: { $select: [], $plural: 'n', $forms: { other: 'child %{n}' } } }
    },
    warn: silence
  });
  c.equal(recovery.t('k', { n: 3 }), 'child 3', 'child override wins initially');
  recovery.extendLocale('fr-CA', { k: { $select: [], $plural: 'n', $forms: { other: null } } });
  c.equal(recovery.t('k', { n: 3 }), 'parent 3', 'null restores the parent tuple');
  c.equal(recovery.t('k', { n: 0 }), 'parent zero', 'parent-only exact tuple stays reachable after deletion');
  recovery.extendLocale('fr-CA', { k: { $select: [], $plural: 'n', $forms: { other: 'child %{n}' } } });
  c.equal(recovery.t('k', { n: 3 }), 'child 3', 're-added override shadows the parent again');

  // Legacy mode without catalogs keeps every historical behavior.
  const legacy = new Polyglot({
    locale: 'en',
    phrases: {
      nested: { hello: 'Hi %{name}' },
      items: 'one item |||| %{smart_count} items'
    },
    warn: silence
  });
  c.equal(legacy.t('nested.hello', { name: 'Ada' }), 'Hi Ada', 'legacy nested phrases still flatten');
  c.equal(legacy.t('items', 1), 'one item', 'legacy |||| pluralization unchanged');
  c.equal(legacy.t('items', 0), '0 items', 'legacy plural form for zero unchanged');
  legacy.extend({ more: 'added' });
  c.equal(legacy.t('more'), 'added', 'legacy extend still works');
  legacy.unset('more');
  c.check(!legacy.has('more'), 'legacy unset still works');
  legacy.replace({ only: 'only' });
  c.check(!legacy.has('items'), 'legacy replace still clears old phrases');
  legacy.clear();
  c.check(!legacy.has('only'), 'legacy clear still empties phrases');

  // Variant-shaped objects without the catalogs option remain plain nested
  // phrase objects, exactly as before.
  const flattened = new Polyglot({
    phrases: { notice: { $select: ['g'], $plural: 'n', $forms: { '*|other': 'flat' } } },
    warn: silence
  });
  c.check(flattened.has('notice.$forms.*|other'), 'legacy mode flattens variant-looking objects');
  c.check(!flattened.has('notice'), 'legacy mode does not treat the object as a table');
  c.equal(flattened.t('notice', { g: 'x', n: 2 }), 'notice', 'legacy missing-key path is unchanged');
  c.throws(
    () => legacy.extendLocale('en', {}),
    /catalogs option/,
    'locale editors are unavailable without catalog mode'
  );

  // Static transformPhrase interface is untouched.
  c.equal(
    Polyglot.transformPhrase('one |||| %{smart_count}', 4, 'en'),
    '4',
    'static transformPhrase keeps its legacy signature and behavior'
  );
  c.equal(
    Polyglot.transformPhrase('Hello %{name}', { name: 'Ada' }),
    'Hello Ada',
    'static transformPhrase interpolation unchanged'
  );
}

module.exports = {
  testInheritance,
  testSelection,
  testMutations
};
